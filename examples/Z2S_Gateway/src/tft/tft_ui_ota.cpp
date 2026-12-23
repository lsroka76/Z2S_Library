// ============================================================================
// Z2S TFT - online gateway update: the firmware part of the System view
// (versions, Check, two-tap Update) and the full-screen "Updating" view with
// progress and errors. The update itself is the Update Center's
// (z2s_version_info.cpp): this file only sends commands and shows its state.
// UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

constexpr uint32_t ARM_MS          = 4000;    // second tap on Update
constexpr uint32_t START_WAIT_MS   = 15000;   // command not taken by loopTask
constexpr uint32_t RESTART_WAIT_MS = 30000;   // done, but no restart: allow Close

TftOtaSnap s_ota;

// System / Actions section (s_sec_text is null while Info is shown)
lv_obj_t* s_sec_text   = nullptr;
lv_obj_t* s_sec_check  = nullptr;
lv_obj_t* s_sec_update = nullptr;
uint32_t  s_armed      = 0;
bool      s_check_sent = false;      // a check started here, result not seen yet
uint32_t  s_check_seq  = 0;

// Full-screen view
enum OvState : uint8_t { OV_CLOSED = 0, OV_WAITING, OV_RUNNING, OV_DONE, OV_FAILED };
OvState   s_ov         = OV_CLOSED;
uint32_t  s_ov_since   = 0;          // lv_tick of the last state change
uint32_t  s_ov_seq     = 0;          // cmd_seq before our install command
bool      s_ov_saw_c6  = false;      // the C6 image was written in this run
bool      s_ov_c6_done = false;      // ... and accepted
lv_obj_t* s_ov_root    = nullptr;
lv_obj_t* s_ov_title   = nullptr;
lv_obj_t* s_ov_sub     = nullptr;
lv_obj_t* s_ov_bar     = nullptr;
lv_obj_t* s_ov_text    = nullptr;
lv_obj_t* s_ov_hint    = nullptr;
lv_obj_t* s_ov_close   = nullptr;
lv_obj_t* s_ov_reboot  = nullptr;

bool isInstall(const TftOtaSnap& o) {
  return o.job == TFT_OTA_JOB_GATEWAY || o.job == TFT_OTA_JOB_NCP;
}
bool installRunning(const TftOtaSnap& o) {
  return isInstall(o) && o.state == TFT_OTA_RUNNING;
}

// "Z2S-1.9.39-22/12/26", "v1.9.40", "ncp-v1.4.3", "NCP-1.4.2-30/1" -> "1.9.39"
void shortVer(char* buf, size_t n, const char* v) {
  int a = 0, b = 0, c = 0;
  for (; *v; ++v) {
    if (*v >= '0' && *v <= '9' && sscanf(v, "%d.%d.%d", &a, &b, &c) == 3) {
      snprintf(buf, n, "%d.%d.%d", a, b, c);
      return;
    }
  }
  snprintf(buf, n, "?");
}

void setEnabled(lv_obj_t* btn, bool on) {
  if (lv_obj_has_state(btn, LV_STATE_DISABLED) != on) return;
  if (on) lv_obj_remove_state(btn, LV_STATE_DISABLED);
  else    lv_obj_add_state(btn, LV_STATE_DISABLED);
  setTextColor(lv_obj_get_child(btn, 0), on ? COL_TEXT : COL_DIM);
}

void setBtn(lv_obj_t* btn, const char* text, uint32_t bg) {
  setText(lv_obj_get_child(btn, 0), text);
  const lv_color_t c = lv_color_hex(bg);
  if (!lv_color_eq(lv_obj_get_style_bg_color(btn, LV_PART_MAIN), c)) {
    lv_obj_set_style_bg_color(btn, c, 0);
  }
}

// ---------------------------------------------------------------------------
// Full-screen view
// ---------------------------------------------------------------------------
void ovSet(OvState st) {
  s_ov = st;
  s_ov_since = lv_tick_get();
}

void ovClose() {
  if (s_ov_root) lv_obj_delete_async(s_ov_root);   // may run in its own button's event
  s_ov_root = nullptr;
  ovSet(OV_CLOSED);
}

void ovCloseCb(lv_event_t*) { ovClose(); }

void ovRebootCb(lv_event_t*) {
  if (sendCmd(0xFF, TFT_ACT_REBOOT, 0)) setText(s_ov_text, "Rebooting...");
}

