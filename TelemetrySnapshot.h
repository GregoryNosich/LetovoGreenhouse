#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "TelemetryBuffer.h"

struct SnapshotHeader {
  uint32_t magic, version, recordSize, count, generation, checksum;
};

struct StoredMeasurement {
  char id[37];
  uint8_t flags;
  int16_t rssi;
  int64_t timestamp;
  float temperature, humidity;
};

inline uint32_t updateChecksum(uint32_t crc, const void *data, size_t size) {
  const auto *bytes = static_cast<const uint8_t *>(data);
  while (size--) {
    crc ^= *bytes++;
    for (unsigned bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
  }
  return crc;
}

inline void storeMeasurement(const Measurement &source, StoredMeasurement &target) {
  std::memset(&target, 0, sizeof(target));
  std::memcpy(target.id, source.id, sizeof(target.id));
  target.flags = (source.hasTime ? 1 : 0) | (source.hasRssi ? 2 : 0);
  target.rssi = source.rssi;
  target.timestamp = source.timestamp;
  target.temperature = source.temperature;
  target.humidity = source.humidity;
}

template <typename File, size_t Capacity>
bool writeSnapshot(File &file, const TelemetryBuffer<Capacity> &buffer, uint32_t generation) {
  SnapshotHeader header = {0x47525131u, 1, sizeof(StoredMeasurement),
                           uint32_t(buffer.size()), generation, 0};
  uint32_t crc = updateChecksum(0xFFFFFFFFu, &header, offsetof(SnapshotHeader, checksum));
  StoredMeasurement record;
  for (size_t i = 0; i < buffer.size(); ++i) {
    storeMeasurement(buffer.at(i), record);
    crc = updateChecksum(crc, &record, sizeof(record));
  }
  header.checksum = crc ^ 0xFFFFFFFFu;
  if (file.write(reinterpret_cast<const uint8_t *>(&header), sizeof(header)) != sizeof(header)) return false;
  for (size_t i = 0; i < buffer.size(); ++i) {
    storeMeasurement(buffer.at(i), record);
    if (file.write(reinterpret_cast<const uint8_t *>(&record), sizeof(record)) != sizeof(record)) return false;
  }
  return true;
}

template <typename File>
bool inspectSnapshot(File &file, size_t capacity, SnapshotHeader &header) {
  if (!file.seek(0) || file.read(reinterpret_cast<uint8_t *>(&header), sizeof(header)) != sizeof(header)) return false;
  if (header.magic != 0x47525131u || header.version != 1 ||
      header.recordSize != sizeof(StoredMeasurement) || header.count > capacity ||
      file.size() != sizeof(header) + header.count * sizeof(StoredMeasurement)) return false;
  uint32_t crc = updateChecksum(0xFFFFFFFFu, &header, offsetof(SnapshotHeader, checksum));
  StoredMeasurement record;
  for (size_t i = 0; i < header.count; ++i) {
    if (file.read(reinterpret_cast<uint8_t *>(&record), sizeof(record)) != sizeof(record)) return false;
    crc = updateChecksum(crc, &record, sizeof(record));
    if (record.id[36] != '\0' || (record.flags & ~3u)) return false;
  }
  return (crc ^ 0xFFFFFFFFu) == header.checksum;
}

template <typename File, size_t Capacity>
bool readSnapshot(File &file, TelemetryBuffer<Capacity> &buffer, SnapshotHeader &header) {
  if (!inspectSnapshot(file, Capacity, header) || !file.seek(sizeof(header))) return false;
  buffer.clear();
  StoredMeasurement record;
  for (size_t i = 0; i < header.count; ++i) {
    if (file.read(reinterpret_cast<uint8_t *>(&record), sizeof(record)) != sizeof(record)) {
      buffer.clear();
      return false;
    }
    Measurement measurement = {};
    std::memcpy(measurement.id, record.id, sizeof(measurement.id));
    measurement.hasTime = record.flags & 1;
    measurement.hasRssi = record.flags & 2;
    measurement.rssi = record.rssi;
    measurement.timestamp = record.timestamp;
    measurement.temperature = record.temperature;
    measurement.humidity = record.humidity;
    buffer.add(measurement);
  }
  return true;
}

inline int newestSnapshot(bool validA, const SnapshotHeader &a,
                          bool validB, const SnapshotHeader &b) {
  if (!validA) return validB ? 1 : -1;
  if (!validB) return 0;
  return int32_t(b.generation - a.generation) > 0 ? 1 : 0;
}
