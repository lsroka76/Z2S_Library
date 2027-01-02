// ============================================================================
// Z2S TFT - shared on-demand overlays: one thermostat (arc, -/+, OFF / ON /
// AUTO), one slider (dimmer, RGB, roller shutter) and the colour of a light. Built once on
// lv_layer_top, reused for every channel. Commands go out on release, so a
// drag never floods the radio, and the 250 ms poll never overwrites a value
// the user is still changing. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_remote.h"
#include "tft_ui_internal.h"

namespace tftui {

namespace {

// SUPLA_HVAC_MODE_* (proto.h) - the UI does not include Supla headers
constexpr int32_t HVAC_MODE_OFF        = 1;
constexpr int32_t HVAC_MODE_CMD_AUTO   = 9;   // SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE
constexpr int32_t HVAC_MODE_CMD_MANUAL = 10;  // SUPLA_HVAC_MODE_CMD_SWITCH_TO_MANUAL

constexpr uint32_t USER_HOLD_MS  = 2500;  // poll keeps off the value this long
constexpr uint32_t STEP_SEND_MS  = 700;   // -/+ taps are sent after this pause

enum ModalKind : uint8_t { MODAL_NONE = 0, MODAL_HVAC, MODAL_SLIDER, MODAL_COLOR };

ModalKind s_kind      = MODAL_NONE;
uint8_t   s_gw        = 0;              // 0 = our own channel, 1..4 = another gateway's
uint8_t   s_ch        = TFT_CH_NONE;
uint8_t   s_ch_kind   = TFT_CK_NONE;
uint32_t  s_user_until = 0;
lv_obj_t* s_backdrop  = nullptr;

// thermostat
lv_obj_t* s_h_card    = nullptr;
lv_obj_t* s_h_title   = nullptr;
lv_obj_t* s_h_arc     = nullptr;
lv_obj_t* s_h_sp      = nullptr;
lv_obj_t* s_h_room    = nullptr;
lv_obj_t* s_h_state   = nullptr;
lv_obj_t* s_h_valve   = nullptr;  // only for valves that report their opening
lv_obj_t* s_h_mode[3] = {};
lv_obj_t* s_h_minus   = nullptr;
lv_obj_t* s_h_plus    = nullptr;
int32_t   s_h_pending = 0;        // setpoint in half degrees
int32_t   s_h_min2    = 10;
int32_t   s_h_max2    = 60;
uint32_t  s_h_send_at = 0;        // -/+ debounce
uint8_t   s_h_mode_cur = 0;

// slider
lv_obj_t* s_s_card    = nullptr;
lv_obj_t* s_s_title   = nullptr;
lv_obj_t* s_s_value   = nullptr;
lv_obj_t* s_s_slider  = nullptr;
lv_obj_t* s_s_btn[3]  = {};
lv_obj_t* s_s_target  = nullptr;  // white / colour switch (DIMMER_RGB)
uint8_t   s_s_part    = 0;        // 0 = white / brightness, 1 = colour
lv_obj_t* s_s_color   = nullptr;  // opens the colour overlay

// colour
lv_obj_t* s_c_card    = nullptr;
lv_obj_t* s_c_title   = nullptr;
lv_obj_t* s_c_area    = nullptr;
ColorCtl* s_c_ctl     = nullptr;  // only while shown: its pictures take about 200 KB of PSRAM
uint8_t   s_c_can     = 0;        // what it was built for

bool userBusy() {
  return s_user_until && static_cast<int32_t>(s_user_until - lv_tick_get()) > 0;
}
void touchUser() {
  s_user_until = lv_tick_get() + USER_HOLD_MS;
  if (!s_user_until) s_user_until = 1;
}

// ---------------------------------------------------------------------------
// Shared frame
// ---------------------------------------------------------------------------
void backdropCb(lv_event_t* e) {
  if (lv_event_get_target_obj(e) == s_backdrop) modalClose();
}
void closeCb(lv_event_t*) { modalClose(); }

lv_obj_t* mkCard(lv_obj_t** title_out) {
  lv_obj_t* card = mkPanel(s_backdrop, 0, 0, 440, 268, COL_PANEL);
  lv_obj_center(card);
  lv_obj_set_style_border_color(card, lv_color_hex(COL_ACCENT), 0);
  lv_obj_set_style_radius(card, 14, 0);
  lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);   // swallow taps inside the card

