#ifndef Z2S_TRV_REMOTE_SENSOR_H_
#define Z2S_TRV_REMOTE_SENSOR_H_

#include <stdint.h>

// A thermostat valve with an external temperature input, whose room sensor is a
// channel of another device (SupLAN). When that sensor has had no value for
// LOST_MS, the valve goes back to its own sensor; when the value returns, the
// external input is switched on again.
//
// A sensor on this gateway doesn't need it: its channel then gets the valve's
// own temperature (Z2S_TRVInterface::forceTRVTemperature()).
//
// No Arduino dependencies: tools/trv_host_test.
struct Z2S_TRVRemoteSensor {

  // covers a restart and short network breaks: battery valves get few writes
  static constexpr uint32_t LOST_MS = 5 * 60 * 1000;

  enum Action : uint8_t { NONE = 0, INPUT_OFF, INPUT_ON };

  uint32_t lost_since_ms = 0;
  bool     lost          = false;
  bool     input_off     = false;

  // Each refresh with an external sensor. remote: on another device.
  Action update(uint32_t now_ms, bool remote, bool has_value) {

    if (!remote || has_value) {
      const bool was_off = input_off;
      clear();
      return was_off ? INPUT_ON : NONE;
    }
    if (!lost) {
      lost          = true;
      lost_since_ms = now_ms;
    }
    if (input_off || (now_ms - lost_since_ms < LOST_MS)) return NONE;
    input_off = true;
    return INPUT_OFF;
  }

  void clear() { lost = input_off = false; }
};

#endif  // Z2S_TRV_REMOTE_SENSOR_H_
