// ============================================================================
// Z2S TFT - colour of a light: a field to touch (left to right the colour, up
// and down how strong it is; for white the temperature and the brightness),
// brightness, ready colours, on / off. For the light panel, the "Colour" button
// of a light tile and the "color" block of a Lua page. It knows nothing about channels: the owner shows a state
// and gets what the user picked. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <initializer_list>
#include <new>
#include <math.h>
#include <stdio.h>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

constexpr int32_t  GAP        = 8;
constexpr int32_t  FIELD_W    = 360;         // a pixel is a degree
constexpr int32_t  STRIP_H    = 56;          // lower than that: only the colour, no strength
constexpr uint8_t  READY      = 8;
constexpr uint32_t DRAG_MS    = 400;         // between two commands while the finger moves
constexpr uint32_t HOLD_MS    = 2500;        // the light needs a moment to follow
constexpr uint32_t OFF_COLOR  = COL_PANEL_HI;

struct Rgb { float r, g, b; };

Rgb hue(float h) {                           // 0..360, full strength
  const auto part = [h](float at) {
    const float d = fabsf(fmodf(h - at + 540.0f, 360.0f) - 180.0f);
    return LV_CLAMP(0.0f, 2.0f - d / 60.0f, 1.0f);
  };
  return {part(0), part(120), part(240)};
}
uint32_t pack(const Rgb& c) {
  return static_cast<uint32_t>(lroundf(c.r * 255)) << 16 | static_cast<uint32_t>(lroundf(c.g * 255)) << 8 |
         static_cast<uint32_t>(lroundf(c.b * 255));
}
Rgb mix(const Rgb& a, const Rgb& b, float f) {
  return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f};
}
Rgb hueSat(float h, float s) { return mix({1, 1, 1}, hue(h), s / 100); }
Rgb white(float t) {                         // 0 = warm .. 100 = cool
  const Rgb warm = {1.0f, 0.68f, 0.35f}, day = {1.0f, 0.96f, 0.90f}, cool = {0.72f, 0.84f, 1.0f};
  return t < 50 ? mix(warm, day, t / 50) : mix(day, cool, t / 50 - 1);
}
void hueSatOf(uint32_t rgb, float& h, float& s) {
  const float r = (rgb >> 16 & 255) / 255.0f, g = (rgb >> 8 & 255) / 255.0f, b = (rgb & 255) / 255.0f;
  const float hi = LV_MAX(r, LV_MAX(g, b)), lo = LV_MIN(r, LV_MIN(g, b)), d = hi - lo;
  s = hi > 0 ? 100 * d / hi : 0;
  if (d <= 0) { h = 0; return; }
  h = 60 * (hi == r ? fmodf((g - b) / d + 6, 6) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4);
}

}  // namespace

// What a finger changes
struct ColorState {
  bool      ready   = false;                 // it has a value to show
  bool      white   = false;                 // the field shown
  bool      on      = false;
  bool      seen_white = false, seen = false;   // what the light did last
  float     h = 0, sat = 100;
  float     level = 100;                     // of the colour, %
  float     cct = 0, wlevel = 100;
};

struct ColorCtl : ColorState {
  ColorSpec s;
  ColorState was;                            // before the finger came
  bool      enabled = true;
  bool      touched = false, moved = false;
  uint32_t  sent_at = 0, hold_until = 0;
  int32_t   fw = 0, fh = 0, wh = 0;          // field; its height for white
  bool      strip = false;
  lv_obj_t* root = nullptr;
  lv_obj_t* field = nullptr;
  lv_obj_t* dot = nullptr;
  lv_obj_t* bar = nullptr;                   // brightness of the colour
  lv_obj_t* preview = nullptr;
  lv_obj_t* text = nullptr;
  lv_obj_t* tab[2] = {};
  lv_obj_t* pick[READY] = {};
  uint8_t*  px[2] = {};                      // pictures of the field: colour, white
  lv_image_dsc_t dsc[2] = {};
  ~ColorCtl() { tftImageFree(px[0]); tftImageFree(px[1]); }
};

