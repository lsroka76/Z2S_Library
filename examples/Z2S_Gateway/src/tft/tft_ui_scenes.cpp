// ============================================================================
// Z2S TFT - buttons that start a scene (tft_scenes.h): the panel page with six
// of them, and what the scene tile of the other pages (tft_ui_pages.cpp) needs.
// UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <initializer_list>
#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

// TftScene::icon 1..30. The numbers are in the file: add new ones at the end
// only, here and in SI of the web editor (tools/gen_scene_icons.py).
const char* const SCENE_ICONS[TFT_SCENE_ICONS] = {
  "",
  "\xEF\x80\x85",        //  1 star
  "\xEF\x80\x88",        //  2 film
  "\xEF\x89\xAC",        //  3 tv
  "\xEF\x80\x81",        //  4 music
  "\xEF\x8B\xA7",        //  5 utensils
  "\xEF\x83\xB4",        //  6 coffee
  "\xEF\x86\x86",        //  7 moon
  "\xEF\x88\xB6",        //  8 bed
  "\xEF\x86\x85",        //  9 sun
  "\xEF\x80\x95",        // 10 home
  TFT_SYMBOL_WALK,       // 11 walking
  "\xEF\x86\xB9",        // 12 car
  TFT_SYMBOL_DOOR_CLOSED,// 13 door
  "\xEF\x80\xA3",        // 14 lock
  TFT_SYMBOL_BULB,       // 15 bulb
  "\xEE\x84\x8A",        // 16 lamp
  LV_SYMBOL_POWER,       // 17 power
  "\xEF\x94\x9A",        // 18 broom
  "\xEF\x8B\x8D",        // 19 bath
  "\xEF\x92\xB8",        // 20 couch
  "\xEF\x83\x80",        // 21 users
  "\xEF\x80\xAD",        // 22 book
  "\xEF\x80\x84",        // 23 heart
  TFT_SYMBOL_FIRE,       // 24 fire
  TFT_SYMBOL_SNOW,       // 25 snowflake
  "\xEE\x84\x84",        // 26 blind
  "\xEE\x84\x85",        // 27 blind, open
  "\xEF\x81\xB2",        // 28 plane
  "\xEF\x81\xAB",        // 29 gift
  LV_SYMBOL_BELL,        // 30 bell
};

constexpr uint32_t SHOW_OK_MS     = 8000;      // "Done" stays so long
constexpr uint32_t SHOW_FAILED_MS = 60000;

void channelName(uint8_t ch, char* buf, size_t n) {
  if (!tftBridgeChannelName(ch, buf, n)) snprintf(buf, n, "Channel %u", ch);
}

const char* reason(uint8_t result) {
  switch (result) {
    case TFT_SR_OFFLINE:   return "offline";
    case TFT_SR_NO_ANSWER: return "no answer";
    default:               return "skipped";
  }
}

// The last run, when it was this scene and there is still something to show
bool lastRun(uint8_t n, TftSceneRun& r) {
  tftScenesRead(r);
  if (r.state == TFT_SS_IDLE || r.scene != n) return false;
  return r.state != TFT_SS_DONE || r.done_ms < (r.failed ? SHOW_FAILED_MS : SHOW_OK_MS);
}

struct Button {
  uint8_t   scene = 0;
  lv_obj_t* card  = nullptr;
  lv_obj_t* line1 = nullptr;
  lv_obj_t* line2 = nullptr;
  lv_obj_t* bar   = nullptr;
  uint32_t  armed_until = 0;
  uint32_t  accent = COL_ACCENT;
};
Button s_b[TFT_MAX_SLOTS];            // goes with its page

bool armed(const Button& b) {
  return b.armed_until && static_cast<int32_t>(b.armed_until - lv_tick_get()) > 0;
}

