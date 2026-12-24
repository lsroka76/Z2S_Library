// Host test for Z2S_BootReadyTimer (BOTR9V after an S3-only restart).
#include <cstdio>
#include <cstdlib>
#include "../../src/Z2S_control/Z2S_boot_ready_timer.h"

#define CHECK(c) do { if (!(c)) { \
  printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

// first ms at which sending opens, 0 = never within the limit.
// seen(t) = last time the thermostat was heard
template <typename Seen>
static uint32_t run(uint32_t from, uint32_t link_at, bool kept, Seen seen,
                    uint32_t limit = 600000) {
  Z2S_BootReadyTimer t;
  t.arm();
  for (uint32_t i = 0; i < limit; i += 100)
    if (t.update(from + i, i >= link_at, kept, seen(from + i))) return i;
  return 0;
}

int main() {
  auto never = [](uint32_t) { return 0u; };

  // not armed (switched off, or not a BOTR9V): never opens
  Z2S_BootReadyTimer off;
  for (uint32_t t = 0; t < 600000; t += 100) CHECK(!off.update(t, true, true, 0));

  // counts from the C6 link, not from boot
  CHECK(run(1000, 0, true, never) == 60100);
  CHECK(run(1000, 20000, true, never) == 80100);

  // C6 restarted too, or the link never comes up: as before, never opens
  CHECK(run(1000, 5000, false, never) == 0);
  CHECK(run(1000, 0xFFFFFFFF, true, never) == 0);

  // rejoin missed while the S3 was down: reports every 2 s until 80 s,
  // opens 15 s after the last one
  CHECK(run(1000, 0, true, [](uint32_t now) {
    uint32_t i = now - 1000;
    return 1000 + (i < 80000 ? i / 2000 * 2000 : 78000); }) == 93000);

  // last heard long before the S3 started (translated time wraps below 0)
  CHECK(run(1000, 0, true, [](uint32_t) { return (uint32_t)-500000; }) == 60100);

  // millis() wrap in the middle
  CHECK(run(0xFFFFFFFF - 30000, 0, true, never) == 60100);

  // cancelled by a rejoin: the rejoin timer decides
  Z2S_BootReadyTimer c;
  c.arm();
  c.update(0, true, true, 0);
  c.cancel();
  CHECK(!c.update(100000, true, true, 0));

  printf("boot ready timer: OK\n");
}
