// ============================================================================
// Z2S TFT - the Lua script library on the display (tft_scripts.h)
// ============================================================================

#include "tft_scripts.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <Z2S_Lua_Config.h>
#include <string.h>

#if Z2S_ENABLE_LUA

#include <Arduino.h>
#include <Preferences.h>
#include <atomic>

#include "../../z2s_lua_scripts.h"
#include "tft_driver.h"

using Z2S_LuaLib::Res;

static_assert(TFT_SCRIPTS_MAX >= Z2S_LuaLib::SLOTS + 1, "every script has a row");
static_assert(sizeof(TftScript::name) >= Z2S_LuaLib::NAME_CAP, "names fit");

static constexpr const char* NVS_NS  = "z2s_tft";
static constexpr const char* NVS_KEY = "lua_main";

static std::atomic<uint32_t>    s_main{0};        // slot | minutes << 8
static std::atomic<uint32_t>    s_return_s{TftReturnTimer::NONE};
static std::atomic<const char*> s_message{nullptr};
static TftReturnTimer           s_timer;          // loopTask

// ---------------------------------------------------------------------------
// The main script
// ---------------------------------------------------------------------------
uint8_t  tftScriptsMain()      { return static_cast<uint8_t>(s_main.load()); }
uint16_t tftScriptsReturnMin() { return static_cast<uint16_t>(s_main.load() >> 8); }

bool tftScriptsSetMain(uint8_t slot, uint16_t minutes) {
  if (slot > Z2S_LuaLib::SLOTS || minutes > TFT_RETURN_MAX_MIN) return false;
  const uint32_t v = slot | (slot ? static_cast<uint32_t>(minutes) << 8 : 0);
  if (v == s_main.load()) return true;
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return false;
  const bool ok = prefs.putULong(NVS_KEY, v) == sizeof(uint32_t);
  prefs.end();
  if (ok) s_main.store(v);
  return ok;
}

void tftScriptsBegin() {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/true)) return;
  const uint32_t v = prefs.isKey(NVS_KEY) ? prefs.getULong(NVS_KEY, 0) : 0;
  prefs.end();
  if ((v & 0xFF) <= Z2S_LuaLib::SLOTS && (v >> 8) <= TFT_RETURN_MAX_MIN) s_main.store(v);
}

// ---------------------------------------------------------------------------
// UI task
// ---------------------------------------------------------------------------
bool tftScriptsRead(TftScripts& out) {
  static Z2S_LuaLib::Overview o;               // UI task only, too big for its stack
  if (!Z2S_LuaLib::overview(o)) return false;
  memset(&out, 0, sizeof(out));
  out.state    = static_cast<uint8_t>(Z2S_LuaScripts::engineState());
  out.return_s = s_return_s.load(std::memory_order_relaxed);
  const uint8_t main_slot = tftScriptsMain();
  const bool    runs      = out.state == static_cast<uint8_t>(Z2S_LuaState::RUNNING);

  if (o.run.exists && !o.run.slot) {
    TftScript& t = out.item[out.count++];
    strcpy(t.name, "(not in the library)");
    t.current = true;
    t.merged  = o.merged_n != 0;
    t.size    = o.run.len;
  }
  for (uint8_t i = 1; i <= Z2S_LuaLib::SLOTS; ++i) {
    const Z2S_LuaLib::Entry& e = o.slots[i - 1];
    if (!e.used) continue;
    TftScript& t  = out.item[out.count++];
    const bool in = memchr(o.merged, i, o.merged_n) != nullptr;
    t.slot    = i;
    t.current = in || (o.run.exists && o.run.slot == i);
    t.merged  = t.current && o.merged_n;
    t.damaged = e.damaged;
    t.main    = i == main_slot;
    t.size    = e.len;
    memcpy(t.name, e.name, sizeof(e.name));
    uint32_t len, fnv;
    t.failed = t.merged && runs && !Z2S_LuaEngine::instance().startedText(i, len, fnv);
  }
  return true;
}

const char* tftScriptsMessage() {
  return s_message.exchange(nullptr, std::memory_order_acquire);
}

// ---------------------------------------------------------------------------
// loopTask
// ---------------------------------------------------------------------------
void tftScriptsExecute(uint8_t action, uint8_t slot) {
  Res r;
  const char* done;
  switch (action) {
    case TFT_ACT_LUA_RUN:   r = Z2S_LuaScripts::run(slot);     done = "Script started";  break;
    case TFT_ACT_LUA_MERGE: r = Z2S_LuaScripts::merge(slot);   done = "Script added";    break;
    case TFT_ACT_LUA_STOP:  r = Z2S_LuaScripts::unmerge(slot); done = "Script stopped";  break;
    default: return;
  }
  if (r != Res::OK) log_w("[TFT] script %u: %s", slot, Z2S_LuaLib::resText(r));
  s_message.store(r == Res::OK ? done : Z2S_LuaLib::resText(r), std::memory_order_release);
}

void tftScriptsLoop() {
  static uint32_t last_ms = 0;
  const uint32_t now = millis();
  if (now - last_ms < 1000) return;
  last_ms = now;

  const uint8_t main_slot = tftScriptsMain();
  const uint16_t minutes  = tftScriptsReturnMin();
  bool     away = false;
  uint32_t sig  = 0;
  if (main_slot && minutes) {
    Z2S_LuaLib::Running run;
    Z2S_LuaLib::Entry   e;
    // a library that is busy: ask again in a second, the time goes on
    if (!Z2S_LuaLib::running(run) || !Z2S_LuaLib::entry(main_slot, e)) return;
    // not in safe mode, and not when someone stopped Lua
    const Z2S_LuaState st = Z2S_LuaScripts::engineState();
    away = run.exists && e.used && !e.damaged && run.slot != main_slot &&
           !Z2S_LuaLib::isMerged(main_slot) &&
           (st == Z2S_LuaState::RUNNING || st == Z2S_LuaState::ERROR);
    sig  = run.fnv ^ (static_cast<uint32_t>(run.slot) << 24) ^ run.len;
  }
  const uint32_t left = s_timer.step(now, tftLastTouchMs(), sig, minutes, away);
  s_return_s.store(left, std::memory_order_relaxed);
  if (left != 0) return;

  s_timer.again();
  const Res r = Z2S_LuaScripts::run(main_slot);
  if (r == Res::OK) log_i("[TFT] nobody at the display: back to the main script");
  else              log_w("[TFT] back to the main script: %s", Z2S_LuaLib::resText(r));
}

#else  // Lua not compiled in

bool tftScriptsRead(TftScripts& out) { memset(&out, 0, sizeof(out)); return true; }
const char* tftScriptsMessage() { return nullptr; }
void tftScriptsBegin() {}
void tftScriptsExecute(uint8_t, uint8_t) {}
void tftScriptsLoop() {}
uint8_t  tftScriptsMain() { return 0; }
uint16_t tftScriptsReturnMin() { return 0; }
bool     tftScriptsSetMain(uint8_t, uint16_t) { return false; }

#endif  // Z2S_ENABLE_LUA
#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
