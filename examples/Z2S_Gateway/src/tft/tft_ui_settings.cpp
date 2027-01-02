// ============================================================================
// Z2S TFT - settings of a Lua script (the fields with tft = true of its
// z2s.settings), opened with the gear in the Scripts list. Numbers and times
// have - / + buttons, switches one button. Nothing changes before Save: a script
// without z2s.on_setting() starts again then. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"
#include "tft_scripts.h"

namespace tftui {

namespace {

constexpr uint8_t  ROWS     = 4;
constexpr uint32_t LEAVE_MS = 4000;       // the second tap on Back comes within this

enum Phase : uint8_t { CLOSED = 0, LOADING, SHOWN, SAVING };

struct Row {
  LuaField* f     = nullptr;
  lv_obj_t* value = nullptr;              // time: the hour
  lv_obj_t* minute = nullptr;
  lv_obj_t* clear = nullptr;
  lv_obj_t* label = nullptr;
  lv_obj_t* sub   = nullptr;
};

Phase     s_phase = CLOSED;
uint8_t   s_page  = 0;
char      s_name[32];
LuaForm*  s_form  = nullptr;              // LVGL pool (PSRAM), only while open
Row       s_rows[ROWS];
lv_obj_t* s_save  = nullptr;
uint32_t  s_leave_until = 0;
uint8_t   s_repeat = 0;                   // while a finger holds - or +

void refillCb(void*) {                    // never delete a button in its own event
  if (activeView() == VIEW_LUA) showView(VIEW_LUA);
}

bool anyChanged() {
  for (uint8_t i = 0; i < s_form->count; ++i) if (s_form->field[i].changed) return true;
  return false;
}

void refreshSave() {
  if (!s_save) return;
  const bool on = s_phase == SHOWN && anyChanged();
  lv_obj_set_style_bg_color(s_save, lv_color_hex(on ? COL_ACCENT : COL_PANEL), 0);
  setTextColor(lv_obj_get_child(s_save, 0), on ? COL_BG : COL_MUTED);
  setText(lv_obj_get_child(s_save, 0), s_phase == SAVING ? "..." : "Save");
}

void fmtLimits(char* buf, size_t n, const LuaField& f) {
  buf[0] = '\0';
  if (f.type != LUA_FIELD_NUMBER) return;
  const int a = Z2S_luaDecimals(f.min), b = Z2S_luaDecimals(f.max);
  if (!isinf(f.min) && !isinf(f.max)) snprintf(buf, n, "%.*f to %.*f", a, f.min, b, f.max);
  else if (!isinf(f.min))             snprintf(buf, n, "at least %.*f", a, f.min);
  else if (!isinf(f.max))             snprintf(buf, n, "at most %.*f", b, f.max);
}

void refreshRow(Row& r) {
  const LuaField& f = *r.f;
  char buf[48];
  setTextColor(r.label, f.changed ? COL_ACCENT : COL_TEXT);
  const uint32_t color = f.known ? COL_TEXT : COL_DIM;
  switch (f.type) {
    case LUA_FIELD_SWITCH: {
      const bool on = f.value != 0;
      lv_obj_set_style_bg_color(lv_obj_get_parent(r.value), lv_color_hex(on ? COL_ON : COL_PANEL_HI), 0);
      setTextColor(r.value, on ? COL_BG : COL_MUTED);
      setText(r.value, on ? "On" : "Off");
    } break;
    case LUA_FIELD_TIME: {
      const int m = static_cast<int>(f.value);
      snprintf(buf, sizeof(buf), f.known ? "%02d" : "--", m / 60);
      setText(r.value, buf);
      snprintf(buf, sizeof(buf), f.known ? "%02d" : "--", m % 60);
      setText(r.minute, buf);
      setTextColor(r.value, color);
      setTextColor(r.minute, color);
    } break;
    default: {
      const uint8_t own = Z2S_luaDecimals(f.value);
      if (f.known) snprintf(buf, sizeof(buf), "%.*f", own > f.dec ? own : f.dec, f.value);
      else         snprintf(buf, sizeof(buf), "--");
      setText(r.value, buf);
      setTextColor(r.value, color);
    } break;
  }
  setHidden(r.clear, !f.known);
  fmtLimits(buf, sizeof(buf), f);
  if (!f.known && !f.optional) snprintf(buf, sizeof(buf), "not set yet");
  setText(r.sub, buf);
  setTextColor(r.sub, !f.known && !f.optional ? COL_WARN : COL_MUTED);
}

// What a button does, packed into its user data: row, steps, 60 = an hour
void* pack(uint8_t row, int8_t n) {
  return reinterpret_cast<void*>(static_cast<intptr_t>(row | (static_cast<uint8_t>(n) << 8)));
}

void stepCb(lv_event_t* e) {
  const intptr_t v   = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
  Row&           r   = s_rows[v & 0xFF];
  int            n   = static_cast<int8_t>((v >> 8) & 0xFF);
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { s_repeat = 0; return; }
  if (!r.f || s_phase != SHOWN) return;
  LuaField& f = *r.f;
  if (code == LV_EVENT_LONG_PRESSED_REPEAT && f.type != LUA_FIELD_SWITCH) {
    if (s_repeat < 255) ++s_repeat;
    if (f.type == LUA_FIELD_NUMBER && s_repeat > 15) n *= s_repeat > 50 ? 100 : 10;   // held: faster
    if (f.type == LUA_FIELD_TIME && (n == 1 || n == -1) && f.known) {
      // whole 5 minutes
      const int m = static_cast<int>(f.value) % 5;
      n = n > 0 ? 5 - m : m ? -m : -5;
    }
  }
  if (f.type == LUA_FIELD_TIME) {
    // the minutes don't change the hour
    const int t = static_cast<int>(f.value);
    if (n > -60 && n < 60) n = (t % 60 + n + 60) % 60 - t % 60;
  }
  Z2S_luaFieldStep(f, n);
  s_leave_until = 0;
  refreshRow(r);
  refreshSave();
}

void clearCb(lv_event_t* e) {
  Row& r = s_rows[reinterpret_cast<intptr_t>(lv_event_get_user_data(e)) & 0xFF];
  if (!r.f || s_phase != SHOWN) return;
  Z2S_luaFieldClear(*r.f);
  refreshRow(r);
  refreshSave();
}

void backCb(lv_event_t*) {
  if (s_phase == SAVING) return;
  const uint32_t now = lv_tick_get();
  if (s_phase == SHOWN && anyChanged() && !(s_leave_until && static_cast<int32_t>(s_leave_until - now) > 0)) {
    s_leave_until = (now + LEAVE_MS) ? now + LEAVE_MS : 1;
    toast("Not saved yet. Tap again to leave without saving.");
    return;
  }
  lv_async_call(refillCb, nullptr);       // luaBuild() closes this page
}

void saveCb(lv_event_t*) {
  if (s_phase != SHOWN) return;
  if (!anyChanged()) { toast("Nothing was changed"); return; }
  if (!tftSettingsPut(*s_form)) { toast("The gateway is busy, try again"); return; }
  if (!sendCmd(0xFF, TFT_ACT_LUA_FORM_SAVE, s_form->slot)) { tftSettingsCancel(); return; }
  s_phase = SAVING;
  refreshSave();
}

void fill(lv_obj_t* parent);
lv_obj_t* s_parent = nullptr;
void fillCb(void*) {
  if (s_phase == SHOWN && s_parent && activeView() == VIEW_LUA) {
    lv_obj_clean(s_parent);
    fill(s_parent);
  }
}

void pageCb(lv_event_t* e) {
  const intptr_t d = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
  const uint8_t pages = (s_form->count + ROWS - 1) / ROWS;
  if (s_phase != SHOWN || pages < 2) return;
  s_page = static_cast<uint8_t>((s_page + pages + d) % pages);
  lv_async_call(fillCb, nullptr);
}

lv_obj_t* stepButton(lv_obj_t* row, int32_t x, int32_t w, const char* text, uint8_t i, int8_t n) {
  lv_obj_t* b = mkButton(row, x, 3, w, 38, text, &z2s_font_16, COL_PANEL_HI, nullptr, nullptr);
  for (lv_event_code_t c : {LV_EVENT_PRESSED, LV_EVENT_SHORT_CLICKED, LV_EVENT_LONG_PRESSED_REPEAT})
    lv_obj_add_event_cb(b, stepCb, c, pack(i, n));
  return b;
}

lv_obj_t* valueLabel(lv_obj_t* row, int32_t x, int32_t w) {
  lv_obj_t* l = mkLabel(row, &z2s_font_22, COL_TEXT, "");
  setOneLine(l, w);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(l, x, 9);
  return l;
}

void buildRow(lv_obj_t* parent, uint8_t i, LuaField& f) {
  Row& r = s_rows[i];
  r.f = &f;
  lv_obj_t* row = mkPanel(parent, 8, 44 + i * 50, 464, 46, COL_PANEL);
  int32_t x = 464 - 6;                    // left end of the controls
  if (f.type == LUA_FIELD_SWITCH) {
    x -= 84;
    r.value = lv_obj_get_child(mkButton(row, x, 3, 84, 38, "", &z2s_font_16, COL_PANEL_HI, nullptr, nullptr), 0);
    lv_obj_add_event_cb(lv_obj_get_parent(r.value), stepCb, LV_EVENT_CLICKED, pack(i, 1));
  } else if (f.type == LUA_FIELD_TIME) {
    x -= 40; stepButton(row, x, 40, LV_SYMBOL_PLUS, i, 1);
    x -= 36; r.minute = valueLabel(row, x, 36);
    x -= 40; stepButton(row, x, 40, LV_SYMBOL_MINUS, i, -1);
    x -= 14;
    lv_obj_t* colon = valueLabel(row, x, 14);
    setText(colon, ":");
    setTextColor(colon, COL_MUTED);
    x -= 40; stepButton(row, x, 40, LV_SYMBOL_PLUS, i, 60);
    x -= 36; r.value = valueLabel(row, x, 36);
    x -= 40; stepButton(row, x, 40, LV_SYMBOL_MINUS, i, -60);
  } else {
    x -= 48; stepButton(row, x, 48, LV_SYMBOL_PLUS, i, 1);
    x -= 92; r.value = valueLabel(row, x, 92);
    x -= 48; stepButton(row, x, 48, LV_SYMBOL_MINUS, i, -1);
  }
  if (f.optional && !f.has_def) {
    x -= 44;
    r.clear = mkButton(row, x, 3, 38, 38, LV_SYMBOL_CLOSE, &z2s_font_14, COL_PANEL, clearCb, pack(i, 0));
  }
  r.label = mkLabel(row, &z2s_font_16, COL_TEXT, f.label);
  setOneLine(r.label, x - 12 - 8);
  r.sub = mkLabel(row, &z2s_font_14, COL_MUTED, "");
  setOneLine(r.sub, x - 12 - 8);
  refreshRow(r);
  lv_obj_set_pos(r.label, 12, lv_label_get_text(r.sub)[0] ? 3 : 13);
  lv_obj_set_pos(r.sub, 12, 24);
}

void fill(lv_obj_t* parent) {
  for (Row& r : s_rows) r = Row();
  const uint8_t count = s_phase == LOADING ? 0 : s_form->count;
  const uint8_t pages = (count + ROWS - 1) / ROWS;
  if (s_page >= pages) s_page = 0;

  mkButton(parent, 8, 4, 48, 34, LV_SYMBOL_LEFT, &z2s_font_16, COL_PANEL, backCb, nullptr);
  s_save = nullptr;
  if (count) s_save = mkButton(parent, 398, 4, 74, 34, "Save", &z2s_font_14, COL_PANEL, saveCb, nullptr);
  int32_t right = count ? 392 : 472;
  if (pages > 1) {
    mkButton(parent, 346, 4, 46, 34, LV_SYMBOL_RIGHT, &z2s_font_16, COL_PANEL, pageCb,
             reinterpret_cast<void*>(static_cast<intptr_t>(1)));
    mkButton(parent, 296, 4, 46, 34, LV_SYMBOL_LEFT, &z2s_font_16, COL_PANEL, pageCb,
             reinterpret_cast<void*>(static_cast<intptr_t>(-1)));
    char buf[12];
    snprintf(buf, sizeof(buf), "%u/%u", s_page + 1, pages);
    lv_obj_t* l = mkLabel(parent, &z2s_font_14, COL_MUTED, buf);
    lv_obj_set_width(l, 34);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, 260, 13);
    right = 258;
  }
  lv_obj_t* title = mkLabel(parent, &z2s_font_16, COL_TEXT, s_name);
  setOneLine(title, right - 66);
  lv_obj_set_pos(title, 66, 12);