void ovOpen(OvState st) {
  s_ov_saw_c6 = false;
  s_ov_c6_done = false;
  ovSet(st);
  if (s_ov_root) return;
  modalClose();

  s_ov_root = mkPanel(lv_layer_top(), 0, 0, SCR_W, SCR_H, COL_BG);
  lv_obj_set_style_radius(s_ov_root, 0, 0);
  lv_obj_set_style_border_width(s_ov_root, 0, 0);
  lv_obj_add_flag(s_ov_root, LV_OBJ_FLAG_CLICKABLE);   // nothing below reacts to taps

  s_ov_title = mkLabel(s_ov_root, &z2s_font_28, COL_TEXT, "");
  lv_obj_align(s_ov_title, LV_ALIGN_TOP_MID, 0, 34);
  s_ov_sub = mkLabel(s_ov_root, &z2s_font_16, COL_MUTED, "");
  lv_obj_align(s_ov_sub, LV_ALIGN_TOP_MID, 0, 76);

  s_ov_bar = lv_bar_create(s_ov_root);
  lv_obj_set_size(s_ov_bar, 400, 14);
  lv_obj_set_pos(s_ov_bar, 40, 122);
  lv_bar_set_range(s_ov_bar, 0, 100);
  lv_obj_set_style_bg_color(s_ov_bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_ov_bar, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);

  s_ov_text = mkLabel(s_ov_root, &z2s_font_16, COL_TEXT, "");
  s_ov_hint = mkLabel(s_ov_root, &z2s_font_16, COL_WARN, "");
  lv_obj_t* const wrapped[] = { s_ov_text, s_ov_hint };
  for (lv_obj_t* l : wrapped) {
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 420);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  }

  s_ov_close = mkButton(s_ov_root, 0, 0, 180, 52, "Close", &z2s_font_16, COL_PANEL_HI,
                        ovCloseCb, nullptr);
  s_ov_reboot = mkButton(s_ov_root, 0, 0, 200, 52, LV_SYMBOL_REFRESH "  Reboot Gateway",
                         &z2s_font_16, COL_ACCENT, ovRebootCb, nullptr);
  setTextColor(lv_obj_get_child(s_ov_reboot, 0), COL_BG);
}

// One place for the whole look. pct < 0 hides the bar.
void ovShow(const char* title, uint32_t color, const char* sub, int32_t pct,
            const char* text, const char* hint, bool close, bool reboot) {
  setText(s_ov_title, title);
  setTextColor(s_ov_title, color);
  setText(s_ov_sub, sub);
  setHidden(s_ov_bar, pct < 0);
  if (pct >= 0 && lv_bar_get_value(s_ov_bar) != pct) lv_bar_set_value(s_ov_bar, pct, LV_ANIM_OFF);
  setText(s_ov_text, text);
  lv_obj_align(s_ov_text, LV_ALIGN_TOP_MID, 0, pct < 0 ? 112 : 150);
  setText(s_ov_hint, hint);
  lv_obj_align(s_ov_hint, LV_ALIGN_TOP_MID, 0, pct < 0 ? 182 : 216);
  setHidden(s_ov_close, !close);
  setHidden(s_ov_reboot, !reboot);
  lv_obj_align(s_ov_close, LV_ALIGN_BOTTOM_MID, reboot ? -110 : 0, -20);
  lv_obj_align(s_ov_reboot, LV_ALIGN_BOTTOM_MID, 100, -20);
}

void ovFail(const char* msg) {
  ovSet(OV_FAILED);
  const char* hint = "";
  if (s_ov_c6_done)            hint = "The C6 was updated. Reboot the gateway to reconnect to it.";
  else if (strstr(msg, "404")) hint = "This release has no update file for this board.";
  char text[200];
  if (s_ov_c6_done && strstr(msg, "404")) {
    snprintf(text, sizeof(text), "%s\nThis release has no update file for this board.", msg);
    msg = text;
  }
  ovShow(LV_SYMBOL_WARNING "  Update failed", COL_ALERT, "The installed gateway firmware is unchanged",
         -1, msg, hint, true, s_ov_c6_done);
}

