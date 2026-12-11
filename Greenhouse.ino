#include <Wire.h>
#include <WiFi.h>
#include <Adafruit_SHT31.h>
#include <mqtt_client.h>
#include <cJSON.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <esp_task_wdt.h>
#include <esp_sleep.h>
#include <atomic>
#include <time.h>
#include "config.h"
#include "WifiConnection.h"
#include "TelemetryBuffer.h"
#include "TelemetryJson.h"
#include "MeasurementStore.h"
#include "WakeCycle.h"

static_assert(MEASUREMENT_INTERVAL_MS > MAX_AWAKE_MS + SHUTDOWN_TIMEOUT_MS,
              "Measurement interval must exceed the wake window");

Adafruit_SHT31 sensor;
WifiConnection wifi(WIFI_NETWORKS);
TelemetryBuffer<BUFFER_SIZE> measurements;
MeasurementStore<BUFFER_SIZE> storage;
WakeCycle cycle(MEASUREMENT_INTERVAL_MS, MAX_AWAKE_MS);
RTC_DATA_ATTR int64_t lastTimeSync = 0;
esp_mqtt_client_handle_t mqtt = nullptr;
QueueHandle_t acknowledgements;
std::atomic<bool> mqttConnected{false}, mqttReady{false};
std::atomic<bool> mqttDisconnected{false}, ntpUpdated{false}, closingSession{false};
char telemetryTopic[96], ackTopic[96], statusTopic[96];
char onlineStatus[96], offlineStatus[96];
bool sensorReady = false, mqttStarted = false, mqttConnecting = false;
bool restartRequested = false, offlineQueued = false;
bool timeTrusted = false, ntpStarted = false, rssiPrepared = false;
bool queueDirty = false, storageFailed = false;
uint32_t shutdownDeadline = 0;
uint32_t nextMqttAttempt = 0, mqttRetry = 1000;
uint32_t lastPublish = 0;

bool due(uint32_t now, uint32_t deadline) {
  return int32_t(now - deadline) >= 0;
}

void scheduleRetry(uint32_t &deadline, uint32_t &interval) {
  deadline = millis() + interval;
  interval = interval >= 32000 ? 60000 : interval * 2;
}

void onMqttEvent(void *, esp_event_base_t, int32_t eventId, void *eventData) {
  auto event = static_cast<esp_mqtt_event_handle_t>(eventData);
  static int subscription = -1;

  switch (eventId) {
    case MQTT_EVENT_CONNECTED:
      mqttConnected = true;
      if (closingSession.load()) break;
      subscription = esp_mqtt_client_subscribe(mqtt, ackTopic, 1);
      esp_mqtt_client_enqueue(mqtt, statusTopic, onlineStatus, 0, 1, true, true);
      Serial.println("MQTT connected");
      if (subscription < 0) esp_mqtt_client_disconnect(mqtt);
      break;

    case MQTT_EVENT_SUBSCRIBED:
      if (event->msg_id == subscription) {
        mqttReady = true;
        Serial.println("ACK subscription ready");
      }
      break;

    case MQTT_EVENT_DISCONNECTED:
      mqttReady = false;
      mqttConnected = false;
      mqttDisconnected = true;
      Serial.println("MQTT disconnected");
      break;

    case MQTT_EVENT_DATA: {
      if (event->retain || event->current_data_offset != 0 ||
          event->data_len != event->total_data_len || event->data_len > 256 ||
          event->topic_len != strlen(ackTopic) ||
          memcmp(event->topic, ackTopic, event->topic_len) != 0) break;

      cJSON *message = cJSON_ParseWithLength(event->data, event->data_len);
      cJSON *id = cJSON_GetObjectItemCaseSensitive(message, "measurement_id");
      cJSON *status = cJSON_GetObjectItemCaseSensitive(message, "status");
      if (cJSON_IsString(id) && strlen(id->valuestring) == 36 &&
          cJSON_IsString(status) && strcmp(status->valuestring, "ok") == 0) {
        char confirmedId[37];
        memcpy(confirmedId, id->valuestring, sizeof(confirmedId));
        xQueueSend(acknowledgements, confirmedId, 0);
      }
      cJSON_Delete(message);
      break;
    }

    case MQTT_EVENT_ERROR:
      if (event->error_handle) {
        Serial.printf("MQTT error: type=%d, TLS=%d, broker=%d\n",
                      event->error_handle->error_type,
                      event->error_handle->esp_tls_last_esp_err,
                      event->error_handle->connect_return_code);
      }
      break;
  }
}

