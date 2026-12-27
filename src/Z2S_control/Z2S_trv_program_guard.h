#ifndef Z2S_TRV_PROGRAM_GUARD_H_
#define Z2S_TRV_PROGRAM_GUARD_H_

#include <stdint.h>

/*****************************************************************************/
/*
 * Keeps a Zigbee thermostat in program mode (weekly schedule) after a restart.
 *
 * In program mode a setpoint reported by the thermostat that differs from the
 * program means "changed by hand" and switches the channel to manual. After a
 * restart the difference often has another cause: the clock came late, the
 * program changed around the restart, or the thermostat had not taken the last
 * setpoint yet. So its setpoints are ignored until it has shown the program's
 * setpoint once. The gateway keeps sending that setpoint in the meantime.
 *
 * The match counts only SETTLE_MS after the clock is set, when the setpoint
 * comes from the right program. A thermostat that never matches is ignored for
 * LIMIT_MS at most. The time starts again when the clock is set, because the
 * program can change at that moment.
 *
 * No Arduino/SDK dependencies - host test in tools/trv_host_test.
 */
/*****************************************************************************/

struct Z2S_TRVProgramGuard {

  static constexpr uint32_t LIMIT_MS  = 10UL * 60UL * 1000UL;
  static constexpr uint32_t SETTLE_MS = 10UL * 1000UL;

  bool     synced     = false;  // setpoints from the thermostat count
  bool     started    = false;
  bool     clock_seen = false;
  uint32_t start_ms   = 0;      // first pass, then the time the clock was set

  // Every pass while the thermostat can be reached.
  // matches: the last setpoint it reported is the one the channel wants
  void update(uint32_t now_ms, bool clock_ready, bool matches) {

    if (synced && clock_seen)
      return;

    if (!started) {
      started  = true;
      start_ms = now_ms;
    }

    if (clock_ready && !clock_seen) {
      clock_seen = true;
      synced     = false;
      start_ms   = now_ms;
    }

    const uint32_t elapsed_ms = now_ms - start_ms;

    if ((elapsed_ms >= LIMIT_MS) ||
        (clock_seen && matches && (elapsed_ms >= SETTLE_MS)))
      synced = true;
  }
};

#endif  // Z2S_TRV_PROGRAM_GUARD_H_
