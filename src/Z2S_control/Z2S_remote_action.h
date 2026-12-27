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
  OP_STOP, OP_OPEN_OR_STOP, OP_CLOSE_OR_STOP, OP_STEP,

  // a = %: white part, colour part, colour temperature (100 = coolest)
  OP_BRIGHTNESS, OP_COLOR_BRIGHTNESS, OP_CCT,
  OP_RGB,                 // a = 0xRRGGBB, b = colour brightness, 0 = keep
  OP_POSITION,            // a = %, 100 = closed
  OP_SETPOINT,            // a = heating, b = cooling, 0.01 °C, NO_TEMP = keep
  OP_SETPOINT_KEEP_OFF,   // the same, but nothing when it is off
  OP_MANUAL, OP_SCHEDULE, OP_TOGGLE_SCHEDULE,

  // a = change from the present value; these must stay last
  OP_BRIGHTNESS_BY, OP_COLOR_BRIGHTNESS_BY, OP_ACTIVE_BRIGHTNESS_BY,
  OP_CCT_BY, OP_SETPOINT_BY
};

inline bool isRelative(Op op) { return op >= OP_BRIGHTNESS_BY; }

constexpr int16_t NO_TEMP = INT16_MIN;

enum ActionId : uint16_t {
  A_OPEN = 10, A_CLOSE = 20, A_SHUT = 30, A_REVEAL = 40,
  A_SHUT_PARTIALLY = 51, A_TURN_ON = 60,
  A_TURN_OFF = 70, A_SET_RGBW = 80, A_OPEN_CLOSE = 90, A_STOP = 100,
  A_TOGGLE = 110, A_UP_OR_STOP = 140, A_DOWN_OR_STOP = 150,
  A_STEP_BY_STEP = 160, A_UP = 170, A_DOWN = 180, A_HVAC_SET = 230
};

enum HvacMode : uint8_t { M_NOT_SET = 0, M_OFF = 1, M_CMD_TURN_ON = 8,
                          M_CMD_SCHEDULE = 9, M_CMD_MANUAL = 10 };

// colour temperature: applied when white is on, else kept for the next time
constexpr uint8_t RGBW_CMD_CCT = 19;

struct Command {
  uint16_t id         = 0;      // 0 = the channel doesn't have such an action
  uint8_t  length     = 0;
  uint8_t  params[16] = {};
};

inline int32_t percent(int32_t v) { return v < 0 ? 0 : v > 100 ? 100 : v; }

inline void put16(uint8_t* p, int16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(static_cast<uint16_t>(v) >> 8);
}

// brightness, colour brightness (2), colour B G R 0 (4), random, on/off,
// command, white temperature, reserved (6). -1 = keep.
inline Command lightCommand(const Snapshot& s, Op op, int32_t a, int16_t b) {

  Command c;
  const bool white = s.type != T_RGB;
  const bool color = s.type != T_DIMMER;
  const bool on    = (white && s.value[0]) || (color && s.value[1]);

  if (op == OP_TOGGLE) op = on ? OP_OFF : OP_ON;
  if (op == OP_ACTIVE_BRIGHTNESS_BY)
    op = color && (s.value[1] || !white) ? OP_COLOR_BRIGHTNESS_BY
                                         : OP_BRIGHTNESS_BY;
  if (op == OP_BRIGHTNESS_BY)       { op = OP_BRIGHTNESS;       a += s.value[0]; }
  if (op == OP_COLOR_BRIGHTNESS_BY) { op = OP_COLOR_BRIGHTNESS; a += s.value[1]; }
  if (op == OP_CCT_BY)              { op = OP_CCT;              a += s.value[7]; }

  uint8_t* p = c.params;
  p[0] = p[1] = p[7] = p[9] = 0xFF;

  switch (op) {
    case OP_ON:
    case OP_OFF:
      p[7] = op == OP_ON;
      break;
    case OP_BRIGHTNESS:
      if (!white) return c;
      p[0] = static_cast<uint8_t>(percent(a));
      break;
    case OP_COLOR_BRIGHTNESS:
      if (!color) return c;
      p[1] = static_cast<uint8_t>(percent(a));
      break;
    case OP_CCT:
      if (!white) return c;
      p[8] = RGBW_CMD_CCT;
      p[9] = static_cast<uint8_t>(percent(a));
      break;
    case OP_RGB:
      // black means "keep the colour" there
      if (!color || !(a & 0xFFFFFF)) return c;
      p[2] = static_cast<uint8_t>(a);
      p[3] = static_cast<uint8_t>(a >> 8);
      p[4] = static_cast<uint8_t>(a >> 16);
      // the brightness from before it was switched off isn't known here
      if (b > 0) p[1] = static_cast<uint8_t>(percent(b));
      else if (!s.value[1]) p[1] = 100;
      break;
    default:
      return c;
  }
  c.id = A_SET_RGBW;
  c.length = 16;
  return c;
}

