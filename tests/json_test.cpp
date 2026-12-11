#include "../TelemetryJson.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

int main() {
  Measurement measurement = {};
  std::strcpy(measurement.id, "550e8400-e29b-41d4-a716-446655440000");
  measurement.temperature = NAN;
  measurement.humidity = NAN;
  char payload[320];
  assert(encodeMeasurement(measurement, "greenhouse_01", payload, sizeof(payload)));
  cJSON *message = cJSON_Parse(payload);
  for (const char *name : {"timestamp", "temperature", "humidity", "rssi"}) {
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(message, name)));
  }
  cJSON_Delete(message);

  measurement.hasTime = true;
  measurement.timestamp = 1796316540;
  measurement.temperature = 24.6f;
  measurement.humidity = 67.3f;
  measurement.hasRssi = true;
  measurement.rssi = -54;
  assert(encodeMeasurement(measurement, "greenhouse_01", payload, sizeof(payload)));
  message = cJSON_Parse(payload);
  assert(cJSON_GetObjectItemCaseSensitive(message, "timestamp")->valuedouble == 1796316540);
  assert(cJSON_GetObjectItemCaseSensitive(message, "rssi")->valuedouble == -54);
  assert(cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(message, "temperature")));
  assert(cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(message, "humidity")));
  cJSON_Delete(message);
  char repeated[320];
  measurement.sent = true;
  measurement.sentAt = 123456;
  assert(encodeMeasurement(measurement, "greenhouse_01", repeated, sizeof(repeated)));
  assert(std::strcmp(payload, repeated) == 0);
  assert(!encodeMeasurement(measurement, "greenhouse_01", repeated, 8));
  std::puts("JSON tests passed");
}
