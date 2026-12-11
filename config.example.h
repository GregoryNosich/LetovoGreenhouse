#pragma once
#include "ca_certificate.h"
#include "WifiNetworks.h"

constexpr WifiNetwork WIFI_NETWORKS[] = {
  {"YOUR_HOME_WIFI", "HOME_PASSWORD"},
  {"YOUR_PHONE_WIFI", "PHONE_PASSWORD"},
  {"YOUR_SCHOOL_WIFI", "ACCOUNT_PASSWORD", "ACCOUNT_LOGIN"},
};

constexpr char MQTT_HOST[] = "mqtt.greenhouse.wgsystem.org";
constexpr unsigned MQTT_PORT = 8883;
constexpr char MQTT_USER[] = "greenhouse_01";
constexpr char MQTT_PASSWORD[] = "";
constexpr char DEVICE_ID[] = "greenhouse_01";
constexpr char NTP_SERVER[] = "pool.ntp.org";

constexpr unsigned MEASUREMENT_INTERVAL_MS = 900000;
constexpr unsigned MAX_AWAKE_MS = 60000;
constexpr unsigned SHUTDOWN_TIMEOUT_MS = 3000;
constexpr unsigned ACK_TIMEOUT_MS = 15000;
constexpr unsigned BUFFER_SIZE = 360;

