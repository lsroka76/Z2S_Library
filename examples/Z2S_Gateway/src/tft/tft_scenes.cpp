// ============================================================================
// Z2S TFT - scenes: the file and the runner (tft_scenes.h). No LVGL, no Supla.
//
// Also builds on the host simulator (TFT_HOST_SIM).
// ============================================================================

#include "tft_scenes.h"

#if defined(USE_TFT_DISPLAY)

#include <math.h>
#include <string.h>
#include <atomic>
#include "tft_driver.h"
#include "tft_z2s_bridge.h"

#if defined(TFT_HOST_SIM)
  #include <stdlib.h>
  uint32_t tftSimMs();                             // sim_main.cpp
  #define SC_LOCK()   do {} while (0)
  #define SC_UNLOCK() do {} while (0)
  #define SC_ALLOC(n) calloc(1, (n))
  #define SC_FREE(p)  free(p)
  #define log_i(...)  do {} while (0)
  #define log_w(...)  do {} while (0)
  #define log_e(...)  do {} while (0)
  static uint32_t msNow() { return tftSimMs(); }
#else
  #include <Arduino.h>
  #include <esp_heap_caps.h>
  #include <freertos/FreeRTOS.h>
  #include <freertos/semphr.h>
  #include <z2s_little_fs.h>

  // A mutex, not a spinlock: the scenes are 7.6 KB of PSRAM. Created on first use.
  static SemaphoreHandle_t sceneMutex() {
    static StaticSemaphore_t buf;
    static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
    return m;
  }
  #define SC_LOCK()   xSemaphoreTake(sceneMutex(), portMAX_DELAY)
  #define SC_UNLOCK() xSemaphoreGive(sceneMutex())
  #define SC_ALLOC(n) heap_caps_calloc(1, (n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  #define SC_FREE(p)  heap_caps_free(p)
  static uint32_t msNow() { return millis(); }
#endif

static constexpr uint32_t GAP_MS    = 150;      // between two commands, for Zigbee
static constexpr uint32_t ANSWER_MS = 5000;     // after the last one

// SUPLA_HVAC_MODE_COOL (proto.h)
static constexpr uint8_t HVAC_COOL = 3;

// Everything that is only needed once scenes can run (PSRAM, kept)
struct Scenes {
  TftSceneFile file;                            // under the mutex, written by loopTask
  TftScene     work;                            // loopTask: the one that runs
  uint32_t     sent_ms[TFT_SCENE_ROWS];         // loopTask
};
static Scenes*                       s_sc = nullptr;
static TftSceneRun                   s_run;             // under the mutex, written by loopTask
static uint32_t                      s_last_ms = 0;     // loopTask: of the last command
static std::atomic<TftSceneFile*>    s_new_file{nullptr};   // whoever takes it out frees it
static std::atomic<TftScene*>        s_new_test{nullptr};
static std::atomic<uint8_t>          s_save{TFT_SCENE_SAVE_IDLE};

// ----------------------------------------------------------------------------
// What a channel can do in a scene
// ----------------------------------------------------------------------------
static constexpr uint8_t canDo(TftSceneAction a) { return static_cast<uint8_t>(1U << a); }
static_assert(TFT_SC_COUNT <= 8, "the actions are bits of one byte");

static uint8_t kindActions(uint8_t kind) {
  switch (kind) {
    case TFT_CK_RELAY:
    case TFT_CK_VALVE:      return canDo(TFT_SC_OFF) | canDo(TFT_SC_ON);
    case TFT_CK_DIMMER:     return canDo(TFT_SC_OFF) | canDo(TFT_SC_WHITE);
    case TFT_CK_RGB:        return canDo(TFT_SC_OFF) | canDo(TFT_SC_COLOR);
    case TFT_CK_DIMMER_RGB: return canDo(TFT_SC_OFF) | canDo(TFT_SC_WHITE) | canDo(TFT_SC_COLOR);
    case TFT_CK_SHUTTER:    return canDo(TFT_SC_LEVEL);
    case TFT_CK_HVAC:       return canDo(TFT_SC_OFF) | canDo(TFT_SC_ON) | canDo(TFT_SC_TEMP) | canDo(TFT_SC_SCHEDULE);
    default:                return 0;
  }
}

