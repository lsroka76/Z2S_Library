#pragma once

// Library of Lua scripts in LittleFS. Files only: starting and stopping the
// script is the job of Z2S_LuaEngine, the caller does it afterwards.
//
//   lua_lib_01.z2s ...  one saved script each: LibHeader (name, size, hash) + text
//   lua_script_v1.z2s   the running script, a plain text copy (as before 1.9.64,
//                       so older firmware still finds it)
//   lua_script_v1.bak   the version of the SAME script before the last save.
//                       Removed when another script is started.
//   lua_active.z2s      which slot the running script came from, with its size
//                       and hash. If they don't match the file (saved by older
//                       firmware), the running script is "not in the library".
//   lua_merged.z2s      the scripts merged with the running one (Merge & Run),
//                       in the order they start. They run from their library
//                       files. Older firmware ignores it and runs the first one.
//   lua_bc_01.bc ...    compiled copy of a merged script, written by the engine
//
// Every file has the usual CRC header and is replaced in one step (written to
// *.tmp, then renamed).

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstddef>
#include <cstdint>

namespace Z2S_LuaLib {

constexpr const char* RUNNING_FILE = "lua_script_v1.z2s";
constexpr const char* RUNNING_BAK  = "lua_script_v1.bak";

constexpr uint8_t SLOTS    = Z2S_LUA_LEAN ? 8 : 16;
constexpr size_t  NAME_CAP = 32;                     // 31 bytes + NUL
// a save into the library leaves at least this much of the file system free;
// more on a board with bigger scripts, see fsReserve()
constexpr size_t  FS_RESERVE = (Z2S_LUA_LEAN ? 100 : 256) * 1024;

enum class Res : uint8_t {
  OK = 0, BUSY, NO_MEMORY, NO_SPACE, FULL, NOT_FOUND, DAMAGED,
  BAD_NAME, NAME_TAKEN, IS_RUNNING, KEEP_FAILED, BAD_SIZE, IO_ERROR, NOT_MERGED
};
const char* resText(Res r);

struct Entry {
  bool     used;
  bool     damaged;          // the file can't be read
  bool     settings;         // the text mentions z2s.settings (S3 only)
  bool     tft;              // some of them are for the display
  uint32_t len;
  uint32_t fnv;
  char     name[NAME_CAP];
};

struct Running {
  bool     exists;           // there is a script to run
  uint8_t  slot;             // 1..SLOTS, 0 = not in the library
  uint32_t len;
  uint32_t fnv;
};

// Script text in a buffer of its own, freed with the object.
class Text {
 public:
  Text() = default;
  ~Text() { reset(); }
  Text(const Text&)            = delete;
  Text& operator=(const Text&) = delete;
  const char* c_str() const { return _text; }   // NUL-terminated
  size_t      size()  const { return _len; }
  void        reset();
  char* release(char*& block);                  // the caller frees block
 private:
  friend struct Impl;
  char*  _block = nullptr;
  char*  _text  = nullptr;
  size_t _len   = 0;
};

// Reads the list, checks the running script (a damaged one is restored from
// the library) and, on the first start with a library, adds it as "My script".
// Called by the engine before it loads the script.
void begin(size_t max_script_bytes);

struct Overview {            // all of it at one moment
  Running run;
  uint8_t merged_n;          // without the running script
  uint8_t merged[SLOTS];
  Entry   slots[SLOTS];      // [0] = slot 1
};

bool   overview(Overview& out);                 // false at once when it is busy
bool   entry(uint8_t slot, Entry& out);         // false: BUSY / not started
bool   running(Running& out);
size_t fsFree();                                // walks the file system: slow
size_t fsReserve();                             // enough to start the largest script

bool validName(const char* name);

Res save(uint8_t slot, const char* text, size_t len);          // new text, same name
Res add(const char* name, const char* text, size_t len, uint8_t& slot);
Res load(uint8_t slot, Text& out);                             // 0 = the running script
Res rename(uint8_t slot, const char* name);
Res copy(uint8_t slot, const char* name, uint8_t& new_slot);   // 0 = the running script
Res remove(uint8_t slot);                       // IS_RUNNING: stop or unmerge it first

// Makes the slot's script the running one. A running script that is not in the
// library yet is added to it first, so it can't be lost. The scripts merged
// with the running one are forgotten, except when this is one of them.
Res setRunning(uint8_t slot);

// Scripts that run together with the running one. These calls only change the
// list; the engine starts or stops them.
Res     merge(uint8_t slot);                    // put it at the end of the list
// Takes it out. If it is the running script, the next one takes its place.
Res     unmerge(uint8_t slot);                  // NOT_MERGED: nothing else runs
uint8_t merged(uint8_t (&slots)[SLOTS]);        // their number, without the running one
bool    isMerged(uint8_t slot);                 // one of a set of two or more

struct CacheFile {                              // compiled copy of a merged script
  char name[16];
  explicit CacheFile(uint8_t slot);
};

// Saves the running script, and its library entry if it has one.
Res saveRunning(const char* text, size_t len);

// Deletes the running script's files; its library entry stays.
bool deleteRunning();

}  // namespace Z2S_LuaLib

#endif  // Z2S_ENABLE_LUA