namespace {

ColorCtl& of(lv_event_t* e) { return *static_cast<ColorCtl*>(lv_event_get_user_data(e)); }

struct Ready { float a, b; };                // hue, strength / temperature, brightness
Ready readyAt(const ColorCtl& c, uint8_t i) {
  static constexpr Ready COLORS[READY] = {{0, 100}, {28, 100}, {52, 100}, {120, 100},
                                          {180, 100}, {235, 100}, {275, 100}, {325, 75}};
  static constexpr float LEVELS[READY] = {5, 15, 30, 45, 60, 75, 90, 100};
  if (!c.white) return COLORS[i];
  if (!c.s.cct) return {0, LEVELS[i]};
  return {static_cast<float>(i % 4) * 100 / 3, i < 4 ? 100.0f : 30.0f};
}
// A dark lamp is still to be seen on the display
Rgb whiteShown(const ColorCtl& c, float t, float level) { return mix({0, 0, 0}, white(c.s.cct ? t : 30), 0.15f + 0.85f * level / 100); }
Rgb readyColor(const ColorCtl& c, uint8_t i) {
  const Ready r = readyAt(c, i);
  return c.white ? whiteShown(c, r.a, r.b) : hueSat(r.a, r.b);
}

int32_t fieldH(const ColorCtl& c) { return c.white ? c.wh : c.fh; }

// The picture is made once for each kind and kept while the page is shown
bool makePicture(ColorCtl& c) {
  const uint8_t k = c.white;
  const int32_t w = c.fw, h = fieldH(c);
  if (!c.px[k]) {
    c.px[k] = tftImageAlloc(static_cast<size_t>(w) * h * 2);
    if (!c.px[k]) return false;
    static constexpr uint8_t DITHER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    uint16_t* p = reinterpret_cast<uint16_t*>(c.px[k]);
    for (int32_t x = 0; x < w; ++x) {
      const float fx = static_cast<float>(x) / LV_MAX(w - 1, 1);
      const Rgb top = k ? white(c.s.cct ? fx * 100 : 30) : hue(fx * 360);
      const Rgb low = k ? mix({0, 0, 0}, top, 0.15f) : Rgb{1, 1, 1};
      for (int32_t y = 0; y < h; ++y) {
        const Rgb q = c.strip ? top : mix(top, low, static_cast<float>(y) / LV_MAX(h - 1, 1));
        const float d = (DITHER[y & 3][x & 3] + 0.5f) / 16;
        const uint32_t r = q.r * 31 + d, g = q.g * 63 + d, b = q.b * 31 + d;
        p[y * w + x] = static_cast<uint16_t>(LV_MIN(r, 31U) << 11 | LV_MIN(g, 63U) << 5 | LV_MIN(b, 31U));
      }
    }
    lv_image_dsc_t& i = c.dsc[k];
    i.header.magic  = LV_IMAGE_HEADER_MAGIC;
    i.header.cf     = LV_COLOR_FORMAT_RGB565;
    i.header.w      = w;
    i.header.h      = h;
    i.header.stride = w * 2;
    i.data_size     = w * h * 2;
    i.data          = c.px[k];
  }
  lv_obj_set_size(c.field, w, h);
  lv_image_set_src(c.field, &c.dsc[k]);
  return true;
}

uint32_t colorOf(const ColorCtl& c, bool white_part) {
  return pack(white_part ? whiteShown(c, c.cct, c.wlevel) : hueSat(c.h, c.strip ? 100 : c.sat));
}

// Marker, preview and slider follow the values
void refresh(ColorCtl& c) {
  uint32_t col = colorOf(c, c.white);
  setHidden(c.dot, !c.ready);
  const int32_t h = fieldH(c), d = lv_obj_get_style_width(c.dot, 0);
  const float fx = c.white ? (c.s.cct ? c.cct / 100 : 0.5f) : c.h / 360;
  const float fy = c.strip ? 0.5f : 1 - (c.white ? c.wlevel : c.sat) / 100;
  // at the edge it sticks out no more than the margin of a page or a block
  const auto at = [d](float f, int32_t len) {
    const int32_t least = d / 2 - 6;
    return LV_CLAMP(least, static_cast<int32_t>(lroundf(f * (len - 1))), LV_MAX(len - 1 - least, least)) - d / 2;
  };
  lv_obj_set_pos(c.dot, lv_obj_get_style_x(c.field, 0) + at(fx, c.fw), at(fy, h));
  lv_obj_set_style_bg_color(c.dot, lv_color_hex(col), 0);
  if (c.bar) lv_obj_invalidate(c.bar);
  if (!c.preview) return;
  const bool lit = c.on && c.ready && c.enabled;
  const bool part = c.seen ? c.seen_white : c.white;     // what is lit, not the field looked at
  col = colorOf(c, part);
  lv_obj_set_style_bg_color(c.preview, lv_color_hex(lit ? col : OFF_COLOR), 0);
  char b[16];
  if (lit) snprintf(b, sizeof(b), "%d%%", static_cast<int>(lroundf(part ? c.wlevel : c.level)));
  else     snprintf(b, sizeof(b), "%s", c.enabled ? "Off" : "--");
  setText(c.text, b);
  const uint32_t lum = ((col >> 16 & 255) * 3 + (col >> 8 & 255) * 6 + (col & 255)) / 10;
  setTextColor(c.text, lit && lum > 120 ? 0x000000 : c.enabled ? COL_TEXT : COL_DIM);
  setTextColor(lv_obj_get_child(c.preview, 0), lit && lum > 120 ? 0x000000 : c.enabled ? COL_TEXT : COL_DIM);
}

void showKind(ColorCtl& c, bool white_field) {
  c.white = white_field;
  if (!makePicture(c)) setHidden(c.field, true);
  if (c.bar) setHidden(c.bar, c.white);
  for (uint8_t i = 0; i < READY; ++i)
    if (c.pick[i]) lv_obj_set_style_bg_color(c.pick[i], lv_color_hex(pack(readyColor(c, i))), 0);
  for (uint8_t i = 0; i < 2; ++i) {
    if (!c.tab[i]) continue;
    const bool sel = i == c.white;
    lv_obj_set_style_bg_color(c.tab[i], lv_color_hex(sel ? COL_ACCENT : COL_PANEL_HI), 0);
    setTextColor(lv_obj_get_child(c.tab[i], 0), sel ? 0x000000 : COL_TEXT);
  }
  refresh(c);
}

void send(ColorCtl& c, uint8_t what, bool last) {
  c.sent_at = lv_tick_get();
  c.hold_until = c.sent_at + HOLD_MS;
  if (!c.hold_until) c.hold_until = 1;
  c.on = true;
  c.moved = false;
  // the light goes over to this part by itself: no news
  c.seen = true;
  c.seen_white = c.white;
  ColorPick p;
  p.what  = what;
  p.last  = last;
  p.rgb   = pack(hueSat(c.h, c.strip ? 100 : c.sat));
  p.level = static_cast<uint8_t>(lroundf(c.white ? c.wlevel : c.level));
  p.cct   = c.s.cct ? static_cast<int8_t>(lroundf(c.cct)) : -1;
  if (c.s.set) c.s.set(c.s.ud, p);
}

bool finger(lv_obj_t* o, float& fx, float& fy) {
  lv_indev_t* in = lv_indev_active();
  if (!in) return false;
  lv_point_t p;
  lv_indev_get_point(in, &p);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  fx = static_cast<float>(p.x - a.x1) / LV_MAX(lv_area_get_width(&a) - 1, 1);
  fy = static_cast<float>(p.y - a.y1) / LV_MAX(lv_area_get_height(&a) - 1, 1);
  fx = LV_CLAMP(0.0f, fx, 1.0f);
  fy = LV_CLAMP(0.0f, fy, 1.0f);
  return true;
}

void drag(ColorCtl& c, uint8_t what, float& a, float va, float& b, float vb) {
  if (!c.touched) {
    c.sent_at = lv_tick_get();                            // the first command after a moment
    c.was = c;
  }
  c.touched = true;
  if (a != va || b != vb || !c.ready) {
    a = va; b = vb;
    c.ready = c.on = c.moved = true;
    c.seen = true;
    c.seen_white = c.white;
    refresh(c);
  }
  if (c.moved && c.s.live && lv_tick_elaps(c.sent_at) >= DRAG_MS) send(c, what, false);
}

// A false touch, or a swipe for the menu that began here: nothing to send
void lost(ColorCtl& c) {
  c.touched = c.moved = false;
  c.hold_until = 0;                          // what it sent on the way is read back
  static_cast<ColorState&>(c) = c.was;
  refresh(c);
}

void fieldCb(lv_event_t* e) {
  ColorCtl& c = of(e);
  const lv_event_code_t code = lv_event_get_code(e);
  const uint8_t what = c.white ? COLOR_WHITE : COLOR_RGB;
  if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
    float x, y;
    if (!finger(c.field, x, y)) return;
    if (c.white) drag(c, what, c.cct, c.s.cct ? roundf(x * 100) : c.cct, c.wlevel, LV_MAX(roundf(100 - y * 100), 1.0f));
    else         drag(c, what, c.h, roundf(x * 360), c.sat, c.strip ? 100 : roundf(100 - y * 100));
  } else if (c.touched && code == LV_EVENT_PRESS_LOST) {
    lost(c);
  } else if (c.touched) {
    c.touched = false;
    send(c, what, true);
  }
}