  *title_out = mkLabel(card, &z2s_font_16, COL_TEXT, "");
  setOneLine(*title_out, 360);
  lv_obj_set_pos(*title_out, 16, 12);

  lv_obj_t* x = mkButton(card, 440 - 52, 6, 44, 36, LV_SYMBOL_CLOSE, &z2s_font_16,
                         COL_PANEL_HI, closeCb, nullptr);
  (void)x;
  lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);
  return card;
}

void colorDrop() {
  if (s_c_area) lv_obj_clean(s_c_area);
  s_c_ctl = nullptr;
}

void showFrame(lv_obj_t* card) {
  setHidden(s_h_card, card != s_h_card);
  setHidden(s_s_card, card != s_s_card);
  setHidden(s_c_card, card != s_c_card);
  if (card != s_c_card) colorDrop();
  setHidden(s_backdrop, false);
  lv_obj_move_foreground(s_backdrop);
  s_user_until = 0;
}

// ---------------------------------------------------------------------------
// Thermostat
// ---------------------------------------------------------------------------
void hvacShowPending(bool glide = true) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%ld.%ld\xC2\xB0", static_cast<long>(s_h_pending / 2),
           static_cast<long>((s_h_pending % 2) ? 5 : 0));
  setText(s_h_sp, buf);
  arcGlide(s_h_arc, s_h_pending, glide);
}

void hvacSendSetpoint() {
  s_h_send_at = 0;
  sendChannelCmd(s_gw, s_ch, TFT_ACT_SET_HVAC_TEMP, s_h_pending * 50);   // 0.5 °C -> 0.01 °C
}

void hvacArcCb(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  touchUser();
  s_h_pending = lv_arc_get_value(s_h_arc);
  hvacShowPending();
  if (code == LV_EVENT_RELEASED) hvacSendSetpoint();
}

// The finger takes over from a running glide
void hvacArcPressedCb(lv_event_t*) { arcGlideStop(s_h_arc); }

void hvacStepCb(lv_event_t* e) {
  const int32_t d = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  touchUser();
  s_h_pending += d;
  if (s_h_pending < s_h_min2) s_h_pending = s_h_min2;
  if (s_h_pending > s_h_max2) s_h_pending = s_h_max2;
  hvacShowPending();
  s_h_send_at = lv_tick_get() + STEP_SEND_MS;
  if (!s_h_send_at) s_h_send_at = 1;
}

void hvacModeCb(lv_event_t* e) {
  const int32_t mode = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  touchUser();
  sendChannelCmd(s_gw, s_ch, TFT_ACT_SET_HVAC_MODE, mode);
}

void hvacMarkMode(const TftChSnap& s) {
  uint8_t cur = 1;                                  // ON (manual)
  if (s.hvac_mode == HVAC_MODE_OFF) cur = 0;
  else if (s.hvac_schedule)         cur = 2;
  if (cur == s_h_mode_cur) return;
  s_h_mode_cur = cur;
  for (uint8_t i = 0; i < 3; ++i) {
    lv_obj_set_style_bg_color(s_h_mode[i], lv_color_hex(i == cur ? COL_ACCENT : COL_PANEL_HI), 0);
    setTextColor(lv_obj_get_child(s_h_mode[i], 0), i == cur ? COL_BG : COL_TEXT);
  }
}

