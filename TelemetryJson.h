#pragma once
#include <cJSON.h>
#include "TelemetryBuffer.h"

inline bool encodeMeasurement(const Measurement &measurement, const char *deviceId,
                              char *output, size_t capacity) {
  cJSON *message = cJSON_CreateObject();
  if (!message) return false;
  bool complete =
      cJSON_AddStringToObject(message, "device_id", deviceId) &&
      cJSON_AddStringToObject(message, "measurement_id", measurement.id) &&
      (measurement.hasTime ? cJSON_AddNumberToObject(message, "timestamp", measurement.timestamp)
                           : cJSON_AddNullToObject(message, "timestamp")) &&
      cJSON_AddNumberToObject(message, "temperature", measurement.temperature) &&
      cJSON_AddNumberToObject(message, "humidity", measurement.humidity) &&
      (measurement.hasRssi ? cJSON_AddNumberToObject(message, "rssi", measurement.rssi)
                           : cJSON_AddNullToObject(message, "rssi"));
  bool encoded = complete && cJSON_PrintPreallocated(message, output, capacity, false);
  cJSON_Delete(message);
  return encoded;
}
