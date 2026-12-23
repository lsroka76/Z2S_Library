// ============================================================================
// Z2S TFT - Wi-Fi and Supla data entered on the display, in config mode.
//
//   Set up here --+-- Wi-Fi   network list (or a typed name) > password > test
//                 +-- E-mail
//                 +-- Server
//                 +-- Save and restart
//
// Everything stays in this file until "Save and restart": leaving earlier
// changes nothing. A new network is tried out first. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <new>
#include "tft_ui_internal.h"

#if LV_USE_KEYBOARD

namespace tftui {

namespace {

enum Step : uint8_t { ST_MENU = 0, ST_NETS, ST_NAME, ST_PASS, ST_TEST, ST_EMAIL, ST_SERVER };

constexpr int32_t HEAD_H  = 42;
constexpr int32_t INPUT_H = 40;
constexpr int32_t KB_Y    = HEAD_H + INPUT_H + 6;

struct Setup {
  TftSetupSnap snap;
  TftSetupSnap old;               // the one before
  // entered here, "" = unchanged
  char new_ssid[33]   = {};
  char new_pass[64]   = {};
  char new_email[256] = {};
  char new_server[65] = {};
  bool new_tested     = false;    // the test connected
  // on the way to a new network
  char ssid[33]       = {};
  char pass[64]       = {};
  bool typed_name     = false;

  Step     step       = ST_MENU;
  int8_t   go         = -1;       // step to show on the next tick
  bool     close      = false;
  bool     saving     = false;    // until the answer, then until the restart
  uint16_t seq        = 0;        // request whose answer counts
  uint32_t test_tick  = 0;
  uint8_t  shown      = 0xFF;     // TftSetupState on the test screen
  uint8_t  div        = 0;

