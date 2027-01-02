#include "z2s_lua_engine.h"

#if Z2S_ENABLE_LUA

#include <Arduino.h>
#include <Preferences.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <Z2S_solar.h>
#if Z2S_LUA_LEAN
#include <SuplaDevice.h>
#endif

#include <Z2S_custom_actions_events.h>
#include <Z2S_control/Z2S_local_action_handlers.h>  // GATEWAY_EVENTS_CHANNEL_NUMBER
#include "z2s_little_fs.h"
#include "z2s_task_end.h"
#include "z2s_task_wdt.h"
#include "z2s_http.h"
#include "z2s_lua_data.h"
#include "z2s_lua_http.h"
#include "z2s_secrets.h"
#include "z2s_lua_link.h"
#include "z2s_lua_settings.h"
#include "z2s_lua_storage.h"
#include "z2s_lua_tft.h"
#include "z2s_lua_timers.h"

/*****************************************************************************/
// RTC_NOINIT_ATTR Boot-Loop Guard, Syntax Validator & Dispatch Trampoline
/*****************************************************************************/

namespace {

constexpr uint32_t Z2S_LUA_RTC_MAGIC = 0x5A324C55UL;  // "Z2LU"

struct Z2S_LuaRtcGuard {
  uint32_t magic;
  uint32_t magic_inv;
  uint8_t  in_lua_exec;
  uint8_t  crash_count;
  uint8_t  safe_mode_latched;
  uint8_t  reserved;
};

RTC_NOINIT_ATTR Z2S_LuaRtcGuard s_lua_rtc_guard;

// Z2S_LuaRtcGuard::reserved bits (lean only)
constexpr uint8_t RTC_ARENA_HELD = 0x01;  // the VM arena was allocated
constexpr uint8_t RTC_LOW_HEAP   = 0x02;  // low-heap trip: no autostart on soft reboots
constexpr uint8_t RTC_NO_AUTO    = 0x04;  // abnormal reset while the arena was held:
                                          // no heap-guard auto-restart until a manual Reload
constexpr uint8_t RTC_AUTO_SHIFT = 4;     // bits 4-5: auto-restarts in the 24 h window
constexpr uint8_t RTC_AUTO_MASK  = 0x30;

#if Z2S_LUA_LEAN
// The largest-block check exists for one thing: a new mbedTLS session to the
// Supla server needs ~16.7 KB blocks for its record buffers. Once the
// session is up (register in progress / registered) those buffers are
// already allocated and held until the connection closes, so a small largest
// block then is expected and harmless (device log 17 Dec: after a reconnect
// MaxAlloc 32 KB -> 16,372 B with 63 KB free; stopping Lua gained nothing).
// No block check either when Supla will not open a connection at all.
// Plain int8 read of the status, safe from the Lua task.
static bool suplaNeedsTlsBlock() {
  switch (SuplaDevice.getCurrentStatus()) {
    case STATUS_REGISTER_IN_PROGRESS:
    case STATUS_REGISTERED_AND_READY:
    case STATUS_ALL_PROTOCOLS_DISABLED:
    case STATUS_CONFIG_MODE:
    case STATUS_SOFTWARE_RESET:
    case STATUS_SW_DOWNLOAD:
    case STATUS_SUPLA_PROTOCOL_DISABLED:
    case STATUS_TEST_WAIT_FOR_CFG_BUTTON:
    case STATUS_OFFLINE_MODE:
    case STATUS_NOT_CONFIGURED_MODE:
      return false;
    default:
      return true;  // disconnected / connecting / rejected: a new handshake comes
  }
}
#endif

static bool isAbnormalReset(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
    case ESP_RST_BROWNOUT:
      return true;
    default:
      return false;
  }
}

struct DispatchArgs {
  const Z2S_LuaEvent* ev;
  bool                invoked;
  Z2S_HttpResult*     http;      // z2s.http result taken for this event
  const Z2S_LuaLinkItem* link;   // gateway link item taken for this event
  int                 from_route;   // z2s.on() handlers from this one on, 0 = all
  uint8_t             only;      // on_event() of this script (1..), 0 = all
  uint8_t             scripts;   // number of scripts
};

static void pushEventArgs(lua_State* L, const Z2S_LuaEvent* ev) {
  lua_pushinteger(L, ev->channel);
  if (const char* evt_name = Z2S_LuaBridge::eventAlias(ev->event_id)) {
    lua_pushstring(L, evt_name);
  } else {
    lua_pushinteger(L, ev->event_id);
  }
}

// registry: list of the global variables (_ENV) of the scripts, if each has its own
char s_envs_key;

// Runs inside lua_pcall() so lua_getglobal() and lua_pushstring() can never
// trigger an unprotected LUA_ERRMEM panic if the PSRAM arena is full.
static int dispatchEventTrampoline(lua_State* L) {
  auto* args = static_cast<DispatchArgs*>(lua_touserdata(L, 1));
  if (!args || !args->ev) return 0;

  // z2s.http result: only the request's own callback runs
  if (args->ev->event_id == Z2S_SUPLA_EVENT_ON_HTTP_DONE &&
      args->ev->channel == GATEWAY_EVENTS_CHANNEL_NUMBER) {
    args->invoked = Z2S_luaHttpDispatch(L, args->ev->watch_slot, &args->http);
    return 0;
  }

  // gateway link: only the z2s.on_message() handler or z2s.send() callback
  if (args->ev->event_id == Z2S_SUPLA_EVENT_ON_LINK &&
      args->ev->channel == GATEWAY_EVENTS_CHANNEL_NUMBER) {
    args->invoked = Z2S_luaLinkDispatch(L, args->link);
    return 0;
  }

  // tap on a Lua page of the TFT: only the z2s.on_tap() handler runs
  if (args->ev->event_id == Z2S_SUPLA_EVENT_ON_TFT_TAP &&
      args->ev->channel == GATEWAY_EVENTS_CHANNEL_NUMBER) {
    args->invoked = Z2S_luaTftTapDispatch(L, args->ev->watch_slot);
    return 0;
  }

  // 1. Built-in prelude router (z2s.on / z2s.window / z2s.at)
  lua_getglobal(L, "z2s");
  if (lua_istable(L, -1)) {
    lua_getfield(L, -1, "_dispatch");
    if (lua_isfunction(L, -1)) {
      pushEventArgs(L, args->ev);
      if (args->from_route) lua_pushinteger(L, args->from_route);
      else                  lua_pushnil(L);
      lua_call(L, 3, 1);
      if (lua_toboolean(L, -1)) {
        args->invoked = true;
      }
      lua_pop(L, 1);
    } else {
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);

  // 2. Optional raw user callback function on_event(ch, evt), of every script
  const int envs = lua_gettop(L) + 1;
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_envs_key) == LUA_TTABLE) {
    for (int i = 1; i <= args->scripts; ++i) {
      if (args->only && i != args->only) continue;
      if (lua_rawgeti(L, envs, i) != LUA_TTABLE) { lua_settop(L, envs); continue; }
      lua_pushliteral(L, "on_event");
      if (lua_rawget(L, -2) == LUA_TFUNCTION) {
        args->invoked = true;
        pushEventArgs(L, args->ev);
        if (args->scripts == 1) {
          lua_call(L, 2, 0);
        } else if (lua_pcall(L, 2, 0, 0) != LUA_OK) {   // the others still get the event
          const char* err = lua_tostring(L, -1);
          z2s_lua_write("[ERR on_event] ", 15);
          if (err) z2s_lua_write(err, strlen(err));
          z2s_lua_write("\n", 1);
        }
      }
      lua_settop(L, envs);
    }
  }
  lua_settop(L, envs - 1);
  if (args->only) return 0;
  lua_getglobal(L, "on_event");
  if (lua_isfunction(L, -1)) {
    args->invoked = true;
    pushEventArgs(L, args->ev);
    lua_call(L, 2, 0);
  } else {
    lua_pop(L, 1);
  }
  return 0;
}

static int syncWindowsTrampoline(lua_State* L) {
  lua_getglobal(L, "z2s");
  if (lua_istable(L, -1)) {
    lua_getfield(L, -1, "_sync_windows");
    if (lua_isfunction(L, -1)) {
      lua_call(L, 0, 0);
    } else {
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);
  return 0;
}

// Auto-loaded into every fresh VM from Flash DROM (0 B user script budget, 0 B DRAM).
// Exposes z2s.on(), z2s.window(), and z2s.at() backed by C++ z2s.sun() & "minute".
#include "z2s_lua_prelude.h"     // Z2S_LUA_PRELUDE (source, fallback on the S3)
#include "z2s_lua_prelude_bc.h"  // Z2S_LUA_PRELUDE_BC (precompiled, generated)

constexpr uint32_t preludeFnv1a(const char* s, size_t n) {
  uint32_t h = 0x811C9DC5u;
  for (size_t i = 0; i < n; ++i) {
    h ^= static_cast<uint8_t>(s[i]);
    h *= 0x01000193u;
  }
  return h;
}
static_assert(sizeof(Z2S_LUA_PRELUDE) - 1 == Z2S_LUA_PRELUDE_SRC_LEN &&
              preludeFnv1a(Z2S_LUA_PRELUDE, sizeof(Z2S_LUA_PRELUDE) - 1) ==
                  Z2S_LUA_PRELUDE_SRC_FNV1A,
              "z2s_lua_prelude.h changed: run python3 tools/gen_lua_prelude.py");

static void* luaSyntaxPsramAlloc(
    void* ud, void* ptr, size_t osize, size_t nsize) {
  auto heap = static_cast<multi_heap_handle_t>(ud);
  if (!heap) return nullptr;

  const size_t old_bytes = (ptr != nullptr) ? osize : 0;

  if (nsize == 0) {
    if (ptr != nullptr) {
      multi_heap_free(heap, ptr);
    }
    return nullptr;
  }

  void* new_ptr = (ptr == nullptr)
                      ? multi_heap_malloc(heap, nsize)
                      : multi_heap_realloc(heap, ptr, nsize);
  if (new_ptr == nullptr && ptr != nullptr && nsize <= old_bytes) {
    return ptr;
  }
  return new_ptr;
}

static void formatSyntaxError(
    const char* lua_err, char* out, size_t out_cap) {
  if (!out || out_cap == 0) return;
  if (!lua_err || lua_err[0] == '\0') {
    snprintf(out, out_cap, "Syntax error");
    return;
  }

  static constexpr char   kPrefix[]  = "z2s_main:";
  static constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;

  if (strncmp(lua_err, kPrefix, kPrefixLen) == 0) {
    const char* rest  = lua_err + kPrefixLen;
    const char* colon = strchr(rest, ':');
    if (colon && colon > rest) {
      int line_len    = static_cast<int>(colon - rest);
      const char* msg = colon + 1;
      while (*msg == ' ') {
        ++msg;
      }
      snprintf(out, out_cap, "Syntax error (line %.*s): %s",
               line_len, rest, msg);
      return;
    }
  }
  snprintf(out, out_cap, "Syntax error: %s", lua_err);
}

}  // namespace

/*****************************************************************************/
// extern "C" print() sink referenced by luaconf.h
/*****************************************************************************/

extern "C" void z2s_lua_write(const char* s, size_t l) {
  if (!s || l == 0) return;
  Z2S_LuaEngine::instance().appendConsole(s, l);
}

/*****************************************************************************/
// RTC Guard & NVS Autostart Lifecycle
/*****************************************************************************/

