#include "../WakeCycle.h"
#include <cassert>
#include <cstdio>

int main() {
  WakeCycle cycle(900000, 30000);
  cycle.begin(100);
  assert(!cycle.shouldMeasure(10100, false));
  assert(!cycle.shouldFinish(10100, 0));
  assert(cycle.shouldMeasure(10100, true));
  cycle.measurementTaken();
  assert(!cycle.shouldMeasure(10200, true));
  assert(!cycle.shouldFinish(12000, 1));
  assert(cycle.shouldFinish(12000, 0));
  assert(cycle.sleepDuration(12100) == 888000);

  cycle.begin(0);
  assert(!cycle.shouldMeasure(29999, false));
  assert(cycle.shouldMeasure(30000, false));
  cycle.measurementTaken();
  assert(cycle.shouldFinish(30000, 360));
  assert(cycle.sleepDuration(33000) == 867000);
  assert(cycle.sleepDuration(900001) == 1000);

  cycle.begin(UINT32_MAX - 10000);
  assert(!cycle.expired(19998));
  assert(cycle.expired(19999));

  const int64_t sync = 1796400000;
  assert(!clockIsTrusted(0, 0));
  assert(!clockIsTrusted(sync, 0));
  assert(clockIsTrusted(sync + 900, sync));
  assert(clockIsTrusted(sync + 3600, sync));
  assert(!clockIsTrusted(sync + 3601, sync));
  assert(!clockIsTrusted(sync - 1, sync));
  std::puts("Wake cycle tests passed: early sleep, unavailable network/NTP, deadlines, clock retention");
}