void barCb(lv_event_t* e) {
  ColorCtl& c = of(e);
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
    float x, y;
    if (finger(c.bar, x, y)) drag(c, COLOR_LEVEL, c.level, LV_MAX(roundf(x * 100), 1.0f), c.level, LV_MAX(roundf(x * 100), 1.0f));
  } else if (c.touched && code == LV_EVENT_PRESS_LOST) {
    lost(c);
  } else if (c.touched) {
    c.touched = false;
    send(c, COLOR_LEVEL, true);
  }
}

// From dark to the colour, with a grip
void barDrawCb(lv_event_t* e) {
  const ColorCtl& c = of(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(c.bar, &a);
  const int32_t in = 5;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 7;
  d.bg_grad.dir = LV_GRAD_DIR_HOR;
  d.bg_grad.stops_count = 2;
  d.bg_grad.stops[0].color = lv_color_hex(0x10151C);
  d.bg_grad.stops[0].opa = LV_OPA_COVER;
  d.bg_grad.stops[0].frac = 0;
  d.bg_grad.stops[1].color = lv_color_hex(c.enabled ? colorOf(c, false) : COL_DIM);
  d.bg_grad.stops[1].opa = LV_OPA_COVER;
  d.bg_grad.stops[1].frac = 255;
  const lv_area_t way = {a.x1, a.y1 + in, a.x2, a.y2 - in};
  lv_draw_rect(layer, &d, &way);
  if (!c.ready) return;
  const int32_t x = a.x1 + 5 + lroundf((lv_area_get_width(&a) - 11) * c.level / 100);
  lv_draw_rect_dsc_init(&d);
  d.radius = 5;
  d.bg_color = lv_color_hex(c.enabled ? COL_TEXT : COL_MUTED);
  d.border_color = lv_color_hex(0x10151C);
  d.border_width = 1;
  const lv_area_t grip = {x - 5, a.y1, x + 5, a.y2};
  lv_draw_rect(layer, &d, &grip);
}

void pickCb(lv_event_t* e) {
  ColorCtl& c = of(e);
  for (uint8_t i = 0; i < READY; ++i) {
    if (c.pick[i] != lv_event_get_current_target_obj(e)) continue;
    const Ready r = readyAt(c, i);
    if (c.white) { if (c.s.cct) c.cct = r.a; c.wlevel = r.b; }
    else         { c.h = r.a; c.sat = r.b; }
    c.ready = c.on = c.seen = true;
    c.seen_white = c.white;
    refresh(c);
    send(c, c.white ? COLOR_WHITE : COLOR_RGB, true);
  }
}

// Only another field: the light changes with the next touch
void tabCb(lv_event_t* e) {
  ColorCtl& c = of(e);
  const bool w = lv_event_get_current_target_obj(e) == c.tab[1];
  if (w != c.white) showKind(c, w);
}

void toggleCb(lv_event_t* e) {
  ColorCtl& c = of(e);
  c.hold_until = 0;
  if (c.s.toggle) c.s.toggle(c.s.ud);
}

void deletedCb(lv_event_t* e) {
  ColorCtl* c = &of(e);
  c->~ColorCtl();
  lv_free(c);
}

// The finger must not count as a swipe over the page
void touchEvents(ColorCtl& c, lv_obj_t* o, lv_event_cb_t cb) {
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  for (const lv_event_code_t k : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
    lv_obj_add_event_cb(o, cb, k, &c);
}

}  // namespace

ColorCtl* colorCreate(lv_obj_t* parent, const ColorSpec& spec) {
  void* mem = lv_malloc(sizeof(ColorCtl));
  if (!mem) return nullptr;
  ColorCtl* c = new (mem) ColorCtl();
  c->s = spec;
  const int32_t w = spec.w, h = spec.h;
  c->root = lv_obj_create(parent);
  lv_obj_remove_style_all(c->root);
  lv_obj_set_pos(c->root, spec.x, spec.y);
  lv_obj_set_size(c->root, w, h);
  lv_obj_remove_flag(c->root, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(c->root, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(c->root, LV_OBJ_FLAG_OVERFLOW_VISIBLE);         // the marker sticks out
  lv_obj_add_event_cb(c->root, deletedCb, LV_EVENT_DELETE, c);

  // from what there is room for: the column on the right, ready colours, brightness
  const int32_t side = !spec.toggle ? 0 : (w >= 300 && h >= 120) ? 96 : (w >= 200 && h >= 80) ? 62 : 0;
  const int32_t row  = h >= 180 ? 36 : 0;
  const int32_t bh   = (spec.color && spec.toggle) ? (h >= 180 ? 36 : h >= 100 ? 28 : 0) : 0;
  c->fw = LV_MIN(w - (side ? side + GAP : 0), FIELD_W);
  c->wh = h - (row ? row + GAP : 0);
  c->fh = c->wh - (bh ? bh + GAP : 0);
  c->strip = c->fh < STRIP_H && spec.color;
  const int32_t x = side ? 0 : (w - c->fw) / 2;

  c->field = lv_image_create(c->root);
  lv_obj_set_pos(c->field, x, 0);
  lv_obj_set_style_radius(c->field, 6, 0);
  touchEvents(*c, c->field, fieldCb);
  if (bh) {
    c->bar = lv_obj_create(c->root);
    lv_obj_remove_style_all(c->bar);
    lv_obj_set_pos(c->bar, x, c->fh + GAP);
    lv_obj_set_size(c->bar, c->fw, bh);
    lv_obj_add_event_cb(c->bar, barDrawCb, LV_EVENT_DRAW_MAIN, c);
    touchEvents(*c, c->bar, barCb);
  }
  const int32_t gap = c->fw >= 280 ? 6 : 4, bw = (c->fw - (READY - 1) * gap) / READY;
  if (row && bw >= 20) for (uint8_t i = 0; i < READY; ++i) {
    c->pick[i] = mkButton(c->root, x + i * (bw + gap), h - row, bw, row, nullptr, nullptr, COL_PANEL_HI, pickCb, c);
    lv_obj_set_style_border_color(c->pick[i], lv_color_hex(COL_TEXT), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(c->pick[i], 3, LV_STATE_PRESSED);
  }
  if (side) {
    const bool both = spec.color && spec.white;
    const int32_t th = h >= 180 ? 48 : 30, sx = w - side;
    const int32_t ph = h - (both ? 2 * (th + GAP / 2) + GAP / 2 : 0);
    c->preview = mkButton(c->root, sx, 0, side, ph, LV_SYMBOL_POWER, ph >= 90 ? &z2s_font_28 : &z2s_font_16,
                          OFF_COLOR, toggleCb, c);
    c->text = mkLabel(c->preview, side >= 90 ? &z2s_font_22 : &z2s_font_14, COL_TEXT, "");
    if (ph >= 60) {
      lv_obj_align(lv_obj_get_child(c->preview, 0), LV_ALIGN_CENTER, 0, ph >= 90 ? -16 : -11);
      lv_obj_align(c->text, LV_ALIGN_CENTER, 0, ph >= 90 ? 18 : 11);
    } else {
      setHidden(lv_obj_get_child(c->preview, 0), true);
      lv_obj_center(c->text);
    }
    static const char* const TXT[2] = {"Colour", "White"};
    if (both) for (int32_t i = 0; i < 2; ++i)
      c->tab[i] = mkButton(c->root, sx, h - (2 - i) * th - (1 - i) * GAP / 2, side, th, TXT[i],
                           side >= 90 ? &z2s_font_16 : &z2s_font_14, COL_PANEL_HI, tabCb, c);
  }
  // no switch: one of the two
  c->dot = lv_obj_create(c->root);
  lv_obj_remove_style_all(c->dot);
  const int32_t d = c->fh >= 90 ? 26 : 20;
  lv_obj_set_size(c->dot, d, d);
  lv_obj_set_style_radius(c->dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(c->dot, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(c->dot, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_border_width(c->dot, 3, 0);
  lv_obj_set_style_outline_color(c->dot, lv_color_hex(0x000000), 0);
  lv_obj_set_style_outline_width(c->dot, 1, 0);
  lv_obj_remove_flag(c->dot, LV_OBJ_FLAG_CLICKABLE);
  showKind(*c, !spec.color);
  return c;
}

void colorSetRgb(ColorCtl* c, uint32_t rgb, bool known) {
  if (!c || colorBusy(c)) return;
  c->ready = known;
  if (known) hueSatOf(rgb, c->h, c->sat);
  refresh(*c);
}

void colorSetLight(ColorCtl* c, const TftChSnap& s) {
  if (!c || colorBusy(c)) return;
  const bool white_only = s.kind == TFT_CK_DIMMER;
  const float wl = s.kind == TFT_CK_RGB ? 0 : s.v[0], cl = s.kind == TFT_CK_RGB ? s.v[0] : white_only ? 0 : s.v[1];
  bool changed = !c->ready || c->on != s.on;
  c->on = s.on;
  c->ready = true;
  const auto take = [&](float& v, float now) { if (v != now) { v = now; changed = true; } };
  // the values of a part that is off are the ones to start with
  if (wl > 0) take(c->wlevel, wl);
  if (cl > 0) take(c->level, cl);
  if (s.cct <= 100) take(c->cct, s.cct);
  if (s.rgb) {
    float h, sat;
    hueSatOf(s.rgb, h, sat);
    if (pack(hueSat(c->h, c->sat)) != s.rgb) { take(c->h, h); take(c->sat, sat); }   // 360 stays 360
  }
  // follow the light when it went over to the other part, not a look at the other field
  if (s.on && c->s.color && c->s.white && c->tab[0]) {
    const bool w = wl > 0;
    if (!c->seen || c->seen_white != w) {
      c->seen = changed = true;
      c->seen_white = w;
      if (c->white != w) { showKind(*c, w); return; }
    }
  }
  if (changed) refresh(*c);
}

void colorEnable(ColorCtl* c, bool on) {
  if (!c || c->enabled == on) return;
  c->enabled = on;
  lv_obj_set_style_image_opa(c->field, on ? LV_OPA_COVER : LV_OPA_30, 0);
  for (lv_obj_t* o : {c->field, c->bar, c->preview})
    if (o) { if (on) lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE); }
  for (lv_obj_t* o : c->pick) if (o) {
    if (on) lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(o, on ? LV_OPA_COVER : LV_OPA_30, 0);
  }
  refresh(*c);
}

bool colorBusy(const ColorCtl* c) {
  return c && (c->touched || (c->hold_until && static_cast<int32_t>(c->hold_until - lv_tick_get()) > 0));
}

void colorSend(uint8_t gw, uint8_t ch, const TftChSnap& s, const ColorPick& p) {
  if (p.what == COLOR_WHITE)      sendChannelCmd(gw, ch, TFT_ACT_SET_WHITE, p.level, p.cct);
  else if (p.what == COLOR_LEVEL) sendChannelCmd(gw, ch, TFT_ACT_SET_VALUE, p.level, s.kind == TFT_CK_DIMMER_RGB ? 1 : 0);
  else                            sendChannelCmd(gw, ch, TFT_ACT_SET_COLOR, static_cast<int32_t>(p.rgb));
}

// ============================================================================
// The panel page: one light, over the whole page
// ============================================================================
namespace {

struct Light {                                // goes with its page: built again every time
  uint8_t   ch = TFT_CH_NONE;
  uint8_t   can = 0;
  ColorCtl* ctl = nullptr;
  lv_obj_t* parent = nullptr;
};
Light s_l;

uint8_t canOf(const TftChSnap& s) { return static_cast<uint8_t>(s.kind << 3 | s.can_color << 2 | s.can_white << 1 | (s.cct <= 100)); }

void lightSet(void*, const ColorPick& p) {
  TftChSnap s;
  if (readChannel(0, s_l.ch, s)) colorSend(0, s_l.ch, s, p);
}
void lightToggle(void*) { sendCmd(s_l.ch, TFT_ACT_TOGGLE, 0); }

void lightFill() {
  lv_obj_clean(s_l.parent);
  s_l.ctl = nullptr;
  TftChSnap s;
  const bool found = s_l.ch != TFT_CH_NONE && readChannel(0, s_l.ch, s);
  s_l.can = found ? canOf(s) : 0;
  if (!found || !(s.can_color || s.can_white)) {
    char msg[64];
    if (s_l.ch == TFT_CH_NONE) snprintf(msg, sizeof(msg), "Choose a light\nin the /tft editor");
    else snprintf(msg, sizeof(msg), found ? "Channel %u is not a light" : "No channel %u", s_l.ch);
    lv_obj_t* l = mkLabel(s_l.parent, &z2s_font_16, COL_MUTED, msg);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return;
  }
  ColorSpec c;
  c.x = 8; c.y = 8; c.w = 464; c.h = 228;
  c.color = s.can_color;
  c.white = s.can_white;
  c.cct = s.cct <= 100;
  c.live = true;
  c.set = lightSet;
  c.toggle = lightToggle;
  s_l.ctl = colorCreate(s_l.parent, c);
  colorSetLight(s_l.ctl, s);
  colorEnable(s_l.ctl, s.online);
}

}  // namespace

void lightBuild(lv_obj_t* parent, const TftPageConfig& pg) {
  s_l = Light();
  s_l.parent = parent;
  s_l.ch = pg.slots[0].primary_ch;
  lightFill();
}

void lightPoll() {
  if (colorBusy(s_l.ctl)) return;
  TftChSnap s;
  const bool found = s_l.ch != TFT_CH_NONE && readChannel(0, s_l.ch, s);
  if ((found ? canOf(s) : 0) != s_l.can) { lightFill(); return; }
  if (!s_l.ctl) return;
  colorSetLight(s_l.ctl, s);
  colorEnable(s_l.ctl, s.online);
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