// duration (4), mode, heating and cooling setpoint (2 + 2), flags (2)
inline Command hvacCommand(const Snapshot& s, Op op, int32_t a, int16_t b) {

  Command c;
  const uint8_t  mode  = s.value[1];
  const uint16_t flags = load<uint16_t>(s, 6);
  const bool     off   = mode == M_OFF || mode == M_NOT_SET;
  int16_t heat = NO_TEMP, cool = NO_TEMP;

  if (op == OP_TOGGLE) op = off ? OP_ON : OP_OFF;
  if (op == OP_TOGGLE_SCHEDULE)
    op = (flags & HVAC_SCHEDULE) ? OP_MANUAL : OP_SCHEDULE;

  switch (op) {
    case OP_ON:       c.params[4] = M_CMD_TURN_ON;  break;
    case OP_OFF:      c.params[4] = M_OFF;          break;
    case OP_MANUAL:   c.params[4] = M_CMD_MANUAL;   break;
    case OP_SCHEDULE: c.params[4] = M_CMD_SCHEDULE; break;

    case OP_SETPOINT_KEEP_OFF:
      if (off) return c;
      // fall through
    case OP_SETPOINT:
    case OP_SETPOINT_BY:
      // a setpoint left out would go back to the last manual one there
      if (flags & HVAC_HEAT_SET) heat = load<int16_t>(s, 2);
      if (flags & HVAC_COOL_SET) cool = load<int16_t>(s, 4);
      if (op == OP_SETPOINT_BY) {
        if (heat != NO_TEMP) heat = static_cast<int16_t>(heat + a);
        if (cool != NO_TEMP) cool = static_cast<int16_t>(cool + a);
      } else {
        if (a > NO_TEMP && a <= INT16_MAX) heat = static_cast<int16_t>(a);
        if (b != NO_TEMP) cool = b;
      }
      if (heat == NO_TEMP && cool == NO_TEMP) return c;
      break;

    default:
      return c;
  }
  if (heat != NO_TEMP) { put16(c.params + 5, heat); c.params[9] |= HVAC_HEAT_SET; }
  if (cool != NO_TEMP) { put16(c.params + 7, cool); c.params[9] |= HVAC_COOL_SET; }
  c.id = A_HVAC_SET;
  c.length = 11;
  return c;
}

// The value the channel will have after a command that sets one: the next
// relative command counts from it, before the other device has reported.
inline void applyCommand(Snapshot& s, const Command& c) {

  if (c.id == A_SET_RGBW) {
    if (c.params[0] != 0xFF) s.value[0] = c.params[0];
    if (c.params[1] != 0xFF) s.value[1] = c.params[1];
    if (c.params[9] != 0xFF) s.value[7] = c.params[9];
  }
  if (c.id == A_HVAC_SET && c.params[9]) {
    memcpy(s.value + 2, c.params + 5, 4);
    s.value[6] |= c.params[9];
  }
}

// impulse: the relay opens a gate, a door etc. with a short impulse
inline Command makeCommand(const Snapshot& s, Op op, bool impulse,
                           int32_t a = 0, int16_t b = 0) {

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
          case OP_POSITION:      // position, flags, tilt (-1 = keep)
            c.id = A_SHUT_PARTIALLY;
            c.length = 16;
            c.params[0] = static_cast<uint8_t>(percent(a));
            c.params[2] = 0xFF;
            break;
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

    case T_DIMMER:
    case T_RGB:
    case T_DIMMER_RGB:
      return lightCommand(s, op, a, b);

    case T_HVAC:
      return hvacCommand(s, op, a, b);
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

  auto field = [params](size_t i) {
    return static_cast<int16_t>(static_cast<int8_t>(params[i]));
  };
  auto wrong = [](int16_t v) { return v < -1 || v > 100; };

  c.brightness       = field(0);
  c.color_brightness = field(1);
  c.white_temp       = field(9);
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
