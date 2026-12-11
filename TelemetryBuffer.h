#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

struct Measurement {
  char id[37];
  int64_t timestamp;
  float temperature;
  float humidity;
  int rssi;
  uint32_t sentAt;
  bool sent;
  bool hasTime;
  bool hasRssi;
};

template <size_t Capacity>
class TelemetryBuffer {
 public:
  static_assert(Capacity > 0, "Buffer must not be empty");
  size_t size() const { return count; }
  bool full() const { return count == Capacity; }
  Measurement &at(size_t index) { return items[index]; }
  const Measurement &at(size_t index) const { return items[index]; }
  void clear() { count = cursor = 0; }

  void add(const Measurement &measurement) {
    if (full()) erase(0);
    items[count++] = measurement;
  }

  bool acknowledge(const char *id) {
    for (size_t i = 0; i < count; ++i) {
      if (std::strcmp(items[i].id, id) == 0) {
        erase(i);
        return true;
      }
    }
    return false;
  }

  Measurement *next(uint32_t now, uint32_t retryMs) {
    if (!count) return nullptr;
    if (!items[count - 1].sent) return &items[count - 1];
    for (size_t checked = 0; checked < count; ++checked) {
      size_t index = cursor;
      cursor = (cursor + 1) % count;
      if (!items[index].sent || uint32_t(now - items[index].sentAt) >= retryMs) {
        return &items[index];
      }
    }
    return nullptr;
  }

 private:
  Measurement items[Capacity] = {};
  size_t count = 0, cursor = 0;

  void erase(size_t index) {
    std::memmove(items + index, items + index + 1,
                 (count - index - 1) * sizeof(Measurement));
    --count;
    if (cursor > index) --cursor;
    if (cursor >= count) cursor = 0;
  }
};