void Z2S_LuaEngine::evaluateRtcGuardOnBoot() {
  esp_reset_reason_t reason = esp_reset_reason();
  bool magic_valid =
      (s_lua_rtc_guard.magic == Z2S_LUA_RTC_MAGIC) &&
      (s_lua_rtc_guard.magic_inv == ~Z2S_LUA_RTC_MAGIC);

  if (reason == ESP_RST_POWERON || !magic_valid) {
    s_lua_rtc_guard.magic             = Z2S_LUA_RTC_MAGIC;
    s_lua_rtc_guard.magic_inv         = ~Z2S_LUA_RTC_MAGIC;
    s_lua_rtc_guard.in_lua_exec       = 0;
    s_lua_rtc_guard.crash_count       = 0;
    s_lua_rtc_guard.safe_mode_latched = 0;
    s_lua_rtc_guard.reserved          = 0;
  } else {
    if (isAbnormalReset(reason) && s_lua_rtc_guard.in_lua_exec != 0) {
      if (s_lua_rtc_guard.crash_count < 255) {
        s_lua_rtc_guard.crash_count++;
      }
      log_e("[LUA] Detected crash inside Lua VM (reset=%d, count=%u/%u)",
            static_cast<int>(reason), s_lua_rtc_guard.crash_count,
            MAX_BOOT_CRASHES);

      if (s_lua_rtc_guard.crash_count >= MAX_BOOT_CRASHES) {
        s_lua_rtc_guard.safe_mode_latched = 1;
      }
    }
    s_lua_rtc_guard.in_lua_exec = 0;
#if Z2S_LUA_LEAN
    // A crash / watchdog reset while Lua held its arena on a no-PSRAM board is
    // most likely heap exhaustion: don't take the memory again by itself.
    if (isAbnormalReset(reason) && (s_lua_rtc_guard.reserved & RTC_ARENA_HELD)) {
      s_lua_rtc_guard.reserved |= RTC_LOW_HEAP | RTC_NO_AUTO;
      log_e("[LUA] reset (%d) while the Lua arena was held - autostart skipped",
            static_cast<int>(reason));
    }
#endif
    s_lua_rtc_guard.reserved &= static_cast<uint8_t>(~RTC_ARENA_HELD);
  }

  taskENTER_CRITICAL(&_stats_mux);
  _crash_count = s_lua_rtc_guard.crash_count;
  _safe_mode   = (s_lua_rtc_guard.safe_mode_latched != 0);
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::markExecEnter() {
  s_lua_rtc_guard.in_lua_exec = 1;
}

void Z2S_LuaEngine::markExecExit() {
  s_lua_rtc_guard.in_lua_exec = 0;
}

void Z2S_LuaEngine::maybeHealCrashCounter() {
  if (_crash_count > 0 && !_safe_mode && _script_loaded_ms != 0 &&
      (millis() - _script_loaded_ms) >= STABILITY_HEAL_MS) {
    s_lua_rtc_guard.crash_count = 0;
    taskENTER_CRITICAL(&_stats_mux);
    _crash_count = 0;
    taskEXIT_CRITICAL(&_stats_mux);
    log_i("[LUA] Script stable for %lu s -> RTC crash counter cleared",
          static_cast<unsigned long>(STABILITY_HEAL_MS / 1000));
  }
}

bool Z2S_LuaEngine::isEnabled() {
  // cached: the value only takes effect at boot
  static int8_t s_enabled = -1;
  if (s_enabled < 0) {
    bool en = ENABLED_DEFAULT;
    Preferences prefs;
    if (prefs.begin(NVS_AUTOSTART_NS, /*readOnly=*/true)) {
      en = prefs.getBool(NVS_ENABLED_KEY, ENABLED_DEFAULT);
      prefs.end();
    }
    s_enabled = en ? 1 : 0;
  }
  return s_enabled == 1;
}

bool Z2S_LuaEngine::setEnabled(bool enabled) {
  Preferences prefs;
  if (!prefs.begin(NVS_AUTOSTART_NS, /*readOnly=*/false)) {
    log_e("[LUA] Failed to open NVS '%s' for the enable switch", NVS_AUTOSTART_NS);
    return false;
  }
  prefs.putBool(NVS_ENABLED_KEY, enabled);
  prefs.end();
  log_i("[LUA] Lua scripting %s (after restart)", enabled ? "enabled" : "disabled");
  return true;
}

bool Z2S_LuaEngine::readAutostartPref() {
  Preferences prefs;
  if (!prefs.begin(NVS_AUTOSTART_NS, /*readOnly=*/true)) {
    return true;
  }
  bool enabled = prefs.getBool(NVS_AUTOSTART_KEY, true);
  prefs.end();
  return enabled;
}

namespace {
constexpr const char* NVS_ARENA_KB_KEY = "arena_kb";    // <= 15 chars
constexpr const char* NVS_GFREE_KB_KEY = "g_free_kb";
constexpr const char* NVS_GBLK_KB_KEY  = "g_block_kb";
uint16_t clampKb(uint32_t v, uint16_t lo, uint16_t hi) {
  return static_cast<uint16_t>(v < lo ? lo : (v > hi ? hi : v));
}
}  // namespace

void Z2S_LuaEngine::loadMemSettings() {
#if Z2S_LUA_LEAN
  if (_mem_loaded) return;
  _mem_loaded = true;
  Preferences prefs;
  if (!prefs.begin(NVS_AUTOSTART_NS, /*readOnly=*/true)) {
    return;  // namespace not created yet: build defaults
  }
  _arena_bytes = 1024u * clampKb(
      prefs.getUShort(NVS_ARENA_KB_KEY, ARENA_BYTES / 1024), ARENA_KB_MIN, ARENA_KB_MAX);
  _guard_min_free = 1024u * clampKb(
      prefs.getUShort(NVS_GFREE_KB_KEY, Z2S_LUA_GUARD_MIN_FREE / 1024),
      GUARD_FREE_KB_MIN, GUARD_FREE_KB_MAX);
  _guard_min_block = 1024u * clampKb(
      prefs.getUShort(NVS_GBLK_KB_KEY, Z2S_LUA_GUARD_MIN_BLOCK / 1024),
      GUARD_BLOCK_KB_MIN, GUARD_BLOCK_KB_MAX);
  prefs.end();
#endif
}

void Z2S_LuaEngine::getMemSettings(Z2S_LuaMemSettings& out) {
  loadMemSettings();
  out.arena_kb       = static_cast<uint16_t>(_arena_bytes / 1024);
  out.guard_free_kb  = static_cast<uint16_t>(_guard_min_free / 1024);
  out.guard_block_kb = static_cast<uint16_t>(_guard_min_block / 1024);
}

bool Z2S_LuaEngine::setMemSettings(const Z2S_LuaMemSettings& in) {
#if Z2S_LUA_LEAN
  loadMemSettings();
  const uint16_t a = clampKb(in.arena_kb, ARENA_KB_MIN, ARENA_KB_MAX);
  const uint16_t f = clampKb(in.guard_free_kb, GUARD_FREE_KB_MIN, GUARD_FREE_KB_MAX);
  const uint16_t b = clampKb(in.guard_block_kb, GUARD_BLOCK_KB_MIN, GUARD_BLOCK_KB_MAX);
  Preferences prefs;
  if (!prefs.begin(NVS_AUTOSTART_NS, /*readOnly=*/false)) {
    log_e("[LUA] Failed to open NVS '%s' for memory settings", NVS_AUTOSTART_NS);
    return false;
  }
  prefs.putUShort(NVS_ARENA_KB_KEY, a);
  prefs.putUShort(NVS_GFREE_KB_KEY, f);
  prefs.putUShort(NVS_GBLK_KB_KEY, b);
  prefs.end();
  _arena_bytes     = 1024u * a;  // used for the next arena that is allocated
  _guard_min_free  = 1024u * f;  // live
  _guard_min_block = 1024u * b;  // live
  log_i("[LUA] memory settings: arena %u KB, guard free %u KB, block %u KB",
        a, f, b);
  return true;
#else
  (void)in;
  return false;
#endif
}

void Z2S_LuaEngine::writeAutostartPref(bool enabled) {
  Preferences prefs;
  if (!prefs.begin(NVS_AUTOSTART_NS, /*readOnly=*/false)) {
    log_e("[LUA] Failed to open NVS '%s' for autostart write", NVS_AUTOSTART_NS);
    return;
  }
  if (prefs.getBool(NVS_AUTOSTART_KEY, true) != enabled) {
    prefs.putBool(NVS_AUTOSTART_KEY, enabled);
  }
  prefs.end();

  taskENTER_CRITICAL(&_stats_mux);
  _autostart_enabled = enabled;
  taskEXIT_CRITICAL(&_stats_mux);
}

/*****************************************************************************/
// Private PSRAM TLSF Allocator & Uncatchable Watchdog
/*****************************************************************************/

namespace {
constexpr uint32_t kSpillCaps      = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr size_t   kSpillMaxBytes  = 24 * 1024;  // per dump (300 strings: 12 KB table + the 6 KB one it replaces)
constexpr size_t   kSpillHeapKeep  = 32 * 1024;  // gateway heap left after a spill
constexpr size_t   kSpillMinBlock  = 1024;       // smaller blocks stay in the arena
}  // namespace

void* Z2S_LuaEngine::luaArenaAlloc(
    void* ud, void* ptr, size_t osize, size_t nsize) {
  auto* ctx = static_cast<SandboxCtx*>(ud);
  if (!ctx || !ctx->heap) {
    return nullptr;
  }

  // CRITICAL: When ptr == nullptr, Lua passes a type tag in osize, not byte count
  const size_t old_bytes = (ptr != nullptr) ? osize : 0;

  // A block spilled to the gateway heap during a bytecode dump
  const uint8_t* arena_lo = static_cast<const uint8_t*>(ctx->slab_ptr);
  if (ptr != nullptr && (static_cast<const uint8_t*>(ptr) < arena_lo ||
                         static_cast<const uint8_t*>(ptr) >= arena_lo + ctx->slab_bytes)) {
    if (nsize == 0) {
      heap_caps_free(ptr);
      ctx->spill_bytes = (ctx->spill_bytes >= old_bytes) ? ctx->spill_bytes - old_bytes : 0;
      return nullptr;
    }
    void* np = heap_caps_realloc(ptr, nsize, kSpillCaps);
    if (!np) return (nsize <= old_bytes) ? ptr : nullptr;
    ctx->spill_bytes = ctx->spill_bytes - old_bytes + nsize;
    if (ctx->spill_bytes > ctx->spill_peak) ctx->spill_peak = ctx->spill_bytes;
    return np;
  }

  // Arena can't give the block: during a dump, take it from the gateway heap
  auto spill = [&]() -> void* {
    // only the big ones (the dump's string table): small blocks such as
    // strings or a call frame never leave the arena
    if (!ctx->spill_ok || nsize <= old_bytes || nsize < kSpillMinBlock) return nullptr;
    if (ctx->spill_bytes + nsize > kSpillMaxBytes) return nullptr;
    if (heap_caps_get_free_size(kSpillCaps) < nsize + kSpillHeapKeep) return nullptr;
    void* np = heap_caps_malloc(nsize, kSpillCaps);
    if (!np) return nullptr;
    if (ptr != nullptr) {
      memcpy(np, ptr, old_bytes);
      multi_heap_free(ctx->heap, ptr);
      ctx->used_bytes = (ctx->used_bytes >= old_bytes) ? ctx->used_bytes - old_bytes : 0;
    }
    ctx->spill_bytes += nsize;
    if (ctx->spill_bytes > ctx->spill_peak) ctx->spill_peak = ctx->spill_bytes;
    return np;
  };

  if (nsize == 0) {
    if (ptr != nullptr) {
      multi_heap_free(ctx->heap, ptr);
      ctx->used_bytes = (ctx->used_bytes >= old_bytes)
                            ? (ctx->used_bytes - old_bytes)
                            : 0;
    }
    return nullptr;
  }

  if (nsize > old_bytes) {
    const size_t delta = nsize - old_bytes;
    if (delta > (ctx->soft_limit_bytes - ctx->used_bytes)) {
      if (void* np = spill()) return np;
      ctx->last_fail_bytes = nsize;
      return nullptr;  // Triggers Lua emergency GC, then LUA_ERRMEM
    }
  }

  void* new_ptr = (ptr == nullptr)
                      ? multi_heap_malloc(ctx->heap, nsize)
                      : multi_heap_realloc(ctx->heap, ptr, nsize);

  if (new_ptr == nullptr) {
    if (ptr != nullptr && nsize <= old_bytes) {
      return ptr;  // Lua contract: shrinking realloc must not fail
    }
    if (void* np = spill()) return np;
    ctx->last_fail_bytes = nsize;
    return nullptr;
  }

  ctx->used_bytes = (ctx->used_bytes - old_bytes) + nsize;
  if (ctx->used_bytes > ctx->peak_bytes) {
    ctx->peak_bytes = ctx->used_bytes;
  }
  return new_ptr;
}

void Z2S_LuaEngine::luaWatchdogHook(lua_State* L, lua_Debug* /*ar*/) {
  void* ud = nullptr;
  lua_getallocf(L, &ud);
  auto* ctx = static_cast<SandboxCtx*>(ud);
  if (!ctx) return;

  if (ctx->watchdog_tripped) {
    luaL_error(L, "script aborted (watchdog)");
  }

  ctx->instr_executed += HOOK_STEP_INSTR;

  const bool over_instr = (ctx->instr_executed >= ctx->instr_limit);
  const bool over_time  = (esp_timer_get_time() >= ctx->deadline_us);

  if (ctx->force_abort || over_instr || over_time) {
    ctx->watchdog_tripped = true;
    // Sticky 1-instruction + return hook defeats pcall() catch loops
    lua_sethook(L, luaWatchdogHook, LUA_MASKCOUNT | LUA_MASKRET, 1);

    if (ctx->force_abort) {
      luaL_error(L, "script aborted (reload/stop)");
    } else if (over_time) {
      luaL_error(L, "script timeout (wall-clock limit)");
    } else {
      luaL_error(L, "script timeout (instruction budget)");
    }
  }
}

void Z2S_LuaEngine::armWatchdog(
    lua_State* L, SandboxCtx& ctx, uint32_t max_instr, int64_t max_us) {
  ctx.instr_executed   = 0;
  ctx.instr_limit      = max_instr;
  ctx.deadline_us      = esp_timer_get_time() + max_us;
  ctx.watchdog_tripped = false;
  lua_sethook(L, luaWatchdogHook, LUA_MASKCOUNT, HOOK_STEP_INSTR);
}

void Z2S_LuaEngine::openSafeStdlib(lua_State* L) {
#if Z2S_LUA_LAZY_LIBS
  // Library functions are looked up in flash on first use (~4.5 KB less VM
  // heap); same sandbox: no dofile, loadfile, load, collectgarbage.
  z2s_lua_open_lazy_stdlib(L);
  return;
#endif
  static constexpr luaL_Reg safe_libs[] = {
    {LUA_GNAME,       luaopen_base},
    {LUA_TABLIBNAME,  luaopen_table},
    {LUA_STRLIBNAME,  luaopen_string},
    {LUA_MATHLIBNAME, luaopen_math},
    {nullptr,         nullptr}
  };

  for (const luaL_Reg* lib = safe_libs; lib->func != nullptr; ++lib) {
    luaL_requiref(L, lib->name, lib->func, 1);
    lua_pop(L, 1);
  }

  static constexpr const char* blocked_globals[] = {
    "dofile", "loadfile", "load", "collectgarbage"
  };
  for (const char* name : blocked_globals) {
    lua_pushnil(L);
    lua_setglobal(L, name);
  }
}

/*****************************************************************************/
// Public Startup & Cross-Task Control API
/*****************************************************************************/

void Z2S_LuaEngine::reserveEarly() {
#if Z2S_LUA_LEAN
  if (_started || !isEnabled()) return;
  evaluateRtcGuardOnBoot();  // idempotent, begin() calls it again
  if (s_lua_rtc_guard.reserved & RTC_LOW_HEAP) {
    return;  // low heap last time: no early reservation
  }
  if (Z2S_fileExists(SCRIPT_FILE) <= 0 && Z2S_fileExists(SCRIPT_BAK_FILE) <= 0) {
    return;  // no script: nothing to reserve
  }
  if (!readAutostartPref()) {
    return;  // autostart off: allocate on the first manual start
  }
  if (!_task_stack) {
    _task_stack = static_cast<StackType_t*>(
        heap_caps_malloc(TASK_STACK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
  loadMemSettings();
  _ctx.slab_bytes       = _arena_bytes;
  _ctx.soft_limit_bytes = softLimitFor(_arena_bytes);
  allocArena();
  log_i("[LUA] early reserve: stack %p, arena %p (%u B), largest free now %u B",
        _task_stack, _ctx.slab_ptr, static_cast<unsigned>(_arena_bytes),
        static_cast<unsigned>(heap_caps_get_largest_free_block(
            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
#endif
}

bool Z2S_LuaEngine::smallPsram() {
#if Z2S_LUA_LEAN
  return true;
#else
  static const bool small =
      heap_caps_get_total_size(MALLOC_CAP_SPIRAM) < 4U * 1024U * 1024U;
  return small;
#endif
}

bool Z2S_LuaEngine::begin() {
  if (_started) return true;

  evaluateRtcGuardOnBoot();
  bool autostart = readAutostartPref();
  taskENTER_CRITICAL(&_stats_mux);
  _autostart_enabled = autostart;
  taskEXIT_CRITICAL(&_stats_mux);

  loadMemSettings();
  _ctx.slab_bytes       = _arena_bytes;
  _ctx.soft_limit_bytes = softLimitFor(_arena_bytes);

#if Z2S_LUA_LEAN
  // Lean (no PSRAM): the arena and the script buffer are allocated only
  // while a script is loaded/running (allocArena() / handleReloadFromFS()),
  // so a gateway without a script pays just the worker stack.
  if (!_task_stack) {
    _task_stack = static_cast<StackType_t*>(
        heap_caps_malloc(TASK_STACK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
  if (!_task_stack) {
    setErrorStatus(Z2S_LuaState::ERROR, "worker stack allocation failed");
    return false;
  }
#else
  // a board with 2 MB of PSRAM shares it with the TFT: smaller arena
  if (smallPsram()) {
    _arena_bytes = Z2S_LUA_ARENA_SMALL_KB * 1024U;
  }
  _ctx.slab_bytes       = _arena_bytes;
  _ctx.soft_limit_bytes = softLimitFor(_arena_bytes);
  _ctx.slab_ptr = heap_caps_aligned_alloc(
      8, _arena_bytes, Z2S_LUA_MALLOC_CAPS);
  _script_buf = static_cast<char*>(heap_caps_malloc(
      maxScriptBytes() + 1, Z2S_LUA_MALLOC_CAPS));

  if (!_ctx.slab_ptr || !_script_buf) {
    log_e("[LUA] PSRAM allocation failed (arena=%p, buf=%p)",
          _ctx.slab_ptr, _script_buf);
    setErrorStatus(Z2S_LuaState::ERROR, "PSRAM arena allocation failed");
    return false;
  }
#endif

  _msg_queue = xQueueCreateStatic(
      MSG_QUEUE_DEPTH, sizeof(WorkerMsg),
      _msg_queue_storage, &_msg_queue_struct);
  if (!_msg_queue) {
    setErrorStatus(Z2S_LuaState::ERROR, "message queue init failed");
    return false;
  }

  _syntax_mtx      = xSemaphoreCreateMutexStatic(&_syntax_mtx_buf);
  _syntax_done_sem = xSemaphoreCreateBinaryStatic(&_syntax_done_buf);
  if (!_syntax_mtx || !_syntax_done_sem) {
    setErrorStatus(Z2S_LuaState::ERROR, "syntax semaphore init failed");
    return false;
  }

  _worker_stopped = false;
  _task = xTaskCreateStaticPinnedToCore(
      workerEntry, "z2s_lua", TASK_STACK_DEPTH, this,
      1,  // Low priority: yields to Wi-Fi, Zigbee, and Supla loop
      _task_stack, &_task_tcb,
      (portNUM_PROCESSORS > 1) ? 1 : 0);  // C6 is single-core: core 1 does not exist
  if (!_task) {
    setErrorStatus(Z2S_LuaState::ERROR, "worker task init failed");
    return false;
  }

  _started = true;

  // Before the script is loaded: a damaged one is restored from the library
  Z2S_LuaLib::begin(maxScriptBytes());

  if (_safe_mode) {
    freeArena();  // lean: reserved by reserveEarly(), not needed in Safe Mode
    setErrorStatus(Z2S_LuaState::SAFE_MODE,
                   "Safe Mode: script disabled after repeated crash resets");
    log_w("[LUA] Safe Mode active (crashes=%u) - skipping boot auto-load",
          _crash_count);
    return true;
  }

  requestReloadFromFS(/*clear_safe_mode=*/false, /*is_boot=*/true);
  return true;
}

bool Z2S_LuaEngine::enqueueEvent(const Z2S_LuaEvent& ev) {
  if (!_started || !_msg_queue || _worker_stopped) {
    return false;
  }

  WorkerMsg msg{};
  msg.type = MsgType::EVENT;
  msg.ev   = ev;

  if (xQueueSend(_msg_queue, &msg, 0) != pdTRUE) {
    taskENTER_CRITICAL(&_stats_mux);
    _events_dropped++;
    taskEXIT_CRITICAL(&_stats_mux);
    return false;
  }
  return true;
}

bool Z2S_LuaEngine::validateSyntax(
    const char* src, size_t len,
    char* err_out, size_t err_cap, bool log_to_console, bool* src_taken) {
  if (src_taken) *src_taken = false;
  if (err_out && err_cap > 0) {
    err_out[0] = '\0';
  }
  if (!src || len == 0) {
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Empty script");
    return false;
  }
  if (len > maxScriptBytes()) {
    if (err_out && err_cap > 0) {
      snprintf(err_out, err_cap, "Script too large (%u / %u B)",
               static_cast<unsigned>(len),
               static_cast<unsigned>(maxScriptBytes()));
    }
    return false;
  }
  if (!_started || !_msg_queue || _worker_stopped ||
      !_syntax_mtx || !_syntax_done_sem) {
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Lua engine not ready");
    return false;
  }

  // Direct execution if already running on the z2s_lua worker task
  if (xTaskGetCurrentTaskHandle() == _task) {
    return runValidateSyntax(src, len, err_out, err_cap, log_to_console);
  }

  // Offload parsing to z2s_lua (TASK_STACK_BYTES stack) so async_tcp (4 KB stack) never overflows
  if (xSemaphoreTake(_syntax_mtx, pdMS_TO_TICKS(1500)) != pdTRUE) {
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Syntax check busy");
    return false;
  }

  taskENTER_CRITICAL(&_stats_mux);
  bool already_busy = _syntax_busy;
  taskEXIT_CRITICAL(&_stats_mux);
  if (already_busy) {
    xSemaphoreGive(_syntax_mtx);
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Syntax check busy");
    return false;
  }

#if Z2S_LUA_LEAN
  // Internal RAM is short: the worker parses the caller's buffer
  char* src_copy = const_cast<char*>(src);
#else
  char* src_copy = static_cast<char*>(
      heap_caps_malloc(len + 1, Z2S_LUA_MALLOC_CAPS));
  if (!src_copy) {
    xSemaphoreGive(_syntax_mtx);
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Syntax check OOM (PSRAM)");
    return false;
  }
  memcpy(src_copy, src, len);
  src_copy[len] = '\0';
#endif

  // Drain any stale completion signal before queueing
  xSemaphoreTake(_syntax_done_sem, 0);

  taskENTER_CRITICAL(&_stats_mux);
  _syntax_req.src_copy       = src_copy;
  _syntax_req.len            = len;
  _syntax_req.log_to_console = log_to_console;
  _syntax_ok                 = false;
  _syntax_err[0]             = '\0';
  _syntax_busy               = true;
  _syntax_reading            = false;
  _syntax_orphaned           = false;
  taskEXIT_CRITICAL(&_stats_mux);

  WorkerMsg msg{};
  msg.type = MsgType::VALIDATE_SYNTAX;
  if (xQueueSendToFront(_msg_queue, &msg, pdMS_TO_TICKS(100)) != pdTRUE) {
    taskENTER_CRITICAL(&_stats_mux);
    _syntax_req.src_copy = nullptr;
    _syntax_busy         = false;
    taskEXIT_CRITICAL(&_stats_mux);
#if !Z2S_LUA_LEAN
    heap_caps_free(src_copy);
#endif
    xSemaphoreGive(_syntax_mtx);
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Lua queue busy");
    return false;
  }

  bool finished = false;
  const uint32_t wait_ms = (len > 2 * MAX_SCRIPT_BYTES_SMALL) ? SYNTAX_WAIT_HUGE_MS :
                           (len > MAX_SCRIPT_BYTES_SMALL)     ? SYNTAX_WAIT_BIG_MS :
                                                                SYNTAX_WAIT_MS;
  const uint32_t wait_start = millis();
  for (;;) {
    const uint32_t waited = millis() - wait_start;
    if (waited >= wait_ms) break;
    // in slices: the web server's task is watched, 5 s would restart the gateway
    const uint32_t slice = (wait_ms - waited < 1000) ? (wait_ms - waited) : 1000;
    const bool     done  = xSemaphoreTake(_syntax_done_sem, pdMS_TO_TICKS(slice)) == pdTRUE;
    Z2S_feedTaskWatchdog();
    if (!done) continue;
    taskENTER_CRITICAL(&_stats_mux);
    finished = !_syntax_busy;
    taskEXIT_CRITICAL(&_stats_mux);
    if (finished) break;  // else: late signal of an earlier check, keep waiting
  }
#if Z2S_LUA_LEAN
  // Timed out: the worker must not touch src once this returns
  while (!finished) {
    bool reading = false;
    taskENTER_CRITICAL(&_stats_mux);
    if (!_syntax_busy) {
      finished = true;                  // done just now
    } else if (_syntax_req.src_copy) {  // not started yet: withdraw it
      _syntax_req.src_copy = nullptr;
      _syntax_busy         = false;
    } else if (_syntax_reading) {
      reading = true;
      if (src_taken) {
        _syntax_orphaned = true;        // the worker frees it
        *src_taken       = true;
      }
    }
    taskEXIT_CRITICAL(&_stats_mux);
    if (!reading || src_taken) break;
    vTaskDelay(pdMS_TO_TICKS(20));
  }
#endif
  if (!finished) {
    // S3: do NOT free src_copy here — worker owns it until _syntax_busy clears
    xSemaphoreGive(_syntax_mtx);
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Syntax check timeout");
    return false;
  }

  bool ok = false;
  taskENTER_CRITICAL(&_stats_mux);
  ok = _syntax_ok;
  if (!ok && err_out && err_cap > 0) {
    snprintf(err_out, err_cap, "%s", _syntax_err);
  }
  taskEXIT_CRITICAL(&_stats_mux);

  xSemaphoreGive(_syntax_mtx);
  return ok;
}

bool Z2S_LuaEngine::runValidateSyntax(
    const char* src, size_t len,
    char* err_out, size_t err_cap, bool log_to_console) {
  if (err_out && err_cap > 0) {
    err_out[0] = '\0';
  }

#if Z2S_LUA_LEAN
  // Lean: parse inside the VM arena, so a save takes no extra system heap
  // (a separate parser VM needed up to 24 KB of it, on top of the HTTP and
  // script buffers). The running script stops for the check: a valid save
  // reloads it anyway, a rejected one restarts the stored script
  // (handleValidateSyntax()).
  _syntax_stopped_vm = (_lua != nullptr);
  closeVM(/*keep_arena=*/true);
  if (!allocArena(/*check_heap=*/true)) {
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Syntax check: heap too low for the Lua arena");
    return false;
  }
  multi_heap_handle_t heap = multi_heap_register(_ctx.slab_ptr, _ctx.slab_bytes);
  if (!heap) {
    if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Syntax check heap init failed");
    return false;
  }
  lua_State* checkL = lua_newstate(luaSyntaxPsramAlloc, heap, luaL_makeseed(nullptr));
  void* arena = nullptr;  // the arena is kept, nothing to free below
  if (!checkL) {
    if (err_out && err_cap > 0) {
      snprintf(err_out, err_cap, "Syntax check VM init failed");
    }
    return false;
  }
#else
  const size_t arena_bytes = (6 * len > SYNTAX_CHECK_ARENA_BYTES)
                                 ? ((6 * len + 7) & ~static_cast<size_t>(7))
                                 : SYNTAX_CHECK_ARENA_BYTES;
  void* arena = heap_caps_aligned_alloc(8, arena_bytes, Z2S_LUA_MALLOC_CAPS);
  if (!arena) {
    if (err_out && err_cap > 0) {
      snprintf(err_out, err_cap, "Syntax check OOM (PSRAM)");
    }
    return false;
  }

  multi_heap_handle_t heap = multi_heap_register(arena, arena_bytes);
  if (!heap) {
    heap_caps_free(arena);
    if (err_out && err_cap > 0) {
      snprintf(err_out, err_cap, "Syntax check heap init failed");
    }
    return false;
  }

  lua_State* checkL = lua_newstate(luaSyntaxPsramAlloc, heap, luaL_makeseed(nullptr));
  if (!checkL) {
    heap_caps_free(arena);
    if (err_out && err_cap > 0) {
      snprintf(err_out, err_cap, "Syntax check VM init failed");
    }
    return false;
  }
#endif

  int status = luaL_loadbufferx(checkL, src, len, "@z2s_main", "t");
  bool ok    = (status == LUA_OK);

  if (!ok) {
    const char* raw_err = lua_tostring(checkL, -1);
    char local_err[192];
    formatSyntaxError(raw_err, local_err, sizeof(local_err));

    if (err_out && err_cap > 0) {
      snprintf(err_out, err_cap, "%s", local_err);
    }
    if (log_to_console) {
      char console_msg[224];
      int n = snprintf(console_msg, sizeof(console_msg),
                       "[LUA] Save rejected: %s\n", local_err);
      if (n > 0) {
        size_t clen = (static_cast<size_t>(n) < sizeof(console_msg))
                          ? static_cast<size_t>(n)
                          : (sizeof(console_msg) - 1);
        appendConsole(console_msg, clen);
      }
    }
    log_w("[LUA] Pre-save syntax check failed: %s", local_err);
  }

  lua_close(checkL);
  if (arena) heap_caps_free(arena);
  return ok;
}

void Z2S_LuaEngine::handleValidateSyntax() {
  taskENTER_CRITICAL(&_stats_mux);
  char*  src_copy = _syntax_req.src_copy;
  size_t len      = _syntax_req.len;
  bool   log_cons = _syntax_req.log_to_console;
  _syntax_req.src_copy = nullptr;
  _syntax_reading      = (src_copy != nullptr);
  taskEXIT_CRITICAL(&_stats_mux);

  if (!src_copy) {
    return;  // withdrawn by validateSyntax(): nobody waits for it
  }

  char err_buf[sizeof(_syntax_err)];
  bool ok = runValidateSyntax(src_copy, len, err_buf, sizeof(err_buf), log_cons);
#if Z2S_LUA_LEAN
  taskENTER_CRITICAL(&_stats_mux);
  _syntax_reading  = false;
  bool orphaned    = _syntax_orphaned;
  _syntax_orphaned = false;
  taskEXIT_CRITICAL(&_stats_mux);
  if (orphaned) heap_caps_free(src_copy);
  // the check ran in the arena and stopped the VM: a rejected script never
  // gets saved, so bring the stored one back (also when nobody waits for the
  // result any more: then the script is not saved either)
  if ((!ok || orphaned) && _syntax_stopped_vm) {
    handleReloadFromFS(/*is_boot=*/false);
  }
  _syntax_stopped_vm = false;
#else
  heap_caps_free(src_copy);
#endif

  taskENTER_CRITICAL(&_stats_mux);
  _syntax_ok = ok;
  if (ok) {
    _syntax_err[0] = '\0';
  } else {
    snprintf(_syntax_err, sizeof(_syntax_err), "%s", err_buf);
  }
  _syntax_busy = false;
  taskEXIT_CRITICAL(&_stats_mux);

  if (_syntax_done_sem) {
    xSemaphoreGive(_syntax_done_sem);
  }
}

bool Z2S_LuaEngine::startMerged(uint8_t slot) {
  if (!_started || !_msg_queue || _worker_stopped) return false;
  WorkerMsg msg{};
  msg.slot = slot;
#if !Z2S_LUA_LEAN
  if (_state == Z2S_LuaState::RUNNING) {
    msg.type = MsgType::MERGE;         // without force_abort: the others go on
    return xQueueSend(_msg_queue, &msg, pdMS_TO_TICKS(100)) == pdTRUE;
  }
#endif
  clearSafeMode(false);
  msg.type = MsgType::RELOAD_FS;
  return sendControlMsg(msg, /*to_front=*/false);
}

bool Z2S_LuaEngine::settingsChanged(uint8_t slot) {
#if Z2S_LUA_LEAN
  (void)slot;
  return false;
#else
  if (!_started || !_msg_queue || _worker_stopped) return false;
  WorkerMsg msg{};
  msg.type = MsgType::SETTINGS;
  msg.slot = slot;
  return xQueueSend(_msg_queue, &msg, pdMS_TO_TICKS(100)) == pdTRUE;
#endif
}

bool Z2S_LuaEngine::startedText(uint8_t slot, uint32_t& len, uint32_t& fnv) {
  bool found = false;
  taskENTER_CRITICAL(&_stats_mux);
  for (uint8_t i = 0; i < _set_n; ++i) {
    if (_set[i].slot != slot || _set[i].state != RUNS) continue;
    len   = _set[i].len;
    fnv   = _set[i].fnv;
    found = true;
  }
  taskEXIT_CRITICAL(&_stats_mux);
  return found;
}

void Z2S_luaScriptName(uint8_t owner, char* out, size_t cap) {
  Z2S_LuaEngine::instance().scriptName(owner, out, cap);
}

bool Z2S_LuaEngine::requestReloadFromFS(bool clear_safe_mode, bool is_boot) {
  if (!_started || !_msg_queue || _worker_stopped) return false;

  if (clear_safe_mode) {
    s_lua_rtc_guard.crash_count       = 0;
    s_lua_rtc_guard.safe_mode_latched = 0;
    taskENTER_CRITICAL(&_stats_mux);
    _crash_count = 0;
    _safe_mode   = false;
    taskEXIT_CRITICAL(&_stats_mux);
  }

  WorkerMsg msg{};
  msg.type  = MsgType::RELOAD_FS;
  msg.flags = is_boot ? 1 : 0;
  return sendControlMsg(msg, /*to_front=*/false);
}

// Sets force_abort (to cut a running script short so the worker picks up the
// message quickly) and queues the message. If queueing fails nobody would
// ever clear force_abort and every event would be silently ignored while the
// state still says RUNNING - so roll it back.
bool Z2S_LuaEngine::sendControlMsg(const WorkerMsg& msg, bool to_front) {
  _ctx.force_abort = true;

  BaseType_t ok = to_front
      ? xQueueSendToFront(_msg_queue, &msg, pdMS_TO_TICKS(100))
      : xQueueSend(_msg_queue, &msg, pdMS_TO_TICKS(100));

  if (ok != pdTRUE) {
    _ctx.force_abort = false;
    log_e("[LUA] control message %u not queued (queue full)",
          static_cast<unsigned>(msg.type));
    return false;
  }
  return true;
}

bool Z2S_LuaEngine::stopVM() {
  if (!_started || !_msg_queue || _worker_stopped) return false;

  WorkerMsg msg{};
  msg.type = MsgType::STOP_VM;
  return sendControlMsg(msg, /*to_front=*/true);
}

bool Z2S_LuaEngine::pauseForUpdate(uint32_t wait_ms) {
#if Z2S_LUA_LEAN
  if (!_started || !_msg_queue || _worker_stopped) return false;
  if (!arenaHeld()) return false;  // nothing loaded, nothing to give back
  WorkerMsg msg{};
  msg.type = MsgType::PAUSE_UPDATE;
  if (!sendControlMsg(msg, /*to_front=*/true)) return false;
  const uint32_t start = millis();
  while (arenaHeld() && (millis() - start) < wait_ms) {
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  if (arenaHeld()) log_w("[LUA] arena still held %lu ms after the update pause",
                         static_cast<unsigned long>(wait_ms));
  return _paused_for_update;
#else
  (void)wait_ms;
  return false;
#endif
}

void Z2S_LuaEngine::resumeAfterUpdate() {
  if (!_paused_for_update) return;
  _paused_for_update = false;
  log_i("[LUA] update did not finish - starting the script again");
  requestReloadFromFS(/*clear_safe_mode=*/false, /*is_boot=*/false);
}

// Worker: like Stop, but also gives the arena back (lean) and remembers
// whether a script was loaded, so a failed update can start it again.
void Z2S_LuaEngine::handlePauseForUpdate() {
  const bool had_script = (_lua != nullptr) || (_ctx.slab_ptr != nullptr);
  Z2S_LuaBridge::instance().enqueueUnwatchAll();
  flushStaleEvents();
  _ctx.force_abort = false;
  closeVM();
  disarmAutoRestart();
  _paused_for_update = had_script;  // before the arena goes: the waiter reads it after
  freeArena();
  setErrorStatus(Z2S_LuaState::STOPPED, "Stopped for a firmware update; arena freed");
  static constexpr char kMsg[] = "[LUA] Stopped for a firmware update (arena freed)\n";
  appendConsole(kMsg, sizeof(kMsg) - 1);
}

bool Z2S_LuaEngine::setAutostart(bool enabled) {
  if (!_started || !_msg_queue || _worker_stopped) return false;

  taskENTER_CRITICAL(&_stats_mux);
  _autostart_enabled = enabled;
  taskEXIT_CRITICAL(&_stats_mux);

  WorkerMsg msg{};
  msg.type  = MsgType::SET_AUTOSTART;
  msg.flags = enabled ? 1 : 0;
  return xQueueSend(_msg_queue, &msg, pdMS_TO_TICKS(100)) == pdTRUE;
}

bool Z2S_LuaEngine::deleteScriptAndStop() {
  if (!_started || !_msg_queue) return false;

  if (!Z2S_LuaLib::deleteRunning()) return false;

  s_lua_rtc_guard.crash_count       = 0;
  s_lua_rtc_guard.safe_mode_latched = 0;
  taskENTER_CRITICAL(&_stats_mux);
  _crash_count = 0;
  _safe_mode   = false;
  taskEXIT_CRITICAL(&_stats_mux);

  WorkerMsg msg{};
  msg.type = MsgType::CLEAR_SCRIPT;
  return sendControlMsg(msg, /*to_front=*/false);
}

bool Z2S_LuaEngine::clearSafeMode(bool reload_now) {
  s_lua_rtc_guard.crash_count       = 0;
  s_lua_rtc_guard.safe_mode_latched = 0;

  taskENTER_CRITICAL(&_stats_mux);
  _crash_count = 0;
  _safe_mode   = false;
  if (_state == Z2S_LuaState::SAFE_MODE) {
    _state         = Z2S_LuaState::NO_SCRIPT;
    _last_error[0] = '\0';
  }
  taskEXIT_CRITICAL(&_stats_mux);

  return reload_now ? requestReloadFromFS(false, false) : true;
}

bool Z2S_LuaEngine::readStoredScript(
    char* dst, size_t dst_cap, size_t& out_len) {
  out_len = 0;
  if (!dst || dst_cap == 0) return false;
  dst[0] = '\0';

  Z2S_FsLoadResult primary_st = Z2S_FsLoadResult::IO_ERROR;
  size_t sz = Z2S_getFileSizeWithCRC(SCRIPT_FILE, &primary_st);

  if (primary_st == Z2S_FsLoadResult::OK && sz > 0 && sz < dst_cap &&
      sz <= maxScriptBytes()) {
    primary_st = Z2S_loadFileWithCRCEx(
        SCRIPT_FILE, reinterpret_cast<uint8_t*>(dst), sz);
    if (primary_st == Z2S_FsLoadResult::OK) {
      dst[sz] = '\0';
      out_len = sz;
      return true;
    }
  }

  if (primary_st != Z2S_FsLoadResult::MUTEX_TIMEOUT) {
    Z2S_FsLoadResult bak_st = Z2S_FsLoadResult::NOT_FOUND;
    size_t bak_sz = Z2S_getFileSizeWithCRC(SCRIPT_BAK_FILE, &bak_st);
    if (bak_st == Z2S_FsLoadResult::OK && bak_sz > 0 && bak_sz < dst_cap &&
        bak_sz <= maxScriptBytes()) {
      bak_st = Z2S_loadFileWithCRCEx(
          SCRIPT_BAK_FILE, reinterpret_cast<uint8_t*>(dst), bak_sz);
      if (bak_st == Z2S_FsLoadResult::OK) {
        dst[bak_sz] = '\0';
        out_len = bak_sz;
        log_w("[LUA] Recovered script from backup (%u bytes)",
              static_cast<unsigned>(bak_sz));
        Z2S_saveFileWithCRC(
            SCRIPT_FILE, reinterpret_cast<const uint8_t*>(dst), bak_sz);
        return true;
      }
    }
  }

  return false;
}

char* Z2S_LuaEngine::readStoredScriptAlloc(size_t& out_len, bool* oom) {
  out_len = 0;
  if (oom) *oom = false;
  // room for the backup too: readStoredScript() falls back to it
  size_t cap = Z2S_getFileSizeWithCRC(SCRIPT_FILE);
  size_t bak = Z2S_getFileSizeWithCRC(SCRIPT_BAK_FILE);
  if (cap > maxScriptBytes()) cap = 0;
  if (bak > maxScriptBytes()) bak = 0;
  for (size_t want : {cap, bak}) {
    if (want == 0) continue;
    char* buf = static_cast<char*>(heap_caps_malloc(want + 1, Z2S_LUA_MALLOC_CAPS));
    if (!buf) {
      if (oom) *oom = true;
      return nullptr;
    }
    if (readStoredScript(buf, want + 1, out_len) && out_len > 0) return buf;
    heap_caps_free(buf);
  }
  return nullptr;
}

void Z2S_LuaEngine::requestStop(uint32_t wait_ms) {
  if (!_started || _worker_stopped) return;

  _ctx.force_abort = true;

  if (_msg_queue) {
    WorkerMsg msg{};
    msg.type = MsgType::STOP;
    xQueueSendToFront(_msg_queue, &msg, pdMS_TO_TICKS(50));
  }

  uint32_t start = millis();
  while (!_worker_stopped && (millis() - start) < wait_ms) {
    vTaskDelay(pdMS_TO_TICKS(5));
  }
#if !Z2S_LUA_LEAN
  // the worker does this when it stops; here in case it didn't get to it
  Z2S_LuaStorage::flush();
  Z2S_secretsFlush();
#endif
}

/*****************************************************************************/
// Telemetry & Console Log (zero heap, spinlock-protected)
/*****************************************************************************/

void Z2S_LuaEngine::publishHeapSnapshot() {
  size_t largest = 0;
  if (_ctx.heap) {
    multi_heap_info_t info = {};
    multi_heap_get_info(_ctx.heap, &info);
    largest = info.largest_free_block;
  }

  // Called only from the worker task -> nullptr = this task
  size_t stack_free = static_cast<size_t>(
      uxTaskGetStackHighWaterMark(nullptr)) * sizeof(StackType_t);

  taskENTER_CRITICAL(&_stats_mux);
  _used_bytes_pub     = _ctx.used_bytes;
  _peak_bytes_pub     = _ctx.peak_bytes;
  _largest_free_pub   = largest;
  _stack_free_min_pub = stack_free;
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::getStatus(Z2S_LuaStatus& out) {
  taskENTER_CRITICAL(&_stats_mux);
  out.state              = _state;
  out.safe_mode          = _safe_mode;
  out.autostart_enabled  = _autostart_enabled;
  out.crash_count        = _crash_count;
  out.arena_bytes        = _ctx.slab_bytes;
  out.used_bytes         = _used_bytes_pub;
  out.peak_bytes         = _peak_bytes_pub;
  out.largest_free_block = _largest_free_pub;
  out.script_size        = _script_size;
  out.scripts            = 0;
  for (uint8_t i = 0; i < _set_n; ++i) out.scripts += _set[i].state == RUNS;
  memcpy(out.set_note, _set_note, sizeof(out.set_note));
  out.stack_free_min     = _stack_free_min_pub;
  out.events_processed   = _events_processed;
  out.events_dropped     = _events_dropped;
  out.watchdog_trips     = _watchdog_trips;
  out.load_instr         = _runs.load_instr;
  out.load_ms            = _runs.load_ms;
  out.max_instr          = _runs.max_instr;
  out.max_ms             = _runs.max_ms;
  memcpy(out.max_instr_what, _runs.max_instr_what, sizeof(out.max_instr_what));
  memcpy(out.max_ms_what, _runs.max_ms_what, sizeof(out.max_ms_what));
  memcpy(out.last_error, _last_error, sizeof(out.last_error));
  memcpy(out.auto_note, _auto_note, sizeof(out.auto_note));
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::getRunMax(uint32_t& instr, uint32_t& ms) {
  taskENTER_CRITICAL(&_stats_mux);
  instr = _runs.max_instr;
  ms    = _runs.max_ms;
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::appendConsole(const char* s, size_t len) {
  if (!s || len == 0) return;

  log_i("[LUA] %.*s", static_cast<int>(len), s);

  taskENTER_CRITICAL(&_stats_mux);
  for (size_t i = 0; i < len; ++i) {
    _console_buf[_console_head] = s[i];
    _console_head = (_console_head + 1) % CONSOLE_BUF_SIZE;
    if (_console_len < CONSOLE_BUF_SIZE) {
      _console_len++;
    } else {
      _console_wrapped = true;
    }
  }
  taskEXIT_CRITICAL(&_stats_mux);
}

size_t Z2S_LuaEngine::copyConsoleLog(
    char* dst, size_t dst_cap, bool* out_wrapped) {
  if (!dst || dst_cap == 0) {
    if (out_wrapped) *out_wrapped = false;
    return 0;
  }

  taskENTER_CRITICAL(&_stats_mux);
  size_t to_copy = (_console_len < (dst_cap - 1)) ? _console_len : (dst_cap - 1);
  size_t start   = (_console_head + CONSOLE_BUF_SIZE - to_copy) % CONSOLE_BUF_SIZE;

  for (size_t i = 0; i < to_copy; ++i) {
    dst[i] = _console_buf[(start + i) % CONSOLE_BUF_SIZE];
  }
  dst[to_copy] = '\0';
  if (out_wrapped) {
    *out_wrapped = _console_wrapped;
  }
  taskEXIT_CRITICAL(&_stats_mux);
  return to_copy;
}

void Z2S_LuaEngine::clearConsoleLog() {
  taskENTER_CRITICAL(&_stats_mux);
  _console_head    = 0;
  _console_len     = 0;
  _console_wrapped = false;
  taskEXIT_CRITICAL(&_stats_mux);
}

/*****************************************************************************/
// Worker Task (Single Owner of lua_State* and _ctx.heap)
/*****************************************************************************/

void Z2S_LuaEngine::workerEntry(void* arg) {
  static_cast<Z2S_LuaEngine*>(arg)->workerLoop();
  Z2S_endTask();
}

// Lean: stop Lua and give its arena back when the gateway's own heap stays
// low for 3 s (free < Z2S_LUA_GUARD_MIN_FREE, or largest block <
// Z2S_LUA_GUARD_MIN_BLOCK while the Supla TLS session is not up - see
// suplaNeedsTlsBlock()). Better a stopped script than a gateway that
// can't reconnect TLS or resets on out-of-memory. Latched in RTC memory so
// a soft reboot doesn't take the memory again; a manual Reload clears it.
void Z2S_LuaEngine::checkHeapGuard() {
#if Z2S_LUA_LEAN
  const uint32_t now = millis();
  if (now - _guard_last_ms < 1000) return;
  _guard_last_ms = now;
  if (!_ctx.slab_ptr) { _guard_low_count = 0; return; }

  const size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t largest  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const bool need_block = suplaNeedsTlsBlock();
  if (free_now >= _guard_min_free && (!need_block || largest >= _guard_min_block)) {
    _guard_low_count = 0;
    return;
  }
  if (++_guard_low_count < 3) return;
  _guard_low_count = 0;

  Z2S_LuaBridge::instance().enqueueUnwatchAll();
  flushStaleEvents();
  closeVM();
  freeArena();
  s_lua_rtc_guard.reserved |= RTC_LOW_HEAP;

  char msg[128];
  snprintf(msg, sizeof(msg),
           "Stopped: gateway heap low (free %u B, largest %u B%s); arena freed",
           static_cast<unsigned>(free_now), static_cast<unsigned>(largest),
           (free_now >= _guard_min_free) ? ", Supla connecting" : "");
  setErrorStatus(Z2S_LuaState::ERROR, msg);
  log_e("[LUA] %s", msg);
  char cmsg[160];
  int n = snprintf(cmsg, sizeof(cmsg), "[LUA] %s\n", msg);
  if (n > 0) appendConsole(cmsg, (static_cast<size_t>(n) < sizeof(cmsg)) ? n : sizeof(cmsg) - 1);

  armAutoRestart();
#endif
}

/*****************************************************************************/
// Lean heap-guard auto-restart. After the guard stopped Lua (or a soft reboot
// skipped the start because it had), wait for a backoff of 5 / 15 / 60 min,
// then start the stored script again once the gateway heap has been good for
// AUTO_HOLD_MS: free >= arena + guard free + AUTO_FREE_MARGIN (default
// 32 + 24 + 8 KB) and a largest block the arena fits in (arena + 1 KB; while
// the Supla TLS session is not up: arena + guard block), so the guard does
// not trip again right away. At most AUTO_MAX restarts in 24 h (counted in
// RTC memory, so soft reboots don't reset it), then off until a manual Reload.
// After an abnormal reset while the arena was held: off until a manual Reload.
/*****************************************************************************/

uint8_t Z2S_LuaEngine::autoCount() {
  return static_cast<uint8_t>((s_lua_rtc_guard.reserved & RTC_AUTO_MASK) >> RTC_AUTO_SHIFT);
}

void Z2S_LuaEngine::setAutoCount(uint8_t n) {
  if (n > 3) n = 3;
  s_lua_rtc_guard.reserved = static_cast<uint8_t>(
      (s_lua_rtc_guard.reserved & ~RTC_AUTO_MASK) | (n << RTC_AUTO_SHIFT));
}

void Z2S_LuaEngine::setAutoNote(const char* fmt, ...) {
  char buf[sizeof(_auto_note)];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  taskENTER_CRITICAL(&_stats_mux);
  memcpy(_auto_note, buf, sizeof(_auto_note));
  taskEXIT_CRITICAL(&_stats_mux);
  if (buf[0]) {
    log_i("[LUA] auto-restart: %s", buf);
    char cmsg[sizeof(buf) + 24];
    int n = snprintf(cmsg, sizeof(cmsg), "[LUA] Auto-restart: %s\n", buf);
    if (n > 0) appendConsole(cmsg, (static_cast<size_t>(n) < sizeof(cmsg)) ? n : sizeof(cmsg) - 1);
  }
}

void Z2S_LuaEngine::disarmAutoRestart(const char* note) {
  _auto_armed       = false;
  _auto_ok_since_ms = 0;
  setAutoNote("%s", note ? note : "");
}

void Z2S_LuaEngine::armAutoRestart() {
#if Z2S_LUA_LEAN
  static constexpr uint32_t BACKOFF_MIN[AUTO_MAX] = {5, 15, 60};
  const uint32_t now = millis();
  _auto_armed = false;
  if (_safe_mode) return;
  if (s_lua_rtc_guard.reserved & RTC_NO_AUTO) {
    setAutoNote("off after a reset while Lua held its memory - Reload to start");
    return;
  }
  if (!readAutostartPref()) {
    setAutoNote("off (Autostart on Boot is off) - Reload to start");
    return;
  }
  uint8_t count = autoCount();
  if (count > 0 && _auto_window_ms == 0) _auto_window_ms = now | 1;  // after a reboot
  if (count > 0 && (now - _auto_window_ms) >= AUTO_WINDOW_MS) {
    count = 0;
    setAutoCount(0);
    _auto_window_ms = 0;
  }
  if (count >= AUTO_MAX) {
    setAutoNote("limit reached (%u/%u in 24 h) - Reload to start",
                static_cast<unsigned>(count), static_cast<unsigned>(AUTO_MAX));
    return;
  }
  _auto_armed       = true;
  _auto_armed_ms    = now;
  _auto_wait_ms     = BACKOFF_MIN[count] * 60UL * 1000UL;
  _auto_ok_since_ms = 0;
  setAutoNote("waiting: try %u/%u in %lu min if heap recovers",
              static_cast<unsigned>(count + 1), static_cast<unsigned>(AUTO_MAX),
              static_cast<unsigned long>(BACKOFF_MIN[count]));
#endif
}

void Z2S_LuaEngine::checkAutoRestart() {
#if Z2S_LUA_LEAN
  if (!_auto_armed) return;
  const uint32_t now = millis();
  if (now - _auto_last_ms < 1000) return;
  _auto_last_ms = now;
  if (_lua || _ctx.slab_ptr || _safe_mode) {  // started some other way
    _auto_armed = false;
    return;
  }

  const size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t largest  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  const size_t need_block = _arena_bytes +
                            (suplaNeedsTlsBlock() ? _guard_min_block : 1024);
  const bool ok = free_now >= _arena_bytes + _guard_min_free + AUTO_FREE_MARGIN &&
                  largest  >= need_block;
  if (!ok) {
    _auto_ok_since_ms = 0;
    return;
  }
  if (_auto_ok_since_ms == 0) _auto_ok_since_ms = now | 1;
  if (now - _auto_armed_ms < _auto_wait_ms) return;       // backoff
  if (now - _auto_ok_since_ms < AUTO_HOLD_MS) return;     // heap good long enough?

  const uint8_t n = static_cast<uint8_t>(autoCount() + 1);
  setAutoCount(n);
  if (n == 1) _auto_window_ms = now | 1;
  _auto_armed = false;
  log_i("[LUA] auto-restart %u/%u: free %u B, largest %u B",
        static_cast<unsigned>(n), static_cast<unsigned>(AUTO_MAX),
        static_cast<unsigned>(free_now), static_cast<unsigned>(largest));

  handleReloadFromFS(/*is_boot=*/false, /*is_auto=*/true);

  if (_lua) {
    setAutoNote("Lua auto-restarted (%u/%u in 24 h)",
                static_cast<unsigned>(n), static_cast<unsigned>(AUTO_MAX));
  } else if (!_ctx.slab_ptr) {
    armAutoRestart();  // heap dropped again before the start: next backoff step
  } else {
    setAutoNote("try %u/%u failed (script error) - Reload to start",
                static_cast<unsigned>(n), static_cast<unsigned>(AUTO_MAX));
  }
#endif
}

void Z2S_LuaEngine::workerLoop() {
  WorkerMsg msg{};

  for (;;) {
    runTimer();
#if !Z2S_LUA_LEAN
    Z2S_LuaStorage::tick(millis());
#endif
    const bool running = _lua && _state == Z2S_LuaState::RUNNING;
    const uint32_t wait = running ? Z2S_luaTimerWait(1000) : 1000;
    if (xQueueReceive(_msg_queue, &msg, pdMS_TO_TICKS(wait)) != pdTRUE) {
      Z2S_LuaBridge::instance().flushPendingWatches(0);
      maybeHealCrashCounter();
      checkHeapGuard();
      checkAutoRestart();
      publishHeapSnapshot();
      continue;
    }

    switch (msg.type) {
      case MsgType::EVENT:
        handleEvent(msg.ev);
        maybeHealCrashCounter();
        checkHeapGuard();
        checkAutoRestart();
        publishHeapSnapshot();
        break;

      case MsgType::RELOAD_FS:
        handleReloadFromFS((msg.flags & 0x01) != 0, /*is_auto=*/false, msg.slot);
        publishHeapSnapshot();
        break;

      case MsgType::MERGE:
        handleMerge(msg.slot);
        publishHeapSnapshot();
        break;

      case MsgType::SETTINGS:
        handleSettings(msg.slot);
        publishHeapSnapshot();
        break;

      case MsgType::STOP_VM:
        handleStopVM();
        publishHeapSnapshot();
        break;

      case MsgType::PAUSE_UPDATE:
        handlePauseForUpdate();
        publishHeapSnapshot();
        break;

      case MsgType::SET_AUTOSTART:
        handleSetAutostart((msg.flags & 0x01) != 0);
        break;

      case MsgType::VALIDATE_SYNTAX:
        handleValidateSyntax();
        break;

      case MsgType::CLEAR_SCRIPT:
        handleClearScript();
        publishHeapSnapshot();
        break;

      case MsgType::STOP: {
        // Unblock any pending HTTP syntax-check waiter before shutting down
        char* orphan_src = nullptr;
        bool  had_syntax = false;
        taskENTER_CRITICAL(&_stats_mux);
        if (_syntax_busy) {
          orphan_src           = _syntax_req.src_copy;
          _syntax_req.src_copy = nullptr;
          _syntax_ok           = false;
          snprintf(_syntax_err, sizeof(_syntax_err), "Engine stopping");
          _syntax_busy         = false;
          had_syntax           = true;
        }
        taskEXIT_CRITICAL(&_stats_mux);
#if Z2S_LUA_LEAN
        (void)orphan_src;  // the waiting caller's buffer, it frees it
#else
        if (orphan_src) heap_caps_free(orphan_src);
#endif
        if (had_syntax && _syntax_done_sem) xSemaphoreGive(_syntax_done_sem);

        Z2S_LuaBridge::instance().enqueueUnwatchAll();
        closeVM();
        publishHeapSnapshot();
        publishState(Z2S_LuaState::STOPPED);
        _worker_stopped = true;
        return;
      }
    } //msg.type
  }
}

void Z2S_LuaEngine::closeVM(bool keep_arena) {
  if (_lua) {
    lua_close(_lua);
    _lua = nullptr;
    Z2S_httpNewGeneration();   // results of this VM's z2s.http requests are dropped
    Z2S_luaLinkVmClosed();     // so are its gateway link messages and callbacks
    Z2S_luaTimersVmClosed();
    Z2S_luaTftVmClosed();      // the TFT keeps the pages but takes no more taps
#if !Z2S_LUA_LEAN
    Z2S_LuaStorage::close();   // writes what z2s.storage has not saved yet
    Z2S_LuaSettings::unbind();
#endif
  }
  for (uint8_t i = 0; i < _set_n; ++i) if (_set[i].state == RUNS) setState(i, IDLE);
  _ctx.heap       = nullptr;
  _ctx.used_bytes = 0;
  // Lean: the arena stays reserved after Stop/errors (a freed 40 KB hole gets
  // reused by other allocations and may not be available again). It is only
  // released when the script is deleted (handleClearScript).
  (void)keep_arena;
}

// S3: the arena is allocated once in begin() and kept.
// Lean: allocated by reserveEarly() or on the first load, kept until the
// script is deleted.
bool Z2S_LuaEngine::allocArena(bool check_heap) {
  if (_ctx.slab_ptr) return true;
#if Z2S_LUA_LEAN
  if (check_heap) {
    // after boot: only take the arena if the gateway keeps enough heap
    // (free after taking the arena must stay above the guard, plus a small
    // margin so the guard does not trip at once; the arena must fit in one block)
    const size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t largest  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    const size_t need     = _arena_bytes + _guard_min_free + 4 * 1024;
    if (free_now < need || largest < _arena_bytes + 1024) {
      char msg[128];
      snprintf(msg, sizeof(msg),
               "Not started: heap too low for the %u KB arena (free %u B, need %u; largest %u B)",
               static_cast<unsigned>(_arena_bytes / 1024),
               static_cast<unsigned>(free_now), static_cast<unsigned>(need),
               static_cast<unsigned>(largest));
      setErrorStatus(Z2S_LuaState::ERROR, msg);
      return false;
    }
  }
  // the size from the settings applies whenever a new arena is taken
  _ctx.slab_bytes       = _arena_bytes;
  _ctx.soft_limit_bytes = softLimitFor(_arena_bytes);
  _ctx.slab_ptr = heap_caps_aligned_alloc(8, _arena_bytes, Z2S_LUA_MALLOC_CAPS);
  if (_ctx.slab_ptr) s_lua_rtc_guard.reserved |= RTC_ARENA_HELD;
  if (!_ctx.slab_ptr) {
    char msg[96];
    snprintf(msg, sizeof(msg), "VM arena OOM (%u B, largest free %u B)",
             static_cast<unsigned>(_arena_bytes),
             static_cast<unsigned>(heap_caps_get_largest_free_block(
                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    setErrorStatus(Z2S_LuaState::ERROR, msg);
    return false;
  }
  return true;
#else
  return false;
#endif
}

void Z2S_LuaEngine::freeArena() {
#if Z2S_LUA_LEAN
  if (_lua) return;  // never under a live VM
  if (_ctx.slab_ptr) {
    heap_caps_free(_ctx.slab_ptr);
    _ctx.slab_ptr = nullptr;
  }
  s_lua_rtc_guard.reserved &= static_cast<uint8_t>(~RTC_ARENA_HELD);
#endif
}

bool Z2S_LuaEngine::resetVM(bool bare) {
  closeVM(/*keep_arena=*/true);
  Z2S_luaTftClearPages();      // the new script draws its own TFT pages
  Z2S_Solar::clearLuaOverride();

  if (!allocArena(/*check_heap=*/true)) {
    return false;
  }

  _ctx.used_bytes = 0;
  _ctx.peak_bytes = 0;
  _ctx.heap = multi_heap_register(_ctx.slab_ptr, _ctx.slab_bytes);
  if (!_ctx.heap) {
    setErrorStatus(Z2S_LuaState::ERROR, "multi_heap_register failed");
    return false;
  }

  _lua = lua_newstate(luaArenaAlloc, &_ctx, luaL_makeseed(nullptr));
  if (!_lua) {
    setErrorStatus(Z2S_LuaState::ERROR, "lua_newstate OOM");
    return false;
  }
  lua_gc(_lua, LUA_GCGEN);
  if (bare) return true;

  openSafeStdlib(_lua);
  Z2S_LuaBridge::registerBindings(_lua);

  // Load built-in Flash prelude (z2s.on / z2s.window / z2s.at)
  // Precompiled, stripped bytecode loaded in fixed mode ("B"): code and long
  // strings stay in flash. VM heap after the prelude ~13.6 KB instead of
  // ~18 KB, and no parser peak (~14 KB instead of ~30 KB).
  int st = luaL_loadbufferx(
      _lua, reinterpret_cast<const char*>(Z2S_LUA_PRELUDE_BC),
      sizeof(Z2S_LUA_PRELUDE_BC), "=z2s_prelude", "B");
#if !Z2S_LUA_LEAN     // no source on the C6: 7 KB of flash for a case the build checks
  if (st != LUA_OK) {
    // bytecode rejected (Lua build mismatch?): fall back to the source
    log_w("[LUA] prelude bytecode rejected (%s) - using source",
          lua_tostring(_lua, -1));
    lua_pop(_lua, 1);
    st = luaL_loadbufferx(
        _lua, Z2S_LUA_PRELUDE, sizeof(Z2S_LUA_PRELUDE) - 1, "@z2s_prelude", "t");
    if (st == LUA_OK) {
      // drop the prelude's debug info: ~4 KB less resident VM heap
      z2s_lua_strip_debug_top(_lua);
    }
  }
#endif
  if (st == LUA_OK) {
    st = lua_pcall(_lua, 0, 0, 0);
  }
  if (st != LUA_OK) {
    captureLuaError("prelude");
    closeVM();
    return false;
  }

  return true;
}

void Z2S_LuaEngine::flushStaleEvents() {
  WorkerMsg tmp{};
  size_t count = uxQueueMessagesWaiting(_msg_queue);
  for (size_t i = 0; i < count; ++i) {
    if (xQueueReceive(_msg_queue, &tmp, 0) != pdTRUE) break;
    if (tmp.type != MsgType::EVENT) {
      xQueueSendToBack(_msg_queue, &tmp, 0);
    }
  }
}

void Z2S_LuaEngine::handleStopVM() {
  Z2S_LuaBridge::instance().enqueueUnwatchAll();
  flushStaleEvents();
  _ctx.force_abort = false;
  closeVM();
  disarmAutoRestart();  // stopped by the user: stay stopped

  taskENTER_CRITICAL(&_stats_mux);
  _script_loaded_ms = 0;
  _last_error[0]    = '\0';
  if (_state != Z2S_LuaState::NO_SCRIPT && _state != Z2S_LuaState::SAFE_MODE) {
    _state = Z2S_LuaState::STOPPED;
  }
  taskEXIT_CRITICAL(&_stats_mux);

  static constexpr char kMsg[] =
      "[LUA] VM stopped (script kept on flash)\n";
  appendConsole(kMsg, sizeof(kMsg) - 1);
}

void Z2S_LuaEngine::handleSetAutostart(bool enabled) {
  writeAutostartPref(enabled);
  if (!enabled && _auto_armed) disarmAutoRestart("off (Autostart on Boot is off) - Reload to start");
  log_i("[LUA] Boot autostart %s (saved to NVS)",
        enabled ? "ENABLED" : "DISABLED");
}

void Z2S_LuaEngine::handleClearScript() {
  Z2S_LuaBridge::instance().enqueueUnwatchAll();
  flushStaleEvents();
  _ctx.force_abort = false;
  closeVM();
  Z2S_luaTftClearPages();
  freeArena();  // lean: no script left, give the arena back
  disarmAutoRestart();

  taskENTER_CRITICAL(&_stats_mux);
  _script_size      = 0;
  _script_loaded_ms = 0;
  _last_error[0]    = '\0';
  _state            = Z2S_LuaState::NO_SCRIPT;
  taskEXIT_CRITICAL(&_stats_mux);

  log_i("[LUA] Script cleared and VM stopped");
}

void Z2S_LuaEngine::handleReloadFromFS(bool is_boot, bool is_auto, uint8_t new_slot) {
  // 1. Disable old watches FIRST (FIFO precedes any z2s.watch() in new script)
  Z2S_LuaBridge::instance().enqueueUnwatchAll();
  flushStaleEvents();
  _ctx.force_abort = false;

  // 2. Check if any script exists before spinning up VM
  int8_t pri_exists = Z2S_fileExists(SCRIPT_FILE);
  int8_t bak_exists = Z2S_fileExists(SCRIPT_BAK_FILE);
  if (pri_exists == 0 && bak_exists == 0) {
    closeVM();
    taskENTER_CRITICAL(&_stats_mux);
    _script_size      = 0;
    _script_loaded_ms = 0;
    _last_error[0]    = '\0';
    _state            = Z2S_LuaState::NO_SCRIPT;
    taskEXIT_CRITICAL(&_stats_mux);
    log_i("[LUA] No saved script found on LittleFS");
    return;
  }

  // 3. Load script into the staging buffer
#if Z2S_LUA_LEAN
  // Lean: arena first (the largest block). The script text is only read when
  // it has to be compiled (scriptSource()), into a buffer of its size that is
  // freed after the parser, at the latest on return from here.
  struct ScriptBufGuard {
    Z2S_LuaEngine* e;
    ~ScriptBufGuard() { e->releaseScriptBuf(); }
  } script_buf_guard{this};

#if Z2S_LUA_LEAN
  if (!is_boot) {
    s_lua_rtc_guard.reserved &= static_cast<uint8_t>(~RTC_LOW_HEAP);  // manual/auto start: try again
    if (!is_auto) {
      // manual Reload/Save: the user is here - fresh auto-restart budget
      s_lua_rtc_guard.reserved &= static_cast<uint8_t>(~RTC_NO_AUTO);
      setAutoCount(0);
      _auto_window_ms = 0;
      disarmAutoRestart();
    }
  } else if (s_lua_rtc_guard.reserved & RTC_LOW_HEAP) {
    closeVM();
    freeArena();
    setErrorStatus(Z2S_LuaState::ERROR,
                   "Not started at boot: low heap or reset while Lua ran last time. "
                   "Reload to try again.");
    armAutoRestart();  // soft reboot after a guard trip: may start later
    return;
  }
#endif
  if (!(is_boot && !readAutostartPref()) && !allocArena(/*check_heap=*/true)) {
    return;
  }
#endif
  readSet();
  if (!identify(0) && _set_n == 1) {
    closeVM();
    taskENTER_CRITICAL(&_stats_mux);
    _script_size      = 0;
    _script_loaded_ms = 0;
    taskEXIT_CRITICAL(&_stats_mux);
    setErrorStatus(Z2S_LuaState::ERROR,
                   _src_oom ? "script buffer OOM"
                            : "failed to load script from LittleFS");
    return;
  }

  // Publish script size immediately so compile/watchdog errors show accurate byte count
  taskENTER_CRITICAL(&_stats_mux);
  _script_size = _src_len;
  taskEXIT_CRITICAL(&_stats_mux);

  // 4. Boot-time autostart guard: keep script on flash, leave VM stopped
  if (is_boot && !readAutostartPref()) {
    closeVM();
    taskENTER_CRITICAL(&_stats_mux);
    _autostart_enabled = false;
    _script_loaded_ms  = 0;
    _last_error[0]     = '\0';
    _state             = Z2S_LuaState::STOPPED;
    taskEXIT_CRITICAL(&_stats_mux);
    static constexpr char kMsg[] =
        "[LUA] Autostart OFF - VM kept stopped (click Reload from Flash to start)\n";
    appendConsole(kMsg, sizeof(kMsg) - 1);
    return;
  }

  // 5. Rebuild pristine VM and run the scripts
  const bool ok = startSet(new_slot);
  if (new_slot && !_ctx.force_abort) forgetFailed(new_slot);
  if (!ok) {
    Z2S_LuaBridge::instance().enqueueUnwatchAll();
    closeVM();
    return;
  }
}

/*****************************************************************************/
// Bytecode cache: the script compiled once is kept in LittleFS, so later
// starts load bytecode instead of running the parser. The parser keeps all
// constants in a hash table and grows its code arrays by doubling, so a
// script's load peak is several KB above what it needs once loaded (host
// sim: 1.2 KB script 23.0 -> 16.6 KB peak). Bytecode keeps debug info, so
// error messages still show line numbers.
//
// The cache is only used when the script's length and FNV-1a hash match and
// the firmware build is the same one that wrote it (bytecode depends on the
// exact Lua build); otherwise the script is compiled from source and the
// cache rewritten. The file has the usual CRC header and the CRC is checked
// before Lua sees a byte.
/*****************************************************************************/

namespace {

constexpr const char* kBytecodeCacheFile = "lua_script_v1.bc";  // of the first script
constexpr uint32_t    kBcMagic           = 0x42434C5AUL;  // "ZLCB"

struct BcHeader {
  uint32_t magic;
  uint32_t build_fnv;  // firmware build that produced the bytecode
  uint32_t src_fnv;
  uint32_t src_len;
};

uint32_t fnv1a(const void* data, size_t len, uint32_t h = 0x811C9DC5UL) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < len; ++i) {
    h ^= p[i];
    h *= 0x01000193UL;
  }
  return h;
}

uint32_t buildFnv() {
  static const char kBuild[] = LUA_RELEASE " " __DATE__ " " __TIME__;
  return fnv1a(kBuild, sizeof(kBuild) - 1);
}

BcHeader makeBcHeader(size_t src_len, uint32_t src_fnv) {
  BcHeader h;
  h.magic     = kBcMagic;
  h.build_fnv = buildFnv();
  h.src_fnv   = src_fnv;
  h.src_len   = static_cast<uint32_t>(src_len);
  return h;
}

struct HashCtx {
  uint32_t fnv;
  size_t   len;
};

bool hashConsumer(void* ctx, Z2S_FsReadFn read, void* rctx, size_t size) {
  HashCtx* c = static_cast<HashCtx*>(ctx);
  char     buf[128];
  size_t   n;
  c->fnv = fnv1a(nullptr, 0);
  c->len = 0;
  while ((n = read(rctx, buf, sizeof(buf))) > 0) {
    c->fnv  = fnv1a(buf, n, c->fnv);
    c->len += n;
  }
  return c->len == size;
}

// Static, not on the worker stack (one VM, used only by the worker task)
struct BcLoadCtx {
  lua_State*   L;
  BcHeader     want;
  bool         header_ok;
  int          status;
  Z2S_FsReadFn read;
  void*        rctx;
  char         buf[256];
};
BcLoadCtx s_bc_load;

const char* bcReader(lua_State* L, void* ud, size_t* size) {
  (void)L;
  BcLoadCtx* c = static_cast<BcLoadCtx*>(ud);
  *size = c->read(c->rctx, c->buf, sizeof(c->buf));
  return *size ? c->buf : nullptr;
}

bool bcConsumer(void* ctx, Z2S_FsReadFn read, void* rctx, size_t size) {
  BcLoadCtx* c = static_cast<BcLoadCtx*>(ctx);
  BcHeader   h;
  if (size <= sizeof(h) || read(rctx, &h, sizeof(h)) != sizeof(h) ||
      memcmp(&h, &c->want, sizeof(h)) != 0) {
    return false;  // stale cache: other script or other firmware build
  }
  c->header_ok = true;
  c->read      = read;
  c->rctx      = rctx;
  c->status    = lua_load(c->L, bcReader, c, "=z2s_cache", "b");
  return c->status == LUA_OK;
}

#if Z2S_LUA_LEAN
// true = the file holds the bytecode that ctx (BcHeader) describes
bool bcIsCurrent(void* ctx, Z2S_FsReadFn read, void* rctx, size_t size) {
  BcHeader h;
  return size > sizeof(h) && read(rctx, &h, sizeof(h)) == sizeof(h) &&
         memcmp(&h, ctx, sizeof(h)) == 0;
}
#endif

struct BcSaveCtx {
  const char* file;
  lua_State* L;
  BcHeader   hdr;
  bool       mem_fail;  // lua_dump ran out of Lua memory
};

struct BcDumpSink {
  Z2S_FsWriteFn write;
  void*         wctx;
};

int bcDumpWriter(lua_State* L, const void* p, size_t size, void* ud) {
  (void)L;
  BcDumpSink* s = static_cast<BcDumpSink*>(ud);
  return s->write(s->wctx, p, size) ? 0 : 1;
}

#if !Z2S_LUA_LEAN
// S3: the bytecode is put together in PSRAM and then saved like any other
// file. Streamed to flash, its header is written last, for which LittleFS
// copies the whole file once more, all of it with the file system locked:
// several seconds for a big script.
struct BcRamBuf {
  uint8_t* data = nullptr;
  size_t   len = 0, cap = 0;
  ~BcRamBuf() { heap_caps_free(data); }
};

bool bcRamWrite(void* wctx, const void* p, size_t n) {
  BcRamBuf* b = static_cast<BcRamBuf*>(wctx);
  if (n == 0) return true;
  if (b->len + n > b->cap) {
    const size_t cap = b->len + n + 64 * 1024;
    uint8_t* d = static_cast<uint8_t*>(heap_caps_realloc(b->data, cap, Z2S_LUA_MALLOC_CAPS));
    if (!d) return false;
    b->data = d;
    b->cap  = cap;
  }
  memcpy(b->data + b->len, p, n);
  b->len += n;
  return true;
}
#endif

struct BcDumpCall {
  BcDumpSink sink;
  int        status;  // lua_dump result (writer error)
};

// Runs inside lua_pcall: args (light userdata BcDumpCall*, function).
int bcDumpThunk(lua_State* L) {
  BcDumpCall* d = static_cast<BcDumpCall*>(lua_touserdata(L, 1));
  d->status = lua_dump(L, bcDumpWriter, &d->sink, 0 /* keep debug info */);
  return 0;
}

bool bcProducer(void* ctx, Z2S_FsWriteFn write, void* wctx) {
  BcSaveCtx* c = static_cast<BcSaveCtx*>(ctx);
  if (!write(wctx, &c->hdr, sizeof(c->hdr))) return false;
  // Lua 5.5 lua_dump allocates (a table of the strings already written), so
  // it can raise "not enough memory". Called bare, outside any pcall, that
  // error has no handler and Lua calls abort() (device: crash right after a
  // script edit, arena fragmented by the parser). Run it protected; the
  // error then only unwinds the thunk, not this C++ frame with the open file.
  BcDumpCall d = {{write, wctx}, 1};
  lua_State* L = c->L;
  if (!lua_checkstack(L, 3)) { c->mem_fail = true; return false; }
  lua_pushcfunction(L, bcDumpThunk);
  lua_pushlightuserdata(L, &d);
  lua_pushvalue(L, -3);  // the compiled script
  int st = lua_pcall(L, 2, 0, 0);
  if (st != LUA_OK) {
    c->mem_fail = (st == LUA_ERRMEM);
    log_w("[LUA] bytecode cache dump failed: %s",
          lua_isstring(L, -1) ? lua_tostring(L, -1) : "?");
    lua_pop(L, 1);
    return false;
  }
  return d.status == 0;
}

bool saveBytecode(BcSaveCtx& save) {
#if Z2S_LUA_LEAN
  return Z2S_saveFileWithCRCStream(save.file, bcProducer, &save);
#else
  BcRamBuf buf;
  return bcProducer(&save, bcRamWrite, &buf) &&
         Z2S_saveFileWithCRC(save.file, buf.data, buf.len);
#endif
}

}  // namespace

// Sets _src_len/_src_fnv for the stored script. Lean: hashed straight from
// flash, no buffer; only a missing or damaged file is read into RAM here,
// because that is what recovers the .bak copy.
bool Z2S_LuaEngine::identifyStoredScript() {
  _src_len = 0;
  _src_fnv = 0;
  _src_oom = false;
#if Z2S_LUA_LEAN && Z2S_LUA_BYTECODE_CACHE
  HashCtx h{0, 0};
  if (Z2S_loadFileWithCRCStream(SCRIPT_FILE, hashConsumer, &h) ==
          Z2S_FsLoadResult::OK &&
      h.len > 0 && h.len <= maxScriptBytes()) {
    _src_len = h.len;
    _src_fnv = h.fnv;
    return true;
  }
#endif
#if Z2S_LUA_LEAN
  return scriptSource() != nullptr;
#else
  if (!readStoredScript(_script_buf, maxScriptBytes() + 1, _src_len) ||
      _src_len == 0) {
    return false;
  }
  _src_fnv = fnv1a(_script_buf, _src_len);
  return true;
#endif
}

/*****************************************************************************/
// Global variables of a script
//
// Each script of a set has its own: its _ENV is a table of its own that falls
// back to the shared one (_G of the VM, with the libraries). Its _G is a proxy:
// _G.x reads the script's x, else the shared one; _G.x = v changes the script's
// x if it has one, else the shared one, which all scripts see.
/*****************************************************************************/

namespace {

// upvalue 1 of both: the script's own table
int ownIndex(lua_State* L) {                 // (proxy, key)
  lua_settop(L, 2);
  lua_pushvalue(L, 2);
  if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) return 1;
  lua_pushglobaltable(L);
  lua_pushvalue(L, 2);
  lua_gettable(L, -2);
  return 1;
}

int ownNewIndex(lua_State* L) {              // (proxy, key, value)
  lua_settop(L, 3);
  lua_pushvalue(L, 2);
  const bool own = lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL;
  lua_settop(L, 3);
  if (own) {
    lua_rawset(L, lua_upvalueindex(1));
  } else {
    lua_pushglobaltable(L);
    lua_insert(L, 2);
    lua_rawset(L, 2);
  }
  return 0;
}

int ownPairs(lua_State* L) {                 // pairs(_G): the script's own
  lua_getglobal(L, "next");
  lua_pushvalue(L, lua_upvalueindex(1));
  lua_pushnil(L);
  return 3;
}

int markThunk(lua_State* L) {
  lua_getglobal(L, "z2s");
  lua_getfield(L, -1, "_mark");
  lua_call(L, 0, 1);
  return 1;
}

#if !Z2S_LUA_LEAN
// rawget(_G, ...), rawset(_G, ...), next(_G): these don't see through the proxy
bool usesRawGlobals(const char* src) {
  static constexpr const char* FN[] = {"rawget", "rawset", "next"};
  for (const char* p = src; p && (p = strstr(p, "_G")); p += 2) {
    const char* q = p;
    while (q > src && (q[-1] == ' ' || q[-1] == '(')) q--;
    for (const char* f : FN) {
      const size_t n = strlen(f);
      if (static_cast<size_t>(q - src) >= n && q != p && memcmp(q - n, f, n) == 0) return true;
    }
  }
  return false;
}
#endif

struct StartCall {
  uint8_t idx;
  bool    own_env;
};

// (light userdata StartCall*, compiled script): gives it its variables, runs it
int startThunk(lua_State* L) {
  const StartCall* c = static_cast<const StartCall*>(lua_touserdata(L, 1));
  if (c->own_env) {
    lua_createtable(L, 0, 4);                // 3: the script's variables
    lua_createtable(L, 0, 2);
    lua_pushglobaltable(L);
    lua_setfield(L, -2, "__index");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, 3);

    lua_createtable(L, 0, 0);                // 4: its _G
    lua_createtable(L, 0, 4);
    static constexpr luaL_Reg META[] = {
      {"__index", ownIndex}, {"__newindex", ownNewIndex}, {"__pairs", ownPairs}, {nullptr, nullptr}
    };
    lua_pushvalue(L, 3);
    luaL_setfuncs(L, META, 1);
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, 4);
    lua_setfield(L, 3, "_G");

#if !Z2S_LUA_LEAN
    if (c->idx) {                            // z2s with its own storage, settings and TFT pages
      lua_createtable(L, 0, 10);
      Z2S_luaTftAddOwned(L, c->idx);
      Z2S_luaAddSettings(L, c->idx);
      Z2S_luaPushStorage(L, c->idx);
      lua_setfield(L, -2, "storage");
      lua_createtable(L, 0, 1);
      lua_getglobal(L, "z2s");
      lua_setfield(L, -2, "__index");
      lua_setmetatable(L, -2);
      lua_setfield(L, 3, "z2s");
    }
#endif

    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_envs_key) != LUA_TTABLE) {
      lua_pop(L, 1);
      lua_newtable(L);
      lua_pushvalue(L, -1);
      lua_rawsetp(L, LUA_REGISTRYINDEX, &s_envs_key);
    }
    lua_pushvalue(L, 3);
    lua_rawseti(L, -2, c->idx + 1);
    lua_settop(L, 3);
    lua_setupvalue(L, 2, 1);                 // _ENV
  }
  lua_settop(L, 2);
  lua_call(L, 0, 0);
  return 0;
}

}  // namespace

/*****************************************************************************/
// The scripts that run together (Merge & Run), often just one
/*****************************************************************************/

void Z2S_LuaEngine::setState(uint8_t i, uint8_t state) {
  taskENTER_CRITICAL(&_stats_mux);
  _set[i].state = state;
  taskEXIT_CRITICAL(&_stats_mux);
}

// Which scripts to run: the running one of the library and those merged with it
void Z2S_LuaEngine::readSet() {
  Script set[Z2S_LuaLib::SLOTS + 1] = {};
  Z2S_LuaLib::Running run = {};
  uint8_t slots[Z2S_LuaLib::SLOTS];
  if (Z2S_LuaLib::running(run)) set[0].slot = run.slot;
  const uint8_t merged = Z2S_LuaLib::merged(slots);
  for (uint8_t i = 0; i < merged; ++i) set[i + 1].slot = slots[i];
  taskENTER_CRITICAL(&_stats_mux);
  memcpy(_set, set, sizeof(_set));
  _set_n       = merged + 1;
  _set_note[0] = '\0';
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::clearSetNote() {
  taskENTER_CRITICAL(&_stats_mux);
  _set_note[0] = '\0';
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::scriptName(uint8_t i, char* out, size_t cap) {
  Z2S_LuaLib::Entry e;
  const bool known = i < _set_n && _set[i].slot && Z2S_LuaLib::entry(_set[i].slot, e) && e.used;
  snprintf(out, cap, "%s", known ? e.name : "z2s_main");
}

// Sets _idx, _src_len and _src_fnv. The text itself is read by scriptSource().
bool Z2S_LuaEngine::identify(uint8_t i) {
  releaseScriptBuf();
  _idx = i;
  if (i == 0) return identifyStoredScript();
  Z2S_LuaLib::Entry e;
  _src_len = 0;
  _src_oom = false;
  if (!Z2S_LuaLib::entry(_set[i].slot, e) || !e.used || e.damaged || e.len == 0) return false;
  _src_len = e.len;
  _src_fnv = e.fnv;
  return true;
}

// "<name>: why" for the list, and in the console
void Z2S_LuaEngine::noteFailure(uint8_t i) {
  if (_set_n < 2) return;
  char name[Z2S_LuaLib::NAME_CAP], msg[sizeof(_set_note) + 24];
  scriptName(i, name, sizeof(name));
  // "[init] Weather:12: why" names the script already
  const char* why = _last_error;
  if (*why == '[' && strstr(why, "] ")) why = strstr(why, "] ") + 2;
  const size_t n_name = strlen(name);
  const bool   named  = strncmp(why, name, n_name) == 0 && why[n_name] == ':';
  taskENTER_CRITICAL(&_stats_mux);
  snprintf(_set_note, sizeof(_set_note), "%s%s%s", named ? "" : name, named ? "" : ": ", why);
  taskEXIT_CRITICAL(&_stats_mux);
  const int n = snprintf(msg, sizeof(msg), "[LUA] not started: %s\n", _set_note);
  if (n > 0) appendConsole(msg, strlen(msg));
}

// "script_started": the first event of every (re)load, z2s.on(z2s.GATEWAY,
// "script_started", fn) or on_event() - the place to read z2s.status() and set
// things up. Delivered here directly, so it needs no watch and can't be missed.
// only = 1..n: to this script, whose z2s.on() handlers start at from_route.
void Z2S_LuaEngine::sendStarted(uint8_t only, int from_route) {
  Z2S_LuaEvent ev{};
  ev.channel    = GATEWAY_EVENTS_CHANNEL_NUMBER;
  ev.watch_slot = 0xFF;
  ev.event_id   = Z2S_SUPLA_EVENT_ON_LUA_SCRIPT_STARTED;
  _only_script  = only;
  _from_route   = from_route;
  handleEvent(ev);
  _only_script = 0;
  _from_route  = 0;
}

void Z2S_LuaEngine::publishRunning() {
  size_t bytes = 0;
  for (uint8_t i = 0; i < _set_n; ++i) if (_set[i].state == RUNS) bytes += _set[i].len;
  taskENTER_CRITICAL(&_stats_mux);
  _script_size      = bytes;
  _script_loaded_ms = millis() ? millis() : 1;
  _last_error[0]    = '\0';
  _state            = Z2S_LuaState::RUNNING;
  taskEXIT_CRITICAL(&_stats_mux);
  log_i("[LUA] %u script(s) loaded OK (%u bytes, VM heap=%u B)",
        static_cast<unsigned>(_set_n), static_cast<unsigned>(bytes),
        static_cast<unsigned>(_ctx.used_bytes));
}

// Starts all scripts of the set in a fresh VM. One that fails is left out. What
// it has registered until then can't be told apart, so the others start once more.
bool Z2S_LuaEngine::startSet(uint8_t new_slot) {
#if Z2S_LUA_LEAN
  _own_env = _set_n > 1;       // a single script saves the ~0.5 KB
  if (!prepareCaches()) return false;
#else
  // Others may be merged later. Alone, a script that handles _G itself as a
  // table gets the real one; a merge then starts it again.
  _own_env = _set_n > 1 || !usesRawGlobals(_script_buf);
  (void)new_slot;
#endif
  for (;;) {
    if (!resetVM()) return false;
    bool again = false;
    for (uint8_t i = 0; i < _set_n && !again; ++i) {
      if (_set[i].state == FAILED) continue;
      const Load r = loadScript(i);
      if (r == Load::OK) continue;
      if (_ctx.force_abort) return false;      // stopped: the next message says why
      noteFailure(i);
      setState(i, FAILED);
      if (_set_n == 1) return false;
      again = r == Load::FAILED;
    }
    uint8_t running = 0;
    for (uint8_t i = 0; i < _set_n; ++i) if (_set[i].state == RUNS) running++;
#if Z2S_LUA_LEAN
    // It fits, but the events of all scripts would run out of memory
    const uint8_t last = _set_n - 1;
    if (!again && new_slot && _set[last].slot == new_slot && _set[last].state == RUNS &&
        _ctx.used_bytes + MERGE_KEEP_FREE > _ctx.soft_limit_bytes) {
      char msg[80];
      snprintf(msg, sizeof(msg), "not enough Lua memory (%u of %u B used)",
               static_cast<unsigned>(_ctx.used_bytes),
               static_cast<unsigned>(_ctx.soft_limit_bytes));
      setErrorStatus(Z2S_LuaState::ERROR, msg);
      noteFailure(last);
      setState(last, FAILED);
      again = true;
    }
#endif
    if (!again) {
      if (!running) return false;
      break;
    }
    Z2S_LuaBridge::instance().enqueueUnwatchAll();
    for (uint8_t i = 0; i < _set_n; ++i) if (_set[i].state == RUNS) setState(i, IDLE);
  }
  publishRunning();
  sendStarted(0, 0);
  return true;
}

// Takes a script that could not be merged off the list again
void Z2S_LuaEngine::forgetFailed(uint8_t slot) {
  const uint8_t last = _set_n - 1;
  if (last == 0 || _set[last].slot != slot || _set[last].state != FAILED) return;
  Z2S_LuaLib::unmerge(slot);
  taskENTER_CRITICAL(&_stats_mux);
  _set_n = last;
  taskEXIT_CRITICAL(&_stats_mux);
}

// S3: a script joins the running ones
void Z2S_LuaEngine::handleMerge(uint8_t slot) {
#if Z2S_LUA_LEAN
  (void)slot;
#else
  uint32_t len, fnv;
  if (startedText(slot, len, fnv)) return;             // a reload was faster
  if (!Z2S_LuaLib::isMerged(slot)) return;             // and so was Unmerge
  if (!_lua || _state != Z2S_LuaState::RUNNING || !_own_env || _set[0].slot == 0 ||
      _set_n > Z2S_LuaLib::SLOTS) {
    handleReloadFromFS(/*is_boot=*/false, /*is_auto=*/false, slot);
    return;
  }
  const uint8_t i = _set_n;
  taskENTER_CRITICAL(&_stats_mux);
  _set[i]      = {slot, IDLE, 0, 0};
  _set_n       = i + 1;
  _set_note[0] = '\0';
  taskEXIT_CRITICAL(&_stats_mux);

  // where its handlers start in the list of z2s.on()
  int from = 1;
  lua_pushcfunction(_lua, markThunk);
  if (lua_pcall(_lua, 0, 1, 0) == LUA_OK) from = static_cast<int>(lua_tointeger(_lua, -1));
  lua_pop(_lua, 1);

  const Load r = loadScript(i);
  if (r == Load::OK) {
    publishRunning();
    sendStarted(i + 1, from);
    return;
  }
  if (_ctx.force_abort) return;                        // Stop or Reload is next
  noteFailure(i);
  setState(i, FAILED);
  forgetFailed(slot);
  if (r == Load::NOT_RUN) {
    publishRunning();                                  // nothing happened to the others
    return;
  }
  // It may have left handlers behind: start the others again
  char note[sizeof(_set_note)];
  memcpy(note, _set_note, sizeof(note));
  handleReloadFromFS(/*is_boot=*/false);
  taskENTER_CRITICAL(&_stats_mux);
  memcpy(_set_note, note, sizeof(_set_note));
  taskEXIT_CRITICAL(&_stats_mux);
#endif
}

void Z2S_LuaEngine::handleSettings(uint8_t slot) {
#if Z2S_LUA_LEAN
  (void)slot;
#else
  if (!_lua || _state != Z2S_LuaState::RUNNING || _ctx.force_abort) return;
  const int bank = Z2S_LuaSettings::bankOf(slot);
  if (bank < 0) return;                                // a start since then has read them
  uint8_t arg = static_cast<uint8_t>(bank);
  runProtected(Z2S_luaSettingsChanged, &arg, "settings");
#endif
}

#if Z2S_LUA_LEAN
// Compiles each script that has no up-to-date bytecode, alone in an empty VM,
// and writes its cache. The parser's temporary blocks would otherwise add to
// the memory of the running scripts and leave the arena in pieces (device:
// largest free block 2 KB of 14 KB free, "not enough memory" in the 2nd HTTP
// callback). If it fails, loadScript() compiles the text once more and reports it.
bool Z2S_LuaEngine::prepareCaches() {
#if Z2S_LUA_BYTECODE_CACHE
  for (uint8_t i = 0; i < _set_n; ++i) {
    if (!identify(i)) continue;
    char name[Z2S_LuaLib::NAME_CAP + 1];
    chunkName(i, name);
    BcHeader want = makeBcHeader(_src_len, fnv1a(name, strlen(name), _src_fnv));
    if (Z2S_loadFileWithCRCStream(cacheFile(i), bcIsCurrent, &want) == Z2S_FsLoadResult::OK) continue;
    if (!resetVM(/*bare=*/true)) return false;
    markExecEnter();
    compileScript(i, /*save=*/true);
    markExecExit();
    if (_ctx.force_abort) return false;
  }
  releaseScriptBuf();
#endif
  return true;
}
#endif

// Lua shows it in error messages: "Weather:12: ..."
void Z2S_LuaEngine::chunkName(uint8_t i, char (&out)[Z2S_LuaLib::NAME_CAP + 1]) {
  out[0] = '@';
  scriptName(i, out + 1, sizeof(out) - 1);
}

const char* Z2S_LuaEngine::cacheFile(uint8_t i) {
  if (i == 0) return kBytecodeCacheFile;
  static char name[sizeof(Z2S_LuaLib::CacheFile::name)];       // worker task only
  memcpy(name, Z2S_LuaLib::CacheFile(_set[i].slot).name, sizeof(name));
  return name;
}

// The text of script _idx, for the parser. It is read now if it isn't in RAM.
const char* Z2S_LuaEngine::scriptSource() {
  if (_idx) {
    Z2S_LuaLib::Text t;
    const Z2S_LuaLib::Res r = Z2S_LuaLib::load(_set[_idx].slot, t);
    _src_oom = r == Z2S_LuaLib::Res::NO_MEMORY;
    if (r != Z2S_LuaLib::Res::OK) return nullptr;
    _src_len = t.size();
    _src_fnv = fnv1a(t.c_str(), t.size());
    return t.release(_lib_block);
  }
#if Z2S_LUA_LEAN
  if (!_script_buf) {
    size_t len  = 0;
    _script_buf = readStoredScriptAlloc(len, &_src_oom);
    if (!_script_buf) return nullptr;
    _src_len = len;
    _src_fnv = fnv1a(_script_buf, len);
  }
#endif
  return _script_buf;
}

void Z2S_LuaEngine::releaseScriptBuf() {
  if (_lib_block) {
    heap_caps_free(_lib_block);
    _lib_block = nullptr;
  }
#if Z2S_LUA_LEAN
  if (_script_buf) {
    heap_caps_free(_script_buf);
    _script_buf = nullptr;
  }
#endif
}

// Leaves the compiled script _idx on the Lua stack and returns LUA_OK, or an
// error status with the message on the stack (like luaL_loadbufferx).
// save: writes the bytecode cache if the source had to be compiled.
int Z2S_LuaEngine::compileScript(uint8_t i, bool save) {
  char name[Z2S_LuaLib::NAME_CAP + 1];
  chunkName(i, name);
#if Z2S_LUA_BYTECODE_CACHE
  // the name is part of the bytecode: a renamed script is compiled again
  s_bc_load.L         = _lua;
  s_bc_load.want      = makeBcHeader(_src_len, fnv1a(name, strlen(name), _src_fnv));
  s_bc_load.header_ok = false;
  s_bc_load.status    = LUA_OK;
  Z2S_FsLoadResult fr = Z2S_loadFileWithCRCStream(
      cacheFile(i), bcConsumer, &s_bc_load);
  if (fr == Z2S_FsLoadResult::OK) {
    log_i("[LUA] script loaded from bytecode cache (VM heap=%u B)",
          static_cast<unsigned>(_ctx.used_bytes));
    return LUA_OK;
  }
  if (s_bc_load.header_ok && s_bc_load.status != LUA_OK) {
    // matching header but Lua refused the bytecode: drop it, use the source
    log_w("[LUA] bytecode cache rejected (%s) - compiling source",
          lua_tostring(_lua, -1));
    lua_pop(_lua, 1);
  }
#endif

  const char* src = scriptSource();
  if (!src) {
    lua_pushnil(_lua);  // no text: loadScript() reports it (_src_len = 0)
    _src_len = 0;
    return LUA_ERRMEM;
  }
  int status = luaL_loadbufferx(_lua, src, _src_len, name, "t");
  // Lean: the text isn't needed any more; give it back before the cache is
  // written, which may borrow gateway heap
  releaseScriptBuf();

#if Z2S_LUA_BYTECODE_CACHE
  // a merged script's cache may not take the last space of the file system
  if (i && save && Z2S_LuaLib::fsFree() < Z2S_LuaLib::FS_RESERVE / 2 + 3 * _src_len) save = false;
  if (status == LUA_OK && save) {
    BcSaveCtx ctx = {cacheFile(i), _lua,
                     makeBcHeader(_src_len, fnv1a(name, strlen(name), _src_fnv)), false};
    bool saved = saveBytecode(ctx);
#if Z2S_LUA_LEAN
    if (!saved && ctx.mem_fail) {
      // The parser left the arena fragmented and lua_dump wants one block
      // for its string table (24 B per string, rounded up to a power of
      // two: 6 KB for 200 strings, plus the old table while it grows).
      // Collect, then let the dump borrow what the arena can't give from
      // the gateway heap. This VM is replaced right after prepareCaches(),
      // so nothing borrowed outlives the save.
      lua_gc(_lua, LUA_GCCOLLECT);
      ctx.mem_fail      = false;
      _ctx.spill_peak   = 0;
      _ctx.spill_ok     = true;
      saved = saveBytecode(ctx);
      _ctx.spill_ok     = false;
      log_i("[LUA] bytecode cache retry %s (borrowed %u B from the gateway heap)",
            saved ? "OK" : "failed", static_cast<unsigned>(_ctx.spill_peak));
    }
#endif
    if (!saved) {
      // the script still runs, from its source
      log_w("[LUA] could not write bytecode cache%s - running from source",
            ctx.mem_fail ? " (low Lua memory)" : "");
    }
  }
#endif
  return status;
}

// Compiles and runs one script in the current VM
Z2S_LuaEngine::Load Z2S_LuaEngine::loadScript(uint8_t i) {
  if (!_lua) return Load::NOT_RUN;
  lua_settop(_lua, 0);
  int status = LUA_ERRMEM;
  if (identify(i)) {
    // The parser recurses on the C stack too - cover it with the crash guard.
    // Lean: prepareCaches() has written the cache, or could not
    markExecEnter();
    status = compileScript(i, /*save=*/!Z2S_LUA_LEAN);
    markExecExit();
  }
  releaseScriptBuf();
  if (status != LUA_OK) {
    if (_src_len == 0) {
      setErrorStatus(Z2S_LuaState::ERROR,
                     _src_oom ? "script buffer OOM"
                              : "failed to load script from LittleFS");
      lua_settop(_lua, 0);
    } else {
      captureLuaError("compile");
    }
    return Load::NOT_RUN;
  }
  taskENTER_CRITICAL(&_stats_mux);
  _set[i].len = _src_len;
  _set[i].fnv = _src_fnv;
  taskEXIT_CRITICAL(&_stats_mux);

#if !Z2S_LUA_LEAN
  // z2s.storage of this script. If another one was started meanwhile, its
  // reload is on the way: this one must not get the other one's values.
  {
    bool known = i > 0;
    if (i == 0) {
      Z2S_LuaLib::Running run;
      known = Z2S_LuaLib::running(run) && run.exists && run.slot == _set[0].slot &&
              run.len == _src_len && run.fnv == _src_fnv;
    }
    Z2S_LuaSettings::bind(i, known ? _set[i].slot : Z2S_LuaSettings::NO_SLOT);
    if (!known || !Z2S_LuaStorage::open(_set[i].slot, i)) {
      static constexpr char kMsg[] =
          "[LUA] z2s.storage: the stored values can't be read now, reload the script\n";
      appendConsole(kMsg, sizeof(kMsg) - 1);
    }
  }
#endif

  // 1. Execute user script top-level chunk
  StartCall call = {i, _own_env};
  lua_pushcfunction(_lua, startThunk);
  lua_insert(_lua, -2);
  lua_pushlightuserdata(_lua, &call);
  lua_insert(_lua, -2);
  armWatchdog(_lua, _ctx, INIT_MAX_INSTR, INIT_MAX_WALL_US);
  markExecEnter();
  status = lua_pcall(_lua, 2, 0, 0);
  markExecExit();
  lua_sethook(_lua, nullptr, 0, 0);
  bool first = true;
  for (uint8_t k = 0; k < i; ++k) first = first && _set[k].state != RUNS;
  noteLoad(first);

  if (status == LUA_OK) {
    // Watches that did not fit into the command queue during init: push them
    // now, outside the watchdog, giving loop() time to drain the queue.
    Z2S_LuaBridge::instance().flushPendingWatches(pdMS_TO_TICKS(50));

    // 2. Immediately sync any declared z2s.window() rules if clock is ready
    lua_pushcfunction(_lua, syncWindowsTrampoline);
    armWatchdog(_lua, _ctx, EVENT_MAX_INSTR, EVENT_MAX_WALL_US);
    markExecEnter();
    status = lua_pcall(_lua, 0, 0, 0);
    markExecExit();
    lua_sethook(_lua, nullptr, 0, 0);
  }

  if (status != LUA_OK) {
    if (_ctx.watchdog_tripped && !_ctx.force_abort) {
      taskENTER_CRITICAL(&_stats_mux);
      _watchdog_trips++;
      taskEXIT_CRITICAL(&_stats_mux);
    }
    captureLuaError("init");
#if !Z2S_LUA_LEAN
    Z2S_LuaStorage::close(i);
#endif
    return Load::FAILED;
  }

  // Drop the parser's garbage now: in generational mode it would otherwise
  // stay until the arena is full, and the first event that grows the Lua
  // stack (no emergency GC allowed there) fails with "not enough memory".
  collectIfHigh(/*force=*/true);
  setState(i, RUNS);
  return Load::OK;
}

// Lua's GC thresholds are relative to the live heap (it may let the heap grow
// to ~1.5-2x before a major collection) and know nothing about the fixed
// arena. Keep headroom: a full collect once the heap passes 70 % of the soft
// limit and at least 2 KB of garbage piled up since the last one. Costs a
// millisecond or two on a ~20 KB heap; with typical scripts it runs every
// few dozen events.
void Z2S_LuaEngine::collectIfHigh(bool force) {
  if (!_lua) return;
  const size_t high = (_ctx.soft_limit_bytes * 7) / 10;
  if (force ||
      (_ctx.used_bytes > high && _ctx.used_bytes > _gc_live_bytes + 2048)) {
    lua_gc(_lua, LUA_GCCOLLECT, 0);
    _gc_live_bytes = _ctx.used_bytes;
  }
}

void Z2S_LuaEngine::handleEvent(const Z2S_LuaEvent& ev) {
  // z2s.http result: taken here, outside Lua, so it is freed whatever
  // happens (script stopped, out of memory in the dispatch)
  Z2S_HttpResult* http = nullptr;
  if (ev.event_id == Z2S_SUPLA_EVENT_ON_HTTP_DONE &&
      ev.channel == GATEWAY_EVENTS_CHANNEL_NUMBER) {
    http = Z2S_httpTake(ev.watch_slot);
  }
  struct HttpGuard {
    Z2S_HttpResult*& r;
    ~HttpGuard() { Z2S_httpFreeResult(r); }
  } http_guard{http};

  // the same for a gateway link message or send result
  struct LinkGuard {
    Z2S_LuaLinkItem* item = nullptr;
    ~LinkGuard() { Z2S_luaLinkFree(item); }
  } link;
  if (ev.event_id == Z2S_SUPLA_EVENT_ON_LINK &&
      ev.channel == GATEWAY_EVENTS_CHANNEL_NUMBER) {
    link.item = Z2S_luaLinkTake(ev.watch_slot);
  }

  if (!_lua || _state != Z2S_LuaState::RUNNING || _ctx.force_abort) {
    return;
  }

  // Watches created at runtime (z2s.on inside a handler) may be pending
  Z2S_LuaBridge::instance().flushPendingWatches(0);

  DispatchArgs args{&ev, false, http, link.item,
                    _from_route, _only_script, _set_n};
  http = nullptr;   // owned by args now

  // name for the statistics: "tick1", "12 change", "TFT tap"
  char what[24];
  const bool own = ev.channel == GATEWAY_EVENTS_CHANNEL_NUMBER;
  const char* name = own && ev.event_id == Z2S_SUPLA_EVENT_ON_HTTP_DONE ? "z2s.http" :
                     own && ev.event_id == Z2S_SUPLA_EVENT_ON_LINK      ? "gateway link" :
                     own && ev.event_id == Z2S_SUPLA_EVENT_ON_TFT_TAP   ? "TFT touch" :
                     Z2S_LuaBridge::eventAlias(ev.event_id);
  if (own) snprintf(what, sizeof(what), "%s", name ? name : "event");
  else     snprintf(what, sizeof(what), "%d %s", static_cast<int>(ev.channel), name ? name : "event");

  const bool ok = runProtected(dispatchEventTrampoline, &args, what);
  http = args.http;   // set if the dispatch failed before taking it over

  if (ok && args.invoked) {
    taskENTER_CRITICAL(&_stats_mux);
    _events_processed++;
    taskEXIT_CRITICAL(&_stats_mux);
  }
}

void Z2S_LuaEngine::runTimer() {
  if (!_lua || _state != Z2S_LuaState::RUNNING || _ctx.force_abort) return;
  int ref;
  if (!Z2S_luaTimerTake(ref)) return;
  Z2S_LuaBridge::instance().flushPendingWatches(0);
  if (runProtected(Z2S_luaTimerCall, &ref, "z2s.after")) {
    taskENTER_CRITICAL(&_stats_mux);
    _events_processed++;
    taskEXIT_CRITICAL(&_stats_mux);
  }
}

void Z2S_LuaEngine::noteLoad(bool first) {
  const RunStats before = _runs;
  noteRun(nullptr, INIT_MAX_WALL_US);
  if (first) return;
  // the script that used the most; the events go on counting
  taskENTER_CRITICAL(&_stats_mux);
  const uint32_t instr = _runs.load_instr, ms = _runs.load_ms;
  _runs = before;
  if (instr > _runs.load_instr) _runs.load_instr = instr;
  if (ms > _runs.load_ms)       _runs.load_ms    = ms;
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::noteRun(const char* what, int64_t max_wall_us) {
  const uint32_t instr = _ctx.instr_executed;
  const uint32_t ms = static_cast<uint32_t>((esp_timer_get_time() - (_ctx.deadline_us - max_wall_us)) / 1000);
  taskENTER_CRITICAL(&_stats_mux);
  if (!what) {
    _runs = RunStats();          // a new script
    _runs.load_instr = instr;
    _runs.load_ms    = ms;
  } else {
    if (instr > _runs.max_instr) {
      _runs.max_instr = instr;
      strlcpy(_runs.max_instr_what, what, sizeof(_runs.max_instr_what));
    }
    if (ms > _runs.max_ms) {
      _runs.max_ms = ms;
      strlcpy(_runs.max_ms_what, what, sizeof(_runs.max_ms_what));
    }
  }
  taskEXIT_CRITICAL(&_stats_mux);
}

bool Z2S_LuaEngine::runProtected(lua_CFunction fn, void* arg, const char* what) {
  lua_pushcfunction(_lua, fn);
  lua_pushlightuserdata(_lua, arg);

  armWatchdog(_lua, _ctx, EVENT_MAX_INSTR, EVENT_MAX_WALL_US);
  markExecEnter();
  int status = lua_pcall(_lua, 1, 0, 0);
  markExecExit();
  lua_sethook(_lua, nullptr, 0, 0);
  noteRun(what, EVENT_MAX_WALL_US);

  // Watches a handler just added (z2s.on inside a callback) - push them now,
  // also when the handler failed afterwards, instead of waiting for the next
  // event or the 1 s idle tick
  Z2S_LuaBridge::instance().flushPendingWatches(0);

  collectIfHigh(/*force=*/false);

  if (status != LUA_OK) {
    if (_ctx.watchdog_tripped && !_ctx.force_abort) {
      taskENTER_CRITICAL(&_stats_mux);
      _watchdog_trips++;
      taskEXIT_CRITICAL(&_stats_mux);
    }
    captureLuaError("runtime");

    if (status == LUA_ERRMEM) {
      // say how full the arena was, to tell "script too big" from fragmentation
      size_t used_before = _ctx.used_bytes;
      lua_gc(_lua, LUA_GCCOLLECT, 0);
      _gc_live_bytes = _ctx.used_bytes;
      size_t largest = 0;
      if (_ctx.heap) {
        multi_heap_info_t info = {};
        multi_heap_get_info(_ctx.heap, &info);
        largest = info.largest_free_block;
      }
      taskENTER_CRITICAL(&_stats_mux);
      size_t l = strnlen(_last_error, sizeof(_last_error));
      snprintf(_last_error + l, sizeof(_last_error) - l,
               " (used %u B, live %u B, largest free %u B, refused %u B)",
               static_cast<unsigned>(used_before),
               static_cast<unsigned>(_gc_live_bytes),
               static_cast<unsigned>(largest),
               static_cast<unsigned>(_ctx.last_fail_bytes));
      taskEXIT_CRITICAL(&_stats_mux);
    }
    return false;
  }
  return true;
}

void Z2S_LuaEngine::captureLuaError(const char* stage) {
  const char* msg = lua_tostring(_lua, -1);
  char buf[128];
  snprintf(buf, sizeof(buf), "[%s] %s", stage, msg ? msg : "unknown");
  lua_pop(_lua, 1);

  log_e("[LUA] %s", buf);

  taskENTER_CRITICAL(&_stats_mux);
  memcpy(_last_error, buf, sizeof(_last_error));
  if (strcmp(stage, "compile") == 0 || strcmp(stage, "init") == 0 ||
      strcmp(stage, "prelude") == 0) {
    
    _state = Z2S_LuaState::ERROR;
  }
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::setErrorStatus(Z2S_LuaState st, const char* msg) {
  taskENTER_CRITICAL(&_stats_mux);
  _state = st;
  snprintf(_last_error, sizeof(_last_error), "%s", msg ? msg : "");
  taskEXIT_CRITICAL(&_stats_mux);
}

void Z2S_LuaEngine::publishState(Z2S_LuaState st) {
  taskENTER_CRITICAL(&_stats_mux);
  _state = st;
  taskEXIT_CRITICAL(&_stats_mux);
}

#else
typedef int z2s_lua_engine_disabled_stub_t;
#endif  // Z2S_ENABLE_LUA