  if (!count) {
    char buf[200];
    if (s_phase == LOADING)    snprintf(buf, sizeof(buf), "Reading the settings...");
    else if (s_form->err[0])   snprintf(buf, sizeof(buf), "%s", s_form->err);
    else                       snprintf(buf, sizeof(buf), "No settings for the display.\nSet this script up in the web GUI, Lua tab.");
    lv_obj_t* l = mkLabel(parent, &z2s_font_16, COL_MUTED, buf);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 430);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, 21);
    return;
  }
  for (uint8_t i = 0; i < ROWS && s_page * ROWS + i < count; ++i) buildRow(parent, i, s_form->field[s_page * ROWS + i]);
  refreshSave();
}

}  // namespace

bool settingsOpen(uint8_t slot, const char* name) {
  settingsClose();
  s_form = static_cast<LuaForm*>(lv_malloc(sizeof(LuaForm)));
  if (!s_form) return false;
  if (!tftSettingsAsk(slot)) { settingsClose(); return false; }
  if (!sendCmd(0xFF, TFT_ACT_LUA_FORM, slot)) { tftSettingsCancel(); settingsClose(); return false; }
  snprintf(s_name, sizeof(s_name), "%s", name);
  s_phase = LOADING;
  s_page  = 0;
  s_leave_until = 0;
  return true;
}

bool settingsIsOpen() { return s_phase != CLOSED; }

void settingsBuild(lv_obj_t* parent) {
  s_parent = parent;
  fill(parent);
}

bool settingsPoll() {
  if (s_phase == LOADING && tftSettingsTake(*s_form)) {
    s_phase = SHOWN;
    return true;
  }
  if (s_phase == SAVING) {
    const TftFormSaved r = tftSettingsSaved();
    if (r == TFT_FORM_SAVED) { settingsClose(); return true; }
    if (r == TFT_FORM_FAILED) { s_phase = SHOWN; refreshSave(); }
  }
  return false;
}

void settingsClose() {
  if (s_form) lv_free(s_form);
  s_form   = nullptr;
  s_phase  = CLOSED;
  s_parent = s_save = nullptr;
  for (Row& r : s_rows) r = Row();
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