void setupMqtt() {
  if (!MQTT_HOST[0] || !MQTT_USER[0] || !MQTT_PASSWORD[0] || !MQTT_CA[0]) {
    Serial.println("Fill MQTT settings and CA certificate in config.h");
    return;
  }

  esp_mqtt_client_config_t settings = {};
  settings.broker.address.hostname = MQTT_HOST;
  settings.broker.address.port = MQTT_PORT;
  settings.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
  settings.broker.verification.certificate = MQTT_CA;
  settings.broker.verification.skip_cert_common_name_check = false;
  settings.credentials.client_id = DEVICE_ID;
  settings.credentials.username = MQTT_USER;
  settings.credentials.authentication.password = MQTT_PASSWORD;
  settings.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
  settings.session.keepalive = 30;
  settings.session.last_will.topic = statusTopic;
  settings.session.last_will.msg = offlineStatus;
  settings.session.last_will.qos = 1;
  settings.session.last_will.retain = true;
  settings.network.disable_auto_reconnect = true;
  settings.network.timeout_ms = 5000;
  settings.buffer.size = 1024;
  settings.outbox.limit = 8192;
  mqtt = esp_mqtt_client_init(&settings);
  if (mqtt) {
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(mqtt, MQTT_EVENT_ANY,
                                                 onMqttEvent, nullptr));
  } else {
    Serial.println("MQTT init failed");
  }
}

void maintainConnections() {
  const uint32_t now = millis();
  static bool wifiWasConnected = false;
  wifi.run(timeTrusted);
  bool wifiConnected = WiFi.status() == WL_CONNECTED;

  if (wifiConnected != wifiWasConnected) {
    Serial.println(wifiConnected ? "Wi-Fi connected" : "Wi-Fi disconnected");
    if (wifiConnected) {
      Serial.printf("Network: %s | signal=%d dBm\n", WiFi.SSID().c_str(), WiFi.RSSI());
      Serial.println(WiFi.localIP());
    }
    wifiWasConnected = wifiConnected;
  }
  if (mqttDisconnected.exchange(false)) {
    mqttConnecting = false;
    scheduleRetry(nextMqttAttempt, mqttRetry);
  }
  if (!wifiConnected) return;
  if (!ntpStarted) {
    configTime(0, 0, NTP_SERVER, "time.google.com");
    ntpStarted = true;
  }
  if (!mqtt || !timeTrusted) return;
  if (mqttConnected.load()) {
    mqttRetry = 1000;
    return;
  }
  if (!mqttConnecting && due(now, nextMqttAttempt)) {
    Serial.println("Connecting MQTT...");
    esp_err_t result = mqttStarted ? esp_mqtt_client_reconnect(mqtt)
                                  : esp_mqtt_client_start(mqtt);
    if (result == ESP_OK) {
      mqttStarted = true;
      mqttConnecting = true;
    } else {
      Serial.printf("MQTT connect error: %s\n", esp_err_to_name(result));
      scheduleRetry(nextMqttAttempt, mqttRetry);
    }
  }
}

void updateClock() {
  if (ntpUpdated.exchange(false)) {
    lastTimeSync = time(nullptr);
    Serial.println("NTP synchronized");
  }
  timeTrusted = clockIsTrusted(time(nullptr), lastTimeSync);
}

bool saveQueue() {
  if (!queueDirty) return true;
  if (!storage.save(measurements)) {
    Serial.println("Storage error: pending measurements could not be saved");
    return false;
  }
  queueDirty = false;
  Serial.printf("Queue saved: %u\n", unsigned(measurements.size()));
  return true;
}

void takeMeasurement() {
  float temperature = NAN, humidity = NAN;
  if (!sensorReady) sensorReady = sensor.begin(0x44);
  if (sensorReady && !sensor.readBoth(&temperature, &humidity)) sensorReady = false;
  const bool timestampValid = timeTrusted;
  const time_t timestamp = time(nullptr);

  uint8_t bytes[16];
  esp_fill_random(bytes, sizeof(bytes));
  bytes[6] = (bytes[6] & 0x0F) | 0x40;
  bytes[8] = (bytes[8] & 0x3F) | 0x80;
  Measurement measurement = {};
  measurement.timestamp = timestamp;
  measurement.hasTime = timestampValid;
  measurement.temperature = temperature;
  measurement.humidity = humidity;
  measurement.hasRssi = WiFi.status() == WL_CONNECTED;
  measurement.rssi = measurement.hasRssi ? WiFi.RSSI() : 0;
  snprintf(measurement.id, sizeof(measurement.id),
           "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
           bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
           bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);

  if (measurements.full()) Serial.println("Buffer full: dropping oldest measurement");
  measurements.add(measurement);
  cycle.measurementTaken();
  queueDirty = true;
  storageFailed = !saveQueue();
  char payload[320];
  if (encodeMeasurement(measurement, DEVICE_ID, payload, sizeof(payload))) {
    Serial.printf("%s | buffer=%u\n", payload, unsigned(measurements.size()));
  } else {
    Serial.println("JSON encoding failed");
  }
}

void processAcknowledgements() {
  char id[37];
  while (xQueueReceive(acknowledgements, id, 0) == pdTRUE) {
    if (measurements.acknowledge(id)) {
      queueDirty = true;
      Serial.printf("ACK %s | buffer=%u\n", id, unsigned(measurements.size()));
    }
  }
}

