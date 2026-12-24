// Host test for Z2S_TRVRestoredOutput (heating state over a planned restart).
#include <cstdio>
#include <cstdlib>
#include "../../src/Z2S_control/Z2S_trv_restored_output.h"

using R = Z2S_TRVRestoredOutput;

#define CHECK(c) do { if (!(c)) { \
  printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

// the gateway around it: shown value, clock, 100 ms loop passes
struct Sim {
  R        r;
  R::Phase phase = R::NONE;
  uint32_t now;
  int      shown;
  int      drops = 0;    // times the boiler demand went away

  Sim(int value, uint32_t age, uint32_t start = 5000) : now(start), shown(value) {
    r.restore(now, age);
  }
  void show(int v) { if (shown > 0 && v == 0) drops++; shown = v; }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 100) {
      now += 100;
      uint8_t v = 0;
      if (r.update(now, phase, v)) show(v);
    }
  }
  void report(int v) { if (r.onReport((uint8_t)v, phase)) show(v); }
};

int main() {
  // no restored value: every report is shown, nothing else changes
  { R r; uint8_t v; CHECK(r.onReport(0, R::MINIMUM)); CHECK(r.onReport(45, R::NONE));
    CHECK(!r.update(1000000, R::NONE, v)); }

  // no sequence (ZCL, HY08WE, BOTR9V, Salus): first report wins, also idle
  { Sim s(100, 20000); s.run(5000); CHECK(s.shown == 100); s.report(0);
    CHECK(s.shown == 0 && !s.r.active); }
  { Sim s(45, 20000); s.report(30); CHECK(s.shown == 30 && !s.r.active); }

  // silent thermostat: 10 minutes from the save, the restart included
  { Sim s(100, 20000); s.run(579000); CHECK(s.shown == 100);
    s.run(1100); CHECK(s.shown == 0 && !s.r.active); }
  // same with a millis() wrap
  { Sim s(100, 20000, 0xFFFFFFFF - 1000); s.run(579000); CHECK(s.shown == 100);
    s.run(1100); CHECK(s.shown == 0); }

  // Tuya sequence, still heating: idle at the minimum, heating again
  { Sim s(100, 20000); s.phase = R::BEFORE; s.run(1000);
    s.phase = R::MINIMUM; s.run(3000); s.report(0); s.run(2000);
    s.phase = R::AFTER; s.run(2000); s.phase = R::NONE; s.run(4000);
    s.report(100); s.run(60000);
    CHECK(s.shown == 100 && s.drops == 0 && !s.r.active); }

  // really idle now: no second report, idle shown 30 s after the end
  { Sim s(100, 20000); s.phase = R::MINIMUM; s.run(3000); s.report(0);
    s.phase = R::AFTER; s.run(2000); s.phase = R::NONE;
    s.run(29000); CHECK(s.shown == 100); s.run(1500);
    CHECK(s.shown == 0 && s.drops == 1 && !s.r.active); }

  // restored idle, heating meanwhile
  { Sim s(0, 20000); s.phase = R::MINIMUM; s.run(3000); s.report(0);
    s.phase = R::AFTER; s.report(100); CHECK(s.shown == 100 && !s.r.active); }

  // setpoint echo and "idle" together: report between the end of the
  // sequence and the next pass is still held
  { Sim s(100, 20000); s.phase = R::AFTER; s.run(1000); s.phase = R::NONE;
    s.report(0); CHECK(s.shown == 100); s.run(31000); CHECK(s.shown == 0); }

  // a real report before the sequence is shown at once and, when nothing
  // else comes, kept (not dropped by the limit)
  { Sim s(100, 20000); s.phase = R::BEFORE; s.report(60); CHECK(s.shown == 60);
    CHECK(!s.r.isOnlyRestored()); s.phase = R::MINIMUM; s.run(3000);
    s.phase = R::NONE; s.run(900000); CHECK(s.shown == 60 && !s.r.active); }

  // silent through the sequence, then its own report counts at once
  { Sim s(100, 20000); s.phase = R::MINIMUM; s.run(60000); s.phase = R::AFTER;
    s.run(60000); s.phase = R::NONE; s.run(40000); CHECK(s.shown == 100);
    s.report(0); CHECK(s.shown == 0 && !s.r.active); }

  // limit reached in the middle of the sequence: the remembered report wins
  { Sim s(100, 595000); s.phase = R::MINIMUM; s.report(0); s.run(5100);
    CHECK(s.shown == 0 && !s.r.active); }

  // restarts one after another don't extend the limit
  { Sim s(100, 20000); s.run(300000); CHECK(s.r.ageNow(s.now) == 320000);
    Sim again(100, s.r.ageNow(s.now) + 20000); again.run(261000);
    CHECK(again.shown == 0); }

  printf("restored thermostat output: OK\n");
}