uint8_t tftSceneActions(const TftChSnap& s) {
  return s.readonly || s.gate ? 0 : kindActions(s.kind);
}

static uint8_t pct(float v) {
  return v <= 0 ? 0 : (v >= 100 ? 100 : static_cast<uint8_t>(lroundf(v)));
}

void tftSceneRowNow(const TftChSnap& s, TftSceneRow& r) {
  memset(&r, 0, sizeof(r));
  r.ch   = s.ch;
  r.kind = s.kind;
  r.cct  = 255;
  const auto lit = [&](TftSceneAction a, float level) {
    r.action = a;
    r.level  = pct(level) ? pct(level) : 1;
    if (a == TFT_SC_COLOR) r.rgb = s.rgb ? s.rgb : 0xFFFFFF;
    else                   r.cct = s.cct;
  };
  switch (s.kind) {
    case TFT_CK_RELAY:
    case TFT_CK_VALVE:
      r.action = s.on ? TFT_SC_ON : TFT_SC_OFF;
      break;
    case TFT_CK_DIMMER:
    case TFT_CK_RGB:
    case TFT_CK_DIMMER_RGB:
      if (s.kind == TFT_CK_DIMMER_RGB && s.has(1) && s.v[1] > 0) lit(TFT_SC_COLOR, s.v[1]);
      else if (s.has(0) && s.v[0] > 0) lit(s.kind == TFT_CK_RGB ? TFT_SC_COLOR : TFT_SC_WHITE, s.v[0]);
      else r.action = TFT_SC_OFF;
      break;
    case TFT_CK_SHUTTER:
      if (!s.has(0)) break;
      r.action = TFT_SC_LEVEL;
      r.level  = pct(s.v[0]);
      break;
    case TFT_CK_HVAC:
      if (!s.on)                r.action = TFT_SC_OFF;
      else if (s.hvac_schedule) r.action = TFT_SC_SCHEDULE;
      else if (s.hvac_mode == HVAC_COOL || !s.has(1)) r.action = TFT_SC_ON;
      else { r.action = TFT_SC_TEMP; r.temp = static_cast<int16_t>(lroundf(s.v[1] * 100)); }
      break;
    default: break;
  }
}

// ----------------------------------------------------------------------------
// The file
// ----------------------------------------------------------------------------
void tftSceneSanitize(TftScene& s) {
  tftTerminateUtf8(s.name, sizeof(s.name));
  if (s.icon >= TFT_SCENE_ICONS) s.icon = 0;
  if (s.color_id > 8) s.color_id = 0;
  if (s.count > TFT_SCENE_ROWS) s.count = TFT_SCENE_ROWS;
  uint8_t n = 0;
  for (uint8_t i = 0; i < s.count; ++i) {
    TftSceneRow r = s.rows[i];
    if (r.ch == TFT_CH_NONE || r.action == TFT_SC_NONE || r.action >= TFT_SC_COUNT ||
        !(kindActions(r.kind) & (1U << r.action))) continue;
    if (r.level > 100) r.level = 100;
    if (r.cct > 100) r.cct = 255;
    r.rgb &= 0xFFFFFF;
    s.rows[n++] = r;
  }
  s.count = n;
  memset(&s.rows[n], 0, (TFT_SCENE_ROWS - n) * sizeof(TftSceneRow));
}

bool tftScenesSanitize(TftSceneFile& f) {
  if (f.magic != TFT_SCENE_MAGIC || f.version != TFT_SCENE_VERSION) return false;
  for (TftScene& s : f.scenes) tftSceneSanitize(s);
  return true;
}

static void setEmpty(TftSceneFile& f) {
  memset(&f, 0, sizeof(f));
  f.magic   = TFT_SCENE_MAGIC;
  f.version = TFT_SCENE_VERSION;
}

