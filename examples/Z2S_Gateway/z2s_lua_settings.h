#pragma once

// Settings of a Lua script (z2s.settings). S3 only: on a C6 the browser writes
// the values into the script's text, see withValues() in web/lua_library.js.
//
// The script lists its fields, the Lua tab shows them as a form, and the values
// are kept here, apart from the script's text and from z2s.storage:
//   lua_cf_01.z2s ...  script 1, 2 ... : one JSON object, field id -> value
// A script that is not in the library has no file, it runs with its defaults.
//
// This is the part without Lua: files, and which running script uses them. The
// script's functions are in z2s_lua_settings_api.cpp, the form in web/lua_library.js.
// Two tasks change values: the web server and, for the display, loopTask. They
// hold a Lock from the first read to the last write.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cstddef>
#include <cstdint>

namespace Z2S_LuaSettings {

constexpr size_t MAX_JSON = 4096;

// true = the text calls z2s.settings (or only mentions it): the list shows a button
bool mentionedIn(const char* text, size_t len);

enum class Load : uint8_t { OK, NONE, DAMAGED, FAILED };
Load        load(uint8_t slot, char* dst, size_t& len);   // dst: MAX_JSON + 1, gets a '\0'
const char* save(uint8_t slot, const char* json, size_t len);   // nullptr = OK, else why not

class Lock {
 public:
  Lock();
  ~Lock();
  Lock(const Lock&)            = delete;
  Lock& operator=(const Lock&) = delete;
};

// Script library
void begin(uint32_t used_slots);          // bit N = script N: deletes the other files
void forget(uint8_t slot);
void copy(uint8_t from, uint8_t to);

// The running scripts, by their number in the set (bank of z2s_lua_storage.h).
// Written by the Lua task.
constexpr uint8_t NO_SLOT = 0xFF;
void    bind(uint8_t bank, uint8_t slot); // before the script's first line
void    unbind();                         // all of them: the VM is closed
uint8_t slotOf(uint8_t bank);
int     bankOf(uint8_t slot);             // -1 = doesn't run
void    setUsed(uint8_t bank);            // it has called z2s.settings
void    setLive(uint8_t bank, bool live); // it has a z2s.on_setting handler
bool    used(uint8_t slot);
bool    live(uint8_t slot);

}  // namespace Z2S_LuaSettings

#endif
