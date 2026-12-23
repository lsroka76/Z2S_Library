// ============================================================================
// Z2S TFT - config mode screen. The gateway restarted into config mode: its
// own access point is up, Zigbee, Lua and the web GUI are off. This screen is
// the whole UI then: how to join the access point, the address of the
// configuration page, a QR code for the current step, a button to enter Wi-Fi
// and Supla data right here (tft_ui_setup.cpp) and a two-tap exit.
// UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

constexpr int32_t QR_CARD = 208;
constexpr int32_t QR_SIZE = 180;     // 5 px per module for the texts used here
constexpr int32_t COL_X   = 240;     // right column
constexpr int32_t COL_W   = SCR_W - COL_X - 12;

#if LV_USE_QRCODE
lv_obj_t* s_qr      = nullptr;
#endif
lv_obj_t* s_qr_card = nullptr;
lv_obj_t* s_qr_note = nullptr;
lv_obj_t* s_ssid    = nullptr;
lv_obj_t* s_step1   = nullptr;
lv_obj_t* s_step2   = nullptr;
lv_obj_t* s_url     = nullptr;
lv_obj_t* s_status  = nullptr;
TwoTapBtn s_exit;
char      s_qr_text[96] = {};
uint8_t   s_div = 0;

void exitCb(lv_event_t*) {
  if (twoTapClick(s_exit)) sendCmd(0xFF, TFT_ACT_REBOOT, 0);
}

#if LV_USE_KEYBOARD
void setupCb(lv_event_t*) {
  TftCfgModeSnap c;
  tftBridgeReadCfgMode(c);
  if (c.locked) toast("Not possible: the Supla identity is locked");
  else if (!setupOpen(lv_screen_active())) toast("Not enough memory");
}
#endif

// "WIFI:T:nopass;S:<name>;;", special characters of the name escaped
void wifiQrText(char* out, size_t n, const char* ssid) {
  size_t o = static_cast<size_t>(snprintf(out, n, "WIFI:T:nopass;S:"));
  for (; *ssid && o + 5 < n; ++ssid) {
    if (strchr("\\;,:\"", *ssid)) out[o++] = '\\';
    out[o++] = *ssid;
  }
  snprintf(out + o, n - o, ";;");
}

void qrShow(const char* text) {
  if (strcmp(text, s_qr_text) == 0) return;
  snprintf(s_qr_text, sizeof(s_qr_text), "%s", text);
#if LV_USE_QRCODE
  const bool ok = text[0] && s_qr &&
                  lv_qrcode_update(s_qr, text, strlen(text)) == LV_RESULT_OK;
#else
  const bool ok = false;             // lv_conf.h from before the config mode screen
#endif
  setHidden(s_qr_card, !ok);
}