void hvacRefresh(bool force) {
  TftChSnap s;
  if (!readChannel(s_gw, s_ch, s) || s.kind != TFT_CK_HVAC) {
    setText(s_h_state, "channel missing");
    setHidden(s_h_valve, true);
    return;
  }

  char buf[48], room[24];
  fmtField(room, sizeof(room), s, TFT_FLD_DEFAULT, true);
  snprintf(buf, sizeof(buf), "room %s", room);
  setText(s_h_room, buf);

  fmtState(buf, sizeof(buf), s, false);
  const char* trouble = s_gw ? tftRemoteTrouble(s_gw) : nullptr;
  if (trouble) snprintf(buf, sizeof(buf), LV_SYMBOL_WARNING " %s", trouble);
  else if (!s.online) snprintf(buf, sizeof(buf), LV_SYMBOL_WARNING " offline");
  else if (s.readonly) snprintf(buf, sizeof(buf), "%s", s.view_only ? "view only" : "follows master thermostat");
  setText(s_h_state, buf);
  setTextColor(s_h_state, s.hvac_heating ? COL_HEAT : (s.hvac_cooling ? COL_COOL : COL_MUTED));
  const bool valve = (s.has(3) || s.valve_wait) && s.online && !trouble;    // otherwise it is old
  if (valve) {
    fmtField(room, sizeof(room), s, TFT_FLD_QUATERNARY, true);
    snprintf(buf, sizeof(buf), "Valve %s", room);
    setText(s_h_valve, buf);
  }
  setHidden(s_h_valve, !valve);
  hvacMarkMode(s);

  if (force) {
    s_h_min2 = (s.hvac_min * 2 + 50) / 100;
    s_h_max2 = (s.hvac_max * 2 + 50) / 100;
    if (s_h_max2 <= s_h_min2) { s_h_min2 = 10; s_h_max2 = 60; }
    lv_arc_set_range(s_h_arc, s_h_min2, s_h_max2);
  }

  if (force || (!userBusy() && !s_h_send_at && !lv_obj_has_state(s_h_arc, LV_STATE_PRESSED))) {
    if (s.has(1)) {
      int32_t sp2 = static_cast<int32_t>(s.v[1] * 2.0f + 0.5f);
      if (sp2 < s_h_min2) sp2 = s_h_min2;
      if (sp2 > s_h_max2) sp2 = s_h_max2;
      s_h_pending = sp2;
    }
    hvacShowPending(!force);
  }

  const bool enabled = s.online && !s.readonly && !trouble;
  lv_obj_t* ctl[] = { s_h_arc, s_h_minus, s_h_plus, s_h_mode[0], s_h_mode[1], s_h_mode[2] };
  for (lv_obj_t* o : ctl) {
    if (lv_obj_has_state(o, LV_STATE_DISABLED) == enabled) {
      if (enabled) lv_obj_remove_state(o, LV_STATE_DISABLED);
      else         lv_obj_add_state(o, LV_STATE_DISABLED);
    }
  }
}