  lv_obj_t* root      = nullptr;
  lv_obj_t* ta        = nullptr;
  lv_obj_t* status    = nullptr;
  lv_obj_t* list      = nullptr;
  lv_obj_t* detail    = nullptr;
  lv_obj_t* btn_left  = nullptr;
  lv_obj_t* btn_right = nullptr;
  TwoTapBtn back;
};
Setup* S = nullptr;

// ---------------------------------------------------------------------------
// Keyboard: 48 px keys, digits always there, every printable ASCII character
// ---------------------------------------------------------------------------
#define KB_DIGITS "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n"

const char* const KB_LOWER[] = {
  KB_DIGITS,
  "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
  "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
  "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
  "1#", "@", "-", " ", "_", ".", LV_SYMBOL_OK, ""
};
const char* const KB_UPPER[] = {
  KB_DIGITS,
  "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
  "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
  "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
  "1#", "@", "-", " ", "_", ".", LV_SYMBOL_OK, ""
};
const char* const KB_SPECIAL[] = {
  KB_DIGITS,
  "!", "\"", "#", "$", "%", "&", "'", "(", ")", "*", "\n",
  "+", ",", "-", ".", "/", ":", ";", "<", "=", ">", "\n",
  "?", "@", "[", "\\", "]", "^", "_", "`", LV_SYMBOL_BACKSPACE, "\n",
  "abc", "{", "|", " ", "}", "~", LV_SYMBOL_OK, ""
};

constexpr lv_buttonmatrix_ctrl_t kc(uint32_t width, uint32_t flags = LV_BUTTONMATRIX_CTRL_NO_REPEAT) {
  return static_cast<lv_buttonmatrix_ctrl_t>(width | flags);
}
constexpr uint32_t KF_SPECIAL = static_cast<uint32_t>(LV_BUTTONMATRIX_CTRL_CHECKED) |     // darker
                                static_cast<uint32_t>(LV_BUTTONMATRIX_CTRL_NO_REPEAT);
constexpr lv_buttonmatrix_ctrl_t K1 = kc(2), KS = kc(3, KF_SPECIAL);
constexpr lv_buttonmatrix_ctrl_t KB = kc(3, LV_BUTTONMATRIX_CTRL_CHECKED);    // backspace repeats
#define KB_ROW10 K1, K1, K1, K1, K1, K1, K1, K1, K1, K1
#define KB_BOTTOM KS, K1, K1, kc(6), K1, K1, KS

const lv_buttonmatrix_ctrl_t KB_CTRL_ABC[] = {
  KB_ROW10, KB_ROW10, K1, K1, K1, K1, K1, K1, K1, K1, K1,
  KS, K1, K1, K1, K1, K1, K1, K1, KB,
  KB_BOTTOM
};
const lv_buttonmatrix_ctrl_t KB_CTRL_SPECIAL[] = {
  KB_ROW10, KB_ROW10, KB_ROW10,
  K1, K1, K1, K1, K1, K1, K1, K1, kc(4, LV_BUTTONMATRIX_CTRL_CHECKED),
  KB_BOTTOM
};

// ---------------------------------------------------------------------------
// Checks
// ---------------------------------------------------------------------------
bool emailOk(const char* s) {
  const char* at = strchr(s, '@');
  if (!at || at == s || strchr(at + 1, '@') || strchr(s, ' ')) return false;
  const char* dot = strrchr(at, '.');
  return dot && dot > at + 1 && dot[1];
}

bool serverOk(const char* s) {
  if (!isalnum(static_cast<unsigned char>(*s))) return false;
  const char* dot = nullptr;
  for (; *s; ++s) {
    if (*s == '.') dot = s;
    else if (!isalnum(static_cast<unsigned char>(*s)) && *s != '-') return false;
  }
  return dot && dot[1];
}

const char* ssidNow()   { return S->new_ssid[0]   ? S->new_ssid   : S->snap.ssid; }
const char* emailNow()  { return S->new_email[0]  ? S->new_email  : S->snap.email; }
const char* serverNow() { return S->new_server[0] ? S->new_server : S->snap.server; }
bool changed()  { return S->new_ssid[0] || S->new_email[0] || S->new_server[0]; }
bool wifiSet()  { return S->new_ssid[0] || (S->snap.ssid[0] && S->snap.has_password); }
bool complete() { return wifiSet() && emailNow()[0] && serverNow()[0]; }

void wipe(char* s, size_t n) {
  volatile char* p = s;
  while (n--) *p++ = 0;
}

void go(Step s) { S->go = static_cast<int8_t>(s); }

bool request(uint8_t action) {
  TftSetupRequest r;
  r.action = action;
  if (action == TFT_SETUP_TEST) {
    strlcpy(r.ssid, S->ssid, sizeof(r.ssid));
    strlcpy(r.password, S->pass, sizeof(r.password));
  } else if (action == TFT_SETUP_SAVE) {
    strlcpy(r.ssid, S->new_ssid, sizeof(r.ssid));
    strlcpy(r.password, S->new_pass, sizeof(r.password));
    strlcpy(r.email, S->new_email, sizeof(r.email));
    strlcpy(r.server, S->new_server, sizeof(r.server));
  }
  const uint16_t seq = tftBridgeSetupRequest(r);
  wipe(r.password, sizeof(r.password));
  if (seq) S->seq = seq;
  else     toast("Gateway busy - try again");
  return seq != 0;
}

// The gateway has answered the last request
bool answered() { return S->snap.seq == S->seq; }

// ---------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------
void setBtnText(lv_obj_t* btn, const char* text) { setText(lv_obj_get_child(btn, 0), text); }

void backCb(lv_event_t*) {
  switch (S->step) {
    case ST_MENU:
      if (S->saving) return;
      if (!changed() || twoTapClick(S->back)) S->close = true;
      break;
    case ST_PASS: go(S->typed_name ? ST_NAME : ST_NETS); break;
    case ST_NAME: go(ST_NETS); break;
    case ST_TEST:
      if (!answered() || S->snap.state == TFT_SETUP_TESTING) request(TFT_SETUP_CANCEL);
      go(ST_PASS);
      break;
    default: go(ST_MENU); break;
  }
}

void head(const char* title) {
  S->back = TwoTapBtn();
  S->back.idle  = LV_SYMBOL_LEFT "  Back";
  S->back.armed = "Discard?";
  S->back.sent  = "Discard?";
  S->back.btn   = mkButton(S->root, 4, 3, 92, HEAD_H - 6, S->back.idle, &z2s_font_16,
                           COL_PANEL_HI, backCb, nullptr);
  lv_obj_t* l = mkLabel(S->root, &z2s_font_16, COL_TEXT, title);
  setOneLine(l, SCR_W - 108 - 112);
  lv_obj_align(l, LV_ALIGN_TOP_LEFT, 108, (HEAD_H - 20) / 2);
}

lv_obj_t* wrapped(int32_t y, const lv_font_t* font, uint32_t color) {
  lv_obj_t* l = mkLabel(S->root, font, color, "");
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, SCR_W - 32);
  lv_obj_set_pos(l, 16, y);
  return l;
}

// ---------------------------------------------------------------------------
// Text entry
// ---------------------------------------------------------------------------
void copyInput(char* out, size_t n) {
  const char* s = lv_textarea_get_text(S->ta);
  while (*s == ' ') ++s;
  strlcpy(out, s, n);
  for (size_t l = strlen(out); l && out[l - 1] == ' '; ) out[--l] = '\0';
}

void okCb(lv_event_t*) {
  if (S->go >= 0) return;
  switch (S->step) {
    case ST_NAME: {
      const char* s = lv_textarea_get_text(S->ta);
      if (!s[0]) { toast("Enter the network name"); return; }
      if (strcmp(s, S->ssid) != 0) wipe(S->pass, sizeof(S->pass));
      strlcpy(S->ssid, s, sizeof(S->ssid));
      go(ST_PASS);
    } break;
    case ST_PASS: {
      const char* s = lv_textarea_get_text(S->ta);     // spaces count
      if (strlen(s) < 8) { toast("A Wi-Fi password has at least 8 characters"); return; }
      strlcpy(S->pass, s, sizeof(S->pass));
      if (request(TFT_SETUP_TEST)) go(ST_TEST);
    } break;
    case ST_EMAIL: {
      char t[sizeof(S->new_email)];
      copyInput(t, sizeof(t));
      if (!emailOk(t)) { toast("This is not a complete e-mail address"); return; }
      strlcpy(S->new_email, strcmp(t, S->snap.email) ? t : "", sizeof(S->new_email));
      go(ST_MENU);
    } break;
    case ST_SERVER: {
      char t[sizeof(S->new_server)];
      copyInput(t, sizeof(t));
      if (!serverOk(t)) { toast("Only the server's address, such as svr12.supla.org"); return; }
      strlcpy(S->new_server, strcmp(t, S->snap.server) ? t : "", sizeof(S->new_server));
      go(ST_MENU);
    } break;
    default: break;
  }
}

void eyeCb(lv_event_t* e) {
  const bool hide = !lv_textarea_get_password_mode(S->ta);
  lv_textarea_set_password_mode(S->ta, hide);
  setBtnText(static_cast<lv_obj_t*>(lv_event_get_target(e)),
             hide ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
}

void buildInput(const char* title, const char* text, const char* hint, uint32_t max_len,
                bool password) {
  head(title);

  lv_obj_t* ta = S->ta = lv_textarea_create(S->root);
  lv_obj_remove_style_all(ta);
  lv_obj_set_pos(ta, 8, HEAD_H);
  lv_obj_set_size(ta, SCR_W - 16 - (password ? 64 : 0), INPUT_H);
  lv_obj_set_style_bg_color(ta, lv_color_hex(COL_PANEL), 0);
  lv_obj_set_style_bg_opa(ta, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(ta, 8, 0);
  lv_obj_set_style_border_width(ta, 1, 0);
  lv_obj_set_style_border_color(ta, lv_color_hex(COL_ACCENT), 0);
  lv_obj_set_style_pad_hor(ta, 12, 0);
  lv_obj_set_style_pad_ver(ta, 10, 0);
  lv_obj_set_style_text_font(ta, &z2s_font_16, 0);
  lv_obj_set_style_text_color(ta, lv_color_hex(COL_TEXT), 0);
  lv_obj_set_style_text_color(ta, lv_color_hex(COL_DIM), LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_set_style_border_color(ta, lv_color_hex(COL_ACCENT), LV_PART_CURSOR);
  lv_obj_set_style_border_side(ta, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(ta, 2, LV_PART_CURSOR);
  lv_obj_set_scrollbar_mode(ta, LV_SCROLLBAR_MODE_OFF);
  lv_textarea_set_one_line(ta, true);
  lv_textarea_set_max_length(ta, max_len);
  lv_textarea_set_placeholder_text(ta, hint);
  lv_textarea_set_password_mode(ta, password);
  lv_textarea_set_text(ta, text);
  if (password) {
    mkButton(S->root, SCR_W - 64, HEAD_H, 56, INPUT_H, LV_SYMBOL_EYE_OPEN, &z2s_font_16,
             COL_PANEL_HI, eyeCb, nullptr);
  }

  lv_obj_t* kb = lv_keyboard_create(S->root);
  lv_obj_remove_style_all(kb);
  lv_obj_set_align(kb, LV_ALIGN_TOP_LEFT);
  lv_obj_set_pos(kb, 0, KB_Y);
  lv_obj_set_size(kb, SCR_W, SCR_H - KB_Y);
  lv_obj_set_style_pad_all(kb, 2, 0);
  lv_obj_set_style_pad_gap(kb, 4, 0);
  lv_obj_set_style_text_font(kb, &z2s_font_22, LV_PART_ITEMS);
  lv_obj_set_style_text_color(kb, lv_color_hex(COL_TEXT), LV_PART_ITEMS);
  lv_obj_set_style_radius(kb, 6, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(kb, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kb, lv_color_hex(COL_PANEL_HI), LV_PART_ITEMS);
  const uint32_t part = static_cast<uint32_t>(LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kb, lv_color_hex(COL_BORDER), part | LV_STATE_CHECKED);
  lv_obj_set_style_text_font(kb, &z2s_font_16, part | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(kb, lv_color_hex(COL_ACCENT), part | LV_STATE_PRESSED);
  lv_obj_set_style_text_color(kb, lv_color_hex(COL_BG), part | LV_STATE_PRESSED);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, KB_LOWER, KB_CTRL_ABC);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, KB_UPPER, KB_CTRL_ABC);
  lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, KB_SPECIAL, KB_CTRL_SPECIAL);
  lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
  lv_keyboard_set_textarea(kb, ta);
  lv_obj_add_event_cb(kb, okCb, LV_EVENT_READY, nullptr);
}

// ---------------------------------------------------------------------------
// Overview
// ---------------------------------------------------------------------------
void rowCb(lv_event_t* e) {
  if (S->saving) return;
  go(static_cast<Step>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))));
}

void saveCb(lv_event_t*) {
  if (S->saving) return;
  if (!complete())     toast("Something is still missing");
  else if (!changed()) toast("Nothing changed");
  else if (request(TFT_SETUP_SAVE)) S->saving = true;
}

void menuRow(int32_t y, const char* name, const char* value, const char* note, bool ok, Step step) {
  lv_obj_t* b = mkButton(S->root, 8, y, SCR_W - 16, 54, nullptr, nullptr, COL_PANEL, rowCb,
                         reinterpret_cast<void*>(static_cast<uintptr_t>(step)));
  lv_obj_t* l = mkLabel(b, &z2s_font_14, COL_MUTED, name);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, 0);
  l = mkLabel(b, &z2s_font_16, ok ? COL_TEXT : COL_WARN, value[0] ? value : "Not set");
  setOneLine(l, note[0] ? 236 : 330);
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 88, 0);
  l = mkLabel(b, &z2s_font_14, COL_MUTED, LV_SYMBOL_RIGHT);
  lv_obj_align(l, LV_ALIGN_RIGHT_MID, -12, 0);
  l = mkLabel(b, &z2s_font_14, S->new_tested ? COL_ON : COL_WARN, note);
  lv_obj_align(l, LV_ALIGN_RIGHT_MID, -34, 0);
}

