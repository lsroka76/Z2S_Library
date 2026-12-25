// ============================================================================
// Z2S TFT - panel page for roller shutters: up to 6 windows side by side, one
// more that moves all of them, and buttons for all below. The channels come
// from the slots of the /tft editor. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <math.h>
#include <stdio.h>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

struct Blinds {                          // goes with its page: built again every time
  uint8_t n = 0;
  uint8_t ch[TFT_MAX_SLOTS] = {};
  Ctl*    ctl[TFT_MAX_SLOTS] = {};       // nullptr = no roller shutter
  Ctl*    all = nullptr;                 // only with two or more
};
Blinds s_w;

// Blinds that can move now
template <typename F>
void each(F f) {
  for (uint8_t i = 0; i < s_w.n; ++i) {
    TftChSnap s;
    if (s_w.ctl[i] && readChannel(0, s_w.ch[i], s) && s.kind == TFT_CK_SHUTTER && s.online) f(s_w.ch[i], s_w.ctl[i]);
  }
}

void oneCb(void* ud, float v) {
  sendCmd(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(ud)), TFT_ACT_SET_VALUE, lroundf(v));
}

void allCb(void*, float v) {
  each([&](uint8_t ch, Ctl*) { sendCmd(ch, TFT_ACT_SET_VALUE, lroundf(v)); });
}

// Up, stop, 50 %, down
void buttonCb(lv_event_t* e) {
  const int32_t k = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  if (k == 1) { each([](uint8_t ch, Ctl*) { sendCmd(ch, TFT_ACT_STOP, 0); }); return; }
  allCb(nullptr, k == 0 ? 0 : (k == 2 ? 50 : 100));
}

void refresh(bool first) {
  float sum = 0;
  uint8_t known = 0, online = 0;
  for (uint8_t i = 0; i < s_w.n; ++i) {
    if (!s_w.ctl[i]) continue;
    TftChSnap s;
    const bool ok = readChannel(0, s_w.ch[i], s) && s.kind == TFT_CK_SHUTTER;
    ctlEnable(s_w.ctl[i], ok && s.online);
    ctlSetValue(s_w.ctl[i], ok && s.has(0) ? s.v[0] : NAN, first);
    if (!ok || !s.online) continue;
    ++online;
    if (s.has(0)) { sum += s.v[0]; ++known; }
  }
  ctlEnable(s_w.all, online > 0);
  ctlSetValue(s_w.all, known ? roundf(sum / known) : NAN, first);
}

Ctl* column(lv_obj_t* parent, int32_t x, int32_t w, const char* name, uint32_t color, bool all,
            bool shutter, uint8_t ch) {
  constexpr int32_t H = 168;
  lv_obj_t* card = mkPanel(parent, x, 8, w, H);
  if (all) lv_obj_set_style_border_color(card, lv_color_hex(COL_ACCENT), 0);
  lv_obj_t* l = mkLabel(card, w >= 80 ? &z2s_font_14 : &z2s_font_12, all ? COL_ACCENT : COL_MUTED, name);
  setOneLine(l, w - 8);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(l, 4, 6);
  if (!shutter) {
    lv_obj_t* t = mkLabel(card, &z2s_font_14, COL_MUTED, "Not a\nroller\nshutter");
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(t);
    return nullptr;
  }
  CtlSpec s;
  s.type = CTL_BLIND;
  s.x = 3; s.y = 26; s.w = w - 6; s.h = H - 32;
  s.step = 5;
  s.color = color;
  s.set = all ? allCb : oneCb;
  s.ud = reinterpret_cast<void*>(static_cast<uintptr_t>(ch));
  return ctlCreate(card, s);
}

}  // namespace

void blindsBuild(lv_obj_t* parent, const TftPageConfig& pg) {
  s_w = Blinds();
  uint8_t from[TFT_MAX_SLOTS];                 // empty slots leave no gap
  for (uint8_t i = 0; i < TFT_MAX_SLOTS; ++i) {
    if (pg.slots[i].primary_ch == TFT_CH_NONE) continue;
    from[s_w.n] = i;
    s_w.ch[s_w.n++] = pg.slots[i].primary_ch;
  }
  if (!s_w.n) {
    lv_obj_t* l = mkLabel(parent, &z2s_font_16, COL_MUTED, "Choose roller shutters\nin the /tft editor");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return;
  }
  const int32_t cols = s_w.n + (s_w.n > 1 ? 1 : 0);
  const int32_t gap = cols > 5 ? 5 : 8, w = (464 - (cols - 1) * gap) / cols;
  int32_t x = 8 + (464 - cols * w - (cols - 1) * gap) / 2;
  for (uint8_t i = 0; i < s_w.n; ++i, x += w + gap) {
    const TftSlotConfig& sc = pg.slots[from[i]];
    TftChSnap s;
    const bool found = readChannel(0, sc.primary_ch, s);
    char name[TFT_NAME_LEN];
    if (sc.label[0]) snprintf(name, sizeof(name), "%s", sc.label);
    else if (!tftBridgeChannelName(sc.primary_ch, name, sizeof(name))) snprintf(name, sizeof(name), "Channel %u", sc.primary_ch);
    s_w.ctl[i] = column(parent, x, w, name, accentColor(sc.color_id, 0x66758A), false,
                        found && s.kind == TFT_CK_SHUTTER, sc.primary_ch);
  }
  if (s_w.n > 1) s_w.all = column(parent, x, w, "All", 0x2C86B3, true, true, 0);

  static const char* const TXT[4] = {LV_SYMBOL_UP, LV_SYMBOL_STOP, "50%", LV_SYMBOL_DOWN};
  for (int32_t i = 0; i < 4; ++i) {
    lv_obj_t* b = mkButton(parent, 8 + i * 118, 184, 110, 52, TXT[i], &z2s_font_22, COL_PANEL_HI, buttonCb,
                           reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_BORDER), LV_STATE_PRESSED);
  }
  refresh(true);
}

void blindsPoll() { refresh(false); }

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
