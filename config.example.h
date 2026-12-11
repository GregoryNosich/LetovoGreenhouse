#pragma once
#include "ca_certificate.h"

constexpr char WIFI_SSID[] = "YOUR_WIFI";
constexpr char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";
constexpr char MQTT_HOST[] = "mqtt.greenhouse.wgsystem.org";
constexpr unsigned MQTT_PORT = 8883;
constexpr char MQTT_USER[] = "greenhouse_01";
constexpr char MQTT_PASSWORD[] = "";
constexpr char DEVICE_ID[] = "greenhouse_01";
constexpr char NTP_SERVER[] = "pool.ntp.org";

constexpr unsigned MEASUREMENT_INTERVAL_MS = 900000;
constexpr unsigned MAX_AWAKE_MS = 30000;
constexpr unsigned SHUTDOWN_TIMEOUT_MS = 3000;
constexpr unsigned ACK_TIMEOUT_MS = 15000;
constexpr unsigned BUFFER_SIZE = 360;

