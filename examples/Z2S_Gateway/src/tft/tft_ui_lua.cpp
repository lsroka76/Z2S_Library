// ============================================================================
// Z2S TFT - Lua page (messages from z2s.tft_msg(), script status, print()
// console, the script library), the alert banner and the unseen-messages badge on the nav.
// UI task only; data comes from tft_lua.h.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"
#include "tft_lua.h"
#include "tft_scripts.h"

namespace tftui {

namespace {

constexpr uint8_t  ROWS          = 4;
constexpr size_t   CONSOLE_CAP   = 1040;    // engine ring is 1024 B
constexpr uint32_t BANNER_MS     = 20000;
constexpr int32_t  BANNER_Y      = TOP_H + 6;

enum LuaTab : uint8_t { TAB_MSGS = 0, TAB_CONSOLE, TAB_SCRIPTS, TAB_COUNT };

struct MsgRow {
  lv_obj_t* row  = nullptr;
  lv_obj_t* icon = nullptr;
  lv_obj_t* text = nullptr;
  lv_obj_t* time = nullptr;
  uint32_t  seq  = 0;
  char      full[TFT_LUA_MSG_LEN] = {};   // LONG_DOT edits the label text
};

struct ScriptRow {
  lv_obj_t*        sub = nullptr;
  TwoTapBtn        run;                  // btn = nullptr: no button that asks
  const TftScript* script = nullptr;     // in s_scripts
};

// page objects (valid while VIEW_LUA is shown)
lv_obj_t* s_parent      = nullptr;
lv_obj_t* s_pagelbl     = nullptr;
lv_obj_t* s_prev        = nullptr;
lv_obj_t* s_next        = nullptr;
lv_obj_t* s_state       = nullptr;
lv_obj_t* s_empty       = nullptr;
MsgRow    s_rows[ROWS];
lv_obj_t* s_status      = nullptr;
lv_obj_t* s_error       = nullptr;
lv_obj_t* s_cons_box    = nullptr;
lv_obj_t* s_cons_lbl    = nullptr;
ScriptRow s_srows[ROWS];
bool      s_safe        = false;         // the safe mode card is shown

LuaTab    s_tab         = TAB_MSGS;
uint8_t   s_page        = 0;
uint32_t  s_view_changes = 0xFFFFFFFFu;   // ring change count last drawn
uint8_t   s_view_live    = 0xFF;          // live count last drawn (TTL expiry)
uint32_t  s_cons_hash    = 0;
TftScripts s_scripts;                     // as shown
TftScripts s_scripts_new;
bool      s_scripts_known = false;
uint32_t  s_note_hash     = 0;            // of the last "doesn't run because" shown
char*     s_cons_buf     = nullptr;       // LVGL pool (PSRAM), kept once made

// global (any view)
uint32_t  s_seen_seq     = 0;             // newest seq the user has looked at
uint32_t  s_banner_seq   = 0;             // newest alert already bannered
uint32_t  s_glob_changes = 0;
lv_obj_t* s_banner       = nullptr;
lv_obj_t* s_banner_lbl   = nullptr;
uint32_t  s_banner_until = 0;

uint32_t levelColor(uint8_t level) {
  switch (level) {
    case TFT_LUA_ALERT: return COL_ALERT;
    case TFT_LUA_WARN:  return COL_WARN;
    default:            return COL_ACCENT;
  }
}

const char* levelSymbol(uint8_t level) {
  return (level == TFT_LUA_INFO) ? LV_SYMBOL_BELL : LV_SYMBOL_WARNING;
}

void fmtMsgTime(char* buf, size_t n, const TftLuaMsg& m) {
  if (m.wall) {
    struct tm t;
    localtime_r(&m.wall, &t);
    snprintf(buf, n, "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
  } else {
    // clock not set yet: time since boot
    const uint32_t s = m.uptime_s;
    snprintf(buf, n, "+%lu:%02lu", (unsigned long)(s / 3600U),
             (unsigned long)((s / 60U) % 60U));
  }
}

uint32_t fnv1a(const char* s) {
  uint32_t h = 2166136261u;
  for (; *s; ++s) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
  return h;
}

// ---------------------------------------------------------------------------
// Banner (lv_layer_top) - an alert on any other view
// ---------------------------------------------------------------------------
void bannerHide() {
  s_banner_until = 0;
  setHidden(s_banner, true);
}

void bannerCb(lv_event_t*) {
  bannerHide();
  s_tab = TAB_MSGS;
  s_page = 0;
  modalClose();
  showView(VIEW_LUA);
}

void bannerShow(const char* text) {
  if (!s_banner) {
    s_banner = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_banner);
    lv_obj_set_size(s_banner, SCR_W - 16, 44);
    lv_obj_set_pos(s_banner, 8, BANNER_Y);
    lv_obj_add_flag(s_banner, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(s_banner, lv_color_hex(0x3B1010), 0);
    lv_obj_set_style_bg_opa(s_banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_banner, lv_color_hex(COL_ALERT), 0);
    lv_obj_set_style_border_width(s_banner, 2, 0);
    lv_obj_set_style_radius(s_banner, 10, 0);
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_banner, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_banner, bannerCb, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* ic = mkLabel(s_banner, &z2s_font_16, COL_ALERT, LV_SYMBOL_WARNING);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 12, 0);
    s_banner_lbl = mkLabel(s_banner, &z2s_font_16, COL_TEXT, "");
    setOneLine(s_banner_lbl, SCR_W - 16 - 40 - 34);
    lv_obj_align(s_banner_lbl, LV_ALIGN_LEFT_MID, 38, 0);
    lv_obj_t* chev = mkLabel(s_banner, &z2s_font_14, COL_MUTED, LV_SYMBOL_RIGHT);
    lv_obj_align(chev, LV_ALIGN_RIGHT_MID, -10, 0);
  }
  setText(s_banner_lbl, text);
  // a newer alert in a banner already shown only changes the text
  if (lv_obj_has_flag(s_banner, LV_OBJ_FLAG_HIDDEN)) slideIn(s_banner, BANNER_Y);
  setHidden(s_banner, false);
  lv_obj_move_foreground(s_banner);
  s_banner_until = lv_tick_get() + BANNER_MS;
}

// ---------------------------------------------------------------------------
// Messages tab
// ---------------------------------------------------------------------------
void rowCb(lv_event_t* e) {
  // the row shows two lines; a tap shows the whole text
  MsgRow* r = static_cast<MsgRow*>(lv_event_get_user_data(e));
  if (r && r->seq && r->full[0]) toast(r->full);
}

void msgsRefresh() {
  const uint32_t now_s = tftLuaUptimeS();
  const uint8_t  live  = tftLuaMsgCount(now_s);
  const uint8_t  pages = (live + ROWS - 1) / ROWS;
  if (s_page >= pages) s_page = pages ? pages - 1 : 0;

  char buf[16];
  snprintf(buf, sizeof(buf), "%u/%u", pages ? s_page + 1 : 0, pages);
  setText(s_pagelbl, buf);

  TftLuaMsg msgs[ROWS];
  const uint8_t n = tftLuaCopyMsgs(s_page * ROWS, msgs, ROWS, now_s);
  for (uint8_t i = 0; i < ROWS; ++i) {
    MsgRow& r = s_rows[i];
    if (i >= n) { setHidden(r.row, true); r.seq = 0; continue; }
    const TftLuaMsg& m = msgs[i];
    r.seq = m.seq;
    snprintf(r.full, sizeof(r.full), "%s", m.text);
    setText(r.icon, levelSymbol(m.level));
    setTextColor(r.icon, levelColor(m.level));
    setText(r.text, m.text[0] ? m.text : " ");
    setTextColor(r.text, m.level == TFT_LUA_ALERT ? COL_TEXT : 0xCBD5E1);
    char t[16];
    fmtMsgTime(t, sizeof(t), m);
    setText(r.time, t);
    lv_obj_set_style_border_color(r.row, lv_color_hex(m.level == TFT_LUA_INFO ? COL_BORDER
                                                     : levelColor(m.level)), 0);
    setHidden(r.row, false);
  }
  setHidden(s_empty, live != 0);

  s_view_changes = tftLuaMsgChangeCount();
  s_view_live    = live;
  // looking at the list = seen
  s_seen_seq = tftLuaMsgLastSeq();
  s_banner_seq = s_seen_seq;
  navBadge(NAV_LUA, 0, 0);
}

void msgsBuild(lv_obj_t* parent) {
  lv_obj_t* list = lv_obj_create(parent);
  lv_obj_remove_style_all(list);
  lv_obj_set_pos(list, 0, 42);
  lv_obj_set_size(list, SCR_W, CONTENT_H - 42);
  lv_obj_remove_flag(list, LV_OBJ_FLAG_SCROLLABLE);

  s_empty = mkLabel(list, &z2s_font_16, COL_MUTED,
                    "No messages yet.\nScripts post here with z2s.tft_msg(\"text\").");
  lv_obj_set_style_text_align(s_empty, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(s_empty);

  for (uint8_t i = 0; i < ROWS; ++i) {
    MsgRow& r = s_rows[i];
    r = MsgRow();
    r.row = mkPanel(list, 8, 2 + i * 50, 464, 46, COL_PANEL);
    lv_obj_set_style_bg_color(r.row, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
    lv_obj_add_flag(r.row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(r.row, rowCb, LV_EVENT_CLICKED, &r);

    r.icon = mkLabel(r.row, &z2s_font_16, COL_ACCENT, LV_SYMBOL_BELL);
    lv_obj_align(r.icon, LV_ALIGN_LEFT_MID, 12, 0);

    r.text = mkLabel(r.row, &z2s_font_14, COL_TEXT, "");
    lv_label_set_long_mode(r.text, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_line_space(r.text, 0, 0);
    // one line sits centred, two lines fill the row, more end with "..."
    lv_obj_set_width(r.text, 352);
    lv_obj_set_height(r.text, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(r.text, 2 * lv_font_get_line_height(&z2s_font_14), 0);
    lv_obj_align(r.text, LV_ALIGN_LEFT_MID, 40, 0);

    r.time = mkLabel(r.row, &z2s_font_14, COL_MUTED, "");
    lv_obj_align(r.time, LV_ALIGN_RIGHT_MID, -10, 0);
    setHidden(r.row, true);
  }
  msgsRefresh();
}

// ---------------------------------------------------------------------------
// Console tab
// ---------------------------------------------------------------------------
void consoleRefresh(bool force) {
  TftLuaStatus st;
  tftLuaReadStatus(st);

  char buf[96];
  if (!st.available) {
    setText(s_state, "Lua off");
    setTextColor(s_state, COL_DIM);
    setText(s_status, "Lua is not compiled into this firmware.");
    setText(s_error, "");
  } else {
    const uint8_t RUNNING = 2, ERROR_ST = 3, SAFE = 4;
    const uint32_t col = (st.state == RUNNING) ? COL_ON
                       : (st.state == ERROR_ST || st.state == SAFE) ? COL_ALERT : COL_MUTED;
    snprintf(buf, sizeof(buf), "\xE2\x80\xA2 %s", tftLuaStateName(st.state));
    setText(s_state, buf);
    setTextColor(s_state, col);

    snprintf(buf, sizeof(buf), "Memory %lu / %lu KB   Events %lu   Dropped %lu",
             (unsigned long)((st.used_bytes + 512U) / 1024U),
             (unsigned long)(st.arena_bytes / 1024U),
             (unsigned long)st.events, (unsigned long)st.dropped);
    setText(s_status, buf);
    if (st.last_error[0]) {
      setText(s_error, st.last_error);
      setTextColor(s_error, COL_ALERT);
    } else {
      snprintf(buf, sizeof(buf), "Script %lu B   Watchdog trips %lu   No errors",
               (unsigned long)st.script_size, (unsigned long)st.wd_trips);
      setText(s_error, buf);
      setTextColor(s_error, COL_MUTED);
    }
  }

  if (!s_cons_buf) {
    s_cons_buf = static_cast<char*>(lv_malloc(CONSOLE_CAP));
    if (!s_cons_buf) return;
  }
  const size_t len = tftLuaCopyConsole(s_cons_buf, CONSOLE_CAP);
  const uint32_t h = fnv1a(s_cons_buf);
  if (!force && h == s_cons_hash) return;
  s_cons_hash = h;

  // The engine ring may start inside a UTF-8 sequence or a line: start at
  // the next full line when it is full, drop trailing newlines
  char* p = s_cons_buf;
  if (len >= 1000) {
    char* nl = strchr(p, '\n');
    if (nl) p = nl + 1;
  }
  while (*p && (static_cast<unsigned char>(*p) & 0xC0) == 0x80) ++p;
  size_t l = strlen(p);
  while (l && (p[l - 1] == '\n' || p[l - 1] == '\r' || p[l - 1] == ' ')) p[--l] = '\0';

  setText(s_cons_lbl, *p ? p : "(console is empty - print() output shows here)");
  setTextColor(s_cons_lbl, *p ? COL_TEXT : COL_DIM);
  lv_obj_align(s_cons_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void consoleBuild(lv_obj_t* parent) {
  s_status = mkLabel(parent, &z2s_font_14, COL_TEXT, "");
  setOneLine(s_status, 456);
  lv_obj_set_pos(s_status, 12, 44);
  s_error = mkLabel(parent, &z2s_font_14, COL_MUTED, "");
  setOneLine(s_error, 456);
  lv_obj_set_pos(s_error, 12, 63);

  // newest lines at the bottom; older ones are clipped off the top
  lv_obj_t* frame = mkPanel(parent, 8, 86, 464, CONTENT_H - 86 - 4, 0x0E1319);
  // inner box = the clip area, so a cut line never runs over the border
  s_cons_box = lv_obj_create(frame);
  lv_obj_remove_style_all(s_cons_box);
  lv_obj_set_size(s_cons_box, 464 - 2 - 16, CONTENT_H - 86 - 4 - 2 - 12);
  lv_obj_align(s_cons_box, LV_ALIGN_CENTER, 0, 0);
  lv_obj_remove_flag(s_cons_box, LV_OBJ_FLAG_SCROLLABLE);
  s_cons_lbl = mkLabel(s_cons_box, &z2s_font_14, COL_TEXT, "");
  lv_label_set_long_mode(s_cons_lbl, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_cons_lbl, 464 - 2 - 16);
  lv_obj_set_style_text_line_space(s_cons_lbl, 1, 0);

  s_cons_hash = 0;
  consoleRefresh(true);
}

// ---------------------------------------------------------------------------
// Scripts tab: the library, with buttons as in the web GUI
// ---------------------------------------------------------------------------
void fillAsyncCb(void*);                 // below

constexpr uint8_t ST_RUNNING = 2, ST_ERROR = 3;    // Z2S_LuaState

void scriptSub(char* buf, size_t n, const TftScript& t) {
  const uint8_t st = s_scripts.state;
  char what[40];
  if (t.damaged)       snprintf(what, sizeof(what), "Damaged");
  else if (!t.current) snprintf(what, sizeof(what), "%lu.%lu KB", (unsigned long)(t.size / 1024U),
                                (unsigned long)(t.size % 1024U * 10U / 1024U));
  else if (t.failed)   snprintf(what, sizeof(what), "Not running");
  else                 snprintf(what, sizeof(what), "%s%s", tftLuaStateName(st), t.merged ? ", merged" : "");
  const uint32_t left = s_scripts.return_s;
  if (!t.main)                             snprintf(buf, n, "%s", what);
  else if (left == TftReturnTimer::NONE)   snprintf(buf, n, "%s, main script", what);
  else if (left >= 60)                     snprintf(buf, n, "Main script, starts in %lu min",
                                                    (unsigned long)((left + 59U) / 60U));
  else                                     snprintf(buf, n, "Main script, starts in %lu s", (unsigned long)left);
}

uint32_t scriptColor(const TftScript& t) {
  if (t.damaged || t.failed) return COL_ALERT;
  if (!t.current) return COL_MUTED;
  return s_scripts.state == ST_RUNNING ? COL_ON : s_scripts.state == ST_ERROR ? COL_ALERT : COL_WARN;
}

const TftScript* rowScript(lv_event_t* e) {
  const ScriptRow* r = static_cast<ScriptRow*>(lv_event_get_user_data(e));
  return r ? r->script : nullptr;
}

void scriptSend(uint8_t action, const TftScript& t) {
  if (sendCmd(0xFF, action, t.slot)) toast("Starting...");
}

// Stops what runs: asks with a second tap
void scriptRunCb(lv_event_t* e) {
  ScriptRow* r = static_cast<ScriptRow*>(lv_event_get_user_data(e));
  if (!r || !r->script) return;
  if (!r->run.btn || twoTapClick(r->run)) scriptSend(TFT_ACT_LUA_RUN, *r->script);
  else if (!r->run.done) toast("Stops the scripts that run now. Tap again to start this one.");
}

void scriptMergeCb(lv_event_t* e) {
  if (const TftScript* t = rowScript(e)) scriptSend(TFT_ACT_LUA_MERGE, *t);
}

void scriptStopCb(lv_event_t* e) {
  const TftScript* t = rowScript(e);
  if (t && sendCmd(0xFF, TFT_ACT_LUA_STOP, t->slot)) toast("Stopping...");
}

void scriptSettingsCb(lv_event_t* e) {
  const TftScript* t = rowScript(e);
  if (!t) return;
  if (settingsOpen(t->slot, t->name)) lv_async_call(fillAsyncCb, nullptr);
  else                                toast("The gateway is busy, try again");
}

uint8_t scriptPages() { return (s_scripts.count + ROWS - 1) / ROWS; }

void scriptsBuild(lv_obj_t* parent) {
  const uint8_t pages = scriptPages();
  if (s_page >= pages) s_page = pages ? pages - 1 : 0;
  char buf[64];
  snprintf(buf, sizeof(buf), "%u/%u", pages ? s_page + 1 : 0, pages);
  setText(s_pagelbl, buf);

  if (!s_scripts.count) {
    lv_obj_t* l = mkLabel(parent, &z2s_font_16, COL_MUTED,
                          s_scripts_known ? "No saved scripts yet.\nAdd them in the web GUI, Lua tab."
                                          : "No script library.\nIs Lua switched off?");
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 21);
    return;
  }

  bool any = false;                       // something runs that Run would stop
  for (uint8_t i = 0; i < s_scripts.count; ++i) any = any || s_scripts.item[i].current;
  const bool runs = s_scripts.state == ST_RUNNING;

  for (uint8_t i = 0; i < ROWS && s_page * ROWS + i < s_scripts.count; ++i) {
    ScriptRow& r = s_srows[i];
    const TftScript& t = s_scripts.item[s_page * ROWS + i];
    r.script = &t;
    lv_obj_t* row = mkPanel(parent, 8, 44 + i * 50, 464, 46, COL_PANEL);
    lv_obj_t* icon = mkLabel(row, &z2s_font_16, scriptColor(t), t.current ? LV_SYMBOL_PLAY : LV_SYMBOL_FILE);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 12, 0);

    int32_t x = 464 - 6;                  // left end of the buttons
    auto add = [&](int32_t w, const char* text, lv_event_cb_t cb) {
      x -= w;
      lv_obj_t* b = mkButton(row, x, 3, w, 38, text, &z2s_font_14, COL_PANEL_HI, cb, &r);
      x -= 6;
      return b;
    };
    if (t.slot && !t.damaged) {
      if (t.current && t.merged && runs) {
        add(74, "Stop", scriptStopCb);
      } else if (t.current) {
        add(74, runs ? "Restart" : "Start", scriptRunCb);
      } else {
        lv_obj_t* b = add(74, "Run", scriptRunCb);
        if (any && runs) {
          r.run.btn   = b;
          r.run.idle  = "Run";
          r.run.armed = "Again?";
          r.run.sent  = "...";
          add(112, "Merge & Run", scriptMergeCb);
        }
      }
      if (t.settings) add(44, LV_SYMBOL_SETTINGS, scriptSettingsCb);
    }
    lv_obj_t* name = mkLabel(row, &z2s_font_16, COL_TEXT, t.name);
    setOneLine(name, x - 40);
    lv_obj_set_pos(name, 40, 3);
    r.sub = mkLabel(row, &z2s_font_14, t.current || t.damaged ? scriptColor(t) : COL_MUTED, "");
    setOneLine(r.sub, x - 40);
    lv_obj_set_pos(r.sub, 40, 24);
    scriptSub(buf, sizeof(buf), t);
    setText(r.sub, buf);
  }
}

// true = the rows have to be built again
bool scriptsRead() {
  if (!tftScriptsRead(s_scripts_new)) return false;      // busy: later
  const uint32_t left = s_scripts_new.return_s;
  s_scripts_new.return_s = s_scripts.return_s;
  const bool same = s_scripts_known && memcmp(&s_scripts, &s_scripts_new, sizeof(s_scripts)) == 0;
  if (!same) memcpy(&s_scripts, &s_scripts_new, sizeof(s_scripts));
  s_scripts.return_s = left;
  s_scripts_known = true;
  return !same;
}

void scriptsRefresh() {
  for (ScriptRow& r : s_srows) {
    if (!r.script) continue;
    char buf[64];
    scriptSub(buf, sizeof(buf), *r.script);
    setText(r.sub, buf);
    twoTapTick(r.run);
  }
}

// A script that fails right after its start is taken out again: say why
void scriptsNote(bool show) {
  TftLuaStatus st;
  tftLuaReadStatus(st);
  const char* why = st.set_note[0] ? st.set_note : st.state == ST_ERROR ? st.last_error : "";
  const uint32_t h = fnv1a(why);
  if (h == s_note_hash) return;
  s_note_hash = h;
  if (show && why[0]) toast(why);
}

// ---------------------------------------------------------------------------
// Header + tab switching
// ---------------------------------------------------------------------------
void luaFill();

void fillAsyncCb(void*) {
  if (activeView() == VIEW_LUA) luaFill();
}

// ---------------------------------------------------------------------------
// Safe mode: a card instead of both tabs. The script has not run since the
// restart, so there are no messages or console lines to hide.
// ---------------------------------------------------------------------------
bool safeModeOn() {
  TftLuaStatus st;
  tftLuaReadStatus(st);
  return st.available && st.safe_mode;
}

void safeClearCb(lv_event_t*) {
  toast(tftLuaClearSafeMode() ? "Safe mode cleared, starting the script"
                              : "Lua is busy, script not started");
  lv_async_call(fillAsyncCb, nullptr);   // never delete the button in its own event
}

void safeBuild(lv_obj_t* parent) {
  TftLuaStatus st;
  tftLuaReadStatus(st);

  lv_obj_t* card = mkPanel(parent, 8, 44, 464, CONTENT_H - 44 - 4);
  lv_obj_set_style_border_color(card, lv_color_hex(COL_ALERT), 0);

  lv_obj_t* title = mkLabel(card, &z2s_font_22, COL_ALERT,
                            LV_SYMBOL_WARNING "  Lua safe mode");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);

  char buf[200];
  snprintf(buf, sizeof(buf),
           "The gateway crashed %u times while the Lua script was running, "
           "so the script is not started. Restarting the gateway does not change this.",
           static_cast<unsigned>(st.crash_count));
  lv_obj_t* text = mkLabel(card, &z2s_font_16, COL_TEXT, buf);
  lv_label_set_long_mode(text, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(text, 430);
  lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(text, LV_ALIGN_TOP_MID, 0, 50);

  mkButton(card, (464 - 330) / 2, CONTENT_H - 48 - 62, 330, 48,
           "Clear safe mode & start script", &z2s_font_16, COL_PANEL_HI, safeClearCb, nullptr);
}

void segCb(lv_event_t* e) {
  const intptr_t v = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
  s_tab = static_cast<LuaTab>(v);
  s_page = 0;
  lv_async_call(fillAsyncCb, nullptr);   // never delete the button in its own event
}

void pageCb(lv_event_t* e) {
  const intptr_t d = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
  const bool scripts = s_tab == TAB_SCRIPTS;
  const uint8_t live  = scripts ? 0 : tftLuaMsgCount(tftLuaUptimeS());
  const uint8_t pages = scripts ? scriptPages() : (live + ROWS - 1) / ROWS;
  if (!pages) return;
  s_page = static_cast<uint8_t>((s_page + pages + d) % pages);
  if (scripts) lv_async_call(fillAsyncCb, nullptr);
  else         msgsRefresh();
}

void clearCb(lv_event_t*) {
  if (s_tab == TAB_MSGS) {
    tftLuaClearMsgs();
    s_page = 0;
    msgsRefresh();
  } else {
    tftLuaClearConsole();
    consoleRefresh(true);
  }
}

void luaFill() {
  lv_obj_clean(s_parent);
  s_safe = safeModeOn();
  if (s_safe) settingsClose();
  s_pagelbl = s_prev = s_next = s_state = s_empty = nullptr;
  s_status = s_error = s_cons_box = s_cons_lbl = nullptr;
  for (MsgRow& r : s_rows) r = MsgRow();
  for (ScriptRow& r : s_srows) r = ScriptRow();
  if (settingsIsOpen()) {
    settingsBuild(s_parent);
    return;
  }

  static const char* const TABS[TAB_COUNT] = { "Messages", "Console", "Scripts" };
  for (uint8_t i = 0; i < TAB_COUNT; ++i) {
    const bool on = (i == s_tab);
    lv_obj_t* b = mkButton(s_parent, 8 + i * 94, 4, 90, 34, TABS[i],
                           &z2s_font_14, on ? COL_ACCENT : COL_PANEL, segCb,
                           reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    if (on) setTextColor(lv_obj_get_child(b, 0), COL_BG);
  }
  if (s_safe) {
    safeBuild(s_parent);
    return;
  }
  if (s_tab != TAB_SCRIPTS)
    mkButton(s_parent, 290, 4, 44, 34, LV_SYMBOL_TRASH, &z2s_font_14, COL_PANEL, clearCb, nullptr);

  if (s_tab != TAB_CONSOLE) {
    s_pagelbl = mkLabel(s_parent, &z2s_font_14, COL_MUTED, "");
    lv_obj_set_width(s_pagelbl, 34);
    lv_obj_set_style_text_align(s_pagelbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_pagelbl, 336, 13);
    s_prev = mkButton(s_parent, 372, 4, 48, 34, LV_SYMBOL_LEFT, &z2s_font_16, COL_PANEL,
                      pageCb, reinterpret_cast<void*>(static_cast<intptr_t>(-1)));
    s_next = mkButton(s_parent, 424, 4, 48, 34, LV_SYMBOL_RIGHT, &z2s_font_16, COL_PANEL,
                      pageCb, reinterpret_cast<void*>(static_cast<intptr_t>(1)));
    if (s_tab == TAB_MSGS) {
      msgsBuild(s_parent);
    } else {
      scriptsRead();
      scriptsNote(/*show=*/false);
      scriptsBuild(s_parent);
    }
  } else {
    s_state = mkLabel(s_parent, &z2s_font_16, COL_MUTED, "");
    lv_obj_set_width(s_state, 130);
    lv_obj_set_style_text_align(s_state, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(s_state, 342, 12);
    consoleBuild(s_parent);
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// View entry points (tft_ui.cpp)
// ---------------------------------------------------------------------------
void luaBuild(lv_obj_t* parent) {
  s_parent = parent;
  bannerHide();
  settingsClose();                        // left without Save
  luaFill();
}

void luaPoll() {
  if (settingsIsOpen()) {
    if (settingsPoll()) luaFill();
    return;
  }
  if (s_tab == TAB_MSGS && s_rows[0].row &&
      tftLuaMsgChangeCount() != s_view_changes) {
    msgsRefresh();
  }
}

void luaTick1s() {
  if (safeModeOn() != s_safe) {   // also cleared in the web GUI
    luaFill();
    return;
  }
  if (settingsIsOpen()) return;
  if (s_tab == TAB_MSGS) {
    if (s_rows[0].row && tftLuaMsgCount(tftLuaUptimeS()) != s_view_live) msgsRefresh();
  } else if (s_tab == TAB_SCRIPTS) {
    if (scriptsRead()) luaFill();
    else               scriptsRefresh();
    scriptsNote(/*show=*/true);
  } else if (s_cons_lbl) {
    consoleRefresh(false);
  }
}

// Every 250 ms on any view (also VIEW_LUA): what became of a script command, banner, nav badge
void luaGlobalPoll() {
  if (const char* what = tftScriptsMessage()) {
    toast(what);
    if (activeView() == VIEW_LUA && s_tab == TAB_SCRIPTS && !s_safe && !settingsIsOpen()) luaFill();
  }

  if (s_banner_until && static_cast<int32_t>(lv_tick_get() - s_banner_until) >= 0) {
    bannerHide();
  }

  const uint32_t ch = tftLuaMsgChangeCount();
  if (ch == s_glob_changes) return;
  s_glob_changes = ch;
  luaBadgeRefresh();

  if (activeView() == VIEW_LUA && s_tab == TAB_MSGS) return;   // the list shows it

  // newest alert not bannered yet
  TftLuaMsg m[ROWS];
  const uint8_t n = tftLuaCopyMsgs(0, m, ROWS, tftLuaUptimeS());
  for (uint8_t i = 0; i < n; ++i) {
    if (m[i].seq <= s_banner_seq) break;
    if (m[i].level == TFT_LUA_ALERT) {
      s_banner_seq = m[0].seq;
      bannerShow(m[i].text);
      return;
    }
  }
}

// Once a second too (messages with a TTL expire without a change count)
void luaBadgeRefresh() {
  if (activeView() == VIEW_LUA && s_tab == TAB_MSGS) {
    navBadge(NAV_LUA, 0, 0);
    return;
  }
  uint8_t cnt = 0;
  const int8_t lvl = tftLuaUnseenLevel(s_seen_seq, tftLuaUptimeS(), &cnt);
  navBadge(NAV_LUA, cnt, lvl < 0 ? 0 : levelColor(static_cast<uint8_t>(lvl)));
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
