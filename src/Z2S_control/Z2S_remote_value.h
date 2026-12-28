#ifndef Z2S_REMOTE_VALUE_H_
#define Z2S_REMOTE_VALUE_H_

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Decodes the 8 bytes of a SUPLA channel value that came from another device
// (SupLAN or the server), where there is no channel object to ask.
//
// No Arduino or SDK dependencies: tools/remote_value_host_test. The numbers
// are checked against the SDK in Z2S_suplan_remote.cpp.
namespace Z2S_Remote {

enum Type : uint32_t {
  T_BINARY = 1000, T_DISTANCE = 1020, T_RELAY = 2900, T_THERMOMETER = 3034,
  T_HUMIDITY = 3036, T_TEMP_HUMI = 3038, T_WIND = 3042, T_PRESSURE = 3044,
  T_RAIN = 3048, T_WEIGHT = 3050, T_CONTAINER = 3200, T_DIMMER = 4000,
  T_RGB = 4010, T_DIMMER_RGB = 4020, T_EM = 5000, T_COUNTER = 5010,
  T_HVAC = 6100, T_VALVE = 7000, T_GPM = 9000, T_GP_METER = 9010
};

enum HvacFlag : uint16_t {
  HVAC_HEAT_SET = 1 << 0, HVAC_COOL_SET = 1 << 1, HVAC_HEATING = 1 << 2,
  HVAC_COOLING = 1 << 3, HVAC_SCHEDULE = 1 << 4
};

struct Snapshot {
  uint32_t type      = 0;
  uint32_t function  = 0;      // 0 = no function: no value
  uint8_t  value[8]  = {};
  bool     available = false;  // received, not expired, source online

  bool usable() const { return available && type && function; }
};

struct Value {
  enum Kind : uint8_t { NIL, BOOL, INT, NUMBER };
  Kind   kind = NIL;
  double v    = 0;

