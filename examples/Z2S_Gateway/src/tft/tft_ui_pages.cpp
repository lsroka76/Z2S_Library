// ============================================================================
// Z2S TFT - custom pages: 4 templates x up to 6 slots, light tiles that
// share one thermostat and one slider modal. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"
#include "tft_pages.h"
#include "tft_remote.h"

namespace tftui {

namespace {

struct Tile {
  lv_obj_t* card   = nullptr;
  lv_obj_t* icon   = nullptr;
  lv_obj_t* name   = nullptr;
  lv_obj_t* value  = nullptr;
  lv_obj_t* sub    = nullptr;
  lv_obj_t* bar    = nullptr;
  uint8_t   slot   = 0;
  uint8_t   kind   = TFT_TILE_AUTO;    // effective TftTileKind
  uint8_t   tap    = TFT_TAP_READONLY; // effective actions
  uint8_t   hold   = TFT_TAP_READONLY;
  uint8_t   ch     = TFT_CH_NONE;
  uint8_t   ch2    = TFT_CH_NONE;
  uint8_t   gw     = 0;                // 1..4: channels of another gateway
  uint8_t   seen   = TFT_CK_NONE;      // kind of the channel when the tile was built
  uint8_t   f1     = TFT_FLD_DEFAULT;
  uint8_t   f2     = TFT_FLD_NONE;
  uint8_t   flags  = 0;
  uint8_t   param  = 0;
  bool      bar_set = false;           // the bar has shown a value
  uint8_t   size   = 0;                // 0 small (3x2), 1 normal, 2 hero, 3 list row,
                                       // 4 mini, 5 low (both on panels)
  uint32_t  accent = COL_ACCENT;
  uint32_t  armed_until = 0;
  char      title[TFT_NAME_LEN] = {};
};

Tile    s_tiles[TFT_MAX_SLOTS];
uint8_t s_tile_count = 0;
uint8_t s_page_idx   = 0;
bool    s_lua        = false;        // the page on screen is filled by the script
bool    s_panel      = false;        // it is a panel, its small tiles are s_tiles

// ---------------------------------------------------------------------------
// Geometry: content area is 480 x 244
// ---------------------------------------------------------------------------
void tileRect(uint8_t tpl, uint8_t i, int32_t& x, int32_t& y, int32_t& w,
              int32_t& h, uint8_t& size) {
  switch (tpl) {
    case TFT_TPL_GRID_2X2:
      w = 228; h = 110; size = 1;
      x = 8 + (i % 2) * (w + 8);
      y = 8 + (i / 2) * (h + 8);
      return;
    case TFT_TPL_GRID_3X2:
      w = 149; h = 110; size = 0;
      x = 7 + (i % 3) * (w + 8);
      y = 8 + (i / 3) * (h + 8);
      return;
    case TFT_TPL_SPLIT_1_2:
      if (i == 0) { x = 8; y = 8; w = 228; h = 228; size = 2; return; }
      w = 228; h = 110; size = 1;
      x = 8 + 228 + 8;
      y = 8 + (i - 1) * (h + 8);
      return;
    case TFT_TPL_PANEL_CTL:
    case TFT_TPL_PANEL_HVAC:
    case TFT_TPL_PANEL_LEVEL:                    // slots 1..3, right of the knob
      if (i == 3) { x = 268; y = 92; w = 204; h = 84; size = 5; return; }
      w = 98; h = 76; size = 4;
      x = (i == 1) ? 268 : 374;
      y = 8;
      return;
    case TFT_TPL_PANEL_GAUGES:                   // slots 3..5, below the gauges
      w = 149; h = 84; size = 5;
      x = 7 + ((i + 3) % 3) * (w + 8);
      y = 152;
      return;
    case TFT_TPL_LIST_4:
    default:
      w = 464; h = 51; size = 3;
      x = 8;
      y = 8 + i * (h + 6);
      return;
  }
}

uint8_t effectiveTap(uint8_t configured, uint8_t tile_kind, bool hold) {
  if (configured != TFT_TAP_AUTO) return configured;
  switch (tile_kind) {
    case TFT_TILE_SWITCH:     return hold ? TFT_TAP_READONLY : TFT_TAP_TOGGLE;
    case TFT_TILE_THERMOSTAT:
    case TFT_TILE_SLIDER:     return hold ? TFT_TAP_TOGGLE : TFT_TAP_MODAL;
    case TFT_TILE_SYS_ACTION: return hold ? TFT_TAP_READONLY : TFT_TAP_SYS_CMD;
    case TFT_TILE_SCENE:      return TFT_TAP_SYS_CMD;      // see tileEventCb()
    default:                  return TFT_TAP_READONLY;
  }
}

const lv_font_t* valueFont(uint8_t size, const char* text) {
  switch (size) {
    case 2:  return isDigitsOnly(text) ? &z2s_font_48 : &z2s_font_28;
    case 1:  return &z2s_font_28;
    case 0:  return (strlen(text) > 7) ? &z2s_font_22 : &z2s_font_28;
    case 4:
    case 5: {                            // the widest that fits a panel's small tile
      const int32_t room = (size == 4) ? 82 : 84;
      if (size == 5 && lv_text_get_width(text, strlen(text), &z2s_font_28, 0) <= room) return &z2s_font_28;
      return (size == 5 || lv_text_get_width(text, strlen(text), &z2s_font_22, 0) <= room) ? &z2s_font_22
                                                                                           : &z2s_font_16;
    }
    default: return &z2s_font_22;
  }
}

void setValue(Tile& t, const char* text, uint32_t color) {
  const lv_font_t* f = valueFont(t.size, text);
  if (lv_obj_get_style_text_font(t.value, LV_PART_MAIN) != f) {
    lv_obj_set_style_text_font(t.value, f, 0);
  }
  setText(t.value, text);
  setTextColor(t.value, color);
}

void setBorder(Tile& t, bool active) {
  const lv_color_t c = lv_color_hex(active ? t.accent : COL_BORDER);
  if (!lv_color_eq(lv_obj_get_style_border_color(t.card, LV_PART_MAIN), c)) {
    lv_obj_set_style_border_color(t.card, c, 0);
    lv_obj_set_style_border_width(t.card, active ? 2 : 1, 0);
  }
}

bool isArmed(const Tile& t) {
  return t.armed_until && static_cast<int32_t>(t.armed_until - lv_tick_get()) > 0;
}

bool readTile(const Tile& t, uint8_t ch, TftChSnap& s) {
  return readChannel(t.gw, ch, s);
}

// ---------------------------------------------------------------------------
// Tile refresh
// ---------------------------------------------------------------------------
void refreshSysTile(Tile& t) {
  char buf[32];
  if (t.param == TFT_ACT_PERMIT_JOIN) {
    const TftSysSnap& sy = sys();
    if (sy.zb_open) {
      snprintf(buf, sizeof(buf), "%u:%02u", sy.zb_open_left / 60U, sy.zb_open_left % 60U);
      setValue(t, buf, COL_ON);
      setText(t.sub, "tap to stop");
      setBorder(t, true);
    } else {
      setValue(t, sy.zb_disabled ? "Off" : "Pair", sy.zb_disabled ? COL_DIM : COL_TEXT);
      setText(t.sub, sy.zb_disabled ? "Zigbee off" :
                     (sy.zb_ready ? "permit join 180 s" : "Zigbee not ready"));
      setBorder(t, false);
    }
  } else if (t.param == TFT_ACT_REBOOT) {
    const bool armed = isArmed(t);
    setValue(t, armed ? "Sure?" : "Reboot", armed ? COL_ALERT : COL_TEXT);
    setText(t.sub, armed ? "tap again to reboot" : "tap twice");
    setBorder(t, armed);
  }
}

void refreshSceneTile(Tile& t) {
  SceneLook k;
  sceneLook(t.param, isArmed(t), k);
  char sub[72];
  if (k.state == SCENE_IDLE || k.state == SCENE_RUNS) {
    setValue(t, k.missing ? "--" : (k.state == SCENE_RUNS ? k.line1 : "Start"), k.missing ? COL_DIM : COL_TEXT);
    snprintf(sub, sizeof(sub), "%s", k.state == SCENE_RUNS ? k.line2 : k.line1);
  } else if (k.state == SCENE_ARMED) {
    setValue(t, "Sure?", k.color);
    snprintf(sub, sizeof(sub), "tap again to start");
  } else if (k.state == SCENE_OK) {
    setValue(t, k.line1, k.color);
    sub[0] = '\0';
  } else {
    char n[16];
    snprintf(n, sizeof(n), "%u failed", k.failed);
    setValue(t, n, k.color);
    snprintf(sub, sizeof(sub), "%s", k.line1);
  }
  setText(t.sub, sub);
  setBorder(t, k.state == SCENE_RUNS || k.state == SCENE_ARMED);
}

void refreshClockTile(Tile& t) {
  const TftSysSnap& sy = sys();
  char hhmm[12], ampm[4], date[32];
  fmtClock(hhmm, sizeof(hhmm), ampm, sizeof(ampm), sy.now,
           (layout().display.flags & TFT_DISP_FLAG_24H_CLOCK) != 0);
  setValue(t, hhmm, COL_TEXT);
  fmtDate(date, sizeof(date), sy.now);
  if (ampm[0]) {
    char s[40];
    snprintf(s, sizeof(s), "%s  %s", ampm, date);
    setText(t.sub, s);
  } else {
    setText(t.sub, date);
  }
}

void refreshTile(Tile& t) {
  if (t.kind == TFT_TILE_CLOCK)      { refreshClockTile(t); return; }
  if (t.kind == TFT_TILE_SYS_ACTION) { refreshSysTile(t);   return; }
  if (t.kind == TFT_TILE_SCENE)      { refreshSceneTile(t); return; }
  if (t.ch == TFT_CH_NONE)           return;

  TftChSnap s;
  const bool known = readTile(t, t.ch, s);
  const char* trouble = t.gw ? tftRemoteTrouble(t.gw) : nullptr;
  if (!known || s.kind == TFT_CK_NONE) {
    setValue(t, "--", COL_DIM);
    // another gateway: "missing" only when it has said so
    setText(t.sub, trouble ? trouble : (t.gw && !known) ? "waiting for data" : "channel missing");
    setBorder(t, false);
    return;
  }

  char val[40];
  char sub[64];
  sub[0] = '\0';
  uint32_t color = COL_TEXT;
  bool active = false;
  const bool unit = (t.flags & TFT_SLOT_FLAG_SHOW_UNIT) != 0;

  switch (t.kind) {
    case TFT_TILE_SWITCH:
      fmtState(val, sizeof(val), s, false);
      active = s.on;
      color = active ? t.accent : COL_MUTED;
      break;

    case TFT_TILE_BINARY:
      fmtState(val, sizeof(val), s, (t.flags & TFT_SLOT_FLAG_INVERT_ACTIVE) != 0);
      active = (t.flags & TFT_SLOT_FLAG_INVERT_ACTIVE) ? !s.on : s.on;
      if (s.style == TFT_STYLE_OPENING) active = !active;   // raw on = closed
      color = active ? ((s.style == TFT_STYLE_FLOOD) ? COL_ALERT : COL_WARN) : COL_MUTED;
      break;

    case TFT_TILE_THERMOSTAT: {
      fmtField(val, sizeof(val), s, t.f1, unit);
      char sp[16], st[16];
      fmtField(sp, sizeof(sp), s, TFT_FLD_SECONDARY, false);
      fmtState(st, sizeof(st), s, false);
      if (s.hvac_mode == 1 /*OFF*/) snprintf(sub, sizeof(sub), "%s", st);
      else snprintf(sub, sizeof(sub), LV_SYMBOL_RIGHT " %s\xC2\xB0  %s", sp, st);
      active = s.hvac_heating || s.hvac_cooling;
      color = s.hvac_heating ? COL_HEAT : (s.hvac_cooling ? COL_COOL : COL_TEXT);
      break;
    }

    case TFT_TILE_SLIDER:
      if (s.kind == TFT_CK_SHUTTER) {
        fmtField(val, sizeof(val), s, TFT_FLD_DEFAULT, true);
        active = s.has(0) && s.v[0] > 0.5f;
        color = COL_TEXT;
      } else {
        if (s.on) fmtField(val, sizeof(val), s, t.f1, true);
        else      snprintf(val, sizeof(val), "OFF");
        active = s.on;
        color = active ? t.accent : COL_MUTED;
      }
      if (t.bar) {
        int32_t pct = s.has(0) ? static_cast<int32_t>(s.v[0] + 0.5f) : 0;
        if (s.kind != TFT_CK_SHUTTER && !s.on) pct = 0;
        barGlide(t.bar, pct, t.bar_set);
        t.bar_set = true;
      }
      break;

    case TFT_TILE_SENSOR:
    default:
      if (!fmtField(val, sizeof(val), s, t.f1, unit)) color = COL_DIM;
      break;
  }

  // secondary line: second channel wins, then the secondary field
  if (sub[0] == '\0' && (t.flags & TFT_SLOT_FLAG_SHOW_SECONDARY)) {
    if (t.ch2 != TFT_CH_NONE) {
      TftChSnap s2;
      if (readTile(t, t.ch2, s2) && s2.kind != TFT_CK_NONE) {
        const uint8_t f = (t.f2 == TFT_FLD_NONE) ? static_cast<uint8_t>(TFT_FLD_DEFAULT) : t.f2;
        fmtField(sub, sizeof(sub), s2, f, true);
      }
    } else if (t.f2 != TFT_FLD_NONE) {
      char tmp[32];
      if (fmtField(tmp, sizeof(tmp), s, t.f2, true)) {
        if (t.f2 == TFT_FLD_BATTERY)   snprintf(sub, sizeof(sub), LV_SYMBOL_BATTERY_2 " %s", tmp);
        else if (t.f2 == TFT_FLD_RSSI) snprintf(sub, sizeof(sub), LV_SYMBOL_WIFI " %s", tmp);
        else                           snprintf(sub, sizeof(sub), "%s", tmp);
      }
    }
  }

  if (!s.online) {
    color = COL_DIM;
    snprintf(sub, sizeof(sub), LV_SYMBOL_WARNING " offline");
    active = false;
  }
  if (trouble) {                       // the values are old
    color = COL_DIM;
    snprintf(sub, sizeof(sub), LV_SYMBOL_WARNING " %s", trouble);
    active = false;
  }
  if (!trouble && t.gw && tftRemoteWaiting(t.gw, t.ch)) {
    snprintf(sub, sizeof(sub), "waiting...");
  }
  if (isArmed(t)) {
    snprintf(sub, sizeof(sub), "tap again to confirm");
  }

  setValue(t, val, color);
  setText(t.sub, sub);
  setBorder(t, active);

  if (t.icon) {
    setText(t.icon, kindSymbol(s));
    setTextColor(t.icon, active ? color : COL_MUTED);
  }
}

// ---------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------
void runAction(Tile& t, uint8_t action) {
  if (action == TFT_TAP_READONLY || action == TFT_TAP_AUTO) return;

  const bool needs_confirm = (t.flags & TFT_SLOT_FLAG_CONFIRM_TAP) ||
                             (action == TFT_TAP_SYS_CMD && t.param == TFT_ACT_REBOOT);
  if (needs_confirm && action != TFT_TAP_MODAL) {
    if (!isArmed(t)) {
      t.armed_until = lv_tick_get() + 3000;
      if (!t.armed_until) t.armed_until = 1;
      refreshTile(t);
      return;
    }
    t.armed_until = 0;
  }

  if (action == TFT_TAP_SYS_CMD) {
    if (t.param == TFT_ACT_PERMIT_JOIN) {
      if (sys().zb_disabled) { toast("Zigbee is off"); return; }
      if (!sys().zb_ready && !sys().zb_open) { toast("Zigbee is not ready"); return; }
      sendCmd(0xFF, TFT_ACT_PERMIT_JOIN, sys().zb_open ? 0 : 180);
      toast(sys().zb_open ? "Closing Zigbee network" : "Zigbee pairing open for 180 s");
    } else if (t.param == TFT_ACT_REBOOT) {
      toast("Rebooting gateway...");
      sendCmd(0xFF, TFT_ACT_REBOOT, 0);
    }
    refreshTile(t);
    return;
  }

  channelTap(t.gw, t.ch, t.title, action);
}

void tileEventCb(lv_event_t* e) {
  const uint8_t i = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
  if (i >= s_tile_count) return;
  Tile& t = s_tiles[i];
  const lv_event_code_t code = lv_event_get_code(e);
  if (t.kind == TFT_TILE_SCENE) {              // tap and hold settings don't apply
    if (code == LV_EVENT_SHORT_CLICKED) sceneTap(t.param, (t.flags & TFT_SLOT_FLAG_CONFIRM_TAP) != 0, t.armed_until);
    else                                sceneReport(t.param);
    refreshTile(t);
    return;
  }
  if (code == LV_EVENT_SHORT_CLICKED)      runAction(t, t.tap);
  else if (code == LV_EVENT_LONG_PRESSED)  runAction(t, t.hold);
}

// ---------------------------------------------------------------------------
// Build
// ---------------------------------------------------------------------------
void buildBar(Tile& t, int32_t w) {
  t.bar = lv_bar_create(t.card);
  lv_obj_set_size(t.bar, w, 5);
  lv_obj_align(t.bar, LV_ALIGN_BOTTOM_MID, 0, -6);
  lv_bar_set_range(t.bar, 0, 100);
  lv_obj_set_style_bg_color(t.bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  lv_obj_set_style_bg_color(t.bar, lv_color_hex(t.accent), LV_PART_INDICATOR);
  lv_obj_remove_flag(t.bar, LV_OBJ_FLAG_CLICKABLE);
}

// index: in s_tiles; place: in the layout
void buildTile(lv_obj_t* parent, uint8_t tpl, uint8_t index, const TftSlotConfig& sc, uint8_t place) {
  Tile& t = s_tiles[index];
  t = Tile();
  t.slot  = index;
  t.ch    = sc.primary_ch;
  t.ch2   = (sc.secondary_ch == sc.primary_ch) ? TFT_CH_NONE : sc.secondary_ch;
  t.gw    = sc.gateway;
  t.flags = sc.flags;
  t.param = sc.param;
  t.f1    = tftPrimaryField(sc.field_sel);
  t.f2    = tftSecondaryField(sc.field_sel);

  int32_t x, y, w, h;
  tileRect(tpl, place, x, y, w, h, t.size);

  // effective kind from the channel, unless the slot says otherwise
  TftChSnap s;
  const bool have_ch = (t.ch != TFT_CH_NONE) && readTile(t, t.ch, s) &&
                       s.kind != TFT_CK_NONE;
  t.seen = have_ch ? s.kind : static_cast<uint8_t>(TFT_CK_NONE);
  t.kind = sc.tile_kind;
  if (t.kind == TFT_TILE_AUTO) {
    t.kind = have_ch ? defaultTileKind(s) : static_cast<uint8_t>(TFT_TILE_SENSOR);
  }
  const bool scene = t.kind == TFT_TILE_SCENE && t.param;
  if (t.kind != TFT_TILE_CLOCK && t.kind != TFT_TILE_SYS_ACTION && !scene && (t.ch == TFT_CH_NONE || t.kind == TFT_TILE_SCENE)) {
    // empty slot: leave a quiet placeholder so the grid keeps its shape
    lv_obj_t* ph = mkPanel(parent, x, y, w, h, COL_BG);
    lv_obj_set_style_border_color(ph, lv_color_hex(0x1A222C), 0);
    return;
  }
  if (have_ch && t.f2 == TFT_FLD_SECONDARY && t.kind == TFT_TILE_SENSOR &&
      !s.has(1) && t.ch2 == TFT_CH_NONE) {
    t.f2 = defaultSecondaryField(s);   // default nibble on a one-value sensor
  }
  t.tap  = effectiveTap(sc.tap_action, t.kind, false);
  t.hold = effectiveTap(sc.hold_action, t.kind, true);
  t.accent = accentColor(sc.color_id, t.kind == TFT_TILE_SWITCH ? COL_ON : COL_ACCENT);
  TftSceneInfo info = {};
  if (scene) {                                 // it has no channel
    t.ch = t.ch2 = TFT_CH_NONE;
    tftSceneInfo(t.param, info);
    if (!sc.color_id) t.accent = accentColor(info.color_id, COL_ACCENT);
  }

  // title: label override, channel name, or a fixed text
  if (sc.label[0]) {
    snprintf(t.title, sizeof(t.title), "%s", sc.label);
  } else if (scene) {
    if (info.name[0]) snprintf(t.title, sizeof(t.title), "%s", info.name);
    else              snprintf(t.title, sizeof(t.title), "Scene %u", t.param);
  } else if (t.kind == TFT_TILE_CLOCK) {
    snprintf(t.title, sizeof(t.title), "Clock");
  } else if (t.kind == TFT_TILE_SYS_ACTION) {
    snprintf(t.title, sizeof(t.title), "%s",
             t.param == TFT_ACT_REBOOT ? "Gateway" : "Zigbee");
  } else if (!(t.gw ? tftRemoteName(t.gw, t.ch, t.title, sizeof(t.title))
                    : tftBridgeChannelName(t.ch, t.title, sizeof(t.title))) || !t.title[0]) {
    snprintf(t.title, sizeof(t.title), "Channel %u", t.ch);
  }

  t.card = mkPanel(parent, x, y, w, h, COL_PANEL);
  lv_obj_set_style_bg_color(t.card, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
  lv_obj_add_flag(t.card, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(t.card, tileEventCb, LV_EVENT_SHORT_CLICKED,
                      reinterpret_cast<void*>(static_cast<uintptr_t>(index)));
  lv_obj_add_event_cb(t.card, tileEventCb, LV_EVENT_LONG_PRESSED,
                      reinterpret_cast<void*>(static_cast<uintptr_t>(index)));

  const bool show_icon = !(sc.flags & TFT_SLOT_FLAG_HIDE_ICON) &&
                         t.kind != TFT_TILE_CLOCK && !(scene && !info.icon);

  if (t.size == 3) {
    // ---- list row: icon | name / sub | value -----------------------------
    int32_t tx = 12;
    if (show_icon) {
      t.icon = mkLabel(t.card, &z2s_font_22, COL_MUTED, LV_SYMBOL_DUMMY);
      lv_obj_align(t.icon, LV_ALIGN_LEFT_MID, 12, 0);
      tx = 46;
    }
    t.name = mkLabel(t.card, &z2s_font_16, COL_TEXT, t.title);
    setOneLine(t.name, 250);
    lv_obj_set_pos(t.name, tx, 5);
    t.sub = mkLabel(t.card, &z2s_font_14, COL_MUTED, "");
    setOneLine(t.sub, 250);
    lv_obj_set_pos(t.sub, tx, 27);
    t.value = mkLabel(t.card, &z2s_font_22, COL_TEXT, "--");
    lv_obj_align(t.value, LV_ALIGN_RIGHT_MID, -14, 0);
  } else if (t.size >= 4) {
    // ---- panel: name on top, value below it, sub line right of it ---------
    const int32_t bar = (t.kind == TFT_TILE_SLIDER) ? 8 : 0;
    t.name = mkLabel(t.card, &z2s_font_14, COL_MUTED, t.title);
    setOneLine(t.name, w - 18);
    lv_obj_set_pos(t.name, 9, 7);
    t.value = mkLabel(t.card, &z2s_font_22, COL_TEXT, "--");
    lv_obj_align(t.value, LV_ALIGN_BOTTOM_LEFT, 9, -8 - bar);
    if (t.size == 5) {
      t.sub = mkLabel(t.card, &z2s_font_14, COL_MUTED, "");
      setOneLine(t.sub, w * 45 / 100);
      lv_obj_set_style_text_align(t.sub, LV_TEXT_ALIGN_RIGHT, 0);
      lv_obj_align(t.sub, LV_ALIGN_BOTTOM_RIGHT, -9, -11 - bar);
    }
    if (bar) buildBar(t, w - 18);
  } else {
    // ---- card: icon + name on top, big value, sub line at the bottom ----
    const int32_t pad = (t.size == 0) ? 8 : 10;
    int32_t name_x = pad;
    if (show_icon) {
      t.icon = mkLabel(t.card, (t.size == 2) ? &z2s_font_28 : &z2s_font_16, COL_MUTED,
                       LV_SYMBOL_DUMMY);
      lv_obj_set_pos(t.icon, pad, pad - 2);
      name_x = pad + ((t.size == 2) ? 38 : 24);
    }
    t.name = mkLabel(t.card, (t.size == 2) ? &z2s_font_16 : &z2s_font_14, COL_MUTED, t.title);
    setOneLine(t.name, w - name_x - pad);
    lv_obj_set_pos(t.name, name_x, (t.size == 2) ? pad + 6 : pad);

    t.value = mkLabel(t.card, &z2s_font_28, COL_TEXT, "--");
    lv_label_set_long_mode(t.value, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(t.value, w - 2 * pad);
    if (t.size == 2) lv_obj_align(t.value, LV_ALIGN_LEFT_MID, pad, -4);
    else             lv_obj_align(t.value, LV_ALIGN_LEFT_MID, pad, 2);

    t.sub = mkLabel(t.card, (t.size == 2) ? &z2s_font_16 : &z2s_font_14, COL_MUTED, "");
    setOneLine(t.sub, w - 2 * pad);
    lv_obj_align(t.sub, LV_ALIGN_BOTTOM_LEFT, pad, -pad + ((t.kind == TFT_TILE_SLIDER) ? -6 : 0));

    if (t.kind == TFT_TILE_SLIDER) {
      buildBar(t, w - 2 * pad);
    }
  }

  if (t.kind == TFT_TILE_SYS_ACTION && t.icon) {
    setText(t.icon, t.param == TFT_ACT_REBOOT ? LV_SYMBOL_REFRESH : LV_SYMBOL_PLUS);
  }
  if (scene && t.icon) {
    setText(t.icon, sceneIcon(info.icon));
    setTextColor(t.icon, t.accent);
  }
  refreshTile(t);
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
uint8_t enabledPageCount() {
  uint8_t n = 0;
  for (uint8_t p = 0; p < TFT_MAX_PAGES; ++p) {
    if (layout().pages[p].template_id != TFT_TPL_DISABLED) ++n;
  }
  return n;
}

int8_t nextEnabledPage(int8_t after) {
  for (uint8_t k = 1; k <= TFT_MAX_PAGES; ++k) {
    const int8_t p = static_cast<int8_t>((after + k + TFT_MAX_PAGES) % TFT_MAX_PAGES);
    if (layout().pages[p].template_id != TFT_TPL_DISABLED) return p;
  }
  return -1;
}

void pageBuild(lv_obj_t* parent, uint8_t page_index) {
  s_page_idx   = page_index;
  s_tile_count = 0;
  const TftPageConfig& pg = layout().pages[page_index];
  s_lua = (pg.template_id == TFT_TPL_LUA);
  s_panel = tftIsPanel(pg.template_id);
  if (s_lua) { lpageBuild(parent, page_index); return; }
  if (s_panel) { panelBuild(parent, page_index); return; }
  const uint8_t n = tftTemplateSlotCount(pg.template_id);
  for (uint8_t i = 0; i < n; ++i) {
    s_tile_count = i + 1;   // callbacks of earlier tiles see a valid count
    buildTile(parent, pg.template_id, i, pg.slots[i], i);
  }
}

void pageAddTile(lv_obj_t* parent, uint8_t tpl, uint8_t slot, const TftSlotConfig& sc) {
  if (s_tile_count >= TFT_MAX_SLOTS) return;
  const uint8_t i = s_tile_count++;
  buildTile(parent, tpl, i, sc, slot);
}

static void pageListCb(lv_event_t* e) {
  showView(VIEW_PAGE, static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))));
}

void pageListBuild(lv_obj_t* parent, uint8_t current) {
  constexpr int32_t COLS = 3, W = 149, H = 52;
  static_assert(TFT_MAX_PAGES <= 12, "the page list is a 3 x 4 grid");
  uint8_t i = 0;
  for (uint8_t p = 0; p < TFT_MAX_PAGES; ++p) {
    const TftPageConfig& pg = layout().pages[p];
    if (pg.template_id == TFT_TPL_DISABLED) continue;

    // same order as the top bar: the script's title, the editor's, "Page n"
    char title[TFT_LP_TITLE_LEN] = "";
    uint8_t blocks;
    if (pg.template_id == TFT_TPL_LUA) tftLpPageInfo(p + 1, title, sizeof(title), blocks);
    if (!title[0]) {
      if (pg.title[0]) snprintf(title, sizeof(title), "%s", pg.title);
      else             snprintf(title, sizeof(title), "Page %u", p + 1);
    }

    lv_obj_t* b = mkButton(parent, 7 + (i % COLS) * (W + 8), 8 + (i / COLS) * (H + 7), W, H,
                           nullptr, nullptr, COL_PANEL, pageListCb,
                           reinterpret_cast<void*>(static_cast<uintptr_t>(p)));
    if (p == current) lv_obj_set_style_border_color(b, lv_color_hex(COL_ACCENT), 0);
    char num[4];
    snprintf(num, sizeof(num), "%u", p + 1);
    lv_obj_align(mkLabel(b, &z2s_font_14, COL_MUTED, num), LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t* l = mkLabel(b, &z2s_font_14, COL_TEXT, title);
    setOneLine(l, W - 30 - 6);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 30, 0);
    ++i;
  }
}

void pagePoll() {
  if (s_lua) { lpagePoll(); return; }
  if (s_panel) panelPoll();
  for (uint8_t i = 0; i < s_tile_count; ++i) {
    Tile& t = s_tiles[i];
    if (!t.card) continue;
    if (t.kind == TFT_TILE_CLOCK) continue;   // 1 s tick
    if (t.armed_until && !isArmed(t)) t.armed_until = 0;
    if (t.gw && t.ch != TFT_CH_NONE) {
      // the first state of another gateway's channel: now its kind and name are known
      TftChSnap s;
      if (readTile(t, t.ch, s) && s.kind != TFT_CK_NONE && s.kind != t.seen) {
        showView(VIEW_PAGE, s_page_idx);
        return;
      }
    }
    refreshTile(t);
  }
}

void pageFastPoll() {
  if (s_lua) lpageChangePoll();
}

void pageTick1s() {
  if (s_lua) { lpageTick1s(); return; }
  for (uint8_t i = 0; i < s_tile_count; ++i) {
    Tile& t = s_tiles[i];
    if (t.card && (t.kind == TFT_TILE_CLOCK || t.kind == TFT_TILE_SYS_ACTION)) {
      refreshTile(t);
    }
  }
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