void refresh(Button& b) {
  if (!b.card) return;
  SceneLook k;
  sceneLook(b.scene, armed(b), k);
  setText(b.line1, k.line1);
  setText(b.line2, k.line2);
  setTextColor(b.line1, k.color);
  setHidden(b.bar, k.percent > 100);
  if (k.percent <= 100) lv_bar_set_value(b.bar, k.percent, LV_ANIM_OFF);
  const uint32_t edge = k.state == SCENE_IDLE ? COL_BORDER : (k.state == SCENE_RUNS ? b.accent : k.color);
  const lv_color_t c = lv_color_hex(edge);
  if (!lv_color_eq(lv_obj_get_style_border_color(b.card, LV_PART_MAIN), c)) {
    lv_obj_set_style_border_color(b.card, c, 0);
    lv_obj_set_style_border_width(b.card, k.state == SCENE_IDLE ? 1 : 2, 0);
  }
}

void buttonCb(lv_event_t* e) {
  Button& b = s_b[reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))];
  if (!b.card) return;
  if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) { sceneReport(b.scene); return; }
  sceneTap(b.scene, false, b.armed_until);
  refresh(b);
}

lv_obj_t* centred(lv_obj_t* card, int32_t y, int32_t w, const lv_font_t* f, uint32_t color, const char* text) {
  lv_obj_t* l = mkLabel(card, f, color, text);
  setOneLine(l, w - 12);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(l, 5, y);
  return l;
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
const char* sceneIcon(uint8_t icon) { return icon < TFT_SCENE_ICONS ? SCENE_ICONS[icon] : ""; }

void sceneLook(uint8_t n, bool is_armed, SceneLook& k) {
  k = SceneLook();
  TftSceneInfo info;
  if (!tftSceneInfo(n, info)) {
    k.missing = true;
    snprintf(k.line1, sizeof(k.line1), "scene deleted");
    k.color = COL_DIM;
    return;
  }
  TftSceneRun r;
  if (is_armed) {
    k.state = SCENE_ARMED;
    k.color = COL_WARN;
    snprintf(k.line1, sizeof(k.line1), "Tap again");
    snprintf(k.line2, sizeof(k.line2), "to start it");
  } else if (!lastRun(n, r)) {
    k.color = COL_MUTED;
    snprintf(k.line1, sizeof(k.line1), info.count == 1 ? "%u channel" : "%u channels", info.count);
  } else if (r.state != TFT_SS_DONE) {
    k.state = SCENE_RUNS;
    k.color = COL_TEXT;
    k.percent = r.total ? static_cast<uint8_t>(r.sent * 100U / r.total) : 100;
    snprintf(k.line1, sizeof(k.line1), "%u/%u", r.sent, r.total);
    if (r.state == TFT_SS_WAITING) {              // all sent: no bar any more
      k.percent = 255;
      snprintf(k.line2, sizeof(k.line2), "waiting...");
    }
  } else if (!r.failed) {
    k.state = SCENE_OK;
    k.color = COL_ON;
    snprintf(k.line1, sizeof(k.line1), "Done");
  } else {
    k.state = SCENE_FAILED;
    k.failed = r.failed;
    k.color = COL_WARN;
    for (uint8_t i = 0; i < r.total; ++i) {
      if (r.result[i] <= TFT_SR_OK) continue;
      channelName(r.ch[i], k.line1, sizeof(k.line1));
      if (r.failed > 1) snprintf(k.line2, sizeof(k.line2), "%s, +%u more", reason(r.result[i]), r.failed - 1);
      else              snprintf(k.line2, sizeof(k.line2), "%s", reason(r.result[i]));
      break;
    }
  }
}

void sceneTap(uint8_t n, bool ask, uint32_t& armed_until) {
  TftSceneInfo info;
  if (!tftSceneInfo(n, info)) return;
  if (!info.count) { toast("This scene has no channels yet"); return; }
  const uint32_t now = lv_tick_get();
  if ((ask || (info.flags & TFT_SCENE_FLAG_ASK)) &&
      !(armed_until && static_cast<int32_t>(armed_until - now) > 0)) {
    armed_until = (now + 4000) ? now + 4000 : 1;
    return;
  }
  armed_until = 0;
  sendCmd(TFT_CH_NONE, TFT_ACT_SCENE, n);
}

void sceneReport(uint8_t n) {
  TftSceneRun r;
  if (!lastRun(n, r) || r.state != TFT_SS_DONE || !r.failed) return;
  char msg[240];
  size_t at = 0;
  uint8_t left = r.failed;
  for (uint8_t i = 0; i < r.total && left; ++i) {
    if (r.result[i] <= TFT_SR_OK) continue;
    char name[TFT_NAME_LEN];
    channelName(r.ch[i], name, sizeof(name));
    if (at + strlen(name) + 40 > sizeof(msg)) break;
    at += snprintf(msg + at, sizeof(msg) - at, "%s%s: %s", at ? "\n" : "", name, reason(r.result[i]));
    --left;
  }
  if (left) snprintf(msg + at, sizeof(msg) - at, "\n+%u more", left);
  toast(msg, 8000);
}

void scenesBuild(lv_obj_t* parent, const TftPageConfig& pg) {
  bool any = false;
  for (uint8_t i = 0; i < TFT_MAX_SLOTS; ++i) {
    s_b[i] = Button();
    any = any || pg.slots[i].param;
  }
  if (!any) {
    lv_obj_t* l = mkLabel(parent, &z2s_font_16, COL_MUTED, "Choose scenes for this page\nin the /tft editor");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return;
  }
  constexpr int32_t W = 149, H = 110;
  for (uint8_t i = 0; i < TFT_MAX_SLOTS; ++i) {
    const int32_t x = 7 + (i % 3) * (W + 8), y = 8 + (i / 3) * (H + 8);
    Button& b = s_b[i];
    b.scene = pg.slots[i].param;
    TftSceneInfo info;
    const bool found = tftSceneInfo(b.scene, info);
    lv_obj_t* card = mkPanel(parent, x, y, W, H, b.scene ? COL_PANEL : COL_BG);
    if (!b.scene) {                             // an empty place keeps the grid's shape
      lv_obj_set_style_border_color(card, lv_color_hex(0x1A222C), 0);
      continue;
    }
    b.card = card;
    b.accent = accentColor(found ? info.color_id : 0, COL_ACCENT);
    char name[TFT_SCENE_NAME_LEN + 8];
    if (found && info.name[0]) snprintf(name, sizeof(name), "%s", info.name);
    else                       snprintf(name, sizeof(name), "Scene %u", b.scene);
    centred(card, 8, W, &z2s_font_28, found ? b.accent : COL_DIM, found ? sceneIcon(info.icon) : "");
    centred(card, 45, W, &z2s_font_16, found ? COL_TEXT : COL_DIM, name);
    b.line1 = centred(card, 66, W, &z2s_font_14, COL_MUTED, "");
    b.line2 = centred(card, 83, W, &z2s_font_14, COL_MUTED, "");
    b.bar = lv_bar_create(card);
    lv_obj_set_size(b.bar, W - 24, 5);
    lv_obj_align(b.bar, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_set_style_bg_color(b.bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_color(b.bar, lv_color_hex(b.accent), LV_PART_INDICATOR);
    lv_obj_remove_flag(b.bar, LV_OBJ_FLAG_CLICKABLE);
    if (found) {
      lv_obj_set_style_bg_color(card, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
      lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
      for (lv_event_code_t code : {LV_EVENT_SHORT_CLICKED, LV_EVENT_LONG_PRESSED})
        lv_obj_add_event_cb(card, buttonCb, code, reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
    }
    refresh(b);
  }
}

void scenesPoll() {
  for (Button& b : s_b) {
    if (b.armed_until && !armed(b)) b.armed_until = 0;
    refresh(b);
  }
}

void scenesLeave() {
  for (Button& b : s_b) b = Button();
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