  static Value nil() { return {}; }
  static Value boolean(bool b) { Value r; r.kind = BOOL; r.v = b; return r; }
  static Value integer(int32_t i) { Value r; r.kind = INT; r.v = i; return r; }
  static Value number(double d) {
    Value r;
    if (isfinite(d)) { r.kind = NUMBER; r.v = d; }
    return r;
  }
  explicit operator bool() const { return kind != NIL; }
};

// roller shutters and similar are relays with one of these functions
inline bool isShutter(const Snapshot& s) {
  if (s.type != T_RELAY) return false;
  switch (s.function) {
    case 110: case 115:                       // roller shutter, roof window
    case 900: case 910: case 920: case 930:   // facade blind, awning, screen,
    case 940: case 950:                       // curtain, vertical blind, door
      return true;
  }
  return false;
}

template <typename T>
inline T load(const Snapshot& s, size_t offset = 0) {
  T out;
  memcpy(&out, s.value + offset, sizeof(out));
  return out;
}

// The same fields as z2s.get() has for the gateway's own channels. nil = no
// valid value.
inline Value read(const Snapshot& s, const char* field = nullptr) {

  auto is = [field](const char* name) {
    return field && strcmp(field, name) == 0;
  };
  auto light = [&s](size_t i) { return Value::integer(s.value[i]); };

  if (!s.usable()) return Value::nil();

  switch (s.type) {
    case T_BINARY:
      return Value::boolean(s.value[0] != 0);

    case T_RELAY:
      if (isShutter(s)) {
        const int8_t position = static_cast<int8_t>(s.value[0]);
        return (position >= 0 && position <= 100) ? Value::integer(position)
                                                  : Value::nil();
      }
      return Value::boolean(s.value[0] != 0);

    case T_VALVE: {
      const bool closed = s.value[0] != 0;    // 0 = open
      return Value::boolean(is("closed") ? closed : !closed);
    }

    case T_THERMOMETER: {
      const double t = load<double>(s);
      return t > -273 ? Value::number(t) : Value::nil();
    }

    case T_HUMIDITY:
    case T_TEMP_HUMI: {
      if (s.type == T_HUMIDITY || is("humi") || is("humidity")) {
        const int32_t h = load<int32_t>(s, 4);
        return h >= 0 ? Value::number(h / 1000.0) : Value::nil();
      }
      const int32_t t = load<int32_t>(s);
      return t > -273000 ? Value::number(t / 1000.0) : Value::nil();
    }

    case T_DISTANCE:
    case T_WIND:
    case T_PRESSURE:
    case T_RAIN:
    case T_WEIGHT: {
      const double d = load<double>(s);
      return d >= 0 ? Value::number(d) : Value::nil();
    }

    case T_GPM:
    case T_GP_METER:
      return Value::number(load<double>(s));

    case T_CONTAINER:     // 0 = unknown, 1..101 = 0..100 %
      return (s.value[0] > 0 && s.value[0] <= 101)
        ? Value::integer(s.value[0] - 1) : Value::nil();

    // brightness, colour brightness, B, G, R, on/off, command, white temp.
    case T_DIMMER:
      return light(is("cct") ? 7 : 0);

    case T_RGB:
    case T_DIMMER_RGB:
      if (is("r")) return light(4);
      if (is("g")) return light(3);
      if (is("b")) return light(2);
      if (is("cct") && s.type == T_DIMMER_RGB) return light(7);
      return light(s.type == T_RGB || is("color") ? 1 : 0);

    // on, mode, heating and cooling setpoint (0.01 °C), flags
    case T_HVAC: {
      const uint16_t flags = load<uint16_t>(s, 6);
      if (is("mode")) return Value::integer(s.value[1]);
      if (is("heating")) return Value::boolean(flags & HVAC_HEATING);
      if (is("cooling")) return Value::boolean(flags & HVAC_COOLING);
      if (is("cool")) {
        return (flags & HVAC_COOL_SET) ? Value::number(load<int16_t>(s, 4) / 100.0)
                                       : Value::nil();
      }
      // the room temperature is in the channel of its thermometer
      if (is("temperature") || is("temp") || is("valve")) return Value::nil();
      return (flags & HVAC_HEAT_SET) ? Value::number(load<int16_t>(s, 2) / 100.0)
                                     : Value::nil();
    }

    // Only the total energy (0.01 kWh) travels, no power: nil, not a value
    // that looks like power
    case T_EM:
      return (is("energy") || is("fwd_energy"))
        ? Value::number(load<uint32_t>(s, 1) / 100.0) : Value::nil();

    case T_COUNTER:
      return Value::number(static_cast<double>(load<uint64_t>(s)));
  }
  return Value::nil();
}

// Temperature and humidity in 0.01, as T/H resend sends them. "None" is what
// a Sonoff display takes as no value.
struct Climate {
  static constexpr int32_t NO_TEMPERATURE = INT16_MIN;
  static constexpr int32_t NO_HUMIDITY    = UINT16_MAX;

  int32_t temperature = NO_TEMPERATURE;
  int32_t humidity    = NO_HUMIDITY;

  bool empty() const {
    return temperature == NO_TEMPERATURE && humidity == NO_HUMIDITY;
  }
  bool operator==(const Climate& other) const {
    return temperature == other.temperature && humidity == other.humidity;
  }
};

// Empty for all but thermometers and humidity sensors
inline Climate readClimate(const Snapshot& s) {
  Climate climate;
  if (s.type == T_THERMOMETER || s.type == T_TEMP_HUMI) {
    // the displays take 16 bits
    const Value t = read(s, "temp");
    if (t && t.v < 327) climate.temperature = lround(t.v * 100);
  }
  if (s.type == T_HUMIDITY || s.type == T_TEMP_HUMI) {
    if (const Value h = read(s, "humi")) climate.humidity = lround(h.v * 100);
  }
  return climate;
}

}  // namespace Z2S_Remote

#endif  // Z2S_REMOTE_VALUE_H_
