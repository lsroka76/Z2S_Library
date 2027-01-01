// ============================================================================
// Z2S TFT - panel pages: ready-made control panels for one channel (a
// Calculated GPM controller with its output, a thermostat, a dimmer / Local
// PWM / roller shutter) and a page of gauges. The channels come from the /tft
// editor, the small tiles are those of tft_ui_pages.cpp. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

#define DEG "\xC2\xB0"

// SUPLA_HVAC_MODE_* (proto.h) - the UI does not include Supla headers
constexpr int32_t HVAC_OFF = 1, HVAC_COOL = 3, HVAC_HEAT_COOL = 4, HVAC_CMD_AUTO = 9, HVAC_CMD_MANUAL = 10;

constexpr uint32_t WAIT_MS = 1500;       // the gateway needs a moment to follow a button

enum Mode : uint8_t { M_NONE = 0, M_SETPOINT, M_OUTPUT, M_LEVEL, M_RELAY, M_WATCH, M_MISSING };

struct Panel {
  uint8_t   tpl  = 0;                    // 0 = no panel on screen
  uint8_t   mode = M_NONE;               // what the big control does now
  uint8_t   ch   = TFT_CH_NONE;
  uint8_t   dst  = TFT_CH_NONE;          // output of the controller
  float     lo = 0, hi = 0;              // of the knob on screen
  uint32_t  color = 0;                   // 0 = by the state
  uint32_t  wait_until = 0;              // a button was tapped
  int8_t    wait_btn = -1;
  int8_t    lit = -1;
  Ctl*      ctl  = nullptr;
  lv_obj_t* card = nullptr;
  lv_obj_t* big  = nullptr;              // M_RELAY: button, M_MISSING: text
  lv_obj_t* set  = nullptr;              // small card "Set"
  lv_obj_t* out  = nullptr;              // output card
  lv_obj_t* state = nullptr;
  lv_obj_t* bar  = nullptr;
  bool      bar_set = false;
  lv_obj_t* btn[3] = {};
  Ctl*      gauge[3] = {};
  uint8_t   gauge_ch[3] = {};
  uint8_t   gauge_fld[3] = {};
};
Panel s_p;

const TftPageConfig* s_pg = nullptr;     // in the UI task's copy of the layout

const TftPanelSettings& settings() {
  return *reinterpret_cast<const TftPanelSettings*>(&s_pg->slots[TFT_PANEL_SETTINGS_SLOT]);
}

uint16_t manualMinutes() {
  const uint8_t q = settings().manual_q;
  return q == 0 ? 120 : (q == 255 ? 0 : q * 15);
}

int32_t centi(float v) { return static_cast<int32_t>(lroundf(v * 100)); }

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------
void setCb(void*, float v) {
  Panel& p = s_p;
  switch (p.mode) {
    case M_SETPOINT:
      if (p.tpl == TFT_TPL_PANEL_CTL) sendCmd(p.ch, TFT_ACT_CTL_SETPOINT, centi(v));
      else                            sendCmd(p.ch, TFT_ACT_SET_HVAC_TEMP, centi(v));
      break;
    case M_OUTPUT: sendCmd(p.dst, TFT_ACT_SET_VALUE, lroundf(v)); break;
    case M_LEVEL:  sendCmd(p.ch, TFT_ACT_SET_VALUE, lroundf(v)); break;
    default: break;
  }
}

void relayCb(lv_event_t*) { sendCmd(s_p.dst, TFT_ACT_TOGGLE, 0); }