void ovRefresh() {
  const TftOtaSnap& o = s_ota;

  if (s_ov == OV_WAITING) {
    if (o.cmd_seq == s_ov_seq) {      // loopTask has not run our command yet
      if (lv_tick_elaps(s_ov_since) > START_WAIT_MS) ovFail("The gateway did not start the update");
      return;
    }
    // the command was handled: from here the state is not an older job's
  } else if (s_ov == OV_FAILED && !installRunning(o)) {
    return;                           // stays until Close
  }

  if (o.state == TFT_OTA_FAILED) {
    ovFail(o.msg[0] ? o.msg : "Unknown error");
    return;
  }
  if (!isInstall(o)) {                // e.g. refused because a check was running
    ovClose();
    toast("Update not started - try again");
    return;
  }

  if (o.job == TFT_OTA_JOB_NCP) {
    s_ov_saw_c6 = true;
    if (o.state == TFT_OTA_SUCCESS) s_ov_c6_done = true;
  } else if (s_ov_saw_c6) {
    s_ov_c6_done = true;              // "update all" goes on only after a good C6 update
  }

  if (o.state == TFT_OTA_SUCCESS) {
    if (s_ov != OV_DONE) ovSet(OV_DONE);
    const bool stuck = lv_tick_elaps(s_ov_since) > RESTART_WAIT_MS;
    ovShow(LV_SYMBOL_OK "  Update installed", COL_ON, "", 100,
           stuck ? "The gateway did not restart by itself" : "Restarting...",
           stuck ? "" : "Don't unplug the gateway", stuck, stuck);
    return;
  }

  if (s_ov != OV_RUNNING) ovSet(OV_RUNNING);
  powerNoteActivity();                // no dimming or night clock while it runs

  char from[16], to[16], sub[80], text[64];
  const bool c6 = (o.job == TFT_OTA_JOB_NCP);
  shortVer(from, sizeof(from), c6 ? o.ncp_cur : o.gw_cur);
  shortVer(to, sizeof(to), c6 ? o.ncp_latest : o.gw_latest);
  const char* step = "";
  if (c6 && o.gw_newer)       step = "Step 1 of 2:  ";
  else if (!c6 && s_ov_saw_c6) step = "Step 2 of 2:  ";
  snprintf(sub, sizeof(sub), "%s%s  %s  " LV_SYMBOL_RIGHT "  %s", step,
           c6 ? "C6 coprocessor" : "Gateway", from, to);

  int32_t pct = 0;
  if (o.total) {
    pct = static_cast<int32_t>((static_cast<uint64_t>(o.cur) * 100U) / o.total);
    if (pct > 100) pct = 100;
    snprintf(text, sizeof(text), "%ld%%   %lu / %lu KB", static_cast<long>(pct),
             static_cast<unsigned long>(o.cur / 1024U), static_cast<unsigned long>(o.total / 1024U));
  } else {
    snprintf(text, sizeof(text), "Connecting to GitHub...");
  }
  ovShow("Updating...", COL_TEXT, sub, pct, text,
         LV_SYMBOL_WARNING "  Don't unplug the gateway.\nIt restarts when the update is done.",
         false, false);
}

// ---------------------------------------------------------------------------
// System view section
// ---------------------------------------------------------------------------
void checkCb(lv_event_t*) {
  s_armed = 0;
  const uint32_t seq = s_ota.cmd_seq;
  if (!sendCmd(0xFF, TFT_ACT_OTA_CHECK, 0)) return;
  s_check_sent = true;
  s_check_seq = seq;
  otaSectionRefresh();
}

