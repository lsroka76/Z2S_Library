// ============================================================================
// Z2S TFT - frame (top bar, content area, bottom nav), view switching,
// helpers and the UI scheduler. UI task only.
// ============================================================================

#include "tft_ui.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_remote.h"
#include "tft_pages.h"
#include "tft_ui_internal.h"

namespace tftui {

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
static TftConfigFile* s_layout = nullptr;   // UI task copy of the live layout (PSRAM)
static TftSysSnap    s_sys;

static lv_obj_t* s_scr        = nullptr;
static lv_obj_t* s_top        = nullptr;
static lv_obj_t* s_top_title  = nullptr;
static lv_obj_t* s_top_pair   = nullptr;
static lv_obj_t* s_top_zb     = nullptr;
static lv_obj_t* s_top_wifi   = nullptr;
static lv_obj_t* s_top_clock  = nullptr;
static lv_obj_t* s_content    = nullptr;
static lv_obj_t* s_nav        = nullptr;
static lv_obj_t* s_nav_btn[NAV_COUNT] = {};
static lv_obj_t* s_nav_badge[NAV_COUNT] = {};
static lv_obj_t* s_toast      = nullptr;
static uint32_t  s_toast_until = 0;

static View    s_view = VIEW_HOME;
static uint8_t s_page = 0;
static uint8_t s_tick = 0;

const TftConfigFile& layout() { return *s_layout; }
const TftSysSnap&    sys()    { return s_sys; }
View activeView()             { return s_view; }

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
uint32_t accentColor(uint8_t color_id, uint32_t fallback) {
  static constexpr uint32_t PALETTE[9] = {
    0,        0x38BDF8, 0x22C55E, 0xF59E0B, 0xEF4444,
    0xA78BFA, 0xF472B6, 0x2DD4BF, 0xE2E8F0
  };
  return (color_id >= 1 && color_id <= 8) ? PALETTE[color_id] : fallback;
}

void setOneLine(lv_obj_t* label, int32_t w) {
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_set_width(label, w);
  lv_obj_set_height(label, lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN)));
}

lv_obj_t* mkPanel(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h,
                  uint32_t bg) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, 10, 0);
  lv_obj_set_style_border_color(o, lv_color_hex(COL_BORDER), 0);
  lv_obj_set_style_border_width(o, 1, 0);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

lv_obj_t* mkLabel(lv_obj_t* parent, const lv_font_t* font, uint32_t color,
                  const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text ? text : "");
  return l;
}

lv_obj_t* mkButton(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h,
                   const char* text, const lv_font_t* font, uint32_t bg,
                   lv_event_cb_t cb, void* user_data) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(b, 8, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
  lv_obj_set_style_border_color(b, lv_color_hex(COL_BORDER), 0);
  lv_obj_set_style_border_width(b, 1, 0);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
  if (text) {
    lv_obj_t* l = mkLabel(b, font, COL_TEXT, text);
    lv_obj_center(l);
  }
  return b;
}

void setText(lv_obj_t* label, const char* text) {
  if (!label) return;
  const char* cur = lv_label_get_text(label);
  if (cur && text && strcmp(cur, text) == 0) return;
  lv_label_set_text(label, text ? text : "");
}

void setTextColor(lv_obj_t* obj, uint32_t color) {
  if (!obj) return;
  lv_color_t c = lv_color_hex(color);
  if (lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), c)) return;
  lv_obj_set_style_text_color(obj, c, 0);
}

void setHidden(lv_obj_t* obj, bool hidden) {
  if (!obj) return;
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
  if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

bool isDigitsOnly(const char* s) {
  for (; s && *s; ++s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if ((c >= '0' && c <= '9') || c == ':' || c == '.' || c == '-' ||
        c == '+' || c == '%' || c == ' ' || c == 'C' || c == 'F') continue;
    if (c == 0xC2 && static_cast<unsigned char>(s[1]) == 0xB0) { ++s; continue; } // °
    return false;
  }
  return true;
}

void toast(const char* text, uint32_t ms) {
  if (!s_toast) {
    s_toast = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(s_toast, &z2s_font_16, 0);
    lv_obj_set_style_text_color(s_toast, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_80, 0);
    lv_obj_set_style_pad_hor(s_toast, 14, 0);
    lv_obj_set_style_pad_ver(s_toast, 8, 0);
    lv_obj_set_style_radius(s_toast, 8, 0);
    lv_obj_set_style_max_width(s_toast, 440, 0);
    lv_label_set_long_mode(s_toast, LV_LABEL_LONG_WRAP);
  }
  lv_label_set_text(s_toast, text ? text : "");
  lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -(NAV_H + 8));
  setHidden(s_toast, false);
  lv_obj_move_foreground(s_toast);
  s_toast_until = lv_tick_get() + ms;
}