void menuRefresh() {
  if (S->saving && answered()) {
    if (S->snap.state == TFT_SETUP_NOT_SAVED) {
      S->saving = false;
      setText(S->status, "Not saved. Try again, or use the configuration page.");
      setTextColor(S->status, COL_ALERT);
      setBtnText(S->btn_right, "Save and restart");
      S->seq = 0;                        // keep the message
      return;
    }
    setText(S->status, "Saved. The gateway restarts and connects to Supla.");
    setTextColor(S->status, COL_ON);
    setBtnText(S->btn_right, "Restarting...");
  }
}

void buildMenu() {
  head("Set up here");
  menuRow(48, "Wi-Fi", ssidNow(), S->new_ssid[0] ? (S->new_tested ? "Tested" : "Not tested") : "",
          wifiSet(), ST_NETS);
  menuRow(108, "E-mail", emailNow(), "", emailNow()[0] != '\0', ST_EMAIL);
  menuRow(168, "Server", serverNow(), "", serverNow()[0] != '\0', ST_SERVER);
  S->status = wrapped(234, &z2s_font_14, COL_MUTED);
  if (!complete())    setText(S->status, "Tap a line to fill it in.");
  else if (changed()) setText(S->status, "Nothing is saved until you tap Save and restart.");
  else                setText(S->status, "Tap a line to change it.");
  const bool ready = complete() && changed();
  S->btn_right = mkButton(S->root, 240, SCR_H - 48 - 8, 232, 48, "Save and restart", &z2s_font_16,
                          ready ? 0x0369A1 : COL_PANEL, saveCb, nullptr);
  if (!ready) lv_obj_set_style_text_color(lv_obj_get_child(S->btn_right, 0), lv_color_hex(COL_DIM), 0);
}

