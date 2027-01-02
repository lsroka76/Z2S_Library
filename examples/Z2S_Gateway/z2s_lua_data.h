#pragma once

// z2s.json and z2s.storage: Lua values as JSON text, and values that survive a
// restart (kept by z2s_lua_storage.cpp). S3 only: no flash left for it on the C6.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstdint>
#include <Z2S_Lua_API.h>

// z2s.json.null: the address of this byte (z2s.http uses it too)
inline char Z2S_luaJsonNullKey;
inline void Z2S_luaPushJsonNull(lua_State* L) { lua_pushlightuserdata(L, &Z2S_luaJsonNullKey); }

#if !Z2S_LUA_LEAN

// z2s.json.encode(v) -> text | nil, err;  z2s.json.decode(text) -> v | nil, err
// z2s.json.array([t]) -> t, written as [...] also when it is empty
// z2s.storage.get(key [, default]);  z2s.storage.set(key, v | nil) -> true | false, err
// z2s.storage.save() -> true
//
// z2s.settings({fields}) -> values;  z2s.on_setting(fn(id, value) | nil)
//
// Adds the tables "json" and "storage", and the functions for settings, to the
// table on top of the stack.
void Z2S_luaAddDataLibs(lua_State* L);

// Pushes a z2s.storage table for the script with this bank of z2s_lua_storage.h
void Z2S_luaPushStorage(lua_State* L, uint8_t bank);

// Adds z2s.settings and z2s.on_setting of that script to the table on top
// (z2s_lua_settings_api.cpp)
void Z2S_luaAddSettings(lua_State* L, uint8_t bank);

// For lua_pcall with a pointer to the script's bank: its settings were saved.
// Changes its table of values and calls its z2s.on_setting() handler.
int Z2S_luaSettingsChanged(lua_State* L);

// Pushes the value of a JSON text; false = not JSON, nothing is pushed
bool Z2S_luaJsonDecode(lua_State* L, const char* text, size_t len);

#endif  // !Z2S_LUA_LEAN
#endif  // Z2S_ENABLE_LUA
