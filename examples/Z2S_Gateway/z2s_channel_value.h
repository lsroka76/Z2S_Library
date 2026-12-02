#pragma once

// Channel value reader shared by Lua (z2s.get) and Pushover message
// templates. Takes SuplaDevice's TimerAccessMutex internally, so it must not
// be called from code that already holds it (onTimer / onFastTimer).

#include <Arduino.h>
#include <cmath>

enum class Z2S_ValKind : uint8_t { NIL, BOOL, INT, NUMBER };

struct Z2S_ValSnapshot {
  Z2S_ValKind kind = Z2S_ValKind::NIL;
  union {
    bool    b;
    int32_t i;
    float   f;
  } u{};

  static Z2S_ValSnapshot makeNil()          { return {}; }
  static Z2S_ValSnapshot makeBool(bool v)   { Z2S_ValSnapshot s; s.kind = Z2S_ValKind::BOOL;   s.u.b = v; return s; }
  static Z2S_ValSnapshot makeInt(int32_t v) { Z2S_ValSnapshot s; s.kind = Z2S_ValKind::INT;    s.u.i = v; return s; }
  static Z2S_ValSnapshot makeNum(double v)  {
    if (std::isnan(v) || std::isinf(v)) return makeNil();
    Z2S_ValSnapshot s; s.kind = Z2S_ValKind::NUMBER; s.u.f = static_cast<float>(v); return s;
  }
};

Z2S_ValSnapshot Z2S_readChannelValue(
    uint8_t ch_num, const char* field, int32_t phase_arg);
Z2S_ValSnapshot Z2S_readGatePinValue(uint8_t gate_ch, uint8_t pin);