#if defined(TFT_HOST_SIM)
static void readStored(TftSceneFile& f) { setEmpty(f); }
static bool writeStored(const TftSceneFile&) { return true; }
#else
static void readStored(TftSceneFile& f) {
  for (const char* name : {TFT_SCENE_FILE, TFT_SCENE_BAK_FILE}) {
    const Z2S_FsLoadResult res = Z2S_loadFileWithCRCEx(name, reinterpret_cast<uint8_t*>(&f), sizeof(f));
    if (res == Z2S_FsLoadResult::OK && tftScenesSanitize(f)) {
      if (name == TFT_SCENE_BAK_FILE) {
        log_w("TFT scenes recovered from %s", name);
        Z2S_saveFileWithCRC(TFT_SCENE_FILE, reinterpret_cast<const uint8_t*>(&f), sizeof(f));
      }
      return;
    }
    if (res != Z2S_FsLoadResult::NOT_FOUND)
      log_w("TFT scenes: %s unusable (%u)", name, static_cast<unsigned>(res));
  }
  setEmpty(f);
}

static bool writeStored(const TftSceneFile& f) {
  return Z2S_saveFileWithCRCAndBackup(TFT_SCENE_FILE, reinterpret_cast<const uint8_t*>(&f), sizeof(f),
                                      TFT_SCENE_BAK_FILE);
}
#endif

void tftScenesBegin() {
  Scenes* s = static_cast<Scenes*>(SC_ALLOC(sizeof(Scenes)));
  if (!s) {
    log_e("[TFT] no memory for scenes");
    return;
  }
  readStored(s->file);
  s_sc = s;
}

bool tftScenesCopyOut(TftSceneFile& out) {
  if (!s_sc) return false;
  SC_LOCK();
  memcpy(&out, &s_sc->file, sizeof(out));
  SC_UNLOCK();
  return true;
}

bool tftSceneInfo(uint8_t n, TftSceneInfo& out) {
  if (!s_sc || n < 1 || n > TFT_SCENES_MAX) return false;
  SC_LOCK();
  const TftScene& s = s_sc->file.scenes[n - 1];
  const bool ok = s.used();
  memcpy(out.name, s.name, sizeof(out.name));
  out.icon     = s.icon;
  out.color_id = s.color_id;
  out.flags    = s.flags;
  out.count    = s.count;
  SC_UNLOCK();
  return ok;
}

TftSceneSave tftScenesSaveState() { return static_cast<TftSceneSave>(s_save.load()); }

bool tftScenesSubmit(const TftSceneFile& f) {
  if (!s_sc) return false;
  TftSceneFile* fresh = static_cast<TftSceneFile*>(SC_ALLOC(sizeof(TftSceneFile)));
  if (!fresh) return false;
  memcpy(fresh, &f, sizeof(*fresh));
  if (!tftScenesSanitize(*fresh)) {
    SC_FREE(fresh);
    return false;
  }
  s_save.store(TFT_SCENE_SAVE_BUSY);
  SC_FREE(s_new_file.exchange(fresh, std::memory_order_acq_rel));
  return true;
}

bool tftScenesTest(const TftScene& s) {
  if (!s_sc) return false;
  TftScene* fresh = static_cast<TftScene*>(SC_ALLOC(sizeof(TftScene)));
  if (!fresh) return false;
  memcpy(fresh, &s, sizeof(*fresh));
  tftSceneSanitize(*fresh);
  SC_FREE(s_new_test.exchange(fresh, std::memory_order_acq_rel));
  return true;
}

// ----------------------------------------------------------------------------
// The runner
// ----------------------------------------------------------------------------
void tftScenesRead(TftSceneRun& out) {
  SC_LOCK();
  out = s_run;
  out.done_ms = msNow() - s_run.done_ms;
  SC_UNLOCK();
}

// s_sc->work holds the scene
static void startWork(uint8_t n) {
  SC_LOCK();
  const uint32_t seq = s_run.seq + 1;
  s_run = TftSceneRun();
  s_run.seq   = seq ? seq : 1;
  s_run.scene = n;
  s_run.state = TFT_SS_SENDING;
  s_run.total = s_sc->work.count;
  for (uint8_t i = 0; i < s_run.total; ++i) s_run.ch[i] = s_sc->work.rows[i].ch;
  SC_UNLOCK();
  s_last_ms = msNow() - GAP_MS;
  log_i("[TFT] scene %u started, %u channels", n, s_sc->work.count);
}

