#pragma once
#include <LittleFS.h>
#include <esp_partition.h>
#include "TelemetrySnapshot.h"

template <size_t Capacity>
class MeasurementStore {
 public:
  bool begin() {
    if (LittleFS.begin(false)) return ready = true;
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
    if (!partition) return false;
    uint8_t bytes[256];
    for (size_t offset = 0; offset < partition->size; offset += sizeof(bytes)) {
      size_t size = partition->size - offset;
      if (size > sizeof(bytes)) size = sizeof(bytes);
      if (esp_partition_read(partition, offset, bytes, size) != ESP_OK) return false;
      for (size_t i = 0; i < size; ++i) if (bytes[i] != 0xFF) return false;
    }
    Serial.println("Preparing empty storage partition");
    return ready = LittleFS.format() && LittleFS.begin(false);
  }

  bool restore(TelemetryBuffer<Capacity> &buffer) {
    if (!ready) return false;
    SnapshotHeader a = {}, b = {};
    bool validA = inspect(0, a), validB = inspect(1, b);
    active = newestSnapshot(validA, a, validB, b);
    if (active < 0) return !LittleFS.exists(path(0)) && !LittleFS.exists(path(1));
    File file = LittleFS.open(path(active), FILE_READ);
    SnapshotHeader header;
    if (!readSnapshot(file, buffer, header)) return false;
    generation = header.generation;
    return true;
  }

  bool save(const TelemetryBuffer<Capacity> &buffer) {
    if (!ready) return false;
    const int next = active == 0 ? 1 : 0;
    File file = LittleFS.open(path(next), FILE_WRITE);
    if (!file) return false;
    bool written = writeSnapshot(file, buffer, generation + 1);
    file.flush();
    file.close();
    SnapshotHeader header;
    if (!written || !inspect(next, header)) return false;
    active = next;
    generation = header.generation;
    return true;
  }

  void end() { if (ready) LittleFS.end(); }

 private:
  bool ready = false;
  int active = -1;
  uint32_t generation = 0;

  const char *path(int slot) const { return slot == 0 ? "/queue-a.bin" : "/queue-b.bin"; }
  bool inspect(int slot, SnapshotHeader &header) {
    File file = LittleFS.open(path(slot), FILE_READ);
    return file && inspectSnapshot(file, Capacity, header);
  }
};
