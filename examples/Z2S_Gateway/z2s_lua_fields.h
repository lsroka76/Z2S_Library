#pragma once

// The fields of a script's z2s.settings{...} that the display can show: those
// with tft = true and the type number, switch or time. Read from the script's
// text, without running it, by the same rules as luaFields() in
// web/lua_library.js. S3 only. No tasks, files or Lua here: see tft_scripts.cpp.
// The functions for saved values are in z2s_lua_fields_json.cpp.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cstddef>
#include <cstdint>

enum LuaFieldType : uint8_t { LUA_FIELD_NUMBER = 0, LUA_FIELD_SWITCH, LUA_FIELD_TIME };

struct LuaField {
  uint8_t type;
  uint8_t dec;               // number: decimals shown
  bool    optional;
  bool    has_def;
  bool    known;             // there is a value; false = nothing entered yet
  bool    changed;           // by the user, not saved yet
  float   value;             // switch: 0 or 1; time: minutes since midnight
  float   def;
  float   min, max, step;    // number: -INFINITY / INFINITY = no limit
  char    id[25];
  char    label[64];
};

struct LuaForm {
  static constexpr uint8_t MAX = 32;
  uint8_t  slot;
  uint8_t  count;
  uint32_t len, fnv;         // of the text the fields come from
  char     name[32];
  char     err[96];          // why there are no fields, "" = fine
  LuaField field[MAX];
};

// text ends with a '\0'. Fills count, err and the fields; values = the defaults.
void Z2S_luaFormParse(const char* text, LuaForm& form);

// true = the display has something to show for this script
bool Z2S_luaHasDisplayFields(const char* text);

// The saved values over the defaults. A value that doesn't fit is left out, as
// z2s.settings does it.
void Z2S_luaFormValues(LuaForm& form, const char* json);

// The changed fields into the saved values (json, "" = none). Returns the
// length, 0 = no memory or longer than cap.
size_t Z2S_luaFormMerge(const LuaForm& form, const char* json, char* out, size_t cap);

int     Z2S_luaTimeMinutes(const char* hh_mm);  // -1 = not a time
uint8_t Z2S_luaDecimals(float v);               // 0..3

// - / + on the display: n steps, kept within the limits
void Z2S_luaFieldStep(LuaField& f, int n);
// The user empties the field: back to the default, or to nothing
void Z2S_luaFieldClear(LuaField& f);

#endif