// ---------------------------------------------------------------------------
// Network list
// ---------------------------------------------------------------------------
void chooseNet(const char* ssid) {
  if (strcmp(ssid, S->ssid) != 0) wipe(S->pass, sizeof(S->pass));
  strlcpy(S->ssid, ssid, sizeof(S->ssid));
  S->typed_name = false;
  go(ST_PASS);
}

void netCb(lv_event_t* e) {
  const auto i = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  if (S->go < 0 && i < S->snap.net_count) chooseNet(S->snap.nets[i].ssid);
}

void otherCb(lv_event_t*) {
  if (S->go >= 0) return;
  S->typed_name = true;
  go(ST_NAME);
}

void scanCb(lv_event_t*) {
  if (!S->snap.scanning) request(TFT_SETUP_SCAN);
}

void fillNets() {
  lv_obj_clean(S->list);
  int32_t y = 0;
  constexpr int32_t ROW = 44;
  for (uint8_t i = 0; i < S->snap.net_count; ++i, y += ROW + 4) {
    const TftSetupNet& n = S->snap.nets[i];
    lv_obj_t* b = mkButton(S->list, 0, y, SCR_W - 16, ROW, nullptr, nullptr, COL_PANEL, netCb,
                           reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
    lv_obj_t* l = mkLabel(b, &z2s_font_16, COL_TEXT, n.ssid);
    setOneLine(l, 330);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, 0);
    char buf[16];
    snprintf(buf, sizeof(buf), "%d dBm", n.rssi);
    l = mkLabel(b, &z2s_font_14, n.rssi >= -75 ? COL_MUTED : COL_WARN, buf);
    lv_obj_align(l, LV_ALIGN_RIGHT_MID, -14, 0);
  }
  mkButton(S->list, 0, y, SCR_W - 16, ROW, LV_SYMBOL_KEYBOARD "  Other network (type its name)",
           &z2s_font_16, COL_PANEL, otherCb, nullptr);
}

