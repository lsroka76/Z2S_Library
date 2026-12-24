#ifndef Z2S_TRV_RESTORED_OUTPUT_H_
#define Z2S_TRV_RESTORED_OUTPUT_H_

#include <stdint.h>

/*****************************************************************************/
/*
 * Heating state / valve opening (0..100) of a Zigbee thermostat, kept over a
 * planned restart (examples/Z2S_Gateway/z2s_values_snapshot.cpp).
 *
 * The restored value only fills the gap until the thermostat's real state is
 * known - nothing extra is sent to any thermostat. It lasts at most LIMIT_MS
 * from the save, the restart included.
 *
 * Most Tuya thermostats are set to the minimum and back after a restart, to
 * make them report their state (Z2S_TRVInterface::runInitSequence()). While
 * the minimum is active "not heating" is true but only caused by the gateway,
 * so it is remembered and not shown:
 *   BEFORE  - not started, or only queried: reports are real, show them
 *   MINIMUM - minimum setpoint active: remember reports
 *   AFTER   - setpoint sent back, and GRACE_MS after the sequence: heating is
 *             shown at once, "not heating" when the time is up
 *   NONE    - no such sequence (or long finished): the first report counts
 *
 * No Arduino/SDK dependencies - host test in tools/trv_host_test.
 */
/*****************************************************************************/

struct Z2S_TRVRestoredOutput {

  static constexpr uint32_t LIMIT_MS = 10UL * 60UL * 1000UL;
  static constexpr uint32_t GRACE_MS = 30UL * 1000UL;

  enum Phase : uint8_t { NONE, BEFORE, MINIMUM, AFTER };

  bool     active      = false;
  bool     reported    = false;   // the shown value is already a real one
  bool     has_pending = false;
  bool     sequence    = false;   // the sequence has been running
  bool     grace       = false;   // ... and ended at grace_ms
  uint8_t  pending     = 0;
  uint32_t age_ms      = 0;       // age at restore (since the save)
  uint32_t start_ms    = 0;
  uint32_t grace_ms    = 0;

  void restore(uint32_t now_ms, uint32_t restored_age_ms) {

    *this    = Z2S_TRVRestoredOutput();
    active   = true;
    age_ms   = restored_age_ms;
    start_ms = now_ms;
  }

  void clear() { active = false; }

  // shown value comes from before the restart, the thermostat said nothing yet
  bool isOnlyRestored() const { return active && !reported; }

  uint32_t ageNow(uint32_t now_ms) const {

    return age_ms + (now_ms - start_ms);
  }

  // A report from the thermostat. true = show it now
  bool onReport(uint8_t value, Phase phase) {

    if (!active)
      return true;

    if ((phase == NONE) && !sequence) {
      active = false;
      return true;
    }

    if (phase == BEFORE) {
      reported = true;
      return true;
    }

    if ((phase == MINIMUM) || (value == 0)) {
      pending     = value;
      has_pending = true;
      return false;
    }

    active = false;               // heating again after the setpoint is back
    return true;
  }

  // Every pass. true = show new_value now
  bool update(uint32_t now_ms, Phase phase, uint8_t &new_value) {

    if (!active)
      return false;

    if ((phase == MINIMUM) || (phase == AFTER)) {
      sequence = true;
    } else if (sequence && (phase == NONE) && !grace) {
      grace    = true;
      grace_ms = now_ms;
    }

    if (grace && ((now_ms - grace_ms) >= GRACE_MS)) {

      grace = false;
      if (has_pending || reported) {
        active    = false;
        new_value = pending;
        return has_pending;
      }
      sequence = false;           // silent so far: wait for its own report
    }

    if (ageNow(now_ms) >= LIMIT_MS) {

      active = false;
      if (has_pending) {
        new_value = pending;
        return true;
      }
      if (reported)
        return false;
      new_value = 0;              // as without a restored value
      return true;
    }
    return false;
  }
};

#endif  // Z2S_TRV_RESTORED_OUTPUT_H_