void sendMeasurements() {
  uint32_t now = millis();
  if (storageFailed || !mqttReady.load() || now - lastPublish < 25) return;
  if (!rssiPrepared) {
    if (WiFi.status() != WL_CONNECTED) return;
    const int rssi = WiFi.RSSI();
    for (size_t i = 0; i < measurements.size(); ++i) {
      Measurement &measurement = measurements.at(i);
      if (!measurement.hasRssi) {
        measurement.rssi = rssi;
        measurement.hasRssi = true;
        queueDirty = true;
      }
    }
    storageFailed = !saveQueue();
    rssiPrepared = true;
    if (storageFailed) return;
  }
  Measurement *measurement = measurements.next(now, ACK_TIMEOUT_MS);
  if (!measurement) return;
  char payload[320];
  if (!encodeMeasurement(*measurement, DEVICE_ID, payload, sizeof(payload))) return;
  int result = esp_mqtt_client_enqueue(mqtt, telemetryTopic, payload, 0, 1, false, true);
  lastPublish = now;
  if (result >= 0) {
    measurement->sent = true;
    measurement->sentAt = now;
    Serial.printf("Queued %s\n", measurement->id);
  } else {
    Serial.printf("MQTT enqueue failed: %d\n", result);
  }
}

void beginShutdown() {
  closingSession = true;
  shutdownDeadline = millis() + SHUTDOWN_TIMEOUT_MS;
}

void finishSession() {
  bool delivered = false;
  if (mqtt && mqttConnected.load()) {
    if (!offlineQueued) {
      offlineQueued = esp_mqtt_client_enqueue(mqtt, statusTopic, offlineStatus,
                                               0, 1, true, true) >= 0;
    }
    delivered = offlineQueued && esp_mqtt_client_get_outbox_size(mqtt) == 0;
    if (!delivered && !due(millis(), shutdownDeadline)) return;
    if (delivered) {
      esp_mqtt_client_disconnect(mqtt);
      Serial.println("Offline confirmed");
    } else {
      Serial.println("Offline unconfirmed; broker will use LWT");
    }
  }
  disableLoopWDT();
  WiFi.disconnect(true);
  if (mqttStarted) esp_mqtt_client_stop(mqtt);
  if (mqtt) esp_mqtt_client_destroy(mqtt);
  processAcknowledgements();
  updateClock();
  saveQueue();
  storage.end();
  Wire.end();
  if (restartRequested) {
    Serial.println("Restarting");
    Serial.flush();
    ESP.restart();
  }
  const uint32_t sleepMs = cycle.sleepDuration(millis());
  Serial.printf("Deep sleep: %lu seconds | pending=%u\n",
                static_cast<unsigned long>(sleepMs / 1000), unsigned(measurements.size()));
  Serial.flush();
  ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(uint64_t(sleepMs) * 1000));
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  cycle.begin(millis());
  if (!storage.begin()) {
    Serial.println("Storage unavailable: check the LittleFS partition");
  } else if (!storage.restore(measurements)) {
    Serial.println("No valid queue snapshot found");
  }
  Serial.printf("Pending after wake: %u\n", unsigned(measurements.size()));
  updateClock();
  Wire.begin(21, 22); // SDA, SCL

  Wire.setTimeOut(50);
  sensorReady = sensor.begin(0x44);
  if (!sensorReady) Serial.println("Sensor not found; retrying every measurement");

  snprintf(telemetryTopic, sizeof(telemetryTopic), "greenhouse/%s/telemetry", DEVICE_ID);
  snprintf(ackTopic, sizeof(ackTopic), "greenhouse/%s/ack", DEVICE_ID);
  snprintf(statusTopic, sizeof(statusTopic), "greenhouse/%s/status", DEVICE_ID);
  snprintf(onlineStatus, sizeof(onlineStatus), "{\"device_id\":\"%s\",\"status\":\"online\"}", DEVICE_ID);
  snprintf(offlineStatus, sizeof(offlineStatus), "{\"device_id\":\"%s\",\"status\":\"offline\"}", DEVICE_ID);
  acknowledgements = xQueueCreate(32, 37);
  if (!acknowledgements) ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
  setupMqtt();

  WiFi.persistent(false);
  if (!WiFi.STA.begin()) Serial.println("Wi-Fi initialization failed");
  WiFi.setAutoReconnect(false);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    Serial.printf("Wi-Fi disconnect reason: %u\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  sntp_set_time_sync_notification_cb([](struct timeval *) { ntpUpdated = true; });
  enableLoopWDT();
  Serial.println("Send r in Serial Monitor for a graceful restart");
  Serial.println("One measurement per wake; interval is 15 minutes by default");
}

void loop() {
  esp_task_wdt_reset();
  while (Serial.available()) {
    if (Serial.read() == 'r' && !restartRequested) {
      restartRequested = true;
      if (!cycle.hasMeasurement()) takeMeasurement();
      if (!closingSession.load()) beginShutdown();
    }
  }
  processAcknowledgements();
  updateClock();
  if (closingSession.load()) {
    finishSession();
    delay(5);
    return;
  }
  if (!cycle.expired(millis())) maintainConnections();
  if (cycle.shouldMeasure(millis(), timeTrusted)) takeMeasurement();
  if (storageFailed || cycle.shouldFinish(millis(), measurements.size())) {
    beginShutdown();
    delay(5);
    return;
  }
  sendMeasurements();
  delay(5);
}