void buildHvac() {
  s_h_card = mkCard(&s_h_title);

  s_h_arc = lv_arc_create(s_h_card);
  lv_obj_set_size(s_h_arc, 196, 196);
  lv_obj_set_pos(s_h_arc, 14, 54);
  lv_arc_set_bg_angles(s_h_arc, 135, 45);
  lv_arc_set_range(s_h_arc, 10, 60);
  lv_obj_set_style_arc_width(s_h_arc, 14, LV_PART_MAIN);
  lv_obj_set_style_arc_width(s_h_arc, 14, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(s_h_arc, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  lv_obj_set_style_arc_color(s_h_arc, lv_color_hex(COL_HEAT), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s_h_arc, lv_color_hex(COL_TEXT), LV_PART_KNOB);
  lv_obj_set_style_pad_all(s_h_arc, 6, LV_PART_KNOB);
  lv_obj_add_event_cb(s_h_arc, hvacArcPressedCb,
                      static_cast<lv_event_code_t>(LV_EVENT_PRESSED | LV_EVENT_PREPROCESS), nullptr);
  lv_obj_add_event_cb(s_h_arc, hvacArcCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(s_h_arc, hvacArcCb, LV_EVENT_RELEASED, nullptr);

  s_h_sp = mkLabel(s_h_card, &z2s_font_48, COL_TEXT, "--");
  // fixed width: lv_obj_align_to() places the label once, the text changes later
  lv_obj_set_width(s_h_sp, 164);
  lv_obj_set_style_text_align(s_h_sp, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align_to(s_h_sp, s_h_arc, LV_ALIGN_CENTER, 0, -6);
  s_h_room = mkLabel(s_h_card, &z2s_font_14, COL_MUTED, "");
  lv_obj_set_width(s_h_room, 150);
  lv_obj_set_style_text_align(s_h_room, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align_to(s_h_room, s_h_arc, LV_ALIGN_CENTER, 0, 34);

  s_h_minus = mkButton(s_h_card, 232, 56, 90, 64, LV_SYMBOL_MINUS, &z2s_font_28,
                       COL_PANEL_HI, hvacStepCb, reinterpret_cast<void*>(static_cast<intptr_t>(-1)));
  s_h_plus  = mkButton(s_h_card, 332, 56, 90, 64, LV_SYMBOL_PLUS, &z2s_font_28,
                       COL_PANEL_HI, hvacStepCb, reinterpret_cast<void*>(static_cast<intptr_t>(1)));

  static const char* const MODE_TXT[3] = { "OFF", "ON", "AUTO" };
  static const int32_t MODE_VAL[3] = { HVAC_MODE_OFF, HVAC_MODE_CMD_MANUAL, HVAC_MODE_CMD_AUTO };
  for (uint8_t i = 0; i < 3; ++i) {
    s_h_mode[i] = mkButton(s_h_card, 232 + i * 64, 136, 58, 44, MODE_TXT[i], &z2s_font_16,
                           COL_PANEL_HI, hvacModeCb,
                           reinterpret_cast<void*>(static_cast<intptr_t>(MODE_VAL[i])));
  }

  s_h_state = mkLabel(s_h_card, &z2s_font_16, COL_MUTED, "");
  setOneLine(s_h_state, 190);
  lv_obj_set_pos(s_h_state, 232, 200);
  s_h_valve = mkLabel(s_h_card, &z2s_font_16, COL_TEXT, "");
  lv_obj_set_pos(s_h_valve, 232, 226);
  lv_obj_add_flag(s_h_valve, LV_OBJ_FLAG_HIDDEN);
}

// ---------------------------------------------------------------------------
// Slider (dimmer / RGB / shutter)
// ---------------------------------------------------------------------------
void colorOpenCb(lv_event_t* e);

bool isShutter() { return s_ch_kind == TFT_CK_SHUTTER; }

void sliderShow(int32_t v) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%ld%%", static_cast<long>(v));
  setText(s_s_value, buf);
}

void sliderSend(int32_t v) {
  sendChannelCmd(s_gw, s_ch, TFT_ACT_SET_VALUE, v, s_s_part);
}

void sliderCb(lv_event_t* e) {
  touchUser();
  const int32_t v = lv_slider_get_value(s_s_slider);
  sliderShow(v);
  if (lv_event_get_code(e) == LV_EVENT_RELEASED) sliderSend(v);
}

// LVGL would overwrite the dragged value when a running glide ends
void sliderPressedCb(lv_event_t*) { barGlideStop(s_s_slider); }

void sliderBtnCb(lv_event_t* e) {
  const int32_t idx = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  touchUser();
  if (!isShutter() && idx == 0) {           // lights: first button toggles
    sendChannelCmd(s_gw, s_ch, TFT_ACT_TOGGLE, 0);
    return;
  }
  const int32_t v = (idx == 0) ? 0 : (idx == 1 ? 50 : 100);
  barGlide(s_s_slider, v);
  sliderShow(v);
  sliderSend(v);
}

const char* partText() { return s_s_part ? "Colour %" : "White %"; }

void sliderPartCb(lv_event_t*) {
  s_s_part = s_s_part ? 0 : 1;
  setText(lv_obj_get_child(s_s_target, 0), partText());
  s_user_until = 0;
  modalPoll();
}

void sliderRefresh(bool force) {
  TftChSnap s;
  if (!readChannel(s_gw, s_ch, s) || s.kind == TFT_CK_NONE) return;
  setHidden(s_s_color, !s.can_color);
  if (force || (!userBusy() && !lv_obj_has_state(s_s_slider, LV_STATE_PRESSED))) {
    const uint8_t i = (s.kind == TFT_CK_DIMMER_RGB && s_s_part) ? 1 : 0;
    int32_t v = s.has(i) ? static_cast<int32_t>(s.v[i] + 0.5f) : 0;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    if (force) barGlideStop(s_s_slider);
    barGlide(s_s_slider, v, !force);
    sliderShow(v);
  }
  setTextColor(s_s_value, s.online && !(s_gw && tftRemoteTrouble(s_gw)) ? COL_TEXT : COL_DIM);
}

void buildSlider() {
  s_s_card = mkCard(&s_s_title);

  s_s_value = mkLabel(s_s_card, &z2s_font_48, COL_TEXT, "--");
  lv_obj_align(s_s_value, LV_ALIGN_TOP_MID, 0, 50);

  s_s_slider = lv_slider_create(s_s_card);
  lv_obj_set_size(s_s_slider, 380, 22);
  lv_obj_align(s_s_slider, LV_ALIGN_TOP_MID, 0, 128);
  lv_slider_set_range(s_s_slider, 0, 100);
  lv_obj_set_style_bg_color(s_s_slider, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_s_slider, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s_s_slider, lv_color_hex(COL_TEXT), LV_PART_KNOB);
  lv_obj_set_style_pad_all(s_s_slider, 8, LV_PART_KNOB);
  lv_obj_set_ext_click_area(s_s_slider, 16);
  lv_obj_add_event_cb(s_s_slider, sliderPressedCb,
                      static_cast<lv_event_code_t>(LV_EVENT_PRESSED | LV_EVENT_PREPROCESS), nullptr);
  lv_obj_add_event_cb(s_s_slider, sliderCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(s_s_slider, sliderCb, LV_EVENT_RELEASED, nullptr);

  for (uint8_t i = 0; i < 3; ++i) {
    s_s_btn[i] = mkButton(s_s_card, 30 + i * 130, 180, 120, 50, "", &z2s_font_16,
                          COL_PANEL_HI, sliderBtnCb,
                          reinterpret_cast<void*>(static_cast<intptr_t>(i)));
  }

  s_s_target = mkButton(s_s_card, 300, 56, 110, 40, "", &z2s_font_14,
                        COL_PANEL_HI, sliderPartCb, nullptr);
  s_s_color = mkButton(s_s_card, 30, 56, 110, 40, LV_SYMBOL_TINT " Colour", &z2s_font_14,
                       COL_PANEL_HI, colorOpenCb, nullptr);
}

// ---------------------------------------------------------------------------
// Colour of a light
// ---------------------------------------------------------------------------
uint8_t colorCan(const TftChSnap& s) {
  return static_cast<uint8_t>(s.can_color << 2 | s.can_white << 1 | (s.cct <= 100));
}

void colorSetCb(void*, const ColorPick& p) {
  TftChSnap s;
  if (readChannel(s_gw, s_ch, s)) colorSend(s_gw, s_ch, s, p);
}
void colorToggleCb(void*) { sendChannelCmd(s_gw, s_ch, TFT_ACT_TOGGLE, 0); }

void colorRefresh() {
  if (colorBusy(s_c_ctl)) return;
  TftChSnap s;
  if (!readChannel(s_gw, s_ch, s) || !s.can_color) { modalClose(); return; }   // not a light any more
  if (!s_c_ctl || colorCan(s) != s_c_can) {
    colorDrop();
    ColorSpec c;
    c.w = lv_obj_get_style_width(s_c_area, 0);
    c.h = lv_obj_get_style_height(s_c_area, 0);
    c.white  = s.can_white;
    c.cct    = s.cct <= 100;
    c.live   = true;
    c.set    = colorSetCb;
    c.toggle = colorToggleCb;
    s_c_ctl = colorCreate(s_c_area, c);
    s_c_can = colorCan(s);
    if (!s_c_ctl) { modalClose(); toast("Not enough memory"); return; }
  }
  colorSetLight(s_c_ctl, s);
  colorEnable(s_c_ctl, s.online && !(s_gw && tftRemoteTrouble(s_gw)));
}

void colorOpenCb(lv_event_t*) {
  s_kind = MODAL_COLOR;
  lv_label_set_text(s_c_title, lv_label_get_text(s_s_title));
  showFrame(s_c_card);
  colorRefresh();
}

void buildColor() {
  s_c_card = mkCard(&s_c_title);
  s_c_area = lv_obj_create(s_c_card);
  lv_obj_remove_style_all(s_c_area);
  lv_obj_set_pos(s_c_area, 12, 50);
  lv_obj_set_size(s_c_area, 440 - 24, 268 - 50 - 12);
  lv_obj_remove_flag(s_c_area, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(s_c_area, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(s_c_area, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // the marker sticks out
}

}  // namespace

// ============================================================================
// Public
// ============================================================================
void modalsInit() {
  s_backdrop = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(s_backdrop);
  lv_obj_set_size(s_backdrop, SCR_W, SCR_H);
  lv_obj_set_style_bg_color(s_backdrop, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(s_backdrop, LV_OPA_60, 0);
  lv_obj_add_flag(s_backdrop, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(s_backdrop, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(s_backdrop, backdropCb, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_flag(s_backdrop, LV_OBJ_FLAG_HIDDEN);

  buildHvac();
  buildSlider();
  buildColor();
}

void modalOpenHvac(uint8_t gw, uint8_t ch, const char* title) {
  s_kind = MODAL_HVAC;
  s_gw = gw;
  s_ch = ch;
  s_ch_kind = TFT_CK_HVAC;
  s_h_send_at = 0;
  s_h_mode_cur = 0xFF;
  lv_label_set_text(s_h_title, title ? title : "");
  showFrame(s_h_card);
  hvacRefresh(true);
}

void modalOpenSlider(uint8_t gw, uint8_t ch, const char* title) {
  TftChSnap s;
  readChannel(gw, ch, s);
  s_kind = MODAL_SLIDER;
  s_gw = gw;
  s_ch = ch;
  s_ch_kind = s.kind;
  s_s_part = (s.kind == TFT_CK_RGB) ? 1 : 0;
  lv_label_set_text(s_s_title, title ? title : "");

  static const char* const SHUT[3] = { LV_SYMBOL_UP " Open", "50%", LV_SYMBOL_DOWN " Close" };
  static const char* const LIGHT[3] = { LV_SYMBOL_POWER " On/Off", "50%", "100%" };
  for (uint8_t i = 0; i < 3; ++i) {
    lv_label_set_text(lv_obj_get_child(s_s_btn[i], 0), isShutter() ? SHUT[i] : LIGHT[i]);
  }
  setHidden(s_s_target, s.kind != TFT_CK_DIMMER_RGB);
  lv_label_set_text(lv_obj_get_child(s_s_target, 0), partText());

  showFrame(s_s_card);
  sliderRefresh(true);
}

void modalClose() {
  if (s_kind == MODAL_NONE) return;
  if (s_kind == MODAL_HVAC && s_h_send_at) hvacSendSetpoint();  // do not lose a pending step
  s_kind = MODAL_NONE;
  s_ch = TFT_CH_NONE;
  setHidden(s_backdrop, true);
  colorDrop();
}

bool modalIsOpen() { return s_kind != MODAL_NONE; }

void modalPoll() {
  if (s_kind == MODAL_HVAC) {
    if (s_h_send_at && static_cast<int32_t>(lv_tick_get() - s_h_send_at) >= 0) {
      hvacSendSetpoint();
    }
    hvacRefresh(false);
  } else if (s_kind == MODAL_SLIDER) {
    sliderRefresh(false);
  } else if (s_kind == MODAL_COLOR) {
    colorRefresh();
  }
}

void channelTap(uint8_t gw, uint8_t ch, const char* title, uint8_t tap_action) {
  if (ch == TFT_CH_NONE) return;
  TftChSnap s;
  if (!readChannel(gw, ch, s) || s.kind == TFT_CK_NONE) {
    toast(gw ? "No data from the other gateway yet" : "Channel not found");
    return;
  }

  uint8_t action = tap_action;
  if (action == TFT_TAP_AUTO) {
    switch (s.kind) {
      case TFT_CK_RELAY:
      case TFT_CK_VALVE:      action = TFT_TAP_TOGGLE; break;
      case TFT_CK_HVAC:
      case TFT_CK_DIMMER:
      case TFT_CK_RGB:
      case TFT_CK_DIMMER_RGB:
      case TFT_CK_SHUTTER:    action = TFT_TAP_MODAL;  break;
      default:                action = TFT_TAP_READONLY; break;
    }
  }

  if (action == TFT_TAP_TOGGLE) {
    if (s.kind == TFT_CK_SHUTTER) {
      // a shutter has no on/off: closed -> open, anything else -> close
      sendChannelCmd(gw, ch, TFT_ACT_SET_VALUE, (s.has(0) && s.v[0] > 50.0f) ? 0 : 100);
    } else if (s.readonly && s.kind == TFT_CK_HVAC) {
      toast(s.view_only ? "View only" : "Follows a master thermostat");
    } else {
      sendChannelCmd(gw, ch, TFT_ACT_TOGGLE, 0);
    }
    return;
  }

  if (action == TFT_TAP_MODAL) {
    switch (s.kind) {
      case TFT_CK_HVAC:       modalOpenHvac(gw, ch, title);   return;
      case TFT_CK_DIMMER:
      case TFT_CK_RGB:
      case TFT_CK_DIMMER_RGB:
      case TFT_CK_SHUTTER:    modalOpenSlider(gw, ch, title); return;
      case TFT_CK_RELAY:
      case TFT_CK_VALVE:      sendChannelCmd(gw, ch, TFT_ACT_TOGGLE, 0); return;
      default: break;
    }
  }

  // read-only: show the full reading
  char v[40], msg[96];
  fmtField(v, sizeof(v), s, TFT_FLD_DEFAULT, true);
  snprintf(msg, sizeof(msg), "%s: %s", title ? title : "", v);
  toast(msg);
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