static void twoTapLook(TwoTapBtn& b, const char* text, uint32_t bg) {
  setText(lv_obj_get_child(b.btn, 0), text);
  lv_obj_set_style_bg_color(b.btn, lv_color_hex(bg), 0);
}

bool twoTapClick(TwoTapBtn& b) {
  const uint32_t now = lv_tick_get();
  const bool armed = b.until && static_cast<int32_t>(b.until - now) > 0;
  if (armed && b.done) return false;            // already on its way
  b.done  = armed;
  // the gateway restarts within a few seconds; if it does not, offer it again
  b.until = now + (b.done ? 15000 : 4000);
  if (!b.until) b.until = 1;
  if (b.done) twoTapLook(b, b.sent, COL_PANEL_HI);
  else        twoTapLook(b, b.armed, COL_ALERT);
  return b.done;
}

void twoTapTick(TwoTapBtn& b) {
  if (!b.btn || !b.until || static_cast<int32_t>(b.until - lv_tick_get()) > 0) return;
  b.until = 0;
  b.done  = false;
  twoTapLook(b, b.idle, COL_PANEL_HI);
}

bool sendCmd(uint8_t ch, uint8_t action, int32_t value, int16_t param) {
  TftUiCommand cmd{};
  cmd.channel_id = ch;
  cmd.action     = action;
  cmd.param      = param;
  cmd.value      = value;
  if (!tftPushCommand(cmd)) {
    toast("Gateway busy - try again");
    return false;
  }
  return true;
}

bool readChannel(uint8_t gw, uint8_t ch, TftChSnap& s) {
  return gw ? tftRemoteRead(gw, ch, s) : tftBridgeReadChannel(ch, s);
}

bool sendChannelCmd(uint8_t gw, uint8_t ch, uint8_t action, int32_t value, int16_t param) {
  if (!gw) return sendCmd(ch, action, value, param);
  if (const char* trouble = tftRemoteTrouble(gw)) {
    char msg[64];
    snprintf(msg, sizeof(msg), "Other gateway: %s", trouble);
    toast(msg);
    return false;
  }
  if (action == TFT_ACT_TOGGLE) {        // the other gateway compares it with its own
    TftChSnap s;
    tftRemoteRead(gw, ch, s);
    value = s.on ? 1 : 0;
  }
  if (tftRemoteControl(gw, ch, action, static_cast<uint8_t>(param), value)) return true;
  toast("Gateway busy - try again");
  return false;
}

// The new rotation is sent, not "turn it": a second tap before the picture
// has turned asks for the same again
static void rotateCb(lv_event_t*) {
  sendCmd(0xFF, TFT_ACT_ROTATE, s_layout->display.rotation == 3 ? 1 : 3);
}

lv_obj_t* mkRotateButton(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h) {
  return mkButton(parent, x, y, w, h, LV_SYMBOL_LOOP "  Rotate screen", &z2s_font_14,
                  COL_PANEL_HI, rotateCb, nullptr);
}

// ---------------------------------------------------------------------------
// Formatting
// ---------------------------------------------------------------------------
static void fmtNum(char* buf, size_t n, float v, int prec, const char* unit,
                   bool with_unit) {
  snprintf(buf, n, "%.*f%s%s", prec, static_cast<double>(v),
           (with_unit && unit && unit[0] && unit[0] != '%' &&
            strncmp(unit, "\xC2\xB0", 2) != 0) ? " " : "",
           with_unit && unit ? unit : "");
}

void fmtState(char* buf, size_t n, const TftChSnap& s, bool invert) {
  bool on = invert ? !s.on : s.on;
  switch (s.kind) {
    case TFT_CK_RELAY:
    case TFT_CK_DIMMER:
    case TFT_CK_RGB:
    case TFT_CK_DIMMER_RGB:
      snprintf(buf, n, "%s", on ? "ON" : "OFF");
      return;
    case TFT_CK_VALVE:
      snprintf(buf, n, "%s", on ? "Open" : "Closed");
      return;
    case TFT_CK_BINARY:
      switch (s.style) {
        case TFT_STYLE_OPENING: snprintf(buf, n, "%s", on ? "Closed" : "Open"); return;
        case TFT_STYLE_FLOOD:   snprintf(buf, n, "%s", on ? "Flood!" : "Dry");   return;
        case TFT_STYLE_MOTION:  snprintf(buf, n, "%s", on ? "Motion" : "Clear"); return;
        default:                snprintf(buf, n, "%s", on ? "Active" : "Idle");  return;
      }
    case TFT_CK_LOGIC:
      snprintf(buf, n, "%s", on ? "True" : "False");
      return;
    case TFT_CK_HVAC:
      if (s.hvac_mode == 1 /*OFF*/) snprintf(buf, n, "OFF");
      else if (s.hvac_heating)      snprintf(buf, n, "%s", s.hvac_schedule ? "AUTO heat" : "Heating");
      else if (s.hvac_cooling)      snprintf(buf, n, "%s", s.hvac_schedule ? "AUTO cool" : "Cooling");
      else                          snprintf(buf, n, "%s", s.hvac_schedule ? "AUTO" : "Manual");
      return;
    default:
      snprintf(buf, n, "--");
      return;
  }
}

