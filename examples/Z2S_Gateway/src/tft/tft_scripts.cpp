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
#include <memory>

#include <esp_heap_caps.h>

#include "../../z2s_lua_scripts.h"
#include "../../z2s_lua_settings.h"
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
    t.settings = e.tft;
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
// Settings of a script. s_form belongs to loopTask in LOAD and SAVE, else to the
// UI task.
// ---------------------------------------------------------------------------
enum FormState : uint8_t { FORM_IDLE = 0, FORM_LOAD, FORM_LOADED, FORM_SAVE, FORM_SAVED, FORM_FAILED };
static std::atomic<uint8_t> s_form_state{FORM_IDLE};
static LuaForm*             s_form = nullptr;        // PSRAM, kept once made

static bool formMine() {
  const uint8_t st = s_form_state.load(std::memory_order_acquire);
  if (st == FORM_LOAD || st == FORM_SAVE) return false;
  if (!s_form) s_form = static_cast<LuaForm*>(heap_caps_calloc(1, sizeof(LuaForm), MALLOC_CAP_SPIRAM));
  return s_form != nullptr;
}

bool tftSettingsAsk(uint8_t slot) {
  if (!formMine()) return false;
  s_form->slot = slot;
  s_form_state.store(FORM_LOAD, std::memory_order_release);
  return true;
}

bool tftSettingsTake(LuaForm& out) {
  if (s_form_state.load(std::memory_order_acquire) != FORM_LOADED) return false;
  out = *s_form;
  s_form_state.store(FORM_IDLE, std::memory_order_relaxed);
  return true;
}

bool tftSettingsPut(const LuaForm& form) {
  if (!formMine()) return false;
  *s_form = form;
  s_form_state.store(FORM_SAVE, std::memory_order_release);
  return true;
}

void tftSettingsCancel() { s_form_state.store(FORM_IDLE, std::memory_order_relaxed); }

TftFormSaved tftSettingsSaved() {
  const uint8_t st = s_form_state.load(std::memory_order_acquire);
  if (st != FORM_SAVED && st != FORM_FAILED) return TFT_FORM_WAIT;
  s_form_state.store(FORM_IDLE, std::memory_order_relaxed);
  return st == FORM_SAVED ? TFT_FORM_SAVED : TFT_FORM_FAILED;
}

using JsonBuf = std::unique_ptr<char, decltype(&heap_caps_free)>;
static JsonBuf jsonBuf() {
  return JsonBuf(static_cast<char*>(heap_caps_malloc(Z2S_LuaSettings::MAX_JSON + 1, MALLOC_CAP_SPIRAM)),
                 &heap_caps_free);
}

static void formLoad(LuaForm& f) {
  using Z2S_LuaSettings::Load;
  const uint8_t slot = f.slot;
  memset(&f, 0, sizeof(f));
  f.slot = slot;
  Z2S_LuaLib::Entry e;
  Z2S_LuaLib::Text  text;
  const Res r = !Z2S_LuaLib::entry(slot, e) ? Res::BUSY : !e.used ? Res::NOT_FOUND : Z2S_LuaLib::load(slot, text);
  if (r != Res::OK) { snprintf(f.err, sizeof(f.err), "%s", Z2S_LuaLib::resText(r)); return; }
  Z2S_luaFormParse(text.c_str(), f);
  f.len = e.len;
  f.fnv = e.fnv;
  memcpy(f.name, e.name, sizeof(e.name));
  JsonBuf json = jsonBuf();
  size_t  len;
  const Load l = json ? Z2S_LuaSettings::load(slot, json.get(), len) : Load::FAILED;
  if (l == Load::OK) Z2S_luaFormValues(f, json.get());
  // never the defaults in place of values that only can't be read now
  if (l == Load::FAILED) { f.count = 0; snprintf(f.err, sizeof(f.err), "%s", Z2S_LuaLib::resText(Res::BUSY)); }
}

// nullptr = saved
static const char* formStore(const LuaForm& f) {
  using Z2S_LuaSettings::Load;
  Z2S_LuaLib::Entry e;
  if (!Z2S_LuaLib::entry(f.slot, e)) return Z2S_LuaLib::resText(Res::BUSY);
  if (!e.used || e.len != f.len || e.fnv != f.fnv) return "Not saved: the script was changed, open its settings again";
  JsonBuf old = jsonBuf(), now = jsonBuf();
  if (!old || !now) return Z2S_LuaLib::resText(Res::NO_MEMORY);
  Z2S_LuaSettings::Lock lock;
  size_t len;
  const Load l = Z2S_LuaSettings::load(f.slot, old.get(), len);
  if (l == Load::FAILED) return Z2S_LuaLib::resText(Res::BUSY);
  len = Z2S_luaFormMerge(f, l == Load::OK ? old.get() : "", now.get(), Z2S_LuaSettings::MAX_JSON + 1);
  if (!len) return "Not saved: too many settings";
  return Z2S_LuaSettings::save(f.slot, now.get(), len) ? "Not saved: no room in the gateway's file system" : nullptr;
}

static const char* formSave(const LuaForm& f, bool& ok) {
  using Z2S_LuaScripts::Applied;
  const char* err = formStore(f);
  ok = !err;
  if (err) return err;
  switch (Z2S_LuaScripts::settingsSaved(f.slot)) {
    case Applied::NOT_RUNNING: return "Saved for the next start of the script";
    case Applied::LIVE:        return "Saved, the script uses it now";
    case Applied::RESTARTED:   return "Saved, the script starts again";
    default:                   return "Saved, but the script did not get it. Restart it.";
  }
}

// ---------------------------------------------------------------------------
// loopTask
// ---------------------------------------------------------------------------
void tftScriptsExecute(uint8_t action, uint8_t slot) {
  if (action == TFT_ACT_LUA_FORM) {
    if (s_form_state.load(std::memory_order_acquire) != FORM_LOAD) return;
    formLoad(*s_form);
    s_form_state.store(FORM_LOADED, std::memory_order_release);
    return;
  }
  if (action == TFT_ACT_LUA_FORM_SAVE) {
    if (s_form_state.load(std::memory_order_acquire) != FORM_SAVE) return;
    bool ok;
    s_message.store(formSave(*s_form, ok), std::memory_order_release);
    s_form_state.store(ok ? FORM_SAVED : FORM_FAILED, std::memory_order_release);
    return;
  }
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
bool tftSettingsAsk(uint8_t) { return false; }
bool tftSettingsTake(LuaForm&) { return false; }
bool tftSettingsPut(const LuaForm&) { return false; }
void tftSettingsCancel() {}
TftFormSaved tftSettingsSaved() { return TFT_FORM_WAIT; }

#endif  // Z2S_ENABLE_LUA
#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
