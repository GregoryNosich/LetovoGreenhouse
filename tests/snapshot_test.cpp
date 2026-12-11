#include "../TelemetrySnapshot.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

struct MemoryFile {
  std::vector<uint8_t> bytes;
  size_t position = 0;
  size_t writeLimit = SIZE_MAX;
  size_t size() const { return bytes.size(); }
  bool seek(size_t target) {
    if (target > size()) return false;
    position = target;
    return true;
  }
  size_t read(uint8_t *output, size_t count) {
    count = std::min(count, size() - position);
    std::memcpy(output, bytes.data() + position, count);
    position += count;
    return count;
  }
  size_t write(const uint8_t *input, size_t count) {
    count = std::min(count, writeLimit);
    if (position + count > size()) bytes.resize(position + count);
    std::memcpy(bytes.data() + position, input, count);
    position += count;
    return count;
  }
};

Measurement sample(unsigned index) {
  Measurement result = {};
  std::snprintf(result.id, sizeof(result.id), "00000000-0000-4000-8000-%012u", index);
  result.timestamp = 1796400217 + index * 900;
  result.hasTime = true;
  result.temperature = 24.6f;
  result.humidity = 67.3f;
  result.rssi = -38;
  result.hasRssi = true;
  result.sent = true;
  result.sentAt = 123456;
  return result;
}

int main() {
  assert((updateChecksum(0xFFFFFFFFu, "123456789", 9) ^ 0xFFFFFFFFu) == 0xCBF43926u);
  TelemetryBuffer<3> original;
  original.add(sample(1));
  Measurement unknown = sample(2);
  unknown.hasTime = unknown.hasRssi = false;
  unknown.temperature = unknown.humidity = NAN;
  original.add(unknown);

  MemoryFile old;
  assert(writeSnapshot(old, original, 4));
  SnapshotHeader a = {}, b = {};
  assert(inspectSnapshot(old, 3, a));
  assert(a.count == 2 && a.generation == 4);
  TelemetryBuffer<3> restored;
  assert(readSnapshot(old, restored, a));
  assert(restored.size() == 2);
  assert(!std::strcmp(restored.at(0).id, original.at(0).id));
  assert(restored.at(0).timestamp == original.at(0).timestamp);
  assert(restored.at(0).temperature == original.at(0).temperature);
  assert(restored.at(0).humidity == original.at(0).humidity);
  assert(restored.at(0).rssi == -38 && restored.at(0).hasRssi);
  assert(!restored.at(0).sent && restored.at(0).sentAt == 0);
  assert(restored.next(0, 15000) != nullptr);
  assert(!restored.at(1).hasTime && !restored.at(1).hasRssi);
  assert(std::isnan(restored.at(1).temperature) && std::isnan(restored.at(1).humidity));

  MemoryFile damaged = old;
  damaged.bytes.back() ^= 1;
  assert(!readSnapshot(damaged, restored, b));
  assert(restored.size() == 2);
  damaged = old;
  damaged.bytes[offsetof(SnapshotHeader, generation)] ^= 1;
  assert(!inspectSnapshot(damaged, 3, b));

  MemoryFile interrupted;
  assert(writeSnapshot(interrupted, original, 5));
  interrupted.bytes.resize(interrupted.size() - 3);
  bool validOld = inspectSnapshot(old, 3, a);
  bool validNew = inspectSnapshot(interrupted, 3, b);
  assert(newestSnapshot(validOld, a, validNew, b) == 0);
  assert(newestSnapshot(false, a, false, b) == -1);

  MemoryFile shortWrite;
  shortWrite.writeLimit = 8;
  assert(!writeSnapshot(shortWrite, original, 5));
  TelemetryBuffer<1> tooSmall;
  SnapshotHeader ignored;
  assert(!readSnapshot(old, tooSmall, ignored));

  original.clear();
  MemoryFile empty;
  assert(writeSnapshot(empty, original, 5));
  assert(inspectSnapshot(empty, 3, b));
  assert(newestSnapshot(true, a, true, b) == 1);
  assert(readSnapshot(empty, restored, b) && restored.size() == 0);
  a.generation = UINT32_MAX;
  b.generation = 0;
  assert(newestSnapshot(true, a, true, b) == 1);

  TelemetryBuffer<360> full, fullRestored;
  for (unsigned i = 0; i < 360; ++i) full.add(sample(i));
  MemoryFile maximum;
  assert(writeSnapshot(maximum, full, 7));
  assert(readSnapshot(maximum, fullRestored, a));
  assert(fullRestored.size() == 360);
  for (size_t i = 0; i < full.size(); ++i) {
    assert(!std::strcmp(full.at(i).id, fullRestored.at(i).id));
    assert(full.at(i).timestamp == fullRestored.at(i).timestamp);
    assert(!fullRestored.at(i).sent);
  }
  std::puts("Snapshot tests passed: restore, null values, interrupted writes, corruption, full queue");
}