void netsRefresh(const TftSetupSnap& old) {
  setBtnText(S->btn_right, S->snap.scanning ? "Searching..." : LV_SYMBOL_REFRESH "  Search");
  bool same = old.net_count == S->snap.net_count;
  for (uint8_t i = 0; same && i < old.net_count; ++i) {
    same = strcmp(old.nets[i].ssid, S->snap.nets[i].ssid) == 0;
  }
  if (!same) fillNets();
}

void buildNets() {
  head("Choose your Wi-Fi (2.4 GHz)");
  S->btn_right = mkButton(S->root, SCR_W - 124, 3, 120, HEAD_H - 6, "", &z2s_font_14,
                          COL_PANEL_HI, scanCb, nullptr);
  S->list = lv_obj_create(S->root);
  lv_obj_remove_style_all(S->list);
  lv_obj_set_pos(S->list, 8, HEAD_H + 4);
  lv_obj_set_size(S->list, SCR_W - 16, SCR_H - HEAD_H - 8);
  lv_obj_set_scroll_dir(S->list, LV_DIR_VER);
  fillNets();
  netsRefresh(S->snap);
  if (!S->snap.scanned && !S->snap.scanning) request(TFT_SETUP_SCAN);
}

// ---------------------------------------------------------------------------
// Connection test
// ---------------------------------------------------------------------------
void acceptNet(bool tested) {
  strlcpy(S->new_ssid, S->ssid, sizeof(S->new_ssid));
  strlcpy(S->new_pass, S->pass, sizeof(S->new_pass));
  S->new_tested = tested;
  go(ST_MENU);
}

