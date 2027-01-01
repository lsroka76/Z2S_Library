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
// Adds the tables "json" and "storage" to the table on top of the stack.
void Z2S_luaAddDataLibs(lua_State* L);

// Pushes a z2s.storage table for the script with this bank of z2s_lua_storage.h
void Z2S_luaPushStorage(lua_State* L, uint8_t bank);

#endif  // !Z2S_LUA_LEAN
#endif  // Z2S_ENABLE_LUA
