// ============================================================================
// Z2S TFT - zero-config built-in views: Home, Devices / Channels browser,
// with the lists of the other gateways, System (tabs Info and Actions). UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_remote.h"
#include "tft_ui_internal.h"

namespace tftui {

namespace {

// What the browser lists (s_b_filter): >= 0 one device's channels, or
constexpr int16_t B_DEVICES = -1, B_CHANNELS = -2,
                  B_GATEWAYS = -3,      // the other gateways
                  B_REMOTE = -4;        // the channels of one of them, s_b_gw

// ===========================================================================
// HOME
// ===========================================================================
struct HomeCard {
  lv_obj_t* card  = nullptr;
  lv_obj_t* icon  = nullptr;
  lv_obj_t* name  = nullptr;
  lv_obj_t* value = nullptr;
  lv_obj_t* sub   = nullptr;
  uint8_t   ch    = TFT_CH_NONE;
  uint8_t   shortcut = 0;      // 0 = channel, 1 = pair zigbee, 2 = all channels
  char      title[TFT_NAME_LEN] = {};
};

lv_obj_t* s_h_clock  = nullptr;
lv_obj_t* s_h_ampm   = nullptr;
lv_obj_t* s_h_date   = nullptr;
lv_obj_t* s_h_dot[3] = {};
lv_obj_t* s_h_txt[3] = {};
lv_obj_t* s_h_summary = nullptr;
HomeCard  s_h_cards[2];

void homeCardCb(lv_event_t* e) {
  HomeCard* c = static_cast<HomeCard*>(lv_event_get_user_data(e));
  if (!c) return;
  switch (c->shortcut) {
    case 1: systemSetTab(SYS_ACTIONS); showView(VIEW_SYSTEM); return;
    case 2: openBrowserChannels(B_CHANNELS); return;
    case 3: systemSetTab(SYS_INFO); showView(VIEW_SYSTEM); return;
    default: channelTap(0, c->ch, c->title, TFT_TAP_AUTO); return;
  }
}

void homeCardRefresh(HomeCard& c) {
  if (c.shortcut == 1) {
    const TftSysSnap& sy = sys();
    char buf[24];
    if (sy.zb_open) {
      snprintf(buf, sizeof(buf), "%u:%02u", sy.zb_open_left / 60U, sy.zb_open_left % 60U);
      setText(c.value, buf);
      setTextColor(c.value, COL_ON);
    } else {
      setText(c.value, "Pair");
      setTextColor(c.value, COL_TEXT);
    }
    return;
  }
  if (c.shortcut == 2) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%u", sys().channels);
    setText(c.value, buf);
    return;
  }
  if (c.shortcut == 3) {
    char buf[24];
    fmtUptime(buf, sizeof(buf), sys().uptime_s);
    setText(c.value, buf);
    return;
  }

