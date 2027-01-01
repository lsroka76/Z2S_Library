// ============================================================================
// Z2S TFT - knob, gauge, slider and blind, for the panel pages (tft_ui_panel.cpp,
// tft_ui_blinds.cpp) and for the blocks of a Lua page. They know nothing about channels: the owner
// shows values with ctlSetValue() and gets the user's value once, when the
// finger is lifted or a moment after the last - / + tap. UI task only.
//
// Scales run in steps: position 0..steps of an lv_arc / lv_slider is
// min + position * step. The upright ones (vertical slider, blind) are plain
// objects that draw themselves.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <initializer_list>
#include <new>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"

namespace tftui {

struct Ctl {
  CtlSpec   s;
  int32_t   steps   = 100;
  int32_t   pos     = 0;            // shown position
  bool      known   = false;        // a value was shown
  bool      enabled = true;
  bool      touched = false;        // finger on it
  uint32_t  send_at = 0;            // - / + taps wait for the last one
  uint32_t  hold_until = 0;         // the owner's values are ignored: the new one is on its way
  float     value   = NAN;
  bool      was_known = false;      // before the finger came
  float     was_value = NAN;
  int32_t   was_pos   = 0;
  float     mark    = NAN;
  uint32_t  mark_color = 0;
  int32_t   cx = 0, cy = 0, r = 0;  // dial, inside the root
  lv_obj_t* root    = nullptr;
  lv_obj_t* scale   = nullptr;      // ticks, zones and mark: drawn by scaleDrawCb
  lv_obj_t* bar     = nullptr;      // lv_arc, lv_slider, or drawn by uprightDrawCb
  uint32_t  fill    = 0;            // upright: its colour now
  lv_obj_t* text    = nullptr;
  lv_obj_t* top     = nullptr;
  lv_obj_t* sub     = nullptr;
  lv_obj_t* minus   = nullptr;
  lv_obj_t* plus    = nullptr;
  lv_obj_t* stop    = nullptr;      // blind; minus = up, plus = down there
};

namespace {

constexpr uint32_t STEP_SEND_MS = 700;
constexpr uint32_t USER_HOLD_MS = 2500;
constexpr int32_t  A0 = 135, SWEEP = 270;       // degrees, clockwise from 3 o'clock
constexpr int32_t  MAX_STEPS = 1000;

constexpr int32_t  GRIP = 12;                   // upright: height of the part to hold

bool dial(const Ctl& c) { return c.s.type == CTL_KNOB || c.s.type == CTL_GAUGE; }
bool upright(const Ctl& c) { return c.s.type == CTL_VSLIDER || c.s.type == CTL_BLIND; }
bool busy(const Ctl& c) {
  return c.touched || c.send_at ||
         (c.hold_until && static_cast<int32_t>(c.hold_until - lv_tick_get()) > 0);
}
uint32_t soon(uint32_t ms) { const uint32_t t = lv_tick_get() + ms; return t ? t : 1; }

float part(const Ctl& c, float v) {               // 0..1 on the scale
  const float f = (v - c.s.min) / (c.s.max - c.s.min);
  return f < 0 ? 0 : (f > 1 ? 1 : f);
}
int32_t posOf(const Ctl& c, float v) { return static_cast<int32_t>(lroundf(part(c, v) * c.steps)); }
float   valueAt(const Ctl& c, int32_t pos) {
  // 21.299999 is 21.3 for a script
  return roundf((c.s.min + pos * (c.s.max - c.s.min) / c.steps) * 1000.0f) / 1000.0f;
}

const lv_font_t* bigFont(int32_t d, const char* t) {
  if (d >= 160 && isDigitsOnly(t) && lv_text_get_width(t, strlen(t), &z2s_font_48, 0) <= d - 72) return &z2s_font_48;
  if (d >= 104 && lv_text_get_width(t, strlen(t), &z2s_font_28, 0) <= d - 46) return &z2s_font_28;
  if (d >= 80  && lv_text_get_width(t, strlen(t), &z2s_font_22, 0) <= d - 26) return &z2s_font_22;
  return &z2s_font_16;
}

void showText(Ctl& c, float v) {
  char b[32];
  if (isnan(v)) snprintf(b, sizeof(b), "--");
  else          snprintf(b, sizeof(b), "%.*f%s", c.s.dec, static_cast<double>(v), c.s.unit);
  if (dial(c)) {
    const lv_font_t* f = bigFont(2 * c.r, b);
    if (lv_obj_get_style_text_font(c.text, LV_PART_MAIN) != f) lv_obj_set_style_text_font(c.text, f, 0);
  }
  setText(c.text, b);
  setTextColor(c.text, (isnan(v) || !c.enabled) ? COL_DIM : COL_TEXT);
}

// The colour at a value: of its zone, or the control's
uint32_t colorAt(const Ctl& c, float v) {
  for (uint8_t i = 0; i < c.s.nz; ++i) if (v <= c.s.zone_to[i]) return c.s.zone_color[i];
  return c.s.nz ? c.s.zone_color[c.s.nz - 1] : c.s.color;
}

void showColor(Ctl& c, float v) {
  const uint32_t rgb = c.enabled ? colorAt(c, isnan(v) ? c.s.min : v) : COL_DIM;
  const lv_color_t col = lv_color_hex(rgb);
  if (upright(c)) {
    if (c.fill != rgb) lv_obj_invalidate(c.bar);
    c.fill = rgb;
  } else if (dial(c)) {
    if (!lv_color_eq(lv_obj_get_style_arc_color(c.bar, LV_PART_INDICATOR), col))
      lv_obj_set_style_arc_color(c.bar, col, LV_PART_INDICATOR);
  } else if (!lv_color_eq(lv_obj_get_style_bg_color(c.bar, LV_PART_INDICATOR), col)) {
    lv_obj_set_style_bg_color(c.bar, col, LV_PART_INDICATOR);
  }
}

void showPos(Ctl& c, int32_t pos, bool glide) {
  if (upright(c) && c.pos != pos) lv_obj_invalidate(c.bar);
  c.pos = pos;
  if (upright(c)) return;
  if (dial(c)) arcGlide(c.bar, pos, glide);
  else         barGlide(c.bar, pos, glide);
}

void userValue(Ctl& c, bool glide) {              // shown at once, the owner hears later
  c.known = true;
  c.value = valueAt(c, c.pos);
  showText(c, c.value);
  showColor(c, c.value);
  if (glide) showPos(c, c.pos, true);
}

void send(Ctl& c) {
  c.send_at = 0;
  c.hold_until = soon(USER_HOLD_MS);
  if (c.s.set) c.s.set(c.s.ud, c.value);
}

Ctl& of(lv_event_t* e) { return *static_cast<Ctl*>(lv_event_get_user_data(e)); }

void pressedCb(lv_event_t* e) {                   // before the widget handles the press
  Ctl& c = of(e);
  if (dial(c))          arcGlideStop(c.bar);
  else if (!upright(c)) barGlideStop(c.bar);
  c.touched = true;
  c.was_known = c.known;
  c.was_value = c.value;
  c.was_pos   = c.pos;
}

void changedCb(lv_event_t* e) {
  Ctl& c = of(e);
  c.pos = dial(c) ? lv_arc_get_value(c.bar) : lv_slider_get_value(c.bar);
  userValue(c, false);
}

// Upright: the position under the finger
void draggedCb(lv_event_t* e) {
  Ctl& c = of(e);
  lv_indev_t* in = lv_indev_active();
  if (!in) return;
  lv_point_t p;
  lv_indev_get_point(in, &p);
  lv_area_t a;
  lv_obj_get_coords(c.bar, &a);
  float f = static_cast<float>(p.y - a.y1 - GRIP / 2) / LV_MAX(lv_area_get_height(&a) - GRIP, 1);
  f = LV_CLAMP(0.0f, f, 1.0f);
  if (c.s.type == CTL_VSLIDER) f = 1 - f;
  const int32_t pos = static_cast<int32_t>(lroundf(f * c.steps));
  c.touched = true;
  if (pos == c.pos && c.known) return;
  lv_obj_add_flag(c.bar, LV_OBJ_FLAG_USER_1);
  showPos(c, pos, false);
  userValue(c, false);
}

void releasedCb(lv_event_t* e) {
  Ctl& c = of(e);
  if (!c.touched) return;
  c.touched = false;
  // a touch in the middle of the ring turns nothing
  if (c.known && posOf(c, c.value) == c.pos && c.send_at == 0 &&
      lv_obj_has_flag(c.bar, LV_OBJ_FLAG_USER_1)) {
    lv_obj_remove_flag(c.bar, LV_OBJ_FLAG_USER_1);
    send(c);
  }
}

// Not the user's wish: a false touch, or a swipe for the menu that began here
void lostCb(lv_event_t* e) {
  Ctl& c = of(e);
  if (!c.touched) return;
  c.touched = false;
  if (!lv_obj_has_flag(c.bar, LV_OBJ_FLAG_USER_1)) return;
  lv_obj_remove_flag(c.bar, LV_OBJ_FLAG_USER_1);
  c.known = c.was_known;
  c.value = c.was_value;
  showPos(c, c.was_pos, false);
  showText(c, c.known ? c.value : NAN);
  showColor(c, c.known ? c.value : NAN);
}

// VALUE_CHANGED only: something was really turned
void turnedCb(lv_event_t* e) { lv_obj_add_flag(of(e).bar, LV_OBJ_FLAG_USER_1); }

void step(Ctl& c, int32_t d) {
  // from a value between two steps to the next step in that direction
  int32_t p = c.known ? c.pos : 0;
  if (c.known && !isnan(c.value)) {
    const float at = part(c, c.value) * c.steps;
    p = d > 0 ? static_cast<int32_t>(floorf(at + 0.01f)) : static_cast<int32_t>(ceilf(at - 0.01f));
  }
  c.pos = LV_CLAMP(0, p + d, c.steps);
  userValue(c, true);
  c.send_at = soon(STEP_SEND_MS);
}
void minusCb(lv_event_t* e) { step(of(e), -1); }
void plusCb(lv_event_t* e)  { step(of(e), 1); }

// The buttons of a blind: all the way, at once
void endCb(lv_event_t* e) {
  Ctl& c = of(e);
  showPos(c, lv_event_get_current_target_obj(e) == c.minus ? 0 : c.steps, false);
  userValue(c, false);
  send(c);
}
void stopCb(lv_event_t* e) {
  Ctl& c = of(e);
  c.hold_until = 0;                               // where it stopped counts
  if (c.s.stop) c.s.stop(c.s.ud);
}

// A window with its blind, or a bar that fills from below
void uprightDrawCb(lv_event_t* e) {
  const Ctl& c = of(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(c.bar, &a);
  const bool blind = c.s.type == CTL_BLIND;
  const int32_t way = lv_area_get_height(&a) - GRIP;
  const float   f = static_cast<float>(c.pos) / c.steps;
  const int32_t at = a.y1 + GRIP / 2 + static_cast<int32_t>(lroundf((blind ? f : 1 - f) * way));   // middle of the grip
  lv_draw_rect_dsc_t d;
  const auto rect = [&](int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color, int32_t radius) {
    if (x2 < x1 || y2 < y1) return;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    d.radius = radius;
    const lv_area_t r = {x1, y1, x2, y2};
    lv_draw_rect(layer, &d, &r);
  };
  const int32_t mid = (a.x1 + a.x2) / 2, top = a.y1 + GRIP / 2, bottom = a.y2 - GRIP / 2;
  if (blind) {
    const int32_t x1 = a.x1 + 5, x2 = a.x2 - 5;
    rect(x1, top, x2, bottom, COL_DIM, 3);                                      // frame, then the panes
    const uint32_t glass = c.enabled ? 0x1C3B57 : COL_PANEL_HI;
    const int32_t half = (top + bottom) / 2;
    rect(x1 + 2, top + 2, mid - 1, half - 1, glass, 0);
    rect(mid + 1, top + 2, x2 - 2, half - 1, glass, 0);
    rect(x1 + 2, half + 1, mid - 1, bottom - 2, glass, 0);
    rect(mid + 1, half + 1, x2 - 2, bottom - 2, glass, 0);
    if (c.known) for (int32_t y = top; y < at; y += 7) rect(x1, y, x2, LV_MIN(y + 5, at), c.fill, 0);
  } else {
    rect(mid - 7, top, mid + 7, bottom, COL_BORDER, 7);
    if (c.known && at < bottom) rect(mid - 7, LV_MIN(at, bottom - 14), mid + 7, bottom, c.fill, 7);
  }
  if (!c.known) return;
  const int32_t half = blind ? (a.x2 - a.x1) / 2 : LV_MIN((a.x2 - a.x1) / 2, 20);
  rect(mid - half, at - (blind ? 4 : 6), mid + half, at + (blind ? 4 : 5), c.enabled ? COL_TEXT : COL_MUTED, 5);
}

void scaleDrawCb(lv_event_t* e) {
  const Ctl& c = of(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(c.scale, &a);
  const lv_point_t mid = {a.x1 + c.r, a.y1 + c.r};
  const int32_t in = c.r - c.s.thick;

  lv_draw_arc_dsc_t z;                            // zones: a thin ring inside
  lv_draw_arc_dsc_init(&z);
  z.center = mid;
  z.radius = static_cast<uint16_t>(in - 2);
  z.width = 3;
  float from = 0;
  for (uint8_t i = 0; i < c.s.nz; ++i) {
    const float to = (i + 1 == c.s.nz) ? 1.0f : part(c, c.s.zone_to[i]);
    if (to <= from) continue;
    z.start_angle = A0 + SWEEP * from;
    z.end_angle   = A0 + SWEEP * to;
    z.color = lv_color_hex(c.enabled ? c.s.zone_color[i] : COL_BORDER);
    lv_draw_arc(layer, &z);
    from = to;
  }

  if (c.r >= 50) {
    const int32_t n = c.r >= 80 ? 40 : 20, major = c.r >= 80 ? 10 : 5;
    const int32_t out = in - (c.s.nz ? 8 : 5);
    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    for (int32_t i = 0; i <= n; ++i) {
      const bool m = i % major == 0;
      const float w = (A0 + static_cast<float>(SWEEP) * i / n) * 3.14159265f / 180.0f;
      const float s = sinf(w), k = cosf(w), len = out - (m ? 9 : 5);
      l.p1 = {static_cast<lv_value_precise_t>(lroundf(mid.x + k * out)), static_cast<lv_value_precise_t>(lroundf(mid.y + s * out))};
      l.p2 = {static_cast<lv_value_precise_t>(lroundf(mid.x + k * len)), static_cast<lv_value_precise_t>(lroundf(mid.y + s * len))};
      l.width = m ? 2 : 1;
      l.color = lv_color_hex(m ? COL_MUTED : COL_DIM);
      lv_draw_line(layer, &l);
    }
  }

  if (!isnan(c.mark)) {
    const float w = (A0 + SWEEP * part(c, c.mark)) * 3.14159265f / 180.0f;
    const int32_t r = in - 8;
    const int32_t x = mid.x + lroundf(cosf(w) * r), y = mid.y + lroundf(sinf(w) * r);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(c.mark_color);
    d.radius = LV_RADIUS_CIRCLE;
    const lv_area_t dot = {x - 5, y - 5, x + 5, y + 5};
    lv_draw_rect(layer, &d, &dot);
  }
}

void deletedCb(lv_event_t* e) {
  Ctl* c = &of(e);
  c->~Ctl();
  lv_free(c);
}

// The drag must not count as a swipe over the page
void barEvents(Ctl& c) {
  lv_obj_remove_flag(c.bar, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(c.bar, pressedCb,
                      static_cast<lv_event_code_t>(LV_EVENT_PRESSED | LV_EVENT_PREPROCESS), &c);
  if (upright(c)) {
    lv_obj_add_event_cb(c.bar, draggedCb, LV_EVENT_PRESSED, &c);
    lv_obj_add_event_cb(c.bar, draggedCb, LV_EVENT_PRESSING, &c);
  } else {
    lv_obj_add_event_cb(c.bar, turnedCb, LV_EVENT_VALUE_CHANGED, &c);
    lv_obj_add_event_cb(c.bar, changedCb, LV_EVENT_VALUE_CHANGED, &c);
  }
  lv_obj_add_event_cb(c.bar, releasedCb, LV_EVENT_RELEASED, &c);
  lv_obj_add_event_cb(c.bar, lostCb, LV_EVENT_PRESS_LOST, &c);
}

lv_obj_t* stepButton(Ctl& c, int32_t x, int32_t y, int32_t w, int32_t h, bool up) {
  lv_obj_t* b = mkButton(c.root, x, y, w, h, up ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS,
                         h >= 36 ? &z2s_font_22 : &z2s_font_16, COL_PANEL_HI, up ? plusCb : minusCb, &c);
  lv_obj_set_style_bg_color(b, lv_color_hex(COL_BORDER), LV_STATE_PRESSED);
  return b;
}

lv_obj_t* centered(Ctl& c, int32_t dy, uint32_t color, int32_t w) {
  lv_obj_t* l = mkLabel(c.root, &z2s_font_14, color, "");
  setOneLine(l, w);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  const int32_t h = lv_font_get_line_height(&z2s_font_14);
  lv_obj_set_pos(l, c.cx - w / 2, c.cy + dy - h / 2);
  return l;
}

void buildDial(Ctl& c) {
  const int32_t w = c.s.w, h = c.s.h;
  const bool knob = c.s.type == CTL_KNOB;
  const int32_t bh = c.s.buttons ? (h >= 180 ? 40 : 32) : 0;
  const int32_t edge = knob ? 6 : 2;              // the knob is wider than the ring
  // the open side of the ring is at the bottom: it is 0.854 of its width high
  int32_t d = static_cast<int32_t>((h - 2 * edge - (bh ? bh + 4 : 0)) / 0.854f);
  d = LV_MIN(d, w - 2 * edge);
  d = LV_MAX(d, 40) & ~1;
  c.r = d / 2;
  c.s.thick = d >= 160 ? 14 : (d >= 100 ? 10 : 8);
  const int32_t room = h - (bh ? bh + 4 : 0) - static_cast<int32_t>(d * 0.854f);
  c.cx = w / 2;
  c.cy = LV_MAX(room / 2, edge) + c.r;

  c.scale = lv_obj_create(c.root);
  lv_obj_remove_style_all(c.scale);
  lv_obj_set_pos(c.scale, c.cx - c.r, c.cy - c.r);
  lv_obj_set_size(c.scale, d, d);
  lv_obj_remove_flag(c.scale, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(c.scale, scaleDrawCb, LV_EVENT_DRAW_MAIN, &c);

  c.bar = lv_arc_create(c.root);
  lv_obj_set_pos(c.bar, c.cx - c.r, c.cy - c.r);
  lv_obj_set_size(c.bar, d, d);
  lv_arc_set_bg_angles(c.bar, A0, (A0 + SWEEP) % 360);
  lv_arc_set_range(c.bar, 0, c.steps);
  lv_arc_set_value(c.bar, 0);
  lv_obj_set_style_pad_all(c.bar, 0, LV_PART_MAIN);
  for (const lv_part_t p : {static_cast<lv_part_t>(LV_PART_MAIN), static_cast<lv_part_t>(LV_PART_INDICATOR)})
    lv_obj_set_style_arc_width(c.bar, c.s.thick, p);
  lv_obj_set_style_arc_color(c.bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  if (knob) {
    lv_obj_set_style_bg_color(c.bar, lv_color_hex(COL_TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(c.bar, 6, LV_PART_KNOB);
    lv_obj_add_flag(c.bar, LV_OBJ_FLAG_ADV_HITTEST);  // the middle stays free for taps
    lv_obj_set_ext_click_area(c.bar, 8);
    barEvents(c);
  } else {
    lv_obj_remove_style(c.bar, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(c.bar, LV_OBJ_FLAG_CLICKABLE);
  }

  c.text = mkLabel(c.root, &z2s_font_28, COL_TEXT, "--");
  lv_obj_align_to(c.text, c.bar, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_width(c.text, d - 2 * c.s.thick);
  lv_label_set_long_mode(c.text, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(c.text, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(c.text, LV_ALIGN_CENTER, c.cx - w / 2, c.cy - h / 2);
  if (d >= 104) {
    c.top = centered(c, d >= 160 ? -38 : -27, COL_MUTED, d / 2);
    c.sub = centered(c, d >= 160 ? 36 : 26, COL_MUTED, d * 6 / 10);
  }
  if (bh) {
    const int32_t bw = LV_MIN(w * 24 / 100, 60);
    c.minus = stepButton(c, 2, h - bh - 2, bw, bh, false);
    c.plus  = stepButton(c, w - bw - 2, h - bh - 2, bw, bh, true);
  }
}

void buildSlider(Ctl& c) {
  // a title above: the value goes to the right of it when there is no more room
  const int32_t w = c.s.w, top = c.s.title_h, h = c.s.h - top;
  const int32_t bw = c.s.buttons ? LV_MIN(h, 44) : 0;
  const int32_t x = bw ? bw + 18 : 14;
  c.bar = lv_slider_create(c.root);
  // the value is above the bar when there is room, else to the right
  const int32_t vh = lv_font_get_line_height(&z2s_font_22);
  const bool above = h >= vh + 26;
  const int32_t side = above || top ? 0 : 62;
  lv_obj_set_size(c.bar, w - 2 * x - side, 14);
  lv_obj_set_pos(c.bar, x, top + (above ? vh + (h - vh - 14) / 2 : (h - 14) / 2 + (top ? 2 : 0)));
  lv_slider_set_range(c.bar, 0, c.steps);
  lv_obj_set_style_bg_color(c.bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(c.bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(c.bar, lv_color_hex(COL_TEXT), LV_PART_KNOB);
  lv_obj_set_style_pad_all(c.bar, h >= 30 ? 7 : 4, LV_PART_KNOB);
  lv_obj_set_ext_click_area(c.bar, 14);
  barEvents(c);
  c.text = mkLabel(c.root, above ? &z2s_font_22 : &z2s_font_16, COL_TEXT, "--");
  if (above)    lv_obj_align(c.text, LV_ALIGN_TOP_MID, 0, top);
  else if (top) lv_obj_align(c.text, LV_ALIGN_TOP_RIGHT, -6, 1);
  else          lv_obj_align(c.text, LV_ALIGN_RIGHT_MID, bw ? -(bw + 8) : -4, 0);
  if (bw) {
    c.minus = stepButton(c, 0, top + (h - bw) / 2, bw, bw, false);
    c.plus  = stepButton(c, w - bw, top + (h - bw) / 2, bw, bw, true);
  }
}

// From the top: the owner's title, the picture, the value, the buttons
void buildUpright(Ctl& c) {
  const int32_t w = c.s.w, top = c.s.title_h, h = c.s.h - top;
  const bool blind = c.s.type == CTL_BLIND;
  const int32_t bh = c.s.buttons ? (h >= 160 ? 40 : 32) : 0;
  const lv_font_t* f = h - bh >= 110 && w >= 60 ? &z2s_font_22 : &z2s_font_16;
  const int32_t vh = lv_font_get_line_height(f);
  c.bar = lv_obj_create(c.root);
  lv_obj_remove_style_all(c.bar);
  const int32_t ph = h - vh - 2 - (bh ? bh + 4 : 0);
  const int32_t pw = blind ? LV_MIN(w - 4, ph * 6 / 5) : LV_MIN(w - 4, 56);
  lv_obj_set_size(c.bar, pw, ph);
  lv_obj_set_pos(c.bar, (w - pw) / 2, top);
  lv_obj_remove_flag(c.bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_ext_click_area(c.bar, 4);
  lv_obj_add_event_cb(c.bar, uprightDrawCb, LV_EVENT_DRAW_MAIN, &c);
  barEvents(c);
  c.text = mkLabel(c.root, f, COL_TEXT, "--");
  lv_obj_set_width(c.text, w);
  lv_label_set_long_mode(c.text, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(c.text, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(c.text, 0, top + ph + 2);
  if (!bh) return;
  const int32_t y = c.s.h - bh;
  if (blind) {
    static const char* const TXT[3] = {LV_SYMBOL_UP, LV_SYMBOL_STOP, LV_SYMBOL_DOWN};
    lv_obj_t** const btn[3] = {&c.minus, &c.stop, &c.plus};
    const int32_t bw = (w - 8) / 3;
    for (int32_t i = 0; i < 3; ++i) {
      *btn[i] = mkButton(c.root, i * (bw + 4), y, bw, bh, TXT[i], &z2s_font_16, COL_PANEL_HI, i == 1 ? stopCb : endCb, &c);
      lv_obj_set_style_bg_color(*btn[i], lv_color_hex(COL_BORDER), LV_STATE_PRESSED);
    }
  } else {
    const int32_t bw = (w - 4) / 2;
    c.minus = stepButton(c, 0, y, bw, bh, false);
    c.plus  = stepButton(c, w - bw, y, bw, bh, true);
  }
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
Ctl* ctlCreate(lv_obj_t* parent, const CtlSpec& spec) {
  void* mem = lv_malloc(sizeof(Ctl));
  if (!mem) return nullptr;
  Ctl* c = new (mem) Ctl();
  c->s = spec;
  if (!(c->s.max > c->s.min)) c->s.max = c->s.min + 1;
  const float range = c->s.max - c->s.min;
  if (!(c->s.step > 0)) c->s.step = range / 100;
  c->steps = static_cast<int32_t>(LV_CLAMP(1.0f, roundf(range / c->s.step), static_cast<float>(MAX_STEPS)));
  if (c->s.type == CTL_GAUGE) c->steps = 270;     // a gauge shows more than whole steps

  c->root = lv_obj_create(parent);
  lv_obj_remove_style_all(c->root);
  lv_obj_set_pos(c->root, spec.x, spec.y);
  lv_obj_set_size(c->root, spec.w, spec.h);
  lv_obj_remove_flag(c->root, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(c->root, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(c->root, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // the thumb sticks out
  lv_obj_add_event_cb(c->root, deletedCb, LV_EVENT_DELETE, c);
  if (upright(*c))   buildUpright(*c);
  else if (dial(*c)) buildDial(*c);
  else               buildSlider(*c);
  showText(*c, NAN);
  showColor(*c, NAN);
  return c;
}

void ctlSetValue(Ctl* c, float v, bool force) {
  if (!c) return;
  if (force) { c->send_at = c->hold_until = 0; }
  else if (busy(*c)) return;
  const bool glide = c->known && !force;
  if (isnan(v)) {
    if (!c->known) return;
    c->known = false;
    c->value = NAN;
    showPos(*c, 0, false);
    if (upright(*c)) lv_obj_invalidate(c->bar);
    showText(*c, NAN);
    return;
  }
  if (c->known && v == c->value && !force) return;
  if (!c->known && upright(*c)) lv_obj_invalidate(c->bar);
  c->known = true;
  c->value = v;
  showPos(*c, posOf(*c, v), glide);
  showText(*c, v);
  showColor(*c, v);
}

void ctlSetTexts(Ctl* c, const char* top, const char* sub, uint32_t sub_color) {
  if (!c || !c->top) return;
  setText(c->top, top);
  const lv_font_t* f = lv_text_get_width(sub, strlen(sub), &z2s_font_14, 0) > lv_obj_get_style_width(c->sub, 0)
                         ? &z2s_font_12 : &z2s_font_14;
  if (lv_obj_get_style_text_font(c->sub, LV_PART_MAIN) != f) lv_obj_set_style_text_font(c->sub, f, 0);
  setText(c->sub, sub);
  setTextColor(c->sub, sub_color);
}

void ctlSetMark(Ctl* c, float v, uint32_t color) {
  if (!c || !c->scale) return;
  if ((isnan(v) && isnan(c->mark)) || (v == c->mark && color == c->mark_color)) return;
  c->mark = v;
  c->mark_color = color;
  lv_obj_invalidate(c->scale);
}

void ctlEnable(Ctl* c, bool on) {
  if (!c || c->enabled == on) return;
  c->enabled = on;
  if (upright(*c)) lv_obj_invalidate(c->bar);
  for (lv_obj_t* o : {c->bar, c->minus, c->plus, c->stop}) {
    if (!o) continue;
    if (on) lv_obj_remove_state(o, LV_STATE_DISABLED);
    else    lv_obj_add_state(o, LV_STATE_DISABLED);
  }
  if (c->minus) setTextColor(lv_obj_get_child(c->minus, 0), on ? COL_TEXT : COL_DIM);
  if (c->plus)  setTextColor(lv_obj_get_child(c->plus, 0), on ? COL_TEXT : COL_DIM);
  if (c->stop)  setTextColor(lv_obj_get_child(c->stop, 0), on ? COL_TEXT : COL_DIM);
  if (!on) c->send_at = 0;
  showText(*c, c->value);
  showColor(*c, c->value);
}

int32_t ctlRadius(const Ctl* c) { return c ? c->r : 0; }

void ctlAccept(Ctl* c) { if (c && !c->touched && !c->send_at) c->hold_until = 0; }

bool ctlBusy(const Ctl* c) { return c && busy(*c); }

void ctlPoll(Ctl* c) {
  if (c && c->send_at && static_cast<int32_t>(lv_tick_get() - c->send_at) >= 0) send(*c);
}

void ctlFlush(Ctl* c) { if (c && c->send_at) send(*c); }

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
