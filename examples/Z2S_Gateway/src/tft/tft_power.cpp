// ============================================================================
// Z2S TFT - backlight state machine and night clock. UI task only.
//
//   ACTIVE --dim_timeout--> DIMMED --sleep_timeout--> SLEEP
//     ^                        |                        |
//     +------ any touch -------+-- touch (swallowed) ---+
//
// Fading down follows the quadratic gamma of tftDriverApplyBacklightPct();
// waking snaps straight back up. In SLEEP the night clock lives on
// lv_layer_sys() and changes once a minute (with a small drift against
// image retention); the main screen is not polled, so between minute ticks
// the panel receives no SPI traffic at all.
//
// The three levels come from the display settings (dimmed: another one between
// two hours), unless a script has set them (tftSetBrightness()).
//
// With a screensaver picture (saver_image) that picture wanders slowly over
// the black screen instead. The bigger it is, the slower: a step redraws all of
// it on core 1, where Lua runs too.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <atomic>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

enum PState : uint8_t { P_ACTIVE = 0, P_DIMMED, P_SLEEP };

PState             s_state = P_ACTIVE;
lv_display_t*      s_disp = nullptr;
TftDisplaySettings s_d{};
TftBrightness      s_lv{85, 15, 3};        // levels in use, see levelsUpdate()
std::atomic<uint32_t> s_script_lv{0xFFFFFF};  // set by a script: active | dimmed << 8 | clock << 16
uint32_t           s_script_seen = 0xFFFFFF;
uint8_t            s_lv_tick = 0;
uint32_t           s_last_activity = 0;
std::atomic<uint32_t> s_last_touch{0};
uint8_t            s_bl_cur = 0xFF;
uint8_t            s_bl_target = 85;
bool               s_swallow = false;      // a wake-up tap is held down
volatile bool      s_wake_pending = false; // set from the touch read callback

lv_obj_t* s_night       = nullptr;
lv_obj_t* s_n_box       = nullptr;
lv_obj_t* s_n_clock     = nullptr;
lv_obj_t* s_n_ampm      = nullptr;
lv_obj_t* s_n_date      = nullptr;
lv_obj_t* s_n_val[2]    = {};
int32_t   s_n_last_min  = -1;
uint8_t   s_n_drift     = 0;

// Screensaver picture
bool      s_saver       = false;       // instead of the night clock
lv_obj_t* s_s_img       = nullptr;     // nullptr = still loading
int32_t   s_s_x = 0, s_s_y = 0;
int32_t   s_s_dx = 1, s_s_dy = 1;      // direction, kept from one sleep to the next
uint32_t  s_s_step_at   = 0;

constexpr uint32_t SAVER_STEP_MS  = 100;     // 1 px, for a small picture
constexpr uint32_t SAVER_BYTES_MS = 200;     // at most so many bytes drawn per ms
constexpr uint32_t SAVER_FULL_MS  = 10000;   // no room to move: only a small drift
constexpr int32_t  SAVER_DRIFT    = 8;
constexpr uint32_t SAVER_HOP_MS   = 60000;   // animations off: a hop once a minute
constexpr int32_t  SAVER_HOP      = 40;

constexpr uint32_t NIGHT_CLOCK_COL = 0x5B6776;
constexpr uint32_t NIGHT_TEXT_COL  = 0x3C4652;

void applyBacklight(uint8_t pct) {
  if (pct == s_bl_cur) return;
  s_bl_cur = pct;
  tftDriverApplyBacklightPct(pct);
}

