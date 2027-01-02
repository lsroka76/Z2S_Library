// z2s.settings and z2s.on_setting, see z2s_lua_settings.h and
// docs/user-guide/lua-api.md

#include "z2s_lua_data.h"

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <esp_heap_caps.h>

#include "z2s_lua_settings.h"

extern "C" void z2s_lua_write(const char* s, size_t l);   // the Lua console

namespace {

constexpr int         MAX_FIELDS   = 32;
constexpr size_t      ID_MAX       = 24;
constexpr size_t      TEXT_MAX     = 128;      // also in web/lua_library.js
constexpr lua_Integer CHANNEL_MAX  = 253;      // 254 = z2s.GATEWAY
constexpr int         CHANNELS_MAX = 64;

enum Type : uint8_t { CHANNEL = 0, CHANNELS, NUMBER, SWITCH, TEXT, TIME, TYPES };
constexpr const char* TYPE_NAMES[TYPES] = {"channel", "channels", "number", "switch", "text", "time"};

// registry: list of the scripts (index bank + 1), each {fields, values, handler}
char s_key;
constexpr int FIELDS = 1, VALUES = 2, HANDLER = 3;

// The file's text. Used by the Lua task only; not Lua memory, so nothing is
// lost when a Lua error jumps out of these functions.
char* s_json = nullptr;

uint8_t bank(lua_State* L) { return static_cast<uint8_t>(lua_tointeger(L, lua_upvalueindex(1))); }

// Pushes this script's entry in the registry
void pushEntry(lua_State* L, uint8_t bank) {
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_key) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_key);
  }
  if (lua_rawgeti(L, -1, bank + 1) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_createtable(L, 3, 0);
    lua_pushvalue(L, -1);
    lua_rawseti(L, -3, bank + 1);
  }
  lua_remove(L, -2);
}

// The text of a field's key, or nullptr. It stays valid: the field holds it.
const char* fieldText(lua_State* L, int field, const char* key) {
  lua_getfield(L, field, key);
  const char* s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
  lua_pop(L, 1);
  return s;
}

bool fieldTrue(lua_State* L, int field, const char* key) {
  lua_getfield(L, field, key);
  const bool yes = lua_toboolean(L, -1);
  lua_pop(L, 1);
  return yes;
}

Type fieldType(lua_State* L, int field) {
  const char* t = fieldText(L, field, "type");
  uint8_t i = 0;
  while (i < TYPES && !(t && strcmp(t, TYPE_NAMES[i]) == 0)) ++i;
  return static_cast<Type>(i);
}

bool validId(const char* s) {
  const size_t n = s ? strlen(s) : 0;
  if (n == 0 || n > ID_MAX || (*s >= '0' && *s <= '9')) return false;
  for (; *s; ++s)
    if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_'))
      return false;
  return true;
}

bool isChannel(lua_State* L, int idx, lua_Integer& ch) {
  int ok = 0;
  ch = lua_type(L, idx) == LUA_TNUMBER ? lua_tointegerx(L, idx, &ok) : 0;
  return ok && ch >= 0 && ch <= CHANNEL_MAX;
}

bool isTime(const char* s, size_t n) {                // HH:MM
  auto digit = [s](int i) { return s[i] >= '0' && s[i] <= '9'; };
  return n == 5 && digit(0) && digit(1) && s[2] == ':' && digit(3) && digit(4) &&
         (s[0] - '0') * 10 + (s[1] - '0') < 24 && s[3] < '6';
}

// Pushes the value at v as the script gets it. false: it doesn't fit the field,
// and nothing is pushed.
bool pushValid(lua_State* L, Type type, int field, int v) {
  switch (type) {
    case CHANNEL: {
      lua_Integer ch;
      if (!isChannel(L, v, ch)) return false;
      lua_pushinteger(L, ch);
      return true;
    }
    case CHANNELS: {
      if (!lua_istable(L, v)) return false;
      const int n = static_cast<int>(lua_rawlen(L, v));
      if (n > CHANNELS_MAX) return false;
      lua_createtable(L, n, 0);
      for (int i = 1; i <= n; ++i) {
        lua_Integer ch;
        lua_rawgeti(L, v, i);
        const bool ok = isChannel(L, -1, ch);
        lua_pop(L, 1);
        if (!ok) { lua_pop(L, 1); return false; }
        lua_pushinteger(L, ch);
        lua_rawseti(L, -2, i);
      }
      return true;
    }
    case NUMBER: {
      if (lua_type(L, v) != LUA_TNUMBER) return false;
      const lua_Number x = lua_tonumber(L, v);
      bool ok = x - x == 0;                           // not infinite
      lua_getfield(L, field, "min");
      if (lua_type(L, -1) == LUA_TNUMBER) ok = ok && x >= lua_tonumber(L, -1);
      lua_getfield(L, field, "max");
      if (lua_type(L, -1) == LUA_TNUMBER) ok = ok && x <= lua_tonumber(L, -1);
      lua_pop(L, 2);
      if (ok) lua_pushvalue(L, v);
      return ok;
    }
    case SWITCH:
      if (!lua_isboolean(L, v)) return false;
      lua_pushvalue(L, v);
      return true;
    case TEXT:
    case TIME: {
      if (lua_type(L, v) != LUA_TSTRING) return false;
      size_t      n;
      const char* s = lua_tolstring(L, v, &n);
      if (type == TEXT ? n > TEXT_MAX : !isTime(s, n)) return false;
      lua_pushvalue(L, v);
      return true;
    }
    default: return false;
  }
}