void testLeftCb(lv_event_t*) {               // Use anyway
  if (S->go < 0) acceptNet(false);
}

void testRightCb(lv_event_t*) {
  if (S->go >= 0) return;
  if (!answered() || S->snap.state == TFT_SETUP_TESTING) backCb(nullptr);       // Cancel
  else if (S->snap.state == TFT_SETUP_CONNECTED)         acceptNet(true);       // Continue
  else if (request(TFT_SETUP_TEST)) {                                           // Try again
    S->test_tick = lv_tick_get();
    S->shown = 0xFF;
  }
}

void testRefresh() {
  const uint8_t st = answered() ? S->snap.state : static_cast<uint8_t>(TFT_SETUP_TESTING);
  char buf[96];
  if (st == TFT_SETUP_TESTING) {
    snprintf(buf, sizeof(buf), "%u s", static_cast<unsigned>(lv_tick_elaps(S->test_tick) / 1000U));
    setText(S->detail, buf);
  }
  if (st == S->shown) return;
  S->shown = st;

  const char* text = "Connecting...";
  const char* more = "";
  uint32_t color = COL_TEXT;
  bool anyway = false;
  switch (st) {
    case TFT_SETUP_TESTING: break;
    case TFT_SETUP_CONNECTED:
      text = LV_SYMBOL_OK "  Connected";
      color = COL_ON;
      snprintf(buf, sizeof(buf), "The password is right. Signal %d dBm.", S->snap.rssi);
      more = buf;
      break;
    case TFT_SETUP_WRONG_PASSWORD:
      text = "Wrong password?";
      color = COL_ALERT;
      more = "The router refused the connection. Go back and check the password.";
      break;
    case TFT_SETUP_NOT_FOUND:
      text = "Network not found";
      color = COL_WARN;
      more = "Is the router on and in range? The gateway needs a 2.4 GHz network.";
      anyway = true;
      break;
    case TFT_SETUP_NO_IP:
      text = "No address from the router";
      color = COL_WARN;
      more = "The password is right, but the router gave no IP address (DHCP).";
      anyway = true;
      break;
    default:
      text = "No connection";
      color = COL_WARN;
      snprintf(buf, sizeof(buf), "The connection failed (reason %u).", S->snap.reason);
      more = buf;
      anyway = true;
      break;
  }
  setText(S->status, text);
  setTextColor(S->status, color);
  if (st != TFT_SETUP_TESTING) setText(S->detail, more);
  setHidden(S->btn_left, !anyway);
  setBtnText(S->btn_right, st == TFT_SETUP_TESTING ? "Cancel"
                         : st == TFT_SETUP_CONNECTED ? "Continue" : "Try again");
}