bool fmtField(char* buf, size_t n, const TftChSnap& s, uint8_t field,
              bool with_unit) {
  if (field == TFT_FLD_BATTERY) {
    if (s.battery <= 100) { snprintf(buf, n, "%u%%", s.battery); return true; }
    snprintf(buf, n, "--");
    return false;
  }
  if (field == TFT_FLD_RSSI) {
    if (s.rssi != 0) { snprintf(buf, n, with_unit ? "%d dBm" : "%d", s.rssi); return true; }
    snprintf(buf, n, "--");
    return false;
  }
  if (field > TFT_FLD_QUATERNARY) { buf[0] = '\0'; return false; }

  const uint8_t i = field;
  switch (s.kind) {
    case TFT_CK_RELAY:
    case TFT_CK_VALVE:
    case TFT_CK_BINARY:
    case TFT_CK_LOGIC:
      if (i == 0) { fmtState(buf, n, s, false); return true; }
      break;
    default:
      break;
  }

  if (!s.has(i)) {
    snprintf(buf, n, "--");
    return false;
  }

  const float v = s.v[i];
  switch (s.kind) {
    case TFT_CK_THERMOMETER:
      fmtNum(buf, n, v, 1, "\xC2\xB0" "C", with_unit); return true;
    case TFT_CK_TEMP_HUMI:
      if (i == 0) fmtNum(buf, n, v, 1, "\xC2\xB0" "C", with_unit);
      else        fmtNum(buf, n, v, 0, "%", with_unit);
      return true;
    case TFT_CK_HVAC:
      if (i == 3) fmtNum(buf, n, v, 0, "%", with_unit);    // valve opening
      else        fmtNum(buf, n, v, 1, "\xC2\xB0" "C", with_unit);
      return true;
    case TFT_CK_PRESSURE:
      fmtNum(buf, n, v, 0, "hPa", with_unit); return true;
    case TFT_CK_DIMMER:
    case TFT_CK_RGB:
    case TFT_CK_DIMMER_RGB:
    case TFT_CK_SHUTTER:
      fmtNum(buf, n, v, 0, "%", with_unit); return true;
    case TFT_CK_EM:
      switch (i) {
        case 0:
          if (v >= 10000.0f || v <= -10000.0f) fmtNum(buf, n, v / 1000.0f, 2, "kW", with_unit);
          else                                 fmtNum(buf, n, v, 0, "W", with_unit);
          return true;
        case 1: fmtNum(buf, n, v, 2, "A", with_unit); return true;
        case 2: fmtNum(buf, n, v, 0, "V", with_unit); return true;
        default:
          fmtNum(buf, n, v, (v < 100.0f) ? 2 : 1, "kWh", with_unit); return true;
      }
    case TFT_CK_GPM: {
      const int prec = (s.precision > 4) ? 4 : s.precision;
      if (with_unit) {
        snprintf(buf, n, "%s%.*f%s%s", s.unit_before, prec, static_cast<double>(v),
                 (s.unit_after[0] && s.unit_after[0] != '%') ? " " : "", s.unit_after);
      } else {
        snprintf(buf, n, "%.*f", prec, static_cast<double>(v));
      }
      return true;
    }
    default:
      snprintf(buf, n, "%.1f", static_cast<double>(v));
      return true;
  }
}