// A required list needs at least one channel
bool isChosen(lua_State* L, Type type, int field, int v) {
  return type != CHANNELS || lua_rawlen(L, v) > 0 || fieldTrue(L, field, "optional");
}

// Pushes the saved values, or an empty table
void pushSaved(lua_State* L, uint8_t bank) {
  using Z2S_LuaSettings::Load;
  if (!s_json)
    s_json = static_cast<char*>(heap_caps_malloc(Z2S_LuaSettings::MAX_JSON + 1, Z2S_LUA_MALLOC_CAPS));
  if (!s_json) luaL_error(L, "settings: out of memory");
  const uint8_t slot = Z2S_LuaSettings::slotOf(bank);
  size_t     len = 0;
  const Load r   = slot == Z2S_LuaSettings::NO_SLOT ? Load::FAILED : Z2S_LuaSettings::load(slot, s_json, len);
  // never with the defaults in their place: they could be other channels
  if (r == Load::FAILED) luaL_error(L, "settings: the saved values can't be read now, start the script again");
  if (r == Load::OK && Z2S_luaJsonDecode(L, s_json, len)) {
    if (lua_istable(L, -1)) return;
    lua_pop(L, 1);
  }
  if (r != Load::NONE) {
    static constexpr char MSG[] = "[LUA] settings: the saved values are damaged, using the defaults\n";
    z2s_lua_write(MSG, sizeof(MSG) - 1);
  }
  lua_newtable(L);
}

const char* label(lua_State* L, int field) {
  const char* s = fieldText(L, field, "label");
  return s ? s : fieldText(L, field, "id");
}

// What the author wrote: errors are for them, so they have a line number
void checkField(lua_State* L, int i, int field) {
  const char* id = fieldText(L, field, "id");
  if (!validId(id)) luaL_error(L, "settings: field %d: id must be 1-24 letters, digits or _", i);
  const char* t = fieldText(L, field, "type");
  if (fieldType(L, field) == TYPES)
    luaL_error(L, "settings: %s: unknown type '%s'", id, t ? t : "?");
  for (const char* key : {"min", "max", "step"}) {
    const int kt = lua_getfield(L, field, key);
    if (kt != LUA_TNIL && kt != LUA_TNUMBER) luaL_error(L, "settings: %s: %s must be a number", id, key);
    lua_pop(L, 1);
  }
}

// z2s.settings({fields}) -> table with a value for each id
int l_settings(lua_State* L) {
  const uint8_t b = bank(L);
  luaL_checktype(L, 1, LUA_TTABLE);
  lua_settop(L, 1);
  const int n = static_cast<int>(lua_rawlen(L, 1));
  luaL_argcheck(L, n >= 1 && n <= MAX_FIELDS, 1, "1 to 32 fields");
  pushEntry(L, b);                                    // 2
  if (lua_rawgeti(L, 2, FIELDS) != LUA_TNIL) return luaL_error(L, "settings: call it only once");
  lua_settop(L, 2);
  Z2S_LuaSettings::setUsed(b);                        // the form works also if this fails
  pushSaved(L, b);                                    // 3
  lua_createtable(L, 0, n);                           // 4: the values
  lua_newtable(L);                                    // 5: ids seen
  lua_pushliteral(L, "");                             // 6: labels of what is missing
  for (int i = 1; i <= n; ++i) {
    lua_settop(L, 6);
    if (lua_rawgeti(L, 1, i) != LUA_TTABLE) return luaL_error(L, "settings: field %d is not a table", i);
    const int field = 7;
    checkField(L, i, field);
    const Type type = fieldType(L, field);
    lua_getfield(L, field, "id");                     // 8
    const char* id = lua_tostring(L, 8);
    if (lua_getfield(L, 5, id) != LUA_TNIL) return luaL_error(L, "settings: id '%s' is used twice", id);
    lua_pushboolean(L, 1);
    lua_setfield(L, 5, id);
    lua_settop(L, 8);

    lua_getfield(L, 3, id);                           // 9: saved
    lua_getfield(L, field, "default");                // 10
    bool has = !lua_isnil(L, 9) && pushValid(L, type, field, 9);
    if (!has && !lua_isnil(L, 9)) {
      const char* msg = lua_pushfstring(L, "[LUA] settings: %s: the saved value doesn't fit any more\n", id);
      z2s_lua_write(msg, strlen(msg));
      lua_settop(L, 10);
    }
    if (!lua_isnil(L, 10)) {
      if (!pushValid(L, type, field, 10)) return luaL_error(L, "settings: %s: the default doesn't fit", id);
      if (has) lua_pop(L, 1);
      has = true;
    }
    if (!has) {                                       // what an empty field means
      has = true;
      if (type == SWITCH)        lua_pushboolean(L, 0);
      else if (type == TEXT)     lua_pushliteral(L, "");
      else if (type == CHANNELS) lua_newtable(L);
      else                       has = false;
    }
    if (has && isChosen(L, type, field, lua_gettop(L))) {
      lua_setfield(L, 4, id);
    } else if (!fieldTrue(L, field, "optional")) {
      size_t len;
      lua_tolstring(L, 6, &len);
      lua_pushfstring(L, len ? "%s, %s" : "%s%s", lua_tostring(L, 6), label(L, field));
      lua_replace(L, 6);
    }
  }
  lua_settop(L, 6);
  size_t len;
  const char* missing = lua_tolstring(L, 6, &len);
  if (len) {                                          // for the user: no line number
    lua_pushfstring(L, Z2S_LuaSettings::slotOf(b) == 0
        ? "add the script to the library and set: %s" : "click Settings and set: %s", missing);
    return lua_error(L);
  }
  lua_pushvalue(L, 1);
  lua_rawseti(L, 2, FIELDS);
  lua_pushvalue(L, 4);
  lua_rawseti(L, 2, VALUES);
  lua_settop(L, 4);
  return 1;
}

