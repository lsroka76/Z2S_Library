#pragma once

// Values a Lua script keeps over a reload and a restart (z2s.storage). S3 only.
//
// Every script has its own file, named after its place in the library:
//   lua_st_01.z2s ...  script 1, 2 ...
//   lua_st_00.z2s      the running script while it is not in the library
//
// Scripts that run together (Merge & Run) each have a bank with their values;
// bank 0 is the first script. Banks are in PSRAM, outside the Lua VM. A change
// only marks them; tick() writes the file later, at most once a minute. The file
// is replaced in one step (*.tmp, then renamed), so a power cut leaves the old one.
//
// This is the part without Lua; the script's functions are in z2s_lua_data.cpp.
// All functions may be called from any task. Locks are taken in this order:
// script library, storage, file system.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cstddef>
#include <cstdint>

namespace Z2S_LuaStorage {

constexpr size_t  MAX_BYTES = 8192;    // keys + values + 4 B for each key
constexpr uint8_t MAX_KEYS  = 64;
constexpr size_t  KEY_MAX   = 32;

enum class Type : uint8_t { NONE = 0, BOOL, INT, FLOAT, TEXT, JSON };

// Called by the script library when it starts, before a script runs: used_slots
// has bit N set for script N. Deletes the files of scripts that are gone, and
// finishes a move() that a power cut interrupted.
void begin(uint32_t used_slots, bool running, uint8_t running_slot);

// Lua task, before the script's first line: its stored values. false: they
// can't be read now, set() is refused then so that they are not overwritten.
bool open(uint8_t slot, uint8_t bank = 0);
// The script is closed: writes changes and lets go of the file.
void close(uint8_t bank);
void close();                          // all of them

// The value of a key, copied to dst (MAX_BYTES). NONE = no such key.
Type get(const char* key, size_t key_len, void* dst, size_t& len,
         uint8_t bank = 0);
// nullptr = OK, otherwise why not (the old value stays). NONE deletes the key.
const char* set(const char* key, size_t key_len, Type type, const void* data, size_t len,
                uint8_t bank = 0);

void saveSoon(uint8_t bank = 0);       // don't wait for the usual delay
void tick(uint32_t now_ms);            // from the Lua task's loop, at least once a second
bool flush();                          // write changes now

// Script library
size_t used(uint8_t slot);             // stored bytes, 0 = none
bool   clear(uint8_t slot);            // the script may go on storing new values
void   forget(uint8_t slot);           // the script is gone, also if it still runs
void   move(uint8_t from, uint8_t to); // the script got another place

}  // namespace Z2S_LuaStorage

#endif
