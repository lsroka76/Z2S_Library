#pragma once

// ============================================================================
// Z2S TFT - Lua page plumbing (messages ring, script status, console)
//
// Writers: the Lua worker task (z2s.tft_msg / z2s.tft_clear), any task.
// Reader:  the UI task (tft_ui_lua.cpp), which polls tftLuaMsgChangeCount()
//          every 250 ms - nothing here calls into LVGL.
//
// The ring (TFT_LUA_MSG_MAX x sizeof(TftLuaMsg), about 3.5 KB) lives in PSRAM
// and is allocated on the first message. A spinlock guards it; a burst of
// messages only overwrites the oldest ones.
//
// The functions exist in every build: without USE_TFT_DISPLAY they are empty
// stubs, so z2s.tft_msg() keeps scripts portable between boards.
// ============================================================================

#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include "tft_config.h"

enum TftLuaLevel : uint8_t {
  TFT_LUA_INFO  = 0,
  TFT_LUA_WARN  = 1,
  TFT_LUA_ALERT = 2,   // wakes the backlight and shows a banner on any view
  TFT_LUA_LEVEL_COUNT
};

static constexpr uint8_t TFT_LUA_MSG_MAX = 32;   // ring entries
static constexpr size_t  TFT_LUA_MSG_LEN = 96;   // bytes incl. '\0' (UTF-8)

struct TftLuaMsg {
  uint32_t seq      = 0;   // 1, 2, 3 ... (0 = empty)
  uint32_t uptime_s = 0;   // when it was posted
  time_t   wall     = 0;   // 0 = clock not set yet
  uint16_t ttl_s    = 0;   // 0 = stays until cleared / overwritten
  uint8_t  level    = TFT_LUA_INFO;
  char     text[TFT_LUA_MSG_LEN] = {};
};

// Script state as the page shows it
struct TftLuaStatus {
  bool     available    = false;   // Lua compiled in
  uint8_t  state        = 0;       // Z2S_LuaState
  bool     safe_mode    = false;
  uint8_t  crash_count  = 0;       // crash restarts that led to safe mode
  uint32_t used_bytes   = 0;
  uint32_t arena_bytes  = 0;
  uint32_t events       = 0;
  uint32_t dropped      = 0;
  uint32_t wd_trips     = 0;
  uint32_t script_size  = 0;
  char     last_error[128] = {};
  char     set_note[112]   = {};   // why a script of a set doesn't run
};

#if defined(USE_TFT_DISPLAY)

// --- any task (Lua worker) --------------------------------------------------
// Copies text (cut at a UTF-8 boundary, control chars -> spaces).
// level > ALERT is clamped. Returns false only when PSRAM is short.
bool     tftLuaPushMsg(const char* text, size_t len, uint8_t level, uint16_t ttl_s);
void     tftLuaClearMsgs();

// --- UI task ----------------------------------------------------------------
// Bumped by every push and clear: cheap "did anything change" check
uint32_t tftLuaMsgChangeCount();
// Newest sequence number posted so far (0 = none)
uint32_t tftLuaMsgLastSeq();
// Live (not expired) messages, newest first. now_s = uptime in seconds.
uint8_t  tftLuaMsgCount(uint32_t now_s);
uint8_t  tftLuaCopyMsgs(uint8_t first, TftLuaMsg* out, uint8_t max, uint32_t now_s);
// Highest level among live messages with seq > after_seq; -1 = none
int8_t   tftLuaUnseenLevel(uint32_t after_seq, uint32_t now_s, uint8_t* out_count);
uint32_t tftLuaUptimeS();

// Script status / print() console (Z2S_LuaEngine), safe from the UI task
void     tftLuaReadStatus(TftLuaStatus& out);
size_t   tftLuaCopyConsole(char* dst, size_t cap);   // tail, '\0'-terminated
void     tftLuaClearConsole();
// Leaves safe mode and starts the saved script; false = the engine is busy
bool     tftLuaClearSafeMode();
const char* tftLuaStateName(uint8_t state);

#else

inline bool tftLuaPushMsg(const char*, size_t, uint8_t, uint16_t) { return false; }
inline void tftLuaClearMsgs() {}

#endif  // USE_TFT_DISPLAY
