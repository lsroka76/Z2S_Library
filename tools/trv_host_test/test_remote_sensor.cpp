// Host test for Z2S_TRVRemoteSensor (room sensor on another device).
#include <cstdio>
#include <cstdlib>
#include "../../src/Z2S_control/Z2S_trv_remote_sensor.h"

using R = Z2S_TRVRemoteSensor;

#define CHECK(c) do { if (!(c)) { \
  printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

// 5 s refreshes
struct Sim {
  R        r;
  uint32_t now;
  int      on = 0, off = 0;

  explicit Sim(uint32_t start) : now(start) {}
  void run(uint32_t ms, bool remote, bool has_value) {
    for (uint32_t t = 0; t < ms; t += 5000) {
      now += 5000;
      R::Action a = r.update(now, remote, has_value);
      if (a == R::INPUT_ON) on++;
      if (a == R::INPUT_OFF) off++;
    }
  }
};

static void testAll(uint32_t start) {
  const uint32_t MIN = 60000;
  // value arrives soon after a restart: nothing is sent
  { Sim s(start); s.run(MIN, true, false); s.run(60 * MIN, true, true);
    CHECK(!s.on && !s.off); }
  // lost for good: one switch off, and one on when it returns
  { Sim s(start); s.run(MIN, true, true); s.run(4 * MIN, true, false);
    CHECK(!s.off); s.run(60 * MIN, true, false); CHECK(s.off == 1 && !s.on);
    s.run(10 * MIN, true, true); CHECK(s.off == 1 && s.on == 1); }
  // short breaks don't add up
  { Sim s(start); for (int i = 0; i < 5; i++) {
      s.run(4 * MIN, true, false); s.run(MIN, true, true); }
    CHECK(!s.on && !s.off); }
  // sensor of this gateway: never switched off
  { Sim s(start); s.run(60 * MIN, false, false); CHECK(!s.on && !s.off); }
  // changed to a sensor of this gateway while the input is off
  { Sim s(start); s.run(10 * MIN, true, false); CHECK(s.off == 1);
    s.run(5000, false, false); CHECK(s.on == 1); }
}

int main() {
  testAll(0);
  testAll(0xFFFFFFFFu - 200000);  // millis() overflow
  printf("remote sensor: OK\n");
}
