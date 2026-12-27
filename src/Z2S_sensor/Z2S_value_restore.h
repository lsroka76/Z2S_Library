#ifndef Z2S_VALUE_RESTORE_H_
#define Z2S_VALUE_RESTORE_H_

#include <Arduino.h>

/*****************************************************************************/
/*
 * Age bookkeeping of a value restored from the planned-restart snapshot
 * (examples/Z2S_Gateway/z2s_values_snapshot.cpp).
 *
 * restored_age_ms: how old the value was when it was restored (time since
 * the device was last heard before the restart + the downtime).
 * restored_at_ms:  millis() at restore.
 *
 * The channel timeout continues from that age: the channel goes offline
 * after (timeout - restored_age_ms) unless a real report comes first.
 * No signed millis() comparisons, so nothing changes for channels that were
 * not restored.
 */
/*****************************************************************************/

// Channels with timeout 0. Many battery sensors report at least once an hour,
// so allow a little more.
#define Z2S_RESTORE_NO_TIMEOUT_CAP_MS   (65UL * 60UL * 1000UL)

struct Z2S_RestoredAge {

  uint32_t restored_at_ms  = 0;
  uint32_t restored_age_ms = 0;
  bool     active          = false;

  void set(uint32_t age_ms) {

    restored_at_ms  = millis();
    restored_age_ms = age_ms;
    active          = true;
  }

  void clear() {

    active = false;
  }

  // current age of the restored value
  uint32_t ageNow() const {

    return restored_age_ms + (millis() - restored_at_ms);
  }

  // timeout to use while the restored value is shown: what is left of it
  uint32_t remainingTimeout(uint32_t timeout_ms) const {

    if (!active)
      return timeout_ms;

    return (timeout_ms > restored_age_ms) ? (timeout_ms - restored_age_ms) : 1;
  }
};

#endif  // Z2S_VALUE_RESTORE_H_
