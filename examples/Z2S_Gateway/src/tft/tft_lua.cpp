// ============================================================================
// Z2S TFT - Lua page plumbing: message ring (any task -> UI task), script
// status and print() console reads. No LVGL here.
//
// The ring part also builds on the host simulator (TFT_HOST_SIM): there the
// lock is a no-op and the status / console functions come from sim_main.cpp.
// ============================================================================

#include "tft_lua.h"

#if defined(USE_TFT_DISPLAY)

#include <string.h>
#include <atomic>

#if defined(TFT_HOST_SIM)
  #include <stdlib.h>
  uint32_t tftSimUptimeS();                        // sim_main.cpp
  #define TFT_LUA_LOCK()        do {} while (0)
  #define TFT_LUA_UNLOCK()      do {} while (0)
  #define TFT_LUA_ALLOC(n)      calloc(1, (n))
  #define TFT_LUA_FREE(p)       free(p)
#else
  #include <Arduino.h>
  #include <esp_heap_caps.h>
  #include <esp_timer.h>
  #include <freertos/FreeRTOS.h>
  #include "tft_driver.h"
  static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
  #define TFT_LUA_LOCK()        portENTER_CRITICAL(&s_mux)
  #define TFT_LUA_UNLOCK()      portEXIT_CRITICAL(&s_mux)
  #define TFT_LUA_ALLOC(n)      heap_caps_calloc(1, (n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  #define TFT_LUA_FREE(p)       heap_caps_free(p)
#endif

// ---------------------------------------------------------------------------
// Ring
// ---------------------------------------------------------------------------
static TftLuaMsg*             s_ring    = nullptr;   // TFT_LUA_MSG_MAX entries
static uint8_t                s_head    = 0;         // next write slot
static uint8_t                s_count   = 0;
static uint32_t               s_seq     = 0;         // under the lock
static std::atomic<uint32_t>  s_changes{0};
static std::atomic<uint32_t>  s_last_seq{0};

uint32_t tftLuaUptimeS() {
#if defined(TFT_HOST_SIM)
  return tftSimUptimeS();
#else
  return static_cast<uint32_t>(esp_timer_get_time() / 1000000LL);
#endif
}

static bool ensureRing() {
  if (s_ring) return true;
  // allocate outside the lock, publish under it (two first pushes may race)
  TftLuaMsg* r = static_cast<TftLuaMsg*>(TFT_LUA_ALLOC(sizeof(TftLuaMsg) * TFT_LUA_MSG_MAX));
  if (!r) return false;
  bool used = false;
  TFT_LUA_LOCK();
  if (!s_ring) { s_ring = r; used = true; }
  TFT_LUA_UNLOCK();
  if (!used) TFT_LUA_FREE(r);
  return true;
}

// Copies at most cap-1 bytes, never cuts a UTF-8 sequence, turns control
// characters (\n, \t ...) into spaces and trims trailing spaces.
static void copyText(char* dst, size_t cap, const char* src, size_t len) {
  size_t n = (len < cap - 1) ? len : cap - 1;
  if (n < len) {
    // step back to the start of a code point
    while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) --n;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(src[i]);
    dst[i] = (c < 0x20 || c == 0x7F) ? ' ' : static_cast<char>(c);
  }
  while (n > 0 && dst[n - 1] == ' ') --n;
  dst[n] = '\0';
}

bool tftLuaPushMsg(const char* text, size_t len, uint8_t level, uint16_t ttl_s) {
  if (!ensureRing()) return false;
  if (level >= TFT_LUA_LEVEL_COUNT) level = TFT_LUA_ALERT;

  // build the entry on the stack (112 B) so the lock covers only a memcpy
  TftLuaMsg m;
  copyText(m.text, sizeof(m.text), text ? text : "", text ? len : 0);
  m.uptime_s = tftLuaUptimeS();
  const time_t now = time(nullptr);
  m.wall  = (now > 1704067200) ? now : 0;   // 2024-01-01: clock synced
  m.ttl_s = ttl_s;
  m.level = level;

  TFT_LUA_LOCK();
  m.seq = ++s_seq;
  memcpy(&s_ring[s_head], &m, sizeof(m));
  s_head = static_cast<uint8_t>((s_head + 1U) % TFT_LUA_MSG_MAX);
  if (s_count < TFT_LUA_MSG_MAX) ++s_count;
  TFT_LUA_UNLOCK();

  s_last_seq.store(m.seq, std::memory_order_release);
  s_changes.fetch_add(1, std::memory_order_release);

#if !defined(TFT_HOST_SIM)
  if (level == TFT_LUA_ALERT) tftRequestWake();   // honours "wake on alert"
#endif
  return true;
}

void tftLuaClearMsgs() {
  TFT_LUA_LOCK();
  s_count = 0;
  s_head  = 0;
  TFT_LUA_UNLOCK();
  s_changes.fetch_add(1, std::memory_order_release);
}