const char* kindSymbol(const TftChSnap& s) {
  switch (s.kind) {
    case TFT_CK_RELAY:       return (s.style == TFT_STYLE_LIGHT) ? TFT_SYMBOL_BULB : LV_SYMBOL_POWER;
    case TFT_CK_VALVE:       return TFT_SYMBOL_WATER;
    case TFT_CK_BINARY:
      switch (s.style) {
        case TFT_STYLE_OPENING: return s.on ? TFT_SYMBOL_DOOR_CLOSED : TFT_SYMBOL_DOOR_OPEN;
        case TFT_STYLE_FLOOD:   return TFT_SYMBOL_WATER;
        case TFT_STYLE_MOTION:  return TFT_SYMBOL_WALK;
        default:                return LV_SYMBOL_EYE_OPEN;
      }
    case TFT_CK_THERMOMETER:
    case TFT_CK_TEMP_HUMI:   return TFT_SYMBOL_THERMO;
    case TFT_CK_PRESSURE:    return LV_SYMBOL_DOWNLOAD;
    case TFT_CK_GPM:         return TFT_SYMBOL_CHIP;
    case TFT_CK_DIMMER:
    case TFT_CK_RGB:
    case TFT_CK_DIMMER_RGB:  return TFT_SYMBOL_BULB;
    case TFT_CK_SHUTTER:     return LV_SYMBOL_DOWN;
    case TFT_CK_HVAC:
      if (s.hvac_heating) return TFT_SYMBOL_FIRE;
      if (s.hvac_cooling) return TFT_SYMBOL_SNOW;
      return TFT_SYMBOL_THERMO;
    case TFT_CK_EM:          return TFT_SYMBOL_BOLT;
    case TFT_CK_LOGIC:       return TFT_SYMBOL_CHIP;
    default:                 return LV_SYMBOL_DUMMY;
  }
}

uint8_t defaultTileKind(const TftChSnap& s) {
  switch (s.kind) {
    case TFT_CK_RELAY:
    case TFT_CK_VALVE:       return TFT_TILE_SWITCH;
    case TFT_CK_BINARY:
    case TFT_CK_LOGIC:       return TFT_TILE_BINARY;
    case TFT_CK_HVAC:        return TFT_TILE_THERMOSTAT;
    case TFT_CK_DIMMER:
    case TFT_CK_RGB:
    case TFT_CK_DIMMER_RGB:
    case TFT_CK_SHUTTER:     return TFT_TILE_SLIDER;
    default:                 return TFT_TILE_SENSOR;
  }
}

uint8_t defaultSecondaryField(const TftChSnap& s) {
  switch (s.kind) {
    case TFT_CK_TEMP_HUMI:   return TFT_FLD_SECONDARY;   // humidity
    case TFT_CK_HVAC:        return TFT_FLD_SECONDARY;   // setpoint
    case TFT_CK_EM:          return TFT_FLD_QUATERNARY;  // kWh
    case TFT_CK_DIMMER_RGB:  return TFT_FLD_SECONDARY;   // colour
    default:                 return (s.battery <= 100) ? TFT_FLD_BATTERY : TFT_FLD_NONE;
  }
}

void fmtClock(char* hhmm, size_t n, char* ampm, size_t an, time_t now, bool h24) {
  if (now == 0) {
    snprintf(hhmm, n, "--:--");
    if (ampm && an) ampm[0] = '\0';
    return;
  }
  struct tm t;
  localtime_r(&now, &t);
  if (h24) {
    snprintf(hhmm, n, "%02d:%02d", t.tm_hour, t.tm_min);
    if (ampm && an) ampm[0] = '\0';
  } else {
    int h = t.tm_hour % 12;
    snprintf(hhmm, n, "%d:%02d", h ? h : 12, t.tm_min);
    if (ampm && an) snprintf(ampm, an, "%s", t.tm_hour < 12 ? "AM" : "PM");
  }
}

void fmtDate(char* buf, size_t n, time_t now) {
  if (now == 0) { snprintf(buf, n, "waiting for time sync"); return; }
  static const char* const WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  struct tm t;
  localtime_r(&now, &t);
  snprintf(buf, n, "%s  %02d.%02d.%04d", WD[t.tm_wday % 7], t.tm_mday, t.tm_mon + 1,
           t.tm_year + 1900);
}

void fmtUptime(char* buf, size_t n, uint32_t s) {
  const uint32_t d = s / 86400U, h = (s / 3600U) % 24U, m = (s / 60U) % 60U;
  if (d) snprintf(buf, n, "%lud %luh %lum", (unsigned long)d, (unsigned long)h, (unsigned long)m);
  else   snprintf(buf, n, "%luh %lum %lus", (unsigned long)h, (unsigned long)m,
                  (unsigned long)(s % 60U));
}

// ---------------------------------------------------------------------------
// Top bar
// ---------------------------------------------------------------------------
void topBarSetTitle(const char* title, uint32_t color) {
  setText(s_top_title, title);
  setTextColor(s_top_title, color);
}

