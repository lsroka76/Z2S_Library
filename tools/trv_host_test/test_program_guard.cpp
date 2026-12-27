// Host test for Z2S_TRVProgramGuard (thermostat stays in program mode).
#include <cstdio>
#include <cstdlib>
#include "../../src/Z2S_control/Z2S_trv_program_guard.h"

using G = Z2S_TRVProgramGuard;

#define CHECK(c) do { if (!(c)) { \
  printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

// 100 ms loop passes
struct Sim {
  G        g;
  uint32_t now;
  bool     clock   = false;
  bool     matches = false;

  explicit Sim(uint32_t start = 5000) : now(start) {}
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 100) {
      now += 100;
      g.update(now, clock, matches);
    }
  }
};

static void testAll(uint32_t start) {
  // software restart: clock ready at once, thermostat already matches
  { Sim s(start); s.clock = s.matches = true;
    s.run(9900); CHECK(!s.g.synced); s.run(300); CHECK(s.g.synced); }

  // late clock: a match with the old setpoint before the clock doesn't count
  { Sim s(start); s.matches = true; s.run(60000); CHECK(!s.g.synced);
    s.clock = true; s.run(5000); CHECK(!s.g.synced);
    s.matches = false; s.run(60000); CHECK(!s.g.synced);  // program changed
    s.matches = true; s.run(200); CHECK(s.g.synced); }

  // it stays on: a change by hand later has to reach the channel
  { Sim s(start); s.clock = s.matches = true; s.run(11000);
    s.matches = false; s.run(3600000); CHECK(s.g.synced); }

  // clock lost again (not expected): nothing starts over
  { Sim s(start); s.clock = s.matches = true; s.run(11000);
    s.clock = s.matches = false; s.run(1000); s.clock = true; s.run(1000);
    CHECK(s.g.synced); }

  // never matches: 10 minutes
  { Sim s(start); s.clock = true; s.run(599900); CHECK(!s.g.synced);
    s.run(300); CHECK(s.g.synced); }

  // no clock: 10 minutes, and once more from the moment the clock is set
  { Sim s(start); s.run(599900); CHECK(!s.g.synced);
    s.run(300); CHECK(s.g.synced);
    s.run(600000); CHECK(s.g.synced);
    s.clock = true; s.run(100); CHECK(!s.g.synced);
    s.run(599000); CHECK(!s.g.synced); s.run(1200); CHECK(s.g.synced); }
}

int main() {
  testAll(5000);
  testAll(0xFFFFFFFF - 3000);  // millis() wrap
  printf("program guard: OK\n");
  return 0;
}
