#include "../TelemetryBuffer.h"
#include <cassert>
#include <cstdio>

Measurement makeMeasurement(const char *id) {
  Measurement result = {};
  std::snprintf(result.id, sizeof(result.id), "%s", id);
  result.temperature = 24.6f;
  result.humidity = 67.3f;
  result.timestamp = 1796316540;
  result.hasTime = true;
  return result;
}

int main() {
  TelemetryBuffer<3> buffer;
  buffer.add(makeMeasurement("first"));
  Measurement *item = buffer.next(0, 15000);
  assert(item && !std::strcmp(item->id, "first"));
  Measurement original = *item;
  item->sent = true;
  item->sentAt = 0;
  assert(buffer.next(14999, 15000) == nullptr);
  item = buffer.next(15000, 15000);
  assert(item && !std::strcmp(item->id, original.id));
  assert(item->timestamp == original.timestamp);
  assert(item->temperature == original.temperature && item->humidity == original.humidity);
  assert(buffer.size() == 1);
  assert(!buffer.acknowledge("unknown"));
  assert(buffer.acknowledge("first"));
  assert(buffer.size() == 0);

  buffer.add(makeMeasurement("oldest"));
  buffer.add(makeMeasurement("middle"));
  buffer.add(makeMeasurement("latest"));
  item = buffer.next(0, 15000);
  assert(!std::strcmp(item->id, "latest"));
  item->sent = true;
  assert(!std::strcmp(buffer.next(0, 15000)->id, "oldest"));
  assert(buffer.acknowledge("middle"));
  buffer.add(makeMeasurement("fourth"));
  buffer.add(makeMeasurement("fifth"));
  assert(buffer.full());
  assert(!buffer.acknowledge("oldest"));
  assert(buffer.acknowledge("fourth"));
  assert(buffer.acknowledge("latest"));
  assert(buffer.acknowledge("fifth"));
  assert(buffer.size() == 0);

  buffer.add(makeMeasurement("wrap"));
  item = buffer.next(0, 15000);
  item->sent = true;
  item->sentAt = UINT32_MAX - 10000;
  assert(buffer.next(4998, 15000) == nullptr);
  assert(buffer.next(4999, 15000) != nullptr);

  TelemetryBuffer<360> backlog;
  for (int i = 0; i < 360; ++i) {
    char id[37];
    std::snprintf(id, sizeof(id), "measurement-%d", i);
    backlog.add(makeMeasurement(id));
  }
  for (int i = 0; i < 360; ++i) {
    item = backlog.next(1000, 15000);
    assert(item && !item->sent);
    item->sent = true;
    item->sentAt = 1000;
  }
  assert(backlog.next(15999, 15000) == nullptr);
  for (int i = 0; i < 360; ++i) {
    item = backlog.next(16000, 15000);
    assert(item && item->sentAt == 1000);
    item->sentAt = 16000;
  }
  assert(backlog.next(16000, 15000) == nullptr);
  std::puts("Buffer tests passed");
}