static void topBarUpdate() {
  char buf[48];
  const TftSysSnap& sy = s_sys;

  // pairing badge
  if (sy.zb_open) {
    snprintf(buf, sizeof(buf), "PAIR %u:%02u", sy.zb_open_left / 60U, sy.zb_open_left % 60U);
    setText(s_top_pair, buf);
    setHidden(s_top_pair, false);
  } else {
    setHidden(s_top_pair, true);
  }

  // zigbee online / total (hidden in no-Zigbee mode)
  setHidden(s_top_zb, sy.zb_disabled);
  if (sy.zb_disabled) {
    buf[0] = '\0';
  } else if (sy.zb_ready) {
    snprintf(buf, sizeof(buf), "ZB %u/%u", sy.dev_online, sy.dev_total);
    setTextColor(s_top_zb, (sy.dev_online < sy.dev_total) ? COL_WARN : COL_MUTED);
  } else {
    snprintf(buf, sizeof(buf), "ZB " LV_SYMBOL_WARNING);
    setTextColor(s_top_zb, COL_ALERT);
  }
  setText(s_top_zb, buf);

  // wi-fi
  if (sy.wifi_up) {
    snprintf(buf, sizeof(buf), LV_SYMBOL_WIFI " %d", sy.wifi_rssi);
    setTextColor(s_top_wifi, sy.wifi_rssi < -80 ? COL_WARN : COL_MUTED);
  } else {
    snprintf(buf, sizeof(buf), LV_SYMBOL_WIFI " " LV_SYMBOL_CLOSE);
    setTextColor(s_top_wifi, COL_ALERT);
  }
  setText(s_top_wifi, buf);

  // clock
  char ampm[4];
  fmtClock(buf, sizeof(buf), ampm, sizeof(ampm), sy.now,
           (s_layout->display.flags & TFT_DISP_FLAG_24H_CLOCK) != 0);
  if (ampm[0]) strncat(buf, ampm, sizeof(buf) - strlen(buf) - 1);
  setText(s_top_clock, buf);
}

