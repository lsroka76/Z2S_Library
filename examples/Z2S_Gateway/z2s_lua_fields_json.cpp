// The saved values of a script's settings for the display, see z2s_lua_fields.h

#include "z2s_lua_fields.h"

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <ArduinoJson.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static bool fits(const LuaField& f, JsonVariantConst v, float& out) {
  switch (f.type) {
    case LUA_FIELD_SWITCH:
      if (!v.is<bool>()) return false;
      out = v.as<bool>();
      return true;
    case LUA_FIELD_TIME:
      out = Z2S_luaTimeMinutes(v.as<const char*>());
      return out >= 0;
    default:
      if (!v.is<float>()) return false;
      out = v.as<float>();
      return out >= f.min && out <= f.max;
  }
}

void Z2S_luaFormValues(LuaForm& form, const char* json) {
  JsonDocument doc;
  if (!json[0] || deserializeJson(doc, json)) return;
  for (uint8_t i = 0; i < form.count; ++i) {
    LuaField& f = form.field[i];
    float v;
    if (!fits(f, doc[f.id], v)) continue;
    f.value = v;
    f.known = true;
  }
}

size_t Z2S_luaFormMerge(const LuaForm& form, const char* json, char* out, size_t cap) {
  JsonDocument doc;
  if (!json[0] || deserializeJson(doc, json) || !doc.is<JsonObject>()) doc.to<JsonObject>();
  for (uint8_t i = 0; i < form.count; ++i) {
    const LuaField& f = form.field[i];
    if (!f.changed) continue;
    if (!f.known) {
      doc.remove(f.id);
    } else if (f.type == LUA_FIELD_SWITCH) {
      doc[f.id] = f.value != 0;
    } else if (f.type == LUA_FIELD_TIME) {
      const unsigned m = static_cast<unsigned>(f.value) % (24 * 60);
      char t[8];
      snprintf(t, sizeof(t), "%02u:%02u", m / 60, m % 60);
      doc[f.id] = t;
    } else {
      // the text, so that 0.1 stays 0.1
      char t[24];
      snprintf(t, sizeof(t), "%.*f", f.dec > Z2S_luaDecimals(f.value) ? f.dec : Z2S_luaDecimals(f.value), static_cast<double>(f.value));
      if (strchr(t, '.')) doc[f.id] = strtod(t, nullptr);
      else                doc[f.id] = static_cast<long>(strtol(t, nullptr, 10));
    }
  }
  if (doc.overflowed()) return 0;
  const size_t n = measureJson(doc);
  return n < cap && serializeJson(doc, out, cap) == n ? n : 0;
}

#endif