uint32_t tftLuaMsgChangeCount() { return s_changes.load(std::memory_order_acquire); }
uint32_t tftLuaMsgLastSeq()     { return s_last_seq.load(std::memory_order_acquire); }

static inline bool expired(const TftLuaMsg& m, uint32_t now_s) {
  return m.ttl_s && (now_s - m.uptime_s) >= m.ttl_s;
}

// i = 0 is the newest entry; lock held by the caller
static inline const TftLuaMsg& nth(uint8_t i) {
  return s_ring[(s_head + TFT_LUA_MSG_MAX - 1U - i) % TFT_LUA_MSG_MAX];
}

uint8_t tftLuaMsgCount(uint32_t now_s) {
  if (!s_ring) return 0;
  uint8_t live = 0;
  TFT_LUA_LOCK();
  for (uint8_t i = 0; i < s_count; ++i) {
    if (!expired(nth(i), now_s)) ++live;
  }
  TFT_LUA_UNLOCK();
  return live;
}

uint8_t tftLuaCopyMsgs(uint8_t first, TftLuaMsg* out, uint8_t max, uint32_t now_s) {
  if (!s_ring || !out || !max) return 0;
  uint8_t live = 0, n = 0;
  TFT_LUA_LOCK();
  for (uint8_t i = 0; i < s_count && n < max; ++i) {
    const TftLuaMsg& m = nth(i);
    if (expired(m, now_s)) continue;
    if (live++ < first) continue;
    memcpy(&out[n++], &m, sizeof(m));
  }
  TFT_LUA_UNLOCK();
  return n;
}

int8_t tftLuaUnseenLevel(uint32_t after_seq, uint32_t now_s, uint8_t* out_count) {
  int8_t lvl = -1;
  uint8_t cnt = 0;
  if (s_ring) {
    TFT_LUA_LOCK();
    for (uint8_t i = 0; i < s_count; ++i) {
      const TftLuaMsg& m = nth(i);
      if (m.seq <= after_seq) break;          // newest first: the rest are older
      if (expired(m, now_s)) continue;
      ++cnt;
      if (static_cast<int8_t>(m.level) > lvl) lvl = static_cast<int8_t>(m.level);
    }
    TFT_LUA_UNLOCK();
  }
  if (out_count) *out_count = cnt;
  return lvl;
}

const char* tftLuaStateName(uint8_t state) {
  // Z2S_LuaState order (z2s_lua_engine.h)
  static const char* const NAMES[] = {
    "Not started", "No script", "Running", "Error", "Safe mode", "Stopped"
  };
  return (state < sizeof(NAMES) / sizeof(NAMES[0])) ? NAMES[state] : "?";
}

// ---------------------------------------------------------------------------
// Script status / console (gateway only)
// ---------------------------------------------------------------------------
#if !defined(TFT_HOST_SIM)

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA
#include "../../z2s_lua_engine.h"

void tftLuaReadStatus(TftLuaStatus& out) {
  Z2S_LuaStatus st;
  Z2S_LuaEngine::instance().getStatus(st);   // copies under the engine's own lock
  out = TftLuaStatus();
  out.available   = true;
  out.state       = static_cast<uint8_t>(st.state);
  out.safe_mode   = st.safe_mode;
  out.crash_count = st.crash_count;
  out.used_bytes  = st.used_bytes;
  out.arena_bytes = st.arena_bytes;
  out.events      = st.events_processed;
  out.dropped     = st.events_dropped;
  out.wd_trips    = st.watchdog_trips;
  out.script_size = st.script_size;
  static_assert(sizeof(out.last_error) >= sizeof(st.last_error), "last_error size");
  memcpy(out.last_error, st.last_error, sizeof(st.last_error));
  out.last_error[sizeof(out.last_error) - 1] = '\0';
  static_assert(sizeof(out.set_note) >= sizeof(st.set_note), "set_note size");
  memcpy(out.set_note, st.set_note, sizeof(st.set_note));
}

size_t tftLuaCopyConsole(char* dst, size_t cap) {
  return Z2S_LuaEngine::instance().copyConsoleLog(dst, cap, nullptr);
}

void tftLuaClearConsole() {
  Z2S_LuaEngine::instance().clearConsoleLog();
}

bool tftLuaClearSafeMode() {
  return Z2S_LuaEngine::instance().clearSafeMode(/*reload_now=*/true);
}

#else  // Lua not compiled in

void tftLuaReadStatus(TftLuaStatus& out) { out = TftLuaStatus(); }
size_t tftLuaCopyConsole(char* dst, size_t cap) {
  if (dst && cap) dst[0] = '\0';
  return 0;
}
void tftLuaClearConsole() {}
bool tftLuaClearSafeMode() { return false; }

#endif  // Z2S_ENABLE_LUA
#endif  // !TFT_HOST_SIM

#endif  // USE_TFT_DISPLAY
