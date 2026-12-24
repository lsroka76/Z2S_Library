#ifndef Z2S_BOOT_READY_TIMER_H_
#define Z2S_BOOT_READY_TIMER_H_

#include <stdint.h>

/*****************************************************************************/
/*
 * BOTR9V after a restart of the S3 only.
 *
 * Nothing may be sent to this thermostat while it reports after a rejoin -
 * it would enter a bootloop. Sending is therefore blocked at boot and opened
 * by its last report (Sunday schedule) or 60 s after a rejoin.
 * When only the S3 restarts, the C6 keeps the Zigbee network running, so the
 * thermostat doesn't rejoin and nothing would open sending again.
 *
 * This timer opens it 60 s after the C6 link is up, but only when the C6 kept
 * running and the thermostat has been quiet for 15 s: its rejoin may have
 * happened while the S3 was down. No Arduino/SDK dependencies - host test in
 * tools/trv_host_test.
 */
/*****************************************************************************/

struct Z2S_BootReadyTimer {

  static constexpr uint32_t WAIT_MS  = 60UL * 1000UL;
  static constexpr uint32_t QUIET_MS = 15UL * 1000UL;

  enum State : uint8_t { OFF, WAIT_LINK, RUNNING };

  State    state    = OFF;
  uint32_t start_ms = 0;

  void arm()    { state = WAIT_LINK; }
  void cancel() { state = OFF; }

  // Returns true once: sending may be opened now.
  // last_seen_ms: 0 = the thermostat hasn't been heard yet
  bool update(uint32_t now_ms, bool link_up, bool c6_kept_running,
              uint32_t last_seen_ms) {

    if (state == OFF)
      return false;

    if (state == WAIT_LINK) {

      if (!link_up)
        return false;

      if (!c6_kept_running) {   // the thermostat rejoins - as before
        state = OFF;
        return false;
      }
      state    = RUNNING;
      start_ms = now_ms;
      return false;
    }

    if ((now_ms - start_ms) <= WAIT_MS)
      return false;

    if (last_seen_ms && ((now_ms - last_seen_ms) < QUIET_MS))
      return false;

    state = OFF;
    return true;
  }
};

#endif  // Z2S_BOOT_READY_TIMER_H_
