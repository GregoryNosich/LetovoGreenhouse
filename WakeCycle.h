#pragma once
#include <cstddef>
#include <cstdint>

class WakeCycle {
 public:
  WakeCycle(uint32_t intervalMs, uint32_t awakeMs)
      : interval(intervalMs), awakeLimit(awakeMs) {}

  void begin(uint32_t now) { started = now; measured = false; }
  void measurementTaken() { measured = true; }
  bool hasMeasurement() const { return measured; }
  bool expired(uint32_t now) const { return uint32_t(now - started) >= awakeLimit; }
  bool shouldMeasure(uint32_t now, bool clockReady) const {
    return !measured && (clockReady || expired(now));
  }
  bool shouldFinish(uint32_t now, size_t pending) const {
    return measured && (pending == 0 || expired(now));
  }
  uint32_t sleepDuration(uint32_t now) const {
    const uint32_t elapsed = now - started;
    return elapsed < interval ? interval - elapsed : 1000;
  }

 private:
  uint32_t interval, awakeLimit, started = 0;
  bool measured = false;
};

inline bool clockIsTrusted(int64_t now, int64_t lastSync, uint32_t maxAge = 3600) {
  return lastSync >= 1700000000 && now >= lastSync && uint64_t(now - lastSync) <= maxAge;
}