  TftChSnap s;
  if (!tftBridgeReadChannel(c.ch, s) || s.kind == TFT_CK_NONE) {
    setText(c.value, "--");
    setText(c.sub, "channel missing");
    return;
  }
  char val[32], sub[48];
  sub[0] = '\0';
  fmtField(val, sizeof(val), s, TFT_FLD_DEFAULT, true);
  const uint8_t f2 = defaultSecondaryField(s);
  if (s.kind == TFT_CK_HVAC) {
    char sp[16], st[16];
    fmtField(sp, sizeof(sp), s, TFT_FLD_SECONDARY, false);
    fmtState(st, sizeof(st), s, false);
    snprintf(sub, sizeof(sub), LV_SYMBOL_RIGHT " %s\xC2\xB0  %s", sp, st);
  } else if (f2 != TFT_FLD_NONE) {
    fmtField(sub, sizeof(sub), s, f2, true);
  }
  if (!s.online) snprintf(sub, sizeof(sub), LV_SYMBOL_WARNING " offline");
  setText(c.value, val);
  setTextColor(c.value, s.online ? (s.on && s.kind == TFT_CK_RELAY ? COL_ON : COL_TEXT) : COL_DIM);
  setText(c.sub, sub);
  setText(c.icon, kindSymbol(s));
}

void homeCardBuild(lv_obj_t* parent, HomeCard& c, int32_t x, int32_t y, uint8_t ch,
                   uint8_t fallback_shortcut) {
  c = HomeCard();
  c.ch = ch;
  c.shortcut = (ch == TFT_CH_NONE) ? fallback_shortcut : 0;
  // no-Zigbee mode: "Pair Zigbee" makes no sense, offer System instead
  if (c.shortcut == 1 && tftBridgeZigbeeDisabled()) c.shortcut = 3;

  c.card = mkPanel(parent, x, y, 200, 110, COL_PANEL);
  lv_obj_set_style_bg_color(c.card, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
  lv_obj_add_flag(c.card, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(c.card, homeCardCb, LV_EVENT_CLICKED, &c);

  const char* icon = LV_SYMBOL_DUMMY;
  if (c.shortcut == 1)      { snprintf(c.title, sizeof(c.title), "Pair Zigbee");  icon = LV_SYMBOL_PLUS; }
  else if (c.shortcut == 2) { snprintf(c.title, sizeof(c.title), "All channels"); icon = LV_SYMBOL_LIST; }
  else if (c.shortcut == 3) { snprintf(c.title, sizeof(c.title), "System");       icon = LV_SYMBOL_SETTINGS; }
  else if (!tftBridgeChannelName(ch, c.title, sizeof(c.title)) || !c.title[0]) {
    snprintf(c.title, sizeof(c.title), "Channel %u", ch);
  }

  c.icon = mkLabel(c.card, &z2s_font_16, COL_MUTED, icon);
  lv_obj_set_pos(c.icon, 10, 8);
  c.name = mkLabel(c.card, &z2s_font_14, COL_MUTED, c.title);
  setOneLine(c.name, 150);
  lv_obj_set_pos(c.name, 36, 9);
  c.value = mkLabel(c.card, &z2s_font_28, COL_TEXT, "--");
  lv_obj_align(c.value, LV_ALIGN_LEFT_MID, 10, 4);
  c.sub = mkLabel(c.card, &z2s_font_14, COL_MUTED,
                  c.shortcut == 1 ? "permit join 180 s" :
                  (c.shortcut == 2 ? "browse and control" :
                  (c.shortcut == 3 ? "uptime, diagnostics" : "")));
  setOneLine(c.sub, 180);
  lv_obj_align(c.sub, LV_ALIGN_BOTTOM_LEFT, 10, -8);
  homeCardRefresh(c);
}

void homeHealth() {
  const TftSysSnap& sy = sys();
  char buf[48];

  char hhmm[12], ampm[4];
  fmtClock(hhmm, sizeof(hhmm), ampm, sizeof(ampm), sy.now,
           (layout().display.flags & TFT_DISP_FLAG_24H_CLOCK) != 0);
  setText(s_h_clock, hhmm);
  setText(s_h_ampm, ampm);
  lv_obj_align_to(s_h_ampm, s_h_clock, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -12);
  fmtDate(buf, sizeof(buf), sy.now);
  setText(s_h_date, buf);

  // C6 / Supla / Wi-Fi
  setTextColor(s_h_dot[0], sy.zb_ready ? COL_ON : COL_ALERT);   // hidden when Zigbee is off
  setTextColor(s_h_dot[1], sy.supla_ready ? COL_ON : COL_WARN);
  setTextColor(s_h_dot[2], sy.wifi_up ? COL_ON : COL_ALERT);
  setText(s_h_txt[2], sy.ip[0] ? sy.ip : "no network");

  if (sy.zb_disabled) {
    snprintf(buf, sizeof(buf), "Zigbee off  " "\xE2\x80\xA2" "  %u channels", sy.channels);
  } else {
    snprintf(buf, sizeof(buf), "Zigbee %u/%u online  " "\xE2\x80\xA2" "  %u channels",
             sy.dev_online, sy.dev_total, sy.channels);
  }
  setText(s_h_summary, buf);
}

// ===========================================================================
// BROWSER
// ===========================================================================
constexpr uint8_t ROWS = 4;

struct Row {
  lv_obj_t* row   = nullptr;
  lv_obj_t* icon  = nullptr;
  lv_obj_t* name  = nullptr;
  lv_obj_t* sub   = nullptr;
  lv_obj_t* value = nullptr;
  uint8_t   id    = 0xFF;   // device index or channel number
  char      title[TFT_NAME_LEN] = {};
};

int16_t   s_b_filter = B_DEVICES;
uint8_t   s_b_gw     = 0;               // 1..4 with B_REMOTE, else 0
uint16_t  s_b_page   = 0;
uint16_t  s_b_total  = 0;
uint8_t   s_b_poll_div = 0;
char      s_b_dev_name[TFT_NAME_LEN] = {};
Row       s_rows[ROWS];
lv_obj_t* s_b_pagelbl = nullptr;
lv_obj_t* s_b_list    = nullptr;

// Channels of the other gateway, a copy of the list tft_remote.cpp got
TftRemoteItem* s_r_item   = nullptr;    // LVGL pool (PSRAM)
uint16_t       s_r_count  = 0;
uint8_t        s_r_gw     = 0;          // the gateway they belong to
enum RemoteList : uint8_t { R_ASKED, R_READY, R_FAILED };
RemoteList     s_r_state  = R_FAILED;
uint32_t       s_r_since  = 0;          // lv_tick of the last request
constexpr uint32_t R_AGAIN_MS = 5000;   // after a failure, or when the web editor asked another one

void browserFill();

// Rows and header buttons live inside the area browserFill() rebuilds: never
// delete them from their own event, rebuild on the next timer pass instead
void browserFillAsyncCb(void*) {
  if (activeView() == VIEW_BROWSER) browserFill();   // user may have left already
}
void browserRefill() { lv_async_call(browserFillAsyncCb, nullptr); }

// ---- channels of another gateway -------------------------------------------
bool anyGateway() {
  char host[TFT_REMOTE_HOST_LEN];
  for (uint8_t gw = 1; gw <= TFT_REMOTE_MAX; ++gw) {
    tftRemoteHost(gw, host, sizeof(host));
    if (host[0]) return true;
  }
  return false;
}

void remoteAsk() {
  s_r_state = R_ASKED;
  s_r_since = lv_tick_get();
  tftRemoteRequestList(s_b_gw);
}

void remoteDrop() {
  lv_free(s_r_item);
  s_r_item  = nullptr;
  s_r_count = 0;
  s_r_gw    = 0;
}

void remoteOpen(uint8_t gw) {
  s_b_gw = gw;
  if (s_r_gw != gw) remoteDrop();       // else the old list shows until the new one is here
  remoteAsk();
}

// States for the rows: all channels, or the 64 around the page
void remoteWatch() {
  uint8_t ch[TFT_REMOTE_BROWSE_MAX];
  uint8_t n = 0;
  const uint16_t at = s_b_page * ROWS;
  for (uint16_t i = at - at % TFT_REMOTE_BROWSE_MAX; i < s_r_count && n < TFT_REMOTE_BROWSE_MAX; ++i)
    ch[n++] = s_r_item[i].ch;
  tftRemoteBrowse(s_b_gw, ch, n);
}

// true = something to show has changed
bool remoteListPoll() {
  const uint32_t age = lv_tick_get() - s_r_since;
  if (s_r_state == R_FAILED) {
    if (age >= R_AGAIN_MS) remoteAsk();
    return false;
  }
  if (s_r_state == R_READY) return false;
  switch (tftRemoteListState(s_b_gw)) {
    case TFT_REMOTE_LIST_READY: {
      const uint16_t n = tftRemoteListCount(s_b_gw);
      TftRemoteItem* item = n ? static_cast<TftRemoteItem*>(lv_malloc(n * sizeof(TftRemoteItem))) : nullptr;
      uint16_t k = 0;
      while (item && k < n && tftRemoteListItem(s_b_gw, k, item[k])) ++k;
      const bool same = k == s_r_count && s_r_gw == s_b_gw &&
                        (!k || memcmp(item, s_r_item, k * sizeof(TftRemoteItem)) == 0);
      lv_free(s_r_item);
      s_r_item  = item;
      s_r_count = k;
      s_r_gw    = s_b_gw;
      s_r_state = R_READY;
      return !same || !k;
    }
    case TFT_REMOTE_LIST_FAILED:
      s_r_state = R_FAILED;
      s_r_since = lv_tick_get();
      return !s_r_count;
    case TFT_REMOTE_LIST_LOADING:
      return false;
    default:                            // the web editor asked another gateway meanwhile
      if (age >= R_AGAIN_MS) remoteAsk();
      return false;
  }
}

void rowCb(lv_event_t* e) {
  Row* r = static_cast<Row*>(lv_event_get_user_data(e));
  if (!r || r->id == 0xFF) return;
  if (s_b_filter == B_GATEWAYS) {
    s_b_filter = B_REMOTE;
    s_b_page = 0;
    remoteOpen(r->id);
    browserRefill();
  } else if (s_b_filter == B_DEVICES) {
    snprintf(s_b_dev_name, sizeof(s_b_dev_name), "%s", r->title);
    s_b_filter = r->id;
    s_b_page = 0;
    browserRefill();
  } else {
    channelTap(s_b_gw, r->id, r->title, TFT_TAP_AUTO);
  }
}

void pageCb(lv_event_t* e) {
  const int32_t d = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  const uint16_t pages = (s_b_total + ROWS - 1) / ROWS;
  if (pages == 0) return;
  if (d < 0) s_b_page = (s_b_page == 0) ? pages - 1 : s_b_page - 1;
  else       s_b_page = (s_b_page + 1 >= pages) ? 0 : s_b_page + 1;
  browserRefill();
}

void segCb(lv_event_t* e) {
  const int32_t which = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  // which: the list to show; Back goes to the one it came from
  s_b_filter = static_cast<int16_t>(which);
  s_b_gw   = 0;
  s_b_page = 0;
  browserRefill();
}

void rowRefreshChannel(Row& r) {
  TftChSnap s;
  const bool known = readChannel(s_b_gw, r.id, s);
  const char* trouble = s_b_gw ? tftRemoteTrouble(s_b_gw) : nullptr;
  if (!known || s.kind == TFT_CK_NONE) {
    setText(r.value, "--");
    setTextColor(r.value, COL_DIM);
    if (s_b_gw) {
      char sub[48];
      snprintf(sub, sizeof(sub), "%s   #%u", trouble ? trouble : known ? "no such channel" : "loading", r.id);
      setText(r.sub, sub);
    }
    return;
  }
  char v[32];
  fmtField(v, sizeof(v), s, TFT_FLD_DEFAULT, true);
  setText(r.value, v);
  uint32_t col = COL_TEXT;
  if (!s.online || trouble) col = COL_DIM;    // trouble: the value is old
  else if ((s.kind == TFT_CK_RELAY || s.kind == TFT_CK_VALVE) && s.on) col = COL_ON;
  else if (s.kind == TFT_CK_HVAC && s.hvac_heating) col = COL_HEAT;
  setTextColor(r.value, col);
  setText(r.icon, kindSymbol(s));

  char sub[48];
  if (trouble) {
    snprintf(sub, sizeof(sub), LV_SYMBOL_WARNING " %s   #%u", trouble, r.id);
  } else if (s_b_gw && tftRemoteWaiting(s_b_gw, r.id)) {
    snprintf(sub, sizeof(sub), "waiting...   #%u", r.id);
  } else if (!s.online) {
    snprintf(sub, sizeof(sub), LV_SYMBOL_WARNING " offline   #%u", r.id);
  } else if (s.kind == TFT_CK_HVAC) {
    char sp[16], st[16];
    fmtField(sp, sizeof(sp), s, TFT_FLD_SECONDARY, false);
    fmtState(st, sizeof(st), s, false);
    snprintf(sub, sizeof(sub), LV_SYMBOL_RIGHT " %s\xC2\xB0  %s   #%u", sp, st, r.id);
  } else {
    char extra[24] = "";
    const uint8_t f2 = defaultSecondaryField(s);
    if (f2 != TFT_FLD_NONE) fmtField(extra, sizeof(extra), s, f2, true);
    if (extra[0]) snprintf(sub, sizeof(sub), "%s   #%u", extra, r.id);
    else          snprintf(sub, sizeof(sub), "#%u", r.id);
  }
  setText(r.sub, sub);
}

void rowRefreshDevice(Row& r, const TftDevSnap& d) {
  char sub[48], val[24];
  snprintf(sub, sizeof(sub), "%u channel%s", d.channels, d.channels == 1 ? "" : "s");
  setText(r.sub, sub);
  if (d.battery <= 100) snprintf(val, sizeof(val), LV_SYMBOL_BATTERY_2 " %u%%", d.battery);
  else                  snprintf(val, sizeof(val), TFT_SYMBOL_PLUG " AC");
  if (d.rssi != 0) {
    const size_t l = strlen(val);
    snprintf(val + l, sizeof(val) - l, "  %d", d.rssi);
  }
  setText(r.value, val);
  setTextColor(r.value, d.online ? COL_TEXT : COL_DIM);
  setTextColor(r.icon, d.online ? COL_ON : COL_ALERT);
}

void rowRefreshGateway(Row& r) {
  const bool  used    = tftRemoteInUse(r.id);      // else nobody has asked it yet
  const char* trouble = used || !tftRemoteHasKey() ? tftRemoteTrouble(r.id) : nullptr;
  char sub[48];
  if (trouble) snprintf(sub, sizeof(sub), LV_SYMBOL_WARNING " %s", trouble);
  else         snprintf(sub, sizeof(sub), "%s", used ? "connected" : "tap to show its channels");
  setText(r.sub, sub);
  setTextColor(r.icon, trouble ? COL_ALERT : used ? COL_ON : COL_MUTED);
}

void browserHeader(lv_obj_t* parent) {
  if (s_b_filter >= 0 || s_b_filter == B_REMOTE) {
    mkButton(parent, 8, 4, 84, 34, LV_SYMBOL_LEFT " Back", &z2s_font_14, COL_PANEL,
             segCb, reinterpret_cast<void*>(static_cast<intptr_t>(
                 s_b_filter == B_REMOTE ? B_GATEWAYS : B_DEVICES)));
    lv_obj_t* l = mkLabel(parent, &z2s_font_16, COL_TEXT, s_b_dev_name);
    setOneLine(l, 210);
    lv_obj_set_pos(l, 102, 12);
  } else {
    static const char* const SEG[3] = { "Devices", "Channels", "Gateways" };
    const uint8_t n = anyGateway() ? 3 : 2;
    for (uint8_t i = 0; i < n; ++i) {
      const int16_t filter = static_cast<int16_t>(B_DEVICES - i);
      const bool on = s_b_filter == filter;
      lv_obj_t* b = mkButton(parent, 8 + i * 103, 4, 99, 34, SEG[i],
                             &z2s_font_14, on ? COL_ACCENT : COL_PANEL, segCb,
                             reinterpret_cast<void*>(static_cast<intptr_t>(filter)));
      if (on) setTextColor(lv_obj_get_child(b, 0), COL_BG);
    }
  }
  s_b_pagelbl = mkLabel(parent, &z2s_font_14, COL_MUTED, "");
  lv_obj_set_width(s_b_pagelbl, 52);
  lv_obj_set_style_text_align(s_b_pagelbl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_b_pagelbl, 316, 13);
  mkButton(parent, 372, 4, 48, 34, LV_SYMBOL_LEFT, &z2s_font_16, COL_PANEL, pageCb,
           reinterpret_cast<void*>(static_cast<intptr_t>(-1)));
  mkButton(parent, 424, 4, 48, 34, LV_SYMBOL_RIGHT, &z2s_font_16, COL_PANEL, pageCb,
           reinterpret_cast<void*>(static_cast<intptr_t>(1)));
}

void browserFill() {
  lv_obj_t* parent = lv_obj_get_parent(s_b_list);
  lv_obj_clean(parent);

  // the gateway was removed in the web GUI
  if (s_b_filter == B_REMOTE) tftRemoteHost(s_b_gw, s_b_dev_name, sizeof(s_b_dev_name));
  if ((s_b_filter == B_REMOTE && !s_b_dev_name[0]) || (s_b_filter == B_GATEWAYS && !anyGateway())) {
    s_b_filter = anyGateway() ? B_GATEWAYS : B_CHANNELS;
    s_b_gw = 0;
  }
  const bool devices  = s_b_filter == B_DEVICES;
  const bool gateways = s_b_filter == B_GATEWAYS;
  const bool remote   = s_b_filter == B_REMOTE;
  const int16_t own   = s_b_filter == B_CHANNELS ? -1 : s_b_filter;   // for the bridge
  uint8_t gw_ids[TFT_REMOTE_MAX];
  if (gateways) {
    char host[TFT_REMOTE_HOST_LEN];
    s_b_total = 0;
    for (uint8_t gw = 1; gw <= TFT_REMOTE_MAX; ++gw) {
      tftRemoteHost(gw, host, sizeof(host));
      if (host[0]) gw_ids[s_b_total++] = gw;
    }
  } else if (remote) {
    s_b_total = s_r_count;
  } else {
    s_b_total = devices ? tftBridgeDeviceCount() : tftBridgeChannelCount(own);
  }
  const uint16_t pages = (s_b_total + ROWS - 1) / ROWS;
  if (s_b_page >= pages) s_b_page = pages ? pages - 1 : 0;

  if (remote) remoteWatch();
  else        tftRemoteBrowse(0, nullptr, 0);

  topBarSetTitle(devices ? "Devices" : gateways ? "Other gateways" :
                 s_b_filter == B_CHANNELS ? "All channels" : "Channels");
  browserHeader(parent);

  char buf[16];
  snprintf(buf, sizeof(buf), "%u/%u", pages ? s_b_page + 1 : 0, pages);
  setText(s_b_pagelbl, buf);

  s_b_list = lv_obj_create(parent);
  lv_obj_remove_style_all(s_b_list);
  lv_obj_set_pos(s_b_list, 0, 42);
  lv_obj_set_size(s_b_list, SCR_W, CONTENT_H - 42);
  lv_obj_remove_flag(s_b_list, LV_OBJ_FLAG_SCROLLABLE);

  TftDevSnap devs[ROWS];
  uint8_t ids[ROWS];
  uint8_t n = 0;
  static_assert(TFT_REMOTE_MAX <= ROWS, "the gateways fit on one page");
  if (devices) {
    n = tftBridgeListDevices(s_b_page * ROWS, devs, ROWS);
  } else if (gateways) {
    for (n = 0; n < s_b_total; ++n) ids[n] = gw_ids[n];
  } else if (remote) {
    for (uint16_t i = s_b_page * ROWS; i < s_r_count && n < ROWS; ++i) ids[n++] = s_r_item[i].ch;
  } else {
    n = tftBridgeListChannels(own, s_b_page * ROWS, ids, ROWS);
  }

  if (n == 0) {
    const char* why = "No channels.";
    if (devices) why = "No Zigbee devices yet.\nUse System " LV_SYMBOL_RIGHT " Permit Join.";
    else if (remote && !tftRemoteHasKey())
      why = "No link key yet.\nWeb GUI " LV_SYMBOL_RIGHT " Gateway " LV_SYMBOL_RIGHT " Gateway Link";
    else if (remote && s_r_state == R_ASKED)  why = "Loading the channels...";
    else if (remote && s_r_state == R_FAILED) why = "No answer from this gateway.\nTrying again...";
    lv_obj_t* l = mkLabel(s_b_list, &z2s_font_16, COL_MUTED, why);
    lv_obj_center(l);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  }

  for (uint8_t i = 0; i < ROWS; ++i) {
    Row& r = s_rows[i];
    r = Row();
    if (i >= n) continue;

    r.row = mkPanel(s_b_list, 8, 2 + i * 50, 464, 46, COL_PANEL);
    lv_obj_set_style_bg_color(r.row, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
    lv_obj_add_flag(r.row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r.row, rowCb, LV_EVENT_CLICKED, &r);

    r.icon = mkLabel(r.row, &z2s_font_16, COL_MUTED, devices || gateways ? "\xE2\x80\xA2" : LV_SYMBOL_DUMMY);
    lv_obj_align(r.icon, LV_ALIGN_LEFT_MID, 12, 0);

    if (devices) {
      r.id = devs[i].index;
      snprintf(r.title, sizeof(r.title), "%s", devs[i].name);
    } else if (gateways) {
      r.id = ids[i];
      tftRemoteHost(r.id, r.title, sizeof(r.title));
    } else if (remote) {
      const TftRemoteItem& it = s_r_item[s_b_page * ROWS + i];
      r.id = it.ch;
      if (it.name[0]) snprintf(r.title, sizeof(r.title), "%s", it.name);
      else            snprintf(r.title, sizeof(r.title), "Channel %u", r.id);
      TftChSnap s;                      // until its state is here
      s.kind = it.kind;
      setText(r.icon, kindSymbol(s));
    } else {
      r.id = ids[i];
      if (!tftBridgeChannelName(r.id, r.title, sizeof(r.title)) || !r.title[0]) {
        snprintf(r.title, sizeof(r.title), "Channel %u", r.id);
      }
    }

    r.name = mkLabel(r.row, &z2s_font_16, COL_TEXT, r.title);
    setOneLine(r.name, 270);
    lv_obj_set_pos(r.name, 40, 3);
    r.sub = mkLabel(r.row, &z2s_font_14, COL_MUTED, "");
    setOneLine(r.sub, 270);
    lv_obj_set_pos(r.sub, 40, 24);
    r.value = mkLabel(r.row, devices ? &z2s_font_14 : &z2s_font_16, COL_TEXT, "");
    lv_obj_align(r.value, LV_ALIGN_RIGHT_MID, -12, 0);

    if (devices || gateways) {
      if (devices) rowRefreshDevice(r, devs[i]);
      else         rowRefreshGateway(r);
      lv_obj_t* chev = mkLabel(r.row, &z2s_font_14, COL_DIM, LV_SYMBOL_RIGHT);
      lv_obj_align(chev, LV_ALIGN_RIGHT_MID, -2, 0);
      lv_obj_align(r.value, LV_ALIGN_RIGHT_MID, -20, 0);
    } else {
      rowRefreshChannel(r);
    }
  }
}

// ===========================================================================
// SYSTEM
// ===========================================================================
SysTab    s_s_tab       = SYS_INFO;
lv_obj_t* s_s_net       = nullptr;     // Info: values, one line per row
lv_obj_t* s_s_mem       = nullptr;
lv_obj_t* s_s_pair_btn  = nullptr;     // Actions
lv_obj_t* s_s_pair_lbl  = nullptr;
lv_obj_t* s_s_pair_bar  = nullptr;
lv_obj_t* s_s_pair_info = nullptr;
TwoTapBtn s_s_reboot;
TwoTapBtn s_s_config;
uint16_t  s_s_open_total = 180;

void sysTabCb(lv_event_t* e) {
  systemSetTab(static_cast<SysTab>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))));
  showView(VIEW_SYSTEM);
}

void pairCb(lv_event_t*) {
  const bool open = sys().zb_open;
  if (sys().zb_disabled) {
    toast("Zigbee is off (coprocessor mode: none)");
    return;
  }
  if (!sys().zb_ready && !open) {
    toast("Zigbee is not ready (C6 offline?)");
    return;
  }
  sendCmd(0xFF, TFT_ACT_PERMIT_JOIN, open ? 0 : 180);
  s_s_open_total = 180;
  toast(open ? "Closing Zigbee network" : "Zigbee pairing open for 180 s");
}

void rebootCb(lv_event_t*) {
  if (twoTapClick(s_s_reboot)) sendCmd(0xFF, TFT_ACT_REBOOT, 0);
}

void configCb(lv_event_t*) {
  if (sys().cfg_locked) {
    toast("Not available: Supla identity locked");
    return;
  }
  if (twoTapClick(s_s_config)) sendCmd(0xFF, TFT_ACT_CONFIG_MODE, 0);
}

void actionsRefresh() {
  const TftSysSnap& sy = sys();
  char buf[64];

  // pairing
  if (sy.zb_disabled) {
    snprintf(buf, sizeof(buf), LV_SYMBOL_CLOSE "  Zigbee off");
    lv_obj_set_style_bg_color(s_s_pair_btn, lv_color_hex(COL_PANEL), 0);
    setHidden(s_s_pair_bar, true);
  } else if (sy.zb_open) {
    snprintf(buf, sizeof(buf), LV_SYMBOL_STOP "  Stop pairing  %u:%02u",
             sy.zb_open_left / 60U, sy.zb_open_left % 60U);
    lv_obj_set_style_bg_color(s_s_pair_btn, lv_color_hex(0x14532D), 0);
    if (sy.zb_open_left > s_s_open_total) s_s_open_total = sy.zb_open_left;
    const int32_t pct = s_s_open_total ? (sy.zb_open_left * 100) / s_s_open_total : 0;
    if (lv_bar_get_value(s_s_pair_bar) != pct) lv_bar_set_value(s_s_pair_bar, pct, LV_ANIM_OFF);
    setHidden(s_s_pair_bar, false);
  } else {
    snprintf(buf, sizeof(buf), LV_SYMBOL_PLUS "  Permit Join (180 s)");
    lv_obj_set_style_bg_color(s_s_pair_btn, lv_color_hex(COL_PANEL_HI), 0);
    setHidden(s_s_pair_bar, true);
  }
  setText(s_s_pair_lbl, buf);

  if (sy.zb_disabled)    snprintf(buf, sizeof(buf), "Local channels only");
  else if (sy.last_joined[0]) snprintf(buf, sizeof(buf), "Last joined: %s", sy.last_joined);
  else if (!sy.zb_ready) snprintf(buf, sizeof(buf), LV_SYMBOL_WARNING " Zigbee not ready");
  else                   snprintf(buf, sizeof(buf), "Put the device in pairing mode");
  setText(s_s_pair_info, buf);

  twoTapTick(s_s_reboot);
  twoTapTick(s_s_config);
}

void infoRefresh() {
  const TftSysSnap& sy = sys();
  char up[24], zb[40], buf[256];
  fmtUptime(up, sizeof(up), sy.uptime_s);
  if (sy.zb_disabled) snprintf(zb, sizeof(zb), "off, %u ch", sy.channels);
  else snprintf(zb, sizeof(zb), "%s, %u/%u, %u ch", sy.zb_ready ? "up" : "C6 DOWN",
                sy.dev_online, sy.dev_total, sy.channels);
  snprintf(buf, sizeof(buf), "%s\n%s %d dBm\n%s (%d)\n%s\n%s\n%s",
           sy.ip[0] ? sy.ip : "-",
           sy.wifi_up ? "up" : "down", sy.wifi_rssi,
           sy.supla_ready ? "registered" : "not ready", sy.supla_status,
           zb, up, sy.fw);
  setText(s_s_net, buf);

  lv_mem_monitor_t mon{};
  lv_mem_monitor(&mon);
  snprintf(buf, sizeof(buf), "%lu KB\n%lu KB\n%lu KB\n%lu KB\n%u%% of %lu KB",
           (unsigned long)(sy.sram_free / 1024U), (unsigned long)(sy.sram_min / 1024U),
           (unsigned long)(sy.sram_largest / 1024U), (unsigned long)(sy.psram_free / 1024U),
           static_cast<unsigned>(mon.used_pct), (unsigned long)(mon.total_size / 1024U));
  setText(s_s_mem, buf);
}

// Panel with a column of names and a column of values; returns the values
lv_obj_t* infoPanel(lv_obj_t* parent, int32_t x, const char* names, int32_t value_x) {
  lv_obj_t* p = mkPanel(parent, x, 44, 228, 192, COL_PANEL);
  lv_obj_t* n = mkLabel(p, &z2s_font_14, COL_MUTED, names);
  lv_obj_t* v = mkLabel(p, &z2s_font_14, COL_TEXT, "");
  lv_obj_t* const both[] = { n, v };
  for (lv_obj_t* l : both) {
    lv_obj_set_pos(l, l == n ? 12 : value_x, 14);
    lv_obj_set_style_text_line_space(l, 11, 0);
  }
  return v;
}

void infoBuild(lv_obj_t* parent) {
  s_s_net = infoPanel(parent, 8, "IP\nWi-Fi\nSupla\nZigbee\nUptime\nFW", 72);
  s_s_mem = infoPanel(parent, 244, "SRAM free\nSRAM lowest\nLargest block\nPSRAM free\nDisplay", 118);
  infoRefresh();
}

// Card with a two-tap button and one line about it
void twoTapCard(lv_obj_t* parent, int32_t x, TwoTapBtn& b, const char* idle, const char* armed,
                const char* note, lv_event_cb_t cb) {
  lv_obj_t* p = mkPanel(parent, x, 156, 228, 80, COL_PANEL);
  b = TwoTapBtn();
  b.idle  = idle;
  b.armed = armed;
  b.sent  = "Restarting...";
  b.btn   = mkButton(p, 10, 8, 208, 42, idle, &z2s_font_16, COL_PANEL_HI, cb, nullptr);
  lv_obj_t* l = mkLabel(p, &z2s_font_14, COL_MUTED, note);
  setOneLine(l, 208);
  lv_obj_set_pos(l, 10, 55);
}

void actionsBuild(lv_obj_t* parent) {
  mkRotateButton(parent, 324, 4, 148, 34);    // right end of the tab row
  lv_obj_t* zb = mkPanel(parent, 8, 44, 228, 104, COL_PANEL);
  s_s_pair_btn = mkButton(zb, 10, 10, 208, 48, nullptr, &z2s_font_16, COL_PANEL_HI, pairCb, nullptr);
  s_s_pair_lbl = mkLabel(s_s_pair_btn, &z2s_font_16, COL_TEXT, "");
  lv_obj_center(s_s_pair_lbl);
  s_s_pair_bar = lv_bar_create(zb);
  lv_obj_set_size(s_s_pair_bar, 208, 6);
  lv_obj_set_pos(s_s_pair_bar, 10, 64);
  lv_bar_set_range(s_s_pair_bar, 0, 100);
  lv_obj_set_style_bg_color(s_s_pair_bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_s_pair_bar, lv_color_hex(COL_ON), LV_PART_INDICATOR);
  s_s_pair_info = mkLabel(zb, &z2s_font_14, COL_MUTED, "");
  setOneLine(s_s_pair_info, 208);
  lv_obj_set_pos(s_s_pair_info, 10, 77);

  lv_obj_t* fw = mkPanel(parent, 244, 44, 228, 104, COL_PANEL);
  if (tftBridgeOtaSupported()) {
    otaSectionBuild(fw, 10);
  } else {
    char buf[96];
    snprintf(buf, sizeof(buf), "Firmware: %s\nThis board is updated over USB.", sys().fw);
    lv_obj_t* l = mkLabel(fw, &z2s_font_14, COL_MUTED, buf);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 208);
    lv_obj_set_pos(l, 10, 12);
  }