void buildNight() {
  s_night = lv_obj_create(lv_layer_sys());
  lv_obj_remove_style_all(s_night);
  lv_obj_set_size(s_night, SCR_W, SCR_H);
  lv_obj_set_style_bg_color(s_night, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(s_night, LV_OPA_COVER, 0);
  lv_obj_remove_flag(s_night, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(s_night, LV_OBJ_FLAG_CLICKABLE);

  s_n_box = lv_obj_create(s_night);
  lv_obj_remove_style_all(s_n_box);
  lv_obj_set_size(s_n_box, 360, 220);
  lv_obj_remove_flag(s_n_box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(s_n_box, LV_OBJ_FLAG_CLICKABLE);

  s_n_clock = mkLabel(s_n_box, &z2s_font_72, NIGHT_CLOCK_COL, "--:--");
  lv_obj_align(s_n_clock, LV_ALIGN_TOP_MID, 0, 10);
  s_n_ampm = mkLabel(s_n_box, &z2s_font_16, NIGHT_TEXT_COL, "");
  s_n_date = mkLabel(s_n_box, &z2s_font_22, NIGHT_TEXT_COL, "");
  lv_obj_align(s_n_date, LV_ALIGN_TOP_MID, 0, 100);
  for (uint8_t i = 0; i < 2; ++i) {
    s_n_val[i] = mkLabel(s_n_box, &z2s_font_22, NIGHT_TEXT_COL, "");
    lv_obj_align(s_n_val[i], LV_ALIGN_TOP_MID, 0, 140 + i * 32);
  }
  lv_obj_add_flag(s_night, LV_OBJ_FLAG_HIDDEN);
}

void nightUpdate(bool force) {
  // sys() is not refreshed while asleep: read the clock directly
  time_t now = time(nullptr);
  if (now < 1704067200) now = 0;   // not synced yet (before 2024-01-01)
  struct tm t{};
  if (now) localtime_r(&now, &t);
  const int32_t minute = now ? (t.tm_hour * 60 + t.tm_min) : -2;
  if (!force && minute == s_n_last_min) return;
  s_n_last_min = minute;

  // drift against image retention: 8 positions around the centre
  static const int8_t DX[8] = { 0, 12, 12, 0, -12, -12, 0, 6 };
  static const int8_t DY[8] = { 0, 0, 10, 10, 10, 0, -10, -6 };
  s_n_drift = (s_n_drift + 1) & 7;
  lv_obj_align(s_n_box, LV_ALIGN_CENTER, DX[s_n_drift], DY[s_n_drift]);

  char hhmm[12], ampm[4], date[32];
  fmtClock(hhmm, sizeof(hhmm), ampm, sizeof(ampm), now,
           (s_d.flags & TFT_DISP_FLAG_24H_CLOCK) != 0);
  setText(s_n_clock, hhmm);
  setText(s_n_ampm, ampm);
  lv_obj_align_to(s_n_ampm, s_n_clock, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, -12);
  fmtDate(date, sizeof(date), now);
  setText(s_n_date, date);

  for (uint8_t i = 0; i < 2; ++i) {
    char line[64] = "";
    const uint8_t ch = s_d.home_ch[i];
    TftChSnap s;
    if (ch != TFT_CH_NONE && tftBridgeReadChannel(ch, s) && s.kind != TFT_CK_NONE) {
      char name[24], v[24];
      if (!tftBridgeChannelName(ch, name, sizeof(name)) || !name[0]) {
        snprintf(name, sizeof(name), "#%u", ch);
      }
      fmtField(v, sizeof(v), s, TFT_FLD_DEFAULT, true);
      snprintf(line, sizeof(line), "%s  %s", name, v);
    }
    setText(s_n_val[i], line);
  }
}

// One axis: moves by n px and turns round at the ends. A picture (nearly) as
// big as the screen drifts a little over the edges.
void saverMove(int32_t& pos, int32_t& dir, int32_t size, int32_t screen, int32_t n) {
  int32_t lo = 0, hi = screen - size;
  if (hi < 2 * SAVER_DRIFT) {
    lo = hi / 2 - SAVER_DRIFT;
    hi = lo + 2 * SAVER_DRIFT;
  }
  pos += dir * n;
  if (pos >= hi) { pos = LV_MAX(2 * hi - pos, lo); dir = -1; }
  if (pos <= lo) { pos = LV_MIN(2 * lo - pos, hi); dir = 1; }
}

void saverStop() {
  if (s_s_img) lv_obj_delete(s_s_img);
  s_s_img = nullptr;
  s_saver = false;
}

void showClockOrBlack() {
  if ((s_d.flags & TFT_DISP_FLAG_NIGHT_CLOCK) && s_lv.clock > 0) {
    setHidden(s_night, false);
    setHidden(s_n_box, false);
    nightUpdate(true);
    s_bl_target = s_lv.clock;
  } else {
    // full blackout: black layer (nothing to burn in) and backlight off
    setHidden(s_night, false);
    setHidden(s_n_box, true);
    s_bl_target = 0;
  }
}

// 50 ms tick while asleep
void saverTick() {
  const uint32_t now = lv_tick_get();
  if (!s_s_img) {
    TftImagePtr img;
    const TftImageState st = tftImageGet(s_d.saver_image, img);
    if (st == TFT_IMG_LOADING) return;
    if (st == TFT_IMG_READY) s_s_img = pictureCreate(s_night, img, SCR_W, SCR_H);
    if (!s_s_img) {                      // deleted, damaged or no memory
      saverStop();
      showClockOrBlack();
      return;
    }
    // start anywhere: always the same place would burn in
    saverMove(s_s_x, s_s_dx, img->w, SCR_W, static_cast<int32_t>(now / 7 % SCR_W));
    saverMove(s_s_y, s_s_dy, img->h, SCR_H, static_cast<int32_t>(now / 11 % SCR_H));
    lv_obj_set_pos(s_s_img, s_s_x, s_s_y);
    s_s_step_at = now;
    return;
  }

  const int32_t w = lv_image_get_src_width(s_s_img), h = lv_image_get_src_height(s_s_img);
  int32_t  n    = 1;
  uint32_t wait = LV_MAX(SAVER_STEP_MS, static_cast<uint32_t>(w) * h * 2 / SAVER_BYTES_MS);
  if (SCR_W - w < 2 * SAVER_DRIFT && SCR_H - h < 2 * SAVER_DRIFT) {
    wait = SAVER_FULL_MS;
  } else if (s_d.flags & TFT_DISP_FLAG_NO_ANIM) {
    wait = SAVER_HOP_MS;
    n = SAVER_HOP;
  }
  if (now - s_s_step_at < wait) return;
  s_s_step_at = now;
  saverMove(s_s_x, s_s_dx, w, SCR_W, n);
  saverMove(s_s_y, s_s_dy, h, SCR_H, n);
  lv_obj_set_pos(s_s_img, s_s_x, s_s_y);
}

void enterSleep() {
  modalClose();
  s_state = P_SLEEP;
  TftImageInfo info;
  s_saver = s_lv.clock > 0 && tftImageInfo(s_d.saver_image, info);
  if (!s_saver) { showClockOrBlack(); return; }
  setHidden(s_n_box, true);
  setHidden(s_night, false);
  s_bl_target = s_lv.clock;
  saverTick();                           // asks for the picture
}

void wakeUp() {
  const bool was_asleep = (s_state == P_SLEEP);
  s_state = P_ACTIVE;
  s_last_activity = lv_tick_get();
  s_bl_target = s_lv.active;
  applyBacklight(s_bl_target);                 // snap up, no fade
  if (was_asleep) {
    saverStop();
    setHidden(s_night, true);
    setHidden(s_n_box, false);
    if (s_d.flags & TFT_DISP_FLAG_AUTO_HOME) goHome();
  }
}

// Dimmed level of the settings now. Without a clock there are no hours.
uint8_t settingsDimmed() {
  if (s_d.dim2_from == s_d.dim2_to) return s_d.idle_brightness;
  const time_t now = time(nullptr);        // local time, see nightUpdate()
  if (now < 1704067200) return s_d.idle_brightness;
  struct tm t{};
  localtime_r(&now, &t);
  return tftInQuarters(s_d.dim2_from, s_d.dim2_to, t.tm_hour * 60 + t.tm_min)
             ? s_d.dim2_brightness : s_d.idle_brightness;
}

void levelsUpdate() {
  s_script_seen = s_script_lv.load(std::memory_order_acquire);
  s_lv_tick = 0;
  const TftBrightness b = tftGetBrightness();
  s_lv.active = b.active != TFT_BL_SETTING ? b.active : s_d.active_brightness;
  s_lv.dimmed = b.dimmed != TFT_BL_SETTING ? b.dimmed : settingsDimmed();
  s_lv.clock  = b.clock  != TFT_BL_SETTING ? b.clock  : s_d.night_brightness;
}

// A script or the hour changed a level: the state stays, only the light follows
void levelsTick() {
  if (s_script_lv.load(std::memory_order_acquire) == s_script_seen && ++s_lv_tick < 20) return;
  const uint8_t clock_was = s_lv.clock;
  levelsUpdate();
  switch (s_state) {
    case P_ACTIVE: s_bl_target = s_lv.active; break;
    case P_DIMMED: s_bl_target = s_lv.dimmed; break;
    case P_SLEEP:
      if ((clock_was > 0) != (s_lv.clock > 0)) {   // from or to a black screen
        saverStop();
        enterSleep();
      } else if (s_bl_target) {
        s_bl_target = s_lv.clock;
      }
      break;
  }
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
void powerInit(lv_display_t* disp) {
  s_disp = disp;
  s_last_activity = lv_tick_get();
  buildNight();
}

void powerApplySettings() {
  tftConfigCopyDisplayOut(s_d);
  levelsUpdate();
  switch (s_state) {
    case P_ACTIVE: s_bl_target = s_lv.active; break;
    case P_DIMMED: s_bl_target = s_lv.dimmed; break;
    case P_SLEEP:  wakeUp();                  break;
  }
  if (s_bl_cur == 0xFF) applyBacklight(s_bl_target);
}

void powerNoteActivity() {
  s_last_activity = lv_tick_get();
}

bool powerIsAsleep() {
  return s_state == P_SLEEP;
}

bool powerIsActive() {
  return s_state == P_ACTIVE;
}

void powerWake() {
  if (s_state != P_ACTIVE) wakeUp();
  s_last_activity = lv_tick_get();
}

// Called from the LVGL touch read callback (UI task): no object changes here
bool powerFilterTouch(bool raw_pressed) {
  if (!raw_pressed) {
    s_swallow = false;
    return false;
  }
  s_last_activity = lv_tick_get();
  s_last_touch.store(s_last_activity, std::memory_order_relaxed);
  if (s_state == P_SLEEP) {
    s_wake_pending = true;
    tftDriverApplyBacklightPct(s_lv.active);   // instant feedback
    s_bl_cur = s_lv.active;
    // tapping a dark screen must not switch something blindly
    s_swallow = !(s_d.flags & TFT_DISP_FLAG_WAKE_TAP_PASS);
  } else if (s_state == P_DIMMED) {
    s_wake_pending = true;     // dimmed: wake and let the tap act (1-tap control)
  }
  return !s_swallow;
}

void powerTick50ms() {
  if (s_wake_pending) {
    s_wake_pending = false;
    wakeUp();
  }
  levelsTick();

  const uint32_t idle_ms = lv_tick_get() - s_last_activity;
  const uint32_t dim_ms   = static_cast<uint32_t>(s_d.dim_timeout_s) * 1000U;
  const uint32_t sleep_ms = static_cast<uint32_t>(s_d.sleep_timeout_s) * 1000U;

  switch (s_state) {
    case P_ACTIVE:
      if (sleep_ms && idle_ms >= sleep_ms) {
        enterSleep();
      } else if (dim_ms && idle_ms >= dim_ms) {
        s_state = P_DIMMED;
        s_bl_target = s_lv.dimmed;
      }
      break;
    case P_DIMMED:
      if (sleep_ms && idle_ms >= sleep_ms) enterSleep();
      break;
    case P_SLEEP:
      if (s_saver) saverTick();
      else if (!lv_obj_has_flag(s_n_box, LV_OBJ_FLAG_HIDDEN)) nightUpdate(false);
      break;
  }

  // smooth fade down (about 0.6 s), instant up
  if (s_bl_cur != s_bl_target) {
    if (s_bl_cur == 0xFF || s_bl_target > s_bl_cur) {
      applyBacklight(s_bl_target);
    } else {
      uint8_t step = static_cast<uint8_t>((s_bl_cur - s_bl_target) / 4U);
      if (step < 1) step = 1;
      applyBacklight(static_cast<uint8_t>(s_bl_cur - step));
    }
  }
}

}  // namespace tftui

void tftSetBrightness(const TftBrightness& b) {
  tftui::s_script_lv.store(b.active | static_cast<uint32_t>(b.dimmed) << 8 |
                           static_cast<uint32_t>(b.clock) << 16, std::memory_order_release);
}
TftBrightness tftGetBrightness() {
  const uint32_t v = tftui::s_script_lv.load(std::memory_order_acquire);
  return {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16)};
}
uint32_t tftLastTouchMs() { return tftui::s_last_touch.load(std::memory_order_relaxed); }

#endif  // USE_TFT_DISPLAY