void buildTest() {
  head("Wi-Fi test");
  lv_obj_t* l = wrapped(76, &z2s_font_16, COL_MUTED);
  setText(l, S->ssid);
  S->status = wrapped(112, &z2s_font_22, COL_TEXT);
  S->detail = wrapped(152, &z2s_font_16, COL_MUTED);
  lv_obj_t* const mid[] = { l, S->status, S->detail };
  for (lv_obj_t* o : mid) lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
  S->btn_left  = mkButton(S->root, 8, SCR_H - 56, 228, 48, "Use it anyway", &z2s_font_16,
                          COL_PANEL_HI, testLeftCb, nullptr);
  S->btn_right = mkButton(S->root, 244, SCR_H - 56, 228, 48, "Cancel", &z2s_font_16,
                          COL_PANEL_HI, testRightCb, nullptr);
  setHidden(S->btn_left, true);
  S->test_tick = lv_tick_get();
  S->shown = 0xFF;
  testRefresh();
}

// ---------------------------------------------------------------------------
void build(Step step) {
  lv_obj_clean(S->root);
  S->ta = S->status = S->list = S->detail = S->btn_left = S->btn_right = nullptr;
  S->step = step;
  char title[64];
  switch (step) {
    case ST_NETS: buildNets(); break;
    case ST_NAME:
      buildInput("Name of the Wi-Fi network", S->ssid, "", sizeof(S->ssid) - 1, false);
      break;
    case ST_PASS:
      snprintf(title, sizeof(title), "Password for %s", S->ssid);
      buildInput(title, S->pass, "Wi-Fi password", sizeof(S->pass) - 1, true);
      break;
    case ST_TEST: buildTest(); break;
    case ST_EMAIL:
      buildInput("E-mail of your Supla account", emailNow(), "name@example.com",
                 sizeof(S->new_email) - 1, false);
      break;
    case ST_SERVER:
      buildInput("Supla server", serverNow(), "svr12.supla.org", sizeof(S->new_server) - 1, false);
      break;
    default: buildMenu(); break;
  }
}

void closeNow() {
  lv_obj_delete(S->root);
  wipe(S->pass, sizeof(S->pass));
  wipe(S->new_pass, sizeof(S->new_pass));
  delete S;
  S = nullptr;
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
bool setupOpen(lv_obj_t* screen) {
  if (S) return true;
  S = new (std::nothrow) Setup();
  if (!S) return false;
  tftBridgeReadSetup(S->snap);
  S->seq  = S->snap.seq;
  S->root = mkPanel(screen, 0, 0, SCR_W, SCR_H, COL_BG);
  lv_obj_set_style_radius(S->root, 0, 0);
  lv_obj_set_style_border_width(S->root, 0, 0);
  lv_obj_add_flag(S->root, LV_OBJ_FLAG_CLICKABLE);       // no taps on what is below
  build(ST_MENU);
  return true;
}

bool setupIsOpen() { return S != nullptr; }

void setupTick50ms() {
  if (!S) return;
  // screens change here, not inside the events of the objects they delete
  if (S->close) { closeNow(); return; }
  if (S->go >= 0) {
    const Step next = static_cast<Step>(S->go);
    S->go = -1;
    build(next);
  }
  if (++S->div < 5) return;              // 250 ms
  S->div = 0;
  S->old = S->snap;
  tftBridgeReadSetup(S->snap);
  switch (S->step) {
    case ST_MENU: twoTapTick(S->back); menuRefresh(); break;
    case ST_NETS: netsRefresh(S->old); break;
    case ST_TEST: testRefresh(); break;
    default: break;
  }
}

}  // namespace tftui

#endif  // LV_USE_KEYBOARD
#endif  // USE_TFT_DISPLAY
