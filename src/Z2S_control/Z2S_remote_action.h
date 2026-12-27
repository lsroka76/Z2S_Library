#ifndef Z2S_REMOTE_ACTION_H_
#define Z2S_REMOTE_ACTION_H_

#include "Z2S_remote_value.h"

// Commands for a channel of another SUPLA device (SupLAN), made from a local
// action and the last value of that channel.
//
// No Arduino or SDK dependencies: tools/remote_value_host_test. The numbers
// are checked against the SDK in Z2S_suplan_remote.cpp.
namespace Z2S_Remote {

enum Op : uint8_t {
  OP_NONE, OP_ON, OP_OFF, OP_TOGGLE, OP_OPEN, OP_CLOSE, OP_UP, OP_DOWN,
  OP_STOP, OP_OPEN_OR_STOP, OP_CLOSE_OR_STOP, OP_STEP
};

enum ActionId : uint16_t {
  A_OPEN = 10, A_CLOSE = 20, A_SHUT = 30, A_REVEAL = 40, A_TURN_ON = 60,
  A_TURN_OFF = 70, A_SET_RGBW = 80, A_OPEN_CLOSE = 90, A_STOP = 100,
  A_TOGGLE = 110, A_UP_OR_STOP = 140, A_DOWN_OR_STOP = 150,
  A_STEP_BY_STEP = 160, A_UP = 170, A_DOWN = 180, A_HVAC_SET = 230
};

enum HvacMode : uint8_t { M_NOT_SET = 0, M_OFF = 1, M_CMD_TURN_ON = 8 };

struct Command {
  uint16_t id         = 0;      // 0 = the channel doesn't have such an action
  uint8_t  length     = 0;
  uint8_t  params[16] = {};
};

// impulse: the relay opens a gate, a door etc. with a short impulse
inline Command makeCommand(const Snapshot& s, Op op, bool impulse) {

  Command c;
  if (!s.usable()) return c;

  switch (s.type) {

    case T_RELAY:
      if (isShutter(s)) {
        switch (op) {
          case OP_OPEN:          c.id = A_REVEAL;       break;
          case OP_CLOSE:         c.id = A_SHUT;         break;
          case OP_UP:            c.id = A_UP;           break;
          case OP_DOWN:          c.id = A_DOWN;         break;
          case OP_STOP:          c.id = A_STOP;         break;
          case OP_OPEN_OR_STOP:  c.id = A_UP_OR_STOP;   break;
          case OP_CLOSE_OR_STOP: c.id = A_DOWN_OR_STOP; break;
          case OP_TOGGLE:
          case OP_STEP:          c.id = A_STEP_BY_STEP; break;
          default: break;
        }
      } else if (impulse) {
        if (op == OP_ON || op == OP_TOGGLE) c.id = A_OPEN_CLOSE;
      } else {
        if (op == OP_ON) c.id = A_TURN_ON;
        if (op == OP_OFF) c.id = A_TURN_OFF;
        if (op == OP_TOGGLE) c.id = A_TOGGLE;
      }
      break;

    case T_VALVE:
      if (op == OP_TOGGLE) op = s.value[0] ? OP_OPEN : OP_CLOSE;  // 0 = open
      if (op == OP_OPEN) c.id = A_OPEN;
      if (op == OP_CLOSE) c.id = A_CLOSE;
      break;

    // -1 = keep: brightness, colour brightness and white temperature
    case T_DIMMER:
    case T_RGB:
    case T_DIMMER_RGB: {
      const bool on = (s.type != T_RGB && s.value[0]) ||
                      (s.type != T_DIMMER && s.value[1]);
      if (op == OP_TOGGLE) op = on ? OP_OFF : OP_ON;
      if (op != OP_ON && op != OP_OFF) break;
      c.id = A_SET_RGBW;
      c.length = 16;
      c.params[0] = c.params[1] = c.params[9] = 0xFF;
      c.params[7] = op == OP_ON;
      break;
    }

    // duration (4), mode, setpoints (2 + 2), flags (2)
    case T_HVAC:
      if (op == OP_TOGGLE)
        op = (s.value[1] == M_OFF || s.value[1] == M_NOT_SET) ? OP_ON : OP_OFF;
      if (op != OP_ON && op != OP_OFF) break;
      c.id = A_HVAC_SET;
      c.length = 11;
      c.params[4] = op == OP_ON ? M_CMD_TURN_ON : M_OFF;
      break;
  }
  return c;
}

// A_SET_RGBW received for a light of this gateway. -1 = keep.
struct LightCommand {
  bool    valid            = false;
  int16_t brightness       = -1;
  int16_t color_brightness = -1;
  int16_t red = -1, green = -1, blue = -1;
  int16_t white_temp       = -1;
  int8_t  on_off           = -1;
  uint8_t command          = 0;

  bool hasValues() const {
    return brightness >= 0 || color_brightness >= 0 || red >= 0 ||
           white_temp >= 0;
  }
};

// Colour 0 = keep, as in the SDK. A random colour isn't supported.
inline LightCommand parseLight(const uint8_t* params, size_t length,
                               uint8_t last_command) {

  LightCommand c;
  if (!params || length != 16) return c;
  for (size_t i = 10; i < 16; i++)
    if (params[i]) return c;

  auto percent = [params](size_t i) {
    return static_cast<int16_t>(static_cast<int8_t>(params[i]));
  };
  auto wrong = [](int16_t v) { return v < -1 || v > 100; };

  c.brightness       = percent(0);
  c.color_brightness = percent(1);
  c.white_temp       = percent(9);
  if (wrong(c.brightness) || wrong(c.color_brightness) || wrong(c.white_temp))
    return c;
  if (params[5] || params[6]) return c;
  if (params[7] != 0xFF && params[7] > 1) return c;
  if (params[8] != 0xFF && params[8] > last_command) return c;

  if (params[2] || params[3] || params[4]) {
    c.blue  = params[2];
    c.green = params[3];
    c.red   = params[4];
  }
  c.on_off  = static_cast<int8_t>(params[7]);
  c.command = params[8] == 0xFF ? 0 : params[8];
  c.valid   = true;
  return c;
}

}  // namespace Z2S_Remote

#endif  // Z2S_REMOTE_ACTION_H_