static void buildTopBar() {
  s_top = mkPanel(s_scr, 0, 0, SCR_W, TOP_H, COL_BAR);
  lv_obj_set_style_radius(s_top, 0, 0);
  lv_obj_set_style_border_width(s_top, 0, 0);
  lv_obj_set_style_pad_hor(s_top, 10, 0);

  s_top_title = mkLabel(s_top, &z2s_font_16, COL_TEXT, "Home");
  setOneLine(s_top_title, 170);
  lv_obj_align(s_top_title, LV_ALIGN_LEFT_MID, 0, 0);

  lv_obj_t* right = lv_obj_create(s_top);
  lv_obj_remove_style_all(right);
  // fixed width: a content-sized flex box kept its first width and clipped
  // the badges added later
  lv_obj_set_size(right, SCR_W - 20 - 170 - 6, TOP_H);
  lv_obj_align(right, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(right, 12, 0);
  lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

  s_top_pair = mkLabel(right, &z2s_font_14, 0x0B0F14, "PAIR");
  lv_obj_set_style_bg_color(s_top_pair, lv_color_hex(COL_ON), 0);
  lv_obj_set_style_bg_opa(s_top_pair, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(s_top_pair, 6, 0);
  lv_obj_set_style_pad_hor(s_top_pair, 6, 0);
  lv_obj_set_style_pad_ver(s_top_pair, 2, 0);
  lv_obj_add_flag(s_top_pair, LV_OBJ_FLAG_HIDDEN);

  s_top_zb    = mkLabel(right, &z2s_font_14, COL_MUTED, "ZB");
  s_top_wifi  = mkLabel(right, &z2s_font_14, COL_MUTED, LV_SYMBOL_WIFI);
  s_top_clock = mkLabel(right, &z2s_font_16, COL_TEXT, "--:--");
}

// ---------------------------------------------------------------------------
// Bottom navigation
// ---------------------------------------------------------------------------

static void navMark(uint8_t active) {
  for (uint8_t i = 0; i < NAV_COUNT; ++i) {
    lv_obj_t* lbl = lv_obj_get_child(s_nav_btn[i], 0);
    setTextColor(lbl, (i == active) ? COL_ACCENT : COL_MUTED);
    lv_obj_set_style_border_width(s_nav_btn[i], (i == active) ? 3 : 0, 0);
  }
}

static void toastNoPages() {
  char msg[96];
  snprintf(msg, sizeof(msg), "No custom pages yet - add them at http://%s/tft",
           s_sys.ip[0] ? s_sys.ip : "<gateway>");
  toast(msg);
}

static void navClickCb(lv_event_t* e) {
  const uint8_t id = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
  modalClose();
  switch (id) {
    case NAV_HOME:
      showView(VIEW_HOME);
      break;
    case NAV_PAGES: {
      int8_t next = (s_view == VIEW_PAGE) ? nextEnabledPage(static_cast<int8_t>(s_page))
                                          : nextEnabledPage(static_cast<int8_t>(s_page) - 1);
      if (next < 0) {
        toastNoPages();
      } else {
        showView(VIEW_PAGE, static_cast<uint8_t>(next));
      }
    } break;
    case NAV_DEVICES:
      // no Zigbee devices without the C6: open straight on the channel list
      browserSetFilter(tftBridgeZigbeeDisabled() ? -2 : -1);
      showView(VIEW_BROWSER);
      break;
    case NAV_SYSTEM:
      systemSetTab(SYS_INFO);
      showView(VIEW_SYSTEM);
      break;
    case NAV_LUA:
      showView(VIEW_LUA);
      break;
  }
}

// Hold on Pages: the list of all enabled pages
static void navPagesHoldCb(lv_event_t*) {
  modalClose();
  if (enabledPageCount()) showView(VIEW_PAGE_LIST);
  else                    toastNoPages();
}

void navBadge(uint8_t nav_id, uint8_t count, uint32_t color) {
  if (nav_id >= NAV_COUNT || !s_nav_btn[nav_id]) return;
  lv_obj_t*& b = s_nav_badge[nav_id];
  if (!count) { setHidden(b, true); return; }
  if (!b) {
    b = mkLabel(s_nav_btn[nav_id], &z2s_font_14, COL_BG, "");
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(b, 5, 0);
    lv_obj_set_style_min_width(b, 18, 0);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(b, LV_ALIGN_TOP_RIGHT, -6, 3);
  }
  char buf[8];
  if (count > 9) snprintf(buf, sizeof(buf), "9+");
  else           snprintf(buf, sizeof(buf), "%u", count);
  setText(b, buf);
  lv_color_t c = lv_color_hex(color);
  if (!lv_color_eq(lv_obj_get_style_bg_color(b, LV_PART_MAIN), c)) {
    lv_obj_set_style_bg_color(b, c, 0);
  }
  setHidden(b, false);
}

static void buildNav() {
  s_nav = mkPanel(s_scr, 0, SCR_H - NAV_H, SCR_W, NAV_H, COL_BAR);
  lv_obj_set_style_radius(s_nav, 0, 0);
  lv_obj_set_style_border_width(s_nav, 0, 0);

  static const char* const TXT[NAV_COUNT] = {
    LV_SYMBOL_HOME " Home", TFT_SYMBOL_GRID " Pages",
    LV_SYMBOL_LIST " Devices", LV_SYMBOL_SETTINGS " System", LV_SYMBOL_BELL " Lua"
  };
  for (uint8_t i = 0; i < NAV_COUNT; ++i) {
    lv_obj_t* b = lv_button_create(s_nav);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, i * (SCR_W / NAV_COUNT), 0);
    lv_obj_set_size(b, SCR_W / NAV_COUNT, NAV_H);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_border_side(b, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_border_width(b, 0, 0);
    // CLICKED also follows a long press, SHORT_CLICKED does not
    lv_obj_add_event_cb(b, navClickCb,
                        (i == NAV_PAGES) ? LV_EVENT_SHORT_CLICKED : LV_EVENT_CLICKED,
                        reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
    if (i == NAV_PAGES) {
      lv_obj_add_event_cb(b, navPagesHoldCb, LV_EVENT_LONG_PRESSED, nullptr);
    }
    lv_obj_t* l = mkLabel(b, &z2s_font_14, COL_MUTED, TXT[i]);
    lv_obj_center(l);
    s_nav_btn[i] = b;
  }
}

// ---------------------------------------------------------------------------
// Full screen: a Lua page without the bars
// ---------------------------------------------------------------------------
static constexpr int32_t  EDGE       = 30;     // px: a swipe for the bars starts here
static constexpr int32_t  EDGE_CTL   = 20;     // on a slider or a colour field: here
static constexpr int32_t  EDGE_WAY   = 36;     // and goes this far, before LVGL's own 50 px
static constexpr uint32_t PEEK_MS    = 5000;   // the bars stay after the last touch on them
static uint8_t  s_bars_hide  = 0;              // TFT_LP_HIDE_*
static uint32_t s_peek_until = 0;              // shown over the page until then, 0 = no

static void barsShow() {
  const bool peek = s_peek_until != 0;
  setHidden(s_top, (s_bars_hide & TFT_LP_HIDE_TOP) && !peek);
  setHidden(s_nav, (s_bars_hide & TFT_LP_HIDE_BOTTOM) && !peek);
  if (peek) {                                    // over the page
    lv_obj_move_foreground(s_top);
    lv_obj_move_foreground(s_nav);
  }
}

static void barsPeek(bool on) {
  s_peek_until = on ? lv_tick_get() + PEEK_MS : 0;
  if (on && !s_peek_until) s_peek_until = 1;
  barsShow();
}

int32_t contentBars(uint8_t hide) {
  const int32_t h = tftLpPageHeight(hide);
  if (hide != s_bars_hide) {
    s_bars_hide = hide;
    lv_obj_set_pos(s_content, 0, (hide & TFT_LP_HIDE_TOP) ? 0 : TOP_H);
    lv_obj_set_size(s_content, SCR_W, h);
    barsShow();
  }
  static bool told = false;
  if (hide && !told && !s_peek_until) {
    told = true;
    toast("Menu: swipe from the top or bottom edge");
  }
  return h;
}

// A control that is dragged: its grip may be close to the edge
static bool onControl(int32_t x, int32_t y) {
  lv_point_t p = {x, y};
  const lv_obj_t* o = lv_indev_search_obj(s_content, &p);
  return o && o != s_content && lv_obj_get_parent(o) != s_content &&
         !lv_obj_has_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
}

// The page belongs to the script, so the swipe is found here, before LVGL. The
// object under the finger gets "press lost": no tap, and a knob goes back.
static void barsTouch(bool pressed, int32_t x, int32_t y) {
  static bool    was = false, edge = false;
  static int32_t x0 = 0, y0 = 0;
  const bool first = pressed && !was;
  was = pressed;
  if (!pressed) { edge = false; return; }
  if (!s_bars_hide || modalIsOpen()) { edge = false; return; }
  if (first) {
    x0 = x; y0 = y;
    const int32_t from = LV_MIN(y, SCR_H - 1 - y);
    edge = !s_peek_until && from < EDGE && (from < EDGE_CTL || !onControl(x, y));
  }
  if (s_peek_until) {
    if (y < TOP_H || y >= SCR_H - NAV_H) { barsPeek(true); return; }
    if (!first) return;
    barsPeek(false);                             // a tap beside them closes them
    lv_indev_wait_release(lv_indev_active());
    return;
  }
  if (!edge) return;
  const int32_t way = y0 < EDGE ? y - y0 : y0 - y;
  if (way < EDGE_WAY || LV_ABS(x - x0) > way) return;
  edge = false;
  barsPeek(true);
  lv_indev_wait_release(lv_indev_active());
}

// ---------------------------------------------------------------------------
// Views
// ---------------------------------------------------------------------------
// showView() is called from event callbacks of objects that live inside the
// content area (home cards, rows). The rebuild deletes them, so it runs on
// the next timer pass, never inside their own event.
static View    s_req_view = VIEW_HOME;
static uint8_t s_req_page = 0;
static bool    s_req_pending = false;

static void applyView(View v, uint8_t page);

static void applyViewAsyncCb(void*) {
  s_req_pending = false;
  applyView(s_req_view, s_req_page);
}

void showView(View v, uint8_t page) {
  s_req_view = v;
  s_req_page = page;
  if (!s_req_pending) {
    s_req_pending = true;
    lv_async_call(applyViewAsyncCb, nullptr);
  }
}

static void applyView(View v, uint8_t page) {
  if (v == VIEW_PAGE) {
    if (page >= TFT_MAX_PAGES || s_layout->pages[page].template_id == TFT_TPL_DISABLED) {
      v = VIEW_HOME;
    }
  }
  panelLeave();
  lpageLeave();
  if (v != VIEW_BROWSER) browserLeave();
  s_view = v;
  if (v == VIEW_PAGE) s_page = page;

  lv_obj_clean(s_content);
  if (v != VIEW_PAGE || s_layout->pages[page].template_id != TFT_TPL_LUA) contentBars(0);
  if (!s_bars_hide) s_peek_until = 0;            // from one full page to the next they stay
  switch (v) {
    case VIEW_HOME:
      topBarSetTitle("Home");
      homeBuild(s_content);
      navMark(NAV_HOME);
      break;
    case VIEW_PAGE: {
      const TftPageConfig& pg = s_layout->pages[page];
      char title[32];
      if (pg.title[0]) snprintf(title, sizeof(title), "%s", pg.title);
      else             snprintf(title, sizeof(title), "Page %u", page + 1);
      topBarSetTitle(title);
      pageBuild(s_content, page);
      navMark(NAV_PAGES);
    } break;
    case VIEW_PAGE_LIST:
      topBarSetTitle("Pages");
      pageListBuild(s_content, s_page);
      navMark(NAV_PAGES);
      break;
    case VIEW_BROWSER:
      browserBuild(s_content);
      navMark(NAV_DEVICES);
      break;
    case VIEW_SYSTEM:
      topBarSetTitle("System");
      systemBuild(s_content);
      navMark(NAV_SYSTEM);
      break;
    case VIEW_LUA:
      topBarSetTitle("Lua");
      luaBuild(s_content);
      navMark(NAV_LUA);
      break;
  }
}

void goHome() {
  const uint8_t dp = s_layout->display.default_page;
  if (dp >= 1 && dp <= TFT_MAX_PAGES &&
      s_layout->pages[dp - 1].template_id != TFT_TPL_DISABLED) {
    showView(VIEW_PAGE, dp - 1);
  } else {
    showView(VIEW_HOME);
  }
}

void openBrowserChannels(int16_t device_index) {
  browserSetFilter(device_index);
  showView(VIEW_BROWSER);
}

}  // namespace tftui

// ============================================================================
// Entry points (tft_ui.h)
// ============================================================================
using namespace tftui;

void tftUiInit(lv_display_t* disp) {
  s_layout = tftConfigUiCopy();   // never null: the display is not started without it
  tftConfigCopyOut(*s_layout);
  tftBridgeReadSys(s_sys, true);

  s_scr = lv_screen_active();
  lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(s_scr, lv_color_hex(COL_BG), 0);
  lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
  lv_obj_set_style_text_font(s_scr, &z2s_font_14, 0);

  if (tftBridgeConfigMode()) {
    powerInit(disp);
    powerApplySettings();
    cfgModeBuild(s_scr);
    return;
  }

  buildTopBar();

  s_content = lv_obj_create(s_scr);
  lv_obj_remove_style_all(s_content);
  lv_obj_set_pos(s_content, 0, CONTENT_Y);
  lv_obj_set_size(s_content, SCR_W, CONTENT_H);
  lv_obj_remove_flag(s_content, LV_OBJ_FLAG_SCROLLABLE);

  buildNav();
  modalsInit();
  powerInit(disp);
  powerApplySettings();

  topBarUpdate();
  goHome();
}

void tftUiReloadLayout() {
  tftConfigCopyOut(*s_layout);
  powerApplySettings();
  if (tftBridgeConfigMode()) return;
  modalClose();
  // rebuild what is on screen with the new layout
  if (s_view == VIEW_PAGE) showView(VIEW_PAGE, s_page);
  else                     showView(s_view);
  topBarUpdate();
}

void tftUiOnChannelDirty(uint8_t /*ch*/) {
  // The 250 ms diff-poll of the on-screen channels catches every source
  // (Zigbee, Supla Cloud, schedules, Lua, local logic). A dirty bit only
  // pulls the next poll forward.
  s_tick = static_cast<uint8_t>((s_tick / 5U) * 5U + 4U);
}

void tftUiTick50ms() {
  powerTick50ms();
  animTick50ms();                       // also puts the icons to rest

  if (s_toast && s_toast_until && static_cast<int32_t>(lv_tick_get() - s_toast_until) >= 0) {
    s_toast_until = 0;
    setHidden(s_toast, true);
  }

  if (tftBridgeConfigMode()) {
    cfgModeTick50ms();
    return;
  }

  // Night clock / blackout: nothing on the main screen changes, so the
  // panel gets no SPI traffic at all
  if (powerIsAsleep()) return;

  if (s_peek_until && static_cast<int32_t>(lv_tick_get() - s_peek_until) >= 0) barsPeek(false);

  ++s_tick;
  if ((s_tick % 5U) == 0U) {           // 250 ms
    switch (s_view) {
      case VIEW_HOME:    homePoll();    break;
      case VIEW_PAGE:    pagePoll();    break;
      case VIEW_BROWSER: browserPoll(); break;
      case VIEW_LUA:     luaPoll();     break;
      default: break;
    }
    luaGlobalPoll();
    lpageGlobalPoll();
    otaGlobalPoll();
    if (modalIsOpen()) modalPoll();
    if (const char* why = tftRemoteMessage()) toast(why);
  } else if (s_view == VIEW_PAGE && !modalIsOpen()) {
    pageFastPoll();                     // a script may draw up to 10 times a second
  }
  if (s_tick >= 20U) {                  // 1 s
    s_tick = 0;
    tftBridgeReadSys(s_sys, true);
    topBarUpdate();
    switch (s_view) {
      case VIEW_HOME:   homeTick1s();   break;
      case VIEW_PAGE:   pageTick1s();   break;
      case VIEW_SYSTEM: systemTick1s(); break;
      case VIEW_LUA:    luaTick1s();    break;
      default: break;
    }
    luaBadgeRefresh();
  }
}

bool tftUiFilterTouch(bool raw_pressed, int32_t x, int32_t y) {
  const bool pass = powerFilterTouch(raw_pressed);
  if (s_nav) barsTouch(pass, x, y);              // none in config mode
  return pass;
}

void tftUiWake() {
  if (s_layout->display.flags & TFT_DISP_FLAG_WAKE_ON_ALERT) powerWake();
}

#endif  // USE_TFT_DISPLAY