void refresh() {
  TftCfgModeSnap c;
  tftBridgeReadCfgMode(c);
  twoTapTick(s_exit);

  const bool joined = c.ap_up && c.clients > 0;
  char buf[96];

  setText(s_ssid, c.ap_up ? c.ssid : "Starting...");
  if (c.ap_up) snprintf(buf, sizeof(buf), "http://%s", c.ip);
  else         snprintf(buf, sizeof(buf), "-");
  setText(s_url, buf);

  // the QR code follows the step: join the network, then open the page
  setTextColor(s_step1, joined ? COL_MUTED : COL_ACCENT);
  setTextColor(s_step2, joined ? COL_ACCENT : COL_MUTED);
  if (!c.ap_up)     buf[0] = '\0';
  else if (!joined) wifiQrText(buf, sizeof(buf), c.ssid);
  qrShow(buf);
  setText(s_qr_note, !s_qr_text[0] ? "" : joined ? "Scan to open the page" : "Scan to join the Wi-Fi");

  if (joined) {
    setText(s_status, "Connected. If your phone says there is no internet, stay on this network.");
    setTextColor(s_status, COL_ON);
  } else {
    setText(s_status, c.configured ? "Exit restarts the gateway with its current settings."
                                   : "Not set up yet: after a restart the gateway comes back here.");
    setTextColor(s_status, c.configured ? COL_MUTED : COL_WARN);
  }
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
void cfgModeBuild(lv_obj_t* screen) {
  lv_obj_t* top = mkPanel(screen, 0, 0, SCR_W, TOP_H, COL_BAR);
  lv_obj_set_style_radius(top, 0, 0);
  lv_obj_set_style_border_width(top, 0, 0);
  lv_obj_t* l = mkLabel(top, &z2s_font_16, COL_TEXT, LV_SYMBOL_SETTINGS "  Config mode");
  lv_obj_align(l, LV_ALIGN_LEFT_MID, 12, 0);
  l = mkLabel(top, &z2s_font_14, COL_MUTED, sys().fw);
  lv_obj_align(l, LV_ALIGN_RIGHT_MID, -12, 0);
  // here too: after a full flash this is the first screen, maybe upside down
  lv_obj_t* rot = mkRotateButton(top, 158, 2, 148, TOP_H - 4);
  lv_obj_set_ext_click_area(rot, 10);

  // white card: a QR code needs a light margin
  s_qr_card = mkPanel(screen, 16, 48, QR_CARD, QR_CARD, 0xFFFFFF);
#if LV_USE_QRCODE
  s_qr = lv_qrcode_create(s_qr_card);
  lv_qrcode_set_size(s_qr, QR_SIZE);
  lv_obj_center(s_qr);
#endif
  setHidden(s_qr_card, true);
  s_qr_note = mkLabel(screen, &z2s_font_14, COL_MUTED, "");
  lv_obj_set_width(s_qr_note, QR_CARD);
  lv_obj_set_style_text_align(s_qr_note, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(s_qr_note, 16, 48 + QR_CARD + 10);

  s_step1 = mkLabel(screen, &z2s_font_14, COL_MUTED, "1.  Join this Wi-Fi (no password)");
  lv_obj_set_pos(s_step1, COL_X, 48);
  s_ssid = mkLabel(screen, &z2s_font_16, COL_TEXT, "");
  s_step2 = mkLabel(screen, &z2s_font_14, COL_MUTED, "2.  Open in a browser");
  lv_obj_set_pos(s_step2, COL_X, 122);
  s_url = mkLabel(screen, &z2s_font_22, COL_TEXT, "");
  lv_obj_set_pos(s_url, COL_X, 142);
  s_status = mkLabel(screen, &z2s_font_14, COL_MUTED, "");
  lv_obj_set_pos(s_ssid, COL_X, 69);
  lv_obj_set_pos(s_status, COL_X, 184);
  lv_obj_t* const wrapped[] = { s_ssid, s_status };
  for (lv_obj_t* w : wrapped) {
    lv_label_set_long_mode(w, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(w, COL_W);
  }

  s_exit = TwoTapBtn();
  s_exit.sent  = "Restarting...";
  int32_t x = COL_X, w = COL_W;
#if LV_USE_KEYBOARD
  w = (COL_W - 8) / 2;
  mkButton(screen, x, SCR_H - 52 - 12, w, 52, "Set up here", &z2s_font_16,
           COL_PANEL_HI, setupCb, nullptr);
  x += w + 8;
  s_exit.idle  = LV_SYMBOL_REFRESH "  Exit";
  s_exit.armed = "Tap again";
#else                                // lv_conf.h from before the keyboard
  s_exit.idle  = LV_SYMBOL_REFRESH "  Exit (reboot)";
  s_exit.armed = "Tap again to reboot";
#endif
  s_exit.btn   = mkButton(screen, x, SCR_H - 52 - 12, w, 52, s_exit.idle, &z2s_font_16,
                          COL_PANEL_HI, exitCb, nullptr);
  refresh();
}

void cfgModeTick50ms() {
  powerNoteActivity();               // no dimming, no night clock: the clock is not set here
#if LV_USE_KEYBOARD
  if (setupIsOpen()) { setupTick50ms(); return; }
#endif
  if (++s_div < 10) return;          // 500 ms
  s_div = 0;
  refresh();
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