  twoTapCard(parent, 8, s_s_config, LV_SYMBOL_SETTINGS "  Config mode", "Tap again: config mode",
             "Stops Zigbee and Lua", configCb);
  twoTapCard(parent, 244, s_s_reboot, LV_SYMBOL_REFRESH "  Reboot Gateway", "Tap again to reboot",
             "Normal restart", rebootCb);
  actionsRefresh();
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
void homeBuild(lv_obj_t* parent) {
  s_h_clock = mkLabel(parent, &z2s_font_72, COL_TEXT, "--:--");
  lv_obj_set_pos(s_h_clock, 14, 6);
  s_h_ampm = mkLabel(parent, &z2s_font_16, COL_MUTED, "");
  s_h_date = mkLabel(parent, &z2s_font_22, COL_MUTED, "");
  lv_obj_set_pos(s_h_date, 18, 92);

  static const char* const NAMES[3] = { "C6", "Supla", "" };
  const bool no_zb = tftBridgeZigbeeDisabled();
  int32_t x = 18;
  for (uint8_t i = 0; i < 3; ++i) {
    s_h_dot[i] = mkLabel(parent, &z2s_font_16, COL_DIM, "\xE2\x80\xA2");
    lv_obj_set_pos(s_h_dot[i], x, 134);
    s_h_txt[i] = mkLabel(parent, &z2s_font_14, COL_TEXT, NAMES[i]);
    lv_obj_set_pos(s_h_txt[i], x + 12, 136);
    if (i == 0 && no_zb) {   // no C6 in no-Zigbee mode: drop its dot
      setHidden(s_h_dot[0], true);
      setHidden(s_h_txt[0], true);
      continue;
    }
    x += (i == 0) ? 52 : 76;
  }

  s_h_summary = mkLabel(parent, &z2s_font_14, COL_MUTED, "");
  lv_obj_set_pos(s_h_summary, 18, 166);

  lv_obj_t* hint = mkLabel(parent, &z2s_font_14, COL_DIM,
                           "Add pages: web GUI " LV_SYMBOL_RIGHT " TFT Display");
  setOneLine(hint, 236);
  lv_obj_set_pos(hint, 18, 210);
  if (enabledPageCount() > 0) setHidden(hint, true);

  const TftDisplaySettings& d = layout().display;
  homeCardBuild(parent, s_h_cards[0], 272, 8,   d.home_ch[0], 1);
  homeCardBuild(parent, s_h_cards[1], 272, 126, d.home_ch[1], 2);
  homeHealth();
}

void homePoll() {
  for (HomeCard& c : s_h_cards) {
    if (c.card && c.shortcut == 0) homeCardRefresh(c);
  }
}

void homeTick1s() {
  homeHealth();
  for (HomeCard& c : s_h_cards) {
    if (c.card && c.shortcut != 0) homeCardRefresh(c);
  }
}

void browserSetFilter(int16_t device_index) {
  if (device_index >= 0) {
    // name for the header
    TftDevSnap d;
    const uint16_t n = tftBridgeDeviceCount();
    s_b_dev_name[0] = '\0';
    for (uint16_t i = 0; i < n; ++i) {
      if (tftBridgeListDevices(i, &d, 1) == 1 && d.index == device_index) {
        snprintf(s_b_dev_name, sizeof(s_b_dev_name), "%s", d.name);
        break;
      }
    }
  }
  s_b_filter = device_index;
  s_b_gw   = 0;
  s_b_page = 0;
}

void browserLeave() { tftRemoteBrowse(0, nullptr, 0); }

void browserBuild(lv_obj_t* parent) {
  s_b_list = lv_obj_create(parent);   // placeholder, browserFill() cleans the parent
  browserFill();
}

void browserPoll() {
  if (s_b_filter == B_REMOTE && remoteListPoll()) {
    browserFill();
    return;
  }
  if (s_b_filter == B_GATEWAYS) {
    for (Row& r : s_rows) if (r.row) rowRefreshGateway(r);
    return;
  }
  if (s_b_filter == B_DEVICES) {
    if (++s_b_poll_div < 4) return;   // device list: once a second
    s_b_poll_div = 0;
    TftDevSnap devs[ROWS];
    const uint8_t n = tftBridgeListDevices(s_b_page * ROWS, devs, ROWS);
    for (uint8_t i = 0; i < ROWS && i < n; ++i) {
      if (s_rows[i].row && s_rows[i].id == devs[i].index) rowRefreshDevice(s_rows[i], devs[i]);
    }
    return;
  }
  for (Row& r : s_rows) {
    if (r.row) rowRefreshChannel(r);
  }
}

void systemSetTab(SysTab tab) { s_s_tab = tab; }

void systemBuild(lv_obj_t* parent) {
  s_s_net = s_s_mem = s_s_pair_btn = nullptr;
  s_s_reboot = s_s_config = TwoTapBtn();
  otaSectionDrop();

  static const char* const TABS[2] = { "Info", "Actions" };
  for (uint8_t i = 0; i < 2; ++i) {
    const bool on = (i == s_s_tab);
    lv_obj_t* b = mkButton(parent, 8 + i * 104, 4, 100, 34, TABS[i], &z2s_font_14,
                           on ? COL_ACCENT : COL_PANEL, sysTabCb,
                           reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
    if (on) setTextColor(lv_obj_get_child(b, 0), COL_BG);
  }
  if (s_s_tab == SYS_ACTIONS) actionsBuild(parent);
  else                        infoBuild(parent);
}

void systemTick1s() {
  if (s_s_net)      infoRefresh();
  if (s_s_pair_btn) actionsRefresh();
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