void tftScenesStart(uint8_t n) {
  if (!s_sc || n < 1 || n > TFT_SCENES_MAX || !s_sc->file.scenes[n - 1].used()) return;
  // a second tap while it runs doesn't start it again
  if (s_run.scene == n && (s_run.state == TFT_SS_SENDING || s_run.state == TFT_SS_WAITING)) return;
  s_sc->work = s_sc->file.scenes[n - 1];        // this task writes the file, no lock needed to read
  startWork(n);
}

static uint8_t sendRow(const TftSceneRow& r) {
  TftChSnap s;
  if (!tftBridgeReadChannel(r.ch, s)) return TFT_SR_SKIPPED;
  // a channel of another device without data has no kind yet
  if (!s.online) return TFT_SR_OFFLINE;
  if (s.kind != r.kind || !(tftSceneActions(s) & (1U << r.action))) return TFT_SR_SKIPPED;
  return tftBridgeSceneSend(r, s);
}

static void setResult(uint8_t i, uint8_t result) {
  SC_LOCK();
  s_run.result[i] = result;
  SC_UNLOCK();
}

static void runScene() {
  if (s_run.state != TFT_SS_SENDING && s_run.state != TFT_SS_WAITING) return;

  // one command per pass; a row without one costs no time
  while (s_run.sent < s_run.total) {
    if (msNow() - s_last_ms < GAP_MS) break;
    const uint8_t i = s_run.sent;
    s_sc->sent_ms[i] = msNow();
    const uint8_t result = sendRow(s_sc->work.rows[i]);
    SC_LOCK();
    s_run.result[i] = result;
    s_run.sent = i + 1;
    SC_UNLOCK();
    if (result == TFT_SR_WAIT || result == TFT_SR_OK) {
      tftMarkChannelDirty(s_run.ch[i]);
      s_last_ms = msNow();
      break;
    }
    log_w("[TFT] scene %u: channel %u %s", s_run.scene, s_run.ch[i],
          result == TFT_SR_OFFLINE ? "is offline" : "skipped");
  }

  bool waiting = false;
  const bool late = s_run.sent == s_run.total && msNow() - s_last_ms >= ANSWER_MS;
  for (uint8_t i = 0; i < s_run.sent; ++i) {
    if (s_run.result[i] != TFT_SR_WAIT) continue;
    if (tftBridgeSceneHeard(s_run.ch[i], s_sc->sent_ms[i])) setResult(i, TFT_SR_OK);
    else if (late) {
      setResult(i, TFT_SR_NO_ANSWER);
      log_w("[TFT] scene %u: no answer from channel %u", s_run.scene, s_run.ch[i]);
    }
    else waiting = true;
  }
  if (s_run.sent < s_run.total) return;

  SC_LOCK();
  s_run.state = waiting ? TFT_SS_WAITING : TFT_SS_DONE;
  s_run.failed = 0;
  s_run.done_ms = msNow();
  for (uint8_t i = 0; i < s_run.total; ++i) s_run.failed += s_run.result[i] > TFT_SR_OK;
  SC_UNLOCK();
}

void tftScenesLoop() {
  if (!s_sc) return;

  if (s_new_file.load(std::memory_order_relaxed)) {
    TftSceneFile* f = s_new_file.exchange(nullptr, std::memory_order_acquire);
    const bool ok = writeStored(*f);
    if (ok) {
      SC_LOCK();
      memcpy(&s_sc->file, f, sizeof(*f));
      SC_UNLOCK();
      tftRequestLayoutReload();                 // names and icons on the page that is shown
      log_i("[TFT] scenes stored");
    } else {
      log_e("[TFT] storing the scenes failed");
    }
    SC_FREE(f);
    // another one may have come meanwhile: that one reports
    uint8_t busy = TFT_SCENE_SAVE_BUSY;
    if (!s_new_file.load()) s_save.compare_exchange_strong(busy, ok ? TFT_SCENE_SAVE_IDLE : TFT_SCENE_SAVE_FAILED);
  }

  if (s_new_test.load(std::memory_order_relaxed)) {
    TftScene* t = s_new_test.exchange(nullptr, std::memory_order_acquire);
    s_sc->work = *t;
    SC_FREE(t);
    startWork(0);
  }

  runScene();
}

#endif  // USE_TFT_DISPLAY