// Another job for the big control: it is built again. Pending taps belong to
// the old one and are dropped.
void setMode(uint8_t mode, float lo, float hi, float step, uint8_t dec, const char* unit,
             uint32_t color, const char* text = nullptr) {
  Panel& p = s_p;
  if (p.mode == mode && p.lo == lo && p.hi == hi) return;
  p.mode = mode;
  p.lo = lo;
  p.hi = hi;
  p.ctl = nullptr;
  p.big = nullptr;
  lv_obj_clean(p.card);
  if (mode == M_MISSING) {
    p.big = mkLabel(p.card, &z2s_font_16, COL_MUTED, text);
    lv_obj_set_width(p.big, 220);
    lv_obj_set_style_text_align(p.big, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(p.big);
    return;
  }
  if (mode == M_RELAY) {
    p.big = mkButton(p.card, 0, 0, 150, 150, "--", &z2s_font_28, COL_PANEL_HI, relayCb, nullptr);
    lv_obj_set_style_radius(p.big, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(p.big, 4, 0);
    lv_obj_center(p.big);
    return;
  }
  CtlSpec s;
  s.type = mode == M_WATCH ? CTL_GAUGE : CTL_KNOB;
  s.x = 1; s.y = 1; s.w = 250; s.h = 226;
  s.min = lo; s.max = hi; s.step = step; s.dec = dec;
  snprintf(s.unit, sizeof(s.unit), "%s", unit);
  s.color = color;
  s.buttons = mode != M_WATCH;
  s.set = setCb;
  p.ctl = ctlCreate(p.card, s);
}

void light(int8_t k, uint32_t color) {
  Panel& p = s_p;
  if (p.wait_until) {
    // the tapped button stays lit until the gateway has followed
    if (k == p.wait_btn || static_cast<int32_t>(p.wait_until - lv_tick_get()) <= 0) p.wait_until = 0;
    else k = p.wait_btn;
  }
  if (k == p.lit) return;
  p.lit = k;
  for (int8_t i = 0; i < 3; ++i) {
    if (!p.btn[i]) continue;
    lv_obj_set_style_bg_color(p.btn[i], lv_color_hex(i == k ? color : COL_PANEL_HI), 0);
    setTextColor(lv_obj_get_child(p.btn[i], 0), i == k ? COL_BG : COL_TEXT);
  }
}

void buttonCb(lv_event_t* e) {
  Panel& p = s_p;
  const int8_t k = static_cast<int8_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  TftChSnap s;
  if (!readChannel(0, p.ch, s)) return;
  if (p.tpl == TFT_TPL_PANEL_CTL) {
    if (s.ctl == TFT_CTL_NONE) return;
    if (k == 0) sendCmd(p.ch, TFT_ACT_CTL_AUTO, 0);
    else        sendCmd(p.ch, TFT_ACT_CTL_MANUAL, manualMinutes());
  } else if (p.tpl == TFT_TPL_PANEL_HVAC) {
    if (s.kind != TFT_CK_HVAC) return;
    if (s.readonly) { toast(s.view_only ? "View only" : "Follows a master thermostat"); return; }
    static constexpr int32_t MODE[3] = {HVAC_OFF, HVAC_CMD_MANUAL, HVAC_CMD_AUTO};
    sendCmd(p.ch, TFT_ACT_SET_HVAC_MODE, MODE[k]);
  } else {
    if (p.mode != M_LEVEL) return;
    if (k == 0 && s.kind != TFT_CK_SHUTTER) { sendCmd(p.ch, TFT_ACT_TOGGLE, 0); return; }
    const int32_t v = k == 0 ? 0 : (k == 1 ? 50 : 100);
    ctlSetValue(p.ctl, v, true);
    sendCmd(p.ch, TFT_ACT_SET_VALUE, v);
    return;
  }
  p.wait_btn = k;
  p.wait_until = lv_tick_get() + WAIT_MS;
  if (!p.wait_until) p.wait_until = 1;
}

void buttons(uint8_t n, const char* const* text) {
  const int32_t w = (204 - (n - 1) * 8) / n;
  for (uint8_t i = 0; i < n; ++i) {
    s_p.btn[i] = mkButton(lv_obj_get_parent(s_p.card), 268 + i * (w + 8), 184, w, 52, text[i],
                          &z2s_font_16, COL_PANEL_HI, buttonCb,
                          reinterpret_cast<void*>(static_cast<intptr_t>(i)));
  }
}

// ---------------------------------------------------------------------------
// Calculated GPM controller
// ---------------------------------------------------------------------------
void outputCard(lv_obj_t* parent) {
  Panel& p = s_p;
  lv_obj_t* c = mkPanel(parent, 268, 92, 204, 84);
  TftChSnap s;
  char name[TFT_NAME_LEN] = "", title[TFT_NAME_LEN + 12];
  if (readChannel(0, p.ch, s) && s.ctl_dst != TFT_CH_NONE) tftBridgeChannelName(s.ctl_dst, name, sizeof(name));
  snprintf(title, sizeof(title), "Output%s%s", name[0] ? ": " : "", name);
  lv_obj_t* l = mkLabel(c, &z2s_font_14, COL_MUTED, title);
  setOneLine(l, 184);
  lv_obj_set_pos(l, 9, 7);
  p.out = mkLabel(c, &z2s_font_28, COL_TEXT, "--");
  lv_obj_align(p.out, LV_ALIGN_LEFT_MID, 9, 5);
  p.state = mkLabel(c, &z2s_font_14, COL_MUTED, "");
  setOneLine(p.state, 112);
  lv_obj_set_style_text_align(p.state, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(p.state, LV_ALIGN_RIGHT_MID, -9, 8);
  p.bar = lv_bar_create(c);
  lv_obj_set_size(p.bar, 184, 6);
  lv_obj_align(p.bar, LV_ALIGN_BOTTOM_MID, 0, -7);
  lv_bar_set_range(p.bar, 0, 100);
  lv_obj_set_style_bg_color(p.bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
}

void refreshController(bool first) {
  Panel& p = s_p;
  TftChSnap s, src, dst;
  if (!readChannel(0, p.ch, s) || s.ctl == TFT_CTL_NONE) {
    setMode(M_MISSING, 0, 0, 0, 0, "", 0,
            p.ch == TFT_CH_NONE ? "Choose a Calculated GPM\nin the /tft editor"
                                : "This channel is not\na PI, PID or linear map\ncontroller");
    setText(p.out, "--");
    setText(p.state, "");
    light(-1, 0);
    return;
  }
  const bool has_src = s.ctl_src != TFT_CH_NONE && readChannel(0, s.ctl_src, src);
  const bool has_dst = s.ctl_dst != TFT_CH_NONE && readChannel(0, s.ctl_dst, dst);
  p.dst = has_dst ? s.ctl_dst : static_cast<uint8_t>(TFT_CH_NONE);
  const bool relay = has_dst && dst.kind == TFT_CK_RELAY;
  const bool hvac  = has_src && src.kind == TFT_CK_HVAC;
  const float room = has_src && src.online && src.has(0) ? src.v[0] : NAN;

  bool cool;                                   // whether the output cools
  const float set = controllerSetpoint(s, has_src ? &src : nullptr, cool);
  const uint32_t col = p.color ? p.color : (cool ? COL_COOL : COL_HEAT);

  if (s.ctl_on && s.ctl == TFT_CTL_PID) {
    float lo = 5, hi = 35, step = 0.5f;
    if (hvac) {
      lo = src.hvac_min / 100.0f;
      hi = src.hvac_max / 100.0f;
    } else {
      const TftPanelSettings& c = settings();
      if (c.max10 > c.min10) { lo = c.min10 / 10.0f; hi = c.max10 / 10.0f; }
      if (c.step10) step = c.step10 / 10.0f;
    }
    setMode(M_SETPOINT, lo, hi, step, 1, DEG, col);
    ctlEnable(p.ctl, !(hvac && src.readonly));
    ctlSetValue(p.ctl, set, first);
    ctlSetMark(p.ctl, room, cool ? COL_HEAT : COL_COOL);
    char now[24] = "";
    if (!isnan(room)) snprintf(now, sizeof(now), "now %.1f" DEG, static_cast<double>(room));
    ctlSetTexts(p.ctl, "Set", now, cool ? COL_HEAT : COL_COOL);
  } else if (s.ctl_on) {                       // linear map: nothing to set
    setMode(M_WATCH, 0, 100, 1, 0, "%", col);
    ctlSetValue(p.ctl, s.has(0) ? s.v[0] : NAN, first);
    ctlSetTexts(p.ctl, "Output", "follows temp.");
  } else if (relay) {
    setMode(M_RELAY, 0, 0, 0, 0, "", col);
    lv_obj_set_style_border_color(p.big, lv_color_hex(dst.on ? COL_ON : COL_BORDER), 0);
    setText(lv_obj_get_child(p.big, 0), dst.on ? "ON" : "OFF");
    setTextColor(lv_obj_get_child(p.big, 0), dst.on ? COL_ON : COL_MUTED);
  } else if (has_dst) {
    setMode(M_OUTPUT, 0, 100, 5, 0, "%", p.color ? p.color : COL_ACCENT);
    ctlSetValue(p.ctl, dst.has(0) ? dst.v[0] : NAN, first);
    ctlSetTexts(p.ctl, "Output", "turn to set");
  } else {
    setMode(M_MISSING, 0, 1, 0, 0, "", 0, "The controller is off\nand has no output channel");
  }

  if (p.set) {
    char b[24];
    if (isnan(set)) snprintf(b, sizeof(b), "--");
    else            snprintf(b, sizeof(b), "%.1f" DEG, static_cast<double>(set));
    setText(p.set, b);
    setTextColor(p.set, s.ctl_on ? col : COL_DIM);
  }

  // output card: the real output; for a relay in AUTO the wanted share
  float out = NAN;
  if (s.ctl_on && (relay || !has_dst)) out = s.has(0) ? s.v[0] : NAN;
  else if (relay)                      out = dst.on ? 100 : 0;
  else if (has_dst && dst.has(0))      out = dst.v[0];
  char b[32];
  if (isnan(out)) snprintf(b, sizeof(b), "--");
  else            snprintf(b, sizeof(b), "%d%%", static_cast<int>(lroundf(out)));
  setText(p.out, b);
  barGlide(p.bar, isnan(out) ? 0 : lroundf(out), p.bar_set);
  p.bar_set = true;
  const lv_color_t bc = lv_color_hex(s.ctl_on ? col : COL_WARN);
  if (!lv_color_eq(lv_obj_get_style_bg_color(p.bar, LV_PART_INDICATOR), bc))
    lv_obj_set_style_bg_color(p.bar, bc, LV_PART_INDICATOR);

  uint32_t sc = COL_MUTED;
  if (!s.ctl_on) {
    sc = COL_WARN;
    if (s.ctl_left) snprintf(b, sizeof(b), "AUTO in %u:%02u", s.ctl_left / 60U, s.ctl_left % 60U);
    else            snprintf(b, sizeof(b), "by hand");
  } else if (!has_src || !src.online || isnan(room)) {
    sc = COL_ALERT;
    snprintf(b, sizeof(b), "no reading");
  } else if (hvac && src.hvac_mode == HVAC_OFF) {
    snprintf(b, sizeof(b), "thermostat off");
  } else {
    sc = COL_ON;
    snprintf(b, sizeof(b), relay ? "of the time" : "controlling");
  }
  setText(p.state, b);
  setTextColor(p.state, sc);
  light(s.ctl_on ? 0 : 1, (s.ctl_on ? !p.wait_until || p.wait_btn == 0 : p.wait_until && p.wait_btn == 0)
                             ? COL_ON : COL_WARN);
}

// ---------------------------------------------------------------------------
// Thermostat
// ---------------------------------------------------------------------------
void refreshHvac(bool first) {
  Panel& p = s_p;
  TftChSnap s;
  if (!readChannel(0, p.ch, s) || s.kind != TFT_CK_HVAC) {
    setMode(M_MISSING, 0, 0, 0, 0, "", 0,
            p.ch == TFT_CH_NONE ? "Choose a thermostat\nin the /tft editor" : "This channel is not a thermostat");
    light(-1, 0);
    return;
  }
  const bool off = s.hvac_mode == HVAC_OFF;
  // the display sets the heating setpoint, as the thermostat overlay does
  const uint32_t col = p.color ? p.color : COL_HEAT;
  setMode(M_SETPOINT, s.hvac_min / 100.0f, s.hvac_max / 100.0f, 0.5f, 1, DEG, col);
  ctlEnable(p.ctl, s.online && !s.readonly);
  ctlSetValue(p.ctl, s.has(1) ? s.v[1] : NAN, first);
  ctlSetMark(p.ctl, s.has(0) ? s.v[0] : NAN, COL_COOL);
  char now[24] = "";
  if (s.has(0)) snprintf(now, sizeof(now), "now %.1f" DEG, static_cast<double>(s.v[0]));
  ctlSetTexts(p.ctl, "Set", now, COL_COOL);

  if (p.state) {
    const char* t = !s.online ? "Offline" : s.readonly ? (s.view_only ? "View only" : "Follows master") : off ? "Off"
                  : s.hvac_heating ? "Heating" : s.hvac_cooling ? "Cooling" : "Idle";
    setText(p.state, t);
    setTextColor(p.state, !s.online ? COL_DIM : off ? COL_MUTED : s.hvac_heating ? COL_HEAT : s.hvac_cooling ? COL_COOL : COL_TEXT);
  }
  light(off ? 0 : (s.hvac_schedule ? 2 : 1), COL_ACCENT);
}

// ---------------------------------------------------------------------------
// Dimmer, Local PWM, roller shutter
// ---------------------------------------------------------------------------
void refreshLevel(bool first) {
  Panel& p = s_p;
  TftChSnap s;
  const bool ok = readChannel(0, p.ch, s) &&
                  (s.kind == TFT_CK_DIMMER || s.kind == TFT_CK_RGB || s.kind == TFT_CK_DIMMER_RGB ||
                   s.kind == TFT_CK_SHUTTER);
  if (!ok) {
    setMode(M_MISSING, 0, 0, 0, 0, "", 0,
            p.ch == TFT_CH_NONE ? "Choose a Local PWM, dimmer\nor roller shutter\nin the /tft editor"
                                : "This channel has no level to set");
    light(-1, 0);
    return;
  }
  const bool shut = s.kind == TFT_CK_SHUTTER;
  setMode(M_LEVEL, 0, 100, 5, 0, "%", p.color ? p.color : COL_ACCENT);
  ctlEnable(p.ctl, s.online);
  ctlSetValue(p.ctl, s.has(0) ? s.v[0] : NAN, first);
  ctlSetTexts(p.ctl, shut ? "Closed" : "Level", !s.online ? "offline" : shut ? "" : (s.on ? "ON" : "OFF"),
              s.on && !shut ? COL_ON : COL_MUTED);
  light(!shut && s.on ? 0 : -1, COL_ON);
}

// ---------------------------------------------------------------------------
// Gauges
// ---------------------------------------------------------------------------
void buildGauge(lv_obj_t* parent, uint8_t i, const TftSlotConfig& sc) {
  Panel& p = s_p;
  lv_obj_t* card = mkPanel(parent, 7 + i * 157, 8, 149, 136, sc.primary_ch == TFT_CH_NONE ? COL_BG : COL_PANEL);
  p.gauge_ch[i] = sc.primary_ch;
  p.gauge_fld[i] = tftPrimaryField(sc.field_sel);
  if (sc.primary_ch == TFT_CH_NONE) return;
  TftChSnap s;
  readChannel(0, sc.primary_ch, s);
  float lo = tftGaugeEnd(sc.icon_id), hi = tftGaugeEnd(sc.param);
  if (!(hi > lo)) gaugeRange(s, p.gauge_fld[i], lo, hi);

  char name[TFT_NAME_LEN];
  if (sc.label[0]) snprintf(name, sizeof(name), "%s", sc.label);
  else if (!tftBridgeChannelName(sc.primary_ch, name, sizeof(name))) snprintf(name, sizeof(name), "Channel %u", sc.primary_ch);
  lv_obj_t* l = mkLabel(card, &z2s_font_14, COL_MUTED, name);
  setOneLine(l, 137);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(l, 6, 4);

  CtlSpec c;
  c.type = CTL_GAUGE;
  c.x = 1; c.y = 22; c.w = 147; c.h = 112;
  c.min = lo; c.max = hi;
  c.unit[0] = '\0';
  const bool warm = (s.kind == TFT_CK_THERMOMETER || s.kind == TFT_CK_TEMP_HUMI) && p.gauge_fld[i] == TFT_FLD_DEFAULT;
  c.color = accentColor(sc.color_id, warm ? COL_HEAT : COL_ACCENT);
  char v[24];
  fmtField(v, sizeof(v), s, p.gauge_fld[i], false);
  if (const char* dot = strchr(v, '.')) c.dec = static_cast<uint8_t>(strlen(dot + 1));
  if (c.dec > 2) c.dec = 2;
  p.gauge[i] = ctlCreate(card, c);

  // the ends of the scale
  for (uint8_t k = 0; k < 2; ++k) {
    snprintf(v, sizeof(v), "%g", static_cast<double>(k ? hi : lo));
    lv_obj_align(mkLabel(card, &z2s_font_12, COL_DIM, v), k ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_BOTTOM_LEFT,
                 k ? -8 : 8, -2);
  }
}

void refreshGauges(bool first) {
  Panel& p = s_p;
  for (uint8_t i = 0; i < 3; ++i) {
    if (!p.gauge[i]) continue;
    TftChSnap s;
    const uint8_t f = p.gauge_fld[i];
    const bool known = readChannel(0, p.gauge_ch[i], s) && f <= TFT_FLD_QUATERNARY && s.has(f);
    ctlEnable(p.gauge[i], known && s.online);
    ctlSetValue(p.gauge[i], known ? s.v[f] : NAN, first);
    char with[40], bare[40];
    fmtField(with, sizeof(with), s, f, true);
    fmtField(bare, sizeof(bare), s, f, false);
    const char* unit = known && strncmp(with, bare, strlen(bare)) == 0 ? with + strlen(bare) : "";
    while (*unit == ' ') ++unit;
    ctlSetTexts(p.gauge[i], "", known && !s.online ? "offline" : unit);
  }
}

// ---------------------------------------------------------------------------
void refresh(bool first) {
  switch (s_p.tpl) {
    case TFT_TPL_PANEL_CTL:    refreshController(first); break;
    case TFT_TPL_PANEL_HVAC:   refreshHvac(first); break;
    case TFT_TPL_PANEL_LEVEL:  refreshLevel(first); break;
    case TFT_TPL_PANEL_GAUGES: refreshGauges(first); break;
    default: break;
  }
}

// A small card the panel fills itself, where the user chose no channel
lv_obj_t* ownCard(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h, const char* title) {
  lv_obj_t* c = mkPanel(parent, x, y, w, h);
  lv_obj_set_pos(mkLabel(c, &z2s_font_14, COL_MUTED, title), 9, 7);
  lv_obj_t* v = mkLabel(c, &z2s_font_22, COL_TEXT, "");
  lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 9, -8);
  return v;
}

TftSlotConfig reading(uint8_t ch, const char* label) {
  TftSlotConfig c;
  tftSlotSetEmpty(c);
  c.primary_ch = ch;
  c.tile_kind  = TFT_TILE_SENSOR;
  c.tap_action = c.hold_action = TFT_TAP_READONLY;
  snprintf(c.label, sizeof(c.label), "%s", label);
  return c;
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
float controllerSetpoint(const TftChSnap& s, const TftChSnap* src, bool& cool) {
  cool = s.ctl_cool;
  if (s.ctl != TFT_CTL_PID) return NAN;
  if (!src || src->kind != TFT_CK_HVAC) return s.ctl_set;
  if (src->hvac_mode != HVAC_HEAT_COOL) cool = src->hvac_mode == HVAC_COOL;
  const uint8_t i = cool ? 2 : 1;
  return src->has(i) ? src->v[i] : NAN;
}

bool channelTarget(uint8_t ch, ChTarget& t) {
  t = ChTarget();
  TftChSnap s;
  if (!readChannel(0, ch, s)) return false;
  t.enabled = s.online && !s.readonly;
  if (s.kind == TFT_CK_DIMMER || s.kind == TFT_CK_RGB || s.kind == TFT_CK_DIMMER_RGB || s.kind == TFT_CK_SHUTTER) {
    t.action = TFT_ACT_SET_VALUE;
    t.value  = s.has(0) ? s.v[0] : NAN;
    return true;
  }
  TftChSnap src;
  const TftChSnap* h = nullptr;                // the thermostat in charge
  if (s.kind == TFT_CK_HVAC) {
    h = &s;
    t.action = TFT_ACT_SET_HVAC_TEMP;
    t.value  = s.has(1) ? s.v[1] : NAN;
    t.room   = s.has(0) ? s.v[0] : NAN;
  } else if (s.ctl == TFT_CTL_PID) {
    const bool has_src = s.ctl_src != TFT_CH_NONE && readChannel(0, s.ctl_src, src);
    t.action  = TFT_ACT_CTL_SETPOINT;
    t.value   = controllerSetpoint(s, has_src ? &src : nullptr, t.cool);
    t.room    = has_src && src.online && src.has(0) ? src.v[0] : NAN;
    t.enabled = true;
    if (has_src && src.kind == TFT_CK_HVAC) { h = &src; t.enabled = !src.readonly; }
  } else {
    return false;
  }
  t.lo = h ? h->hvac_min / 100.0f : 5;
  t.hi = h ? h->hvac_max / 100.0f : 35;
  t.step = 0.5f;
  t.dec = 1;
  snprintf(t.unit, sizeof(t.unit), DEG);
  return true;
}

void gaugeRange(const TftChSnap& s, uint8_t f, float& lo, float& hi) {
  const auto set = [&](float l, float h) { lo = l; hi = h; };
  set(0, 100);
  switch (s.kind) {
    case TFT_CK_THERMOMETER: set(-20, 40); break;
    case TFT_CK_TEMP_HUMI:   if (f != TFT_FLD_SECONDARY) set(-20, 40); break;
    case TFT_CK_HVAC:        set(5, 35); break;
    case TFT_CK_PRESSURE:    set(950, 1050); break;
    case TFT_CK_EM:
      if (f == TFT_FLD_SECONDARY)     set(0, 16);
      else if (f == TFT_FLD_TERTIARY) set(200, 260);
      else                            set(0, 3000);
      break;
    case TFT_CK_GPM: {
      if (strstr(s.unit_after, "ppm")) { set(0, 2000); break; }
      if (strstr(s.unit_after, "%")) break;
      // the next round number above the reading
      const float v = s.has(0) ? fabsf(s.v[0]) : 0;
      float h = 10;
      for (bool five = true; h < v * 1.2f && h < 1e6f; five = !five) h *= five ? 5 : 2;
      set(s.has(0) && s.v[0] < 0 ? -h : 0, h);
    } break;
    default: break;
  }
}

void panelBuild(lv_obj_t* parent, uint8_t page_index) {
  s_pg = &layout().pages[page_index];
  s_p = Panel();
  Panel& p = s_p;
  p.tpl = s_pg->template_id;
  p.ch  = s_pg->slots[0].primary_ch;
  p.color = accentColor(s_pg->slots[0].color_id, 0);

  if (p.tpl == TFT_TPL_PANEL_BLINDS) { blindsBuild(parent, *s_pg); return; }
  if (p.tpl == TFT_TPL_PANEL_LIGHT)  { lightBuild(parent, *s_pg); return; }
  if (p.tpl == TFT_TPL_PANEL_SCENES) { scenesBuild(parent, *s_pg); return; }
  if (p.tpl == TFT_TPL_PANEL_GAUGES) {
    for (uint8_t i = 0; i < 3; ++i) buildGauge(parent, i, s_pg->slots[i]);
    for (uint8_t i = 3; i < 6; ++i) pageAddTile(parent, p.tpl, i, s_pg->slots[i]);
    refresh(true);
    return;
  }

  p.card = mkPanel(parent, 8, 8, 252, 228);
  TftSlotConfig t[4];
  for (uint8_t i = 1; i < 4; ++i) t[i] = s_pg->slots[i];
  TftChSnap s;
  const bool known = p.ch != TFT_CH_NONE && readChannel(0, p.ch, s);

  if (p.tpl == TFT_TPL_PANEL_CTL) {
    if (t[1].primary_ch == TFT_CH_NONE && known && s.ctl_src != TFT_CH_NONE) t[1] = reading(s.ctl_src, "Temp.");
    pageAddTile(parent, p.tpl, 1, t[1]);
    if (t[2].primary_ch == TFT_CH_NONE && !(known && s.ctl == TFT_CTL_LINEAR))
      p.set = ownCard(parent, 374, 8, 98, 76, "Set");
    else pageAddTile(parent, p.tpl, 2, t[2]);
    outputCard(parent);
    static const char* const TXT[2] = {"AUTO", "MANUAL"};
    buttons(2, TXT);
  } else if (p.tpl == TFT_TPL_PANEL_HVAC) {
    if (t[1].primary_ch == TFT_CH_NONE && known) t[1] = reading(p.ch, "Room");
    for (uint8_t i = 1; i < 3; ++i) pageAddTile(parent, p.tpl, i, t[i]);
    if (t[3].primary_ch == TFT_CH_NONE) p.state = ownCard(parent, 268, 92, 204, 84, "State");
    else pageAddTile(parent, p.tpl, 3, t[3]);
    static const char* const TXT[3] = {"OFF", "ON", "AUTO"};
    buttons(3, TXT);
  } else {
    for (uint8_t i = 1; i < 4; ++i) pageAddTile(parent, p.tpl, i, t[i]);
    static const char* const LIGHT[3] = {LV_SYMBOL_POWER, "50%", "100%"};
    static const char* const SHUT[3]  = {LV_SYMBOL_UP, "50%", LV_SYMBOL_DOWN};
    buttons(3, known && s.kind == TFT_CK_SHUTTER ? SHUT : LIGHT);
  }
  refresh(true);
}

void panelPoll() {
  if (s_p.tpl == TFT_TPL_PANEL_BLINDS) { blindsPoll(); return; }
  if (s_p.tpl == TFT_TPL_PANEL_LIGHT)  { lightPoll(); return; }
  if (s_p.tpl == TFT_TPL_PANEL_SCENES) { scenesPoll(); return; }
  ctlPoll(s_p.ctl);
  refresh(false);
}

void panelLeave() {
  ctlFlush(s_p.ctl);                       // a - / + tap just before leaving still counts
  s_p = Panel();
  scenesLeave();
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