void updateCb(lv_event_t*) {
  const uint32_t now = lv_tick_get();
  if (s_armed && static_cast<int32_t>(s_armed - now) > 0) {
    s_armed = 0;
    const uint32_t seq = s_ota.cmd_seq;
    if (!sendCmd(0xFF, TFT_ACT_OTA_INSTALL, 0)) return;
    s_ov_seq = seq;
    ovOpen(OV_WAITING);
    ovShow("Updating...", COL_TEXT, "", 0, "Starting...", "Don't unplug the gateway", false, false);
    return;
  }
  s_armed = now + ARM_MS;
  if (!s_armed) s_armed = 1;
  otaSectionRefresh();
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
void otaSectionBuild(lv_obj_t* parent, int32_t y) {
  s_armed = 0;
  s_sec_text = mkLabel(parent, &z2s_font_14, COL_MUTED, "");
  lv_label_set_long_mode(s_sec_text, LV_LABEL_LONG_DOT);
  lv_obj_set_size(s_sec_text, 204, 2 * lv_font_get_line_height(&z2s_font_14));
  lv_obj_set_pos(s_sec_text, 10, y);
  s_sec_check = mkButton(parent, 10, y + 38, 92, 40, "Check", &z2s_font_16,
                         COL_PANEL_HI, checkCb, nullptr);
  s_sec_update = mkButton(parent, 108, y + 38, 102, 40, "Update", &z2s_font_16,
                          COL_PANEL_HI, updateCb, nullptr);
  tftBridgeReadOta(s_ota);
  otaSectionRefresh();
}

void otaSectionDrop() {
  s_sec_text = s_sec_check = s_sec_update = nullptr;
  s_armed = 0;
}

void otaSectionRefresh() {
  const TftOtaSnap& o = s_ota;

  // a check sent from here: over when loopTask took it and no check runs
  const bool check_job = (o.job == TFT_OTA_JOB_CHECK && o.state == TFT_OTA_RUNNING);
  if (s_check_sent && o.cmd_seq != s_check_seq && !check_job) {
    s_check_sent = false;
    if (o.checked && !o.check_ok) toast(o.check_err[0] ? o.check_err : "Update check failed");
  }
  const bool checking = s_check_sent || check_job;

  char cur[16], gw[16], c6[16], line[128], text[176];
  shortVer(cur, sizeof(cur), o.gw_cur);
  shortVer(gw, sizeof(gw), o.gw_latest);
  shortVer(c6, sizeof(c6), o.ncp_latest);
  uint32_t color = COL_MUTED;

  if (checking) {
    snprintf(line, sizeof(line), "Checking GitHub...");
  } else if (!o.checked) {
    snprintf(line, sizeof(line), "Latest: not checked yet");
  } else if (!o.check_ok) {
    snprintf(line, sizeof(line), "Update check failed");
    color = COL_ALERT;
  } else if (o.gw_newer && o.ncp_newer) {
    snprintf(line, sizeof(line), "Latest: %s, C6 %s", gw, c6);
    color = COL_ACCENT;
  } else if (o.gw_newer) {
    snprintf(line, sizeof(line), "Latest: %s", gw);
    color = COL_ACCENT;
  } else if (o.ncp_newer) {
    snprintf(line, sizeof(line), "Up to date, new C6 %s", c6);
    color = COL_ACCENT;
  } else if (o.check_err[0]) {
    snprintf(line, sizeof(line), "Latest: %s, C6 unknown", gw);
    color = COL_WARN;
  } else {
    snprintf(line, sizeof(line), "Latest: %s, up to date", gw);
  }
  snprintf(text, sizeof(text), "Firmware: %s\n%s", cur, line);
  setText(s_sec_text, text);
  setTextColor(s_sec_text, color);

  const bool can_install = o.checked && o.check_ok && (o.gw_newer || o.ncp_newer) &&
                           !checking && !o.busy;
  if (s_armed && (!can_install || static_cast<int32_t>(s_armed - lv_tick_get()) <= 0)) s_armed = 0;
  setBtn(s_sec_update, s_armed ? "Tap again" : "Update",
         s_armed ? COL_ALERT : (can_install ? 0x0C4A6E : COL_PANEL));
  setEnabled(s_sec_update, can_install);
  setBtn(s_sec_check, checking ? "..." : "Check", COL_PANEL_HI);
  setEnabled(s_sec_check, !checking && !o.busy);
}

bool otaViewIsOpen() { return s_ov_root != nullptr; }

void otaGlobalPoll() {
  if (!tftBridgeOtaSupported()) return;
  const bool on_system = (activeView() == VIEW_SYSTEM) && s_sec_text;
  // off the Actions tab the state matters only while a job runs
  if (s_ov == OV_CLOSED && !on_system && !tftBridgeOtaBusy()) return;

  tftBridgeReadOta(s_ota);
  // also an update started from the Update Center or Supla Cloud
  if (s_ov == OV_CLOSED && installRunning(s_ota)) {
    powerWake();
    ovOpen(OV_RUNNING);
  }
  if (s_ov != OV_CLOSED) ovRefresh();
  if (on_system) otaSectionRefresh();
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