// z2s.on_setting(fn(id, value) | nil)
int l_on_setting(lua_State* L) {
  const uint8_t b = bank(L);
  if (!lua_isnoneornil(L, 1)) luaL_checktype(L, 1, LUA_TFUNCTION);
  lua_settop(L, 1);
  pushEntry(L, b);
  lua_pushvalue(L, 1);
  lua_rawseti(L, 2, HANDLER);
  Z2S_LuaSettings::setLive(b, !lua_isnil(L, 1));
  return 0;
}

bool same(lua_State* L, int a, int b) {
  if (!lua_istable(L, a) || !lua_istable(L, b)) return lua_rawequal(L, a, b);
  const lua_Unsigned n = lua_rawlen(L, a);
  if (n != lua_rawlen(L, b)) return false;
  for (lua_Unsigned i = 1; i <= n; ++i) {
    lua_rawgeti(L, a, static_cast<lua_Integer>(i));
    lua_rawgeti(L, b, static_cast<lua_Integer>(i));
    const bool eq = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    if (!eq) return false;
  }
  return true;
}

}  // namespace

// New values for a running script: all of them first, then its handler for each
int Z2S_luaSettingsChanged(lua_State* L) {
  const uint8_t b = *static_cast<const uint8_t*>(lua_touserdata(L, 1));
  pushEntry(L, b);                                    // 2
  if (lua_rawgeti(L, 2, FIELDS) != LUA_TTABLE) return 0;       // 3
  if (lua_rawgeti(L, 2, VALUES) != LUA_TTABLE) return 0;       // 4
  pushSaved(L, b);                                    // 5
  lua_newtable(L);                                    // 6: ids that changed
  const int n = static_cast<int>(lua_rawlen(L, 3));
  int changed = 0;
  for (int i = 1; i <= n; ++i) {
    lua_settop(L, 6);
    if (lua_rawgeti(L, 3, i) != LUA_TTABLE) continue;          // 7
    lua_getfield(L, 7, "id");                         // 8
    const char* id   = lua_tostring(L, 8);
    const Type  type = fieldType(L, 7);
    if (!id) continue;
    if (lua_getfield(L, 5, id) == LUA_TNIL) {         // 9: saved without a value
      lua_pop(L, 1);
      lua_getfield(L, 7, "default");                  // 9: as after a restart
    }
    if (lua_isnil(L, 9)) {
      if (!fieldTrue(L, 7, "optional")) continue;
      lua_pushnil(L);                                 // 10
    } else if (!pushValid(L, type, 7, 9) || !isChosen(L, type, 7, 10)) {
      continue;                                       // the old value stays
    }
    lua_getfield(L, 4, id);                           // 11
    if (same(L, 10, 11)) continue;
    lua_pushvalue(L, 10);
    lua_setfield(L, 4, id);
    lua_pushvalue(L, 8);
    lua_rawseti(L, 6, ++changed);
  }
  for (int i = 1; i <= changed; ++i) {
    lua_settop(L, 6);
    if (lua_rawgeti(L, 2, HANDLER) != LUA_TFUNCTION) return 0;
    lua_rawgeti(L, 6, i);
    lua_pushvalue(L, -1);
    lua_gettable(L, 4);
    if (lua_pcall(L, 2, 0, 0) != LUA_OK) {            // the others still arrive
      const char* err = lua_tostring(L, -1);
      const char* msg = lua_pushfstring(L, "[ERR on_setting] %s\n", err ? err : "?");
      z2s_lua_write(msg, strlen(msg));
    }
  }
  return 0;
}

void Z2S_luaAddSettings(lua_State* L, uint8_t bank) {
  luaL_checkstack(L, 2, nullptr);
  static constexpr luaL_Reg FUNCS[] = {
    {"settings", l_settings}, {"on_setting", l_on_setting}, {nullptr, nullptr}
  };
  lua_pushinteger(L, bank);
  luaL_setfuncs(L, FUNCS, 1);
}

#endif
