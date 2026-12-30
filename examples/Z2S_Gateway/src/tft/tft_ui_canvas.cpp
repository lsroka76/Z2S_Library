// ============================================================================
// Z2S TFT - canvas block of the Lua pages: lines, rectangles, circles, arcs,
// triangles, texts and icons at the places the script gives. One object with a
// copy of the list, drawn straight into the layer. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <math.h>
#include <string.h>
#include "tft_ui_internal.h"
#include "tft_pages.h"

namespace tftui {

namespace {

constexpr int32_t NEAR = 12;         // px a tap may miss a shape by

struct Shape {
  TftLpShape s;
  lv_area_t  box;                    // all that it paints, relative to the object
  const lv_font_t*      font;        // text, icon that is a symbol
  const char*           text;
  const lv_image_dsc_t* img;         // icon that is a picture
};

struct Canvas {
  uint8_t n;
  char    text[TFT_LP_CTEXT];
  Shape   shapes[1];                 // n of them
};

lv_color_t from565(uint16_t c) {
  const uint32_t r = c >> 11, g = (c >> 5) & 0x3F, b = c & 0x1F;
  return lv_color_make(static_cast<uint8_t>(r << 3 | r >> 2), static_cast<uint8_t>(g << 2 | g >> 4),
                       static_cast<uint8_t>(b << 3 | b >> 2));
}

// First character of '\0'-terminated UTF-8
uint32_t firstChar(const char* s) {
  const unsigned char c = static_cast<unsigned char>(*s);
  uint8_t more = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
  uint32_t cp = c < 0x80 ? c : c & (0x3FU >> more);
  while (more-- && *++s) cp = (cp << 6) | (*s & 0x3F);
  return cp;
}

void grow(lv_area_t& a, int32_t by) { a.x1 -= by; a.y1 -= by; a.x2 += by; a.y2 += by; }

// Works out everything that doesn't change until the script sends new shapes
void prepare(Shape& o, const Canvas& c) {
  const TftLpShape& s = o.s;
  switch (s.kind) {
    case TFT_LP_SHAPE_LINE:
      o.box = {LV_MIN(s.x, s.a), LV_MIN(s.y, s.b), LV_MAX(s.x, s.a), LV_MAX(s.y, s.b)};
      grow(o.box, s.width / 2 + 1);
      break;
    case TFT_LP_SHAPE_RECT:
      o.box = {s.x, s.y, s.x + s.a - 1, s.y + s.b - 1};
      break;
    case TFT_LP_SHAPE_CIRCLE:
    case TFT_LP_SHAPE_ARC:
      o.box = {s.x - s.a, s.y - s.a, s.x + s.a, s.y + s.a};
      break;
    case TFT_LP_SHAPE_TRIANGLE:
      o.box = {LV_MIN3(s.x, s.a, s.c), LV_MIN3(s.y, s.b, s.d), LV_MAX3(s.x, s.a, s.c), LV_MAX3(s.y, s.b, s.d)};
      break;
    case TFT_LP_SHAPE_TEXT: {
      o.text = c.text + s.ref;
      o.font = lpFont(s.size, s.mono);
      lv_point_t z;
      lv_text_get_size(&z, o.text, o.font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
      const uint8_t h = s.align & 0x0F, v = s.align >> 4;
      const int32_t x = s.x - (h == TFT_LP_ALIGN_CENTER ? z.x / 2 : h == TFT_LP_ALIGN_END ? z.x : 0);
      const int32_t y = s.y - (v == TFT_LP_ALIGN_CENTER ? z.y / 2 : v == TFT_LP_ALIGN_END ? z.y : 0);
      o.box = {x, y, x + z.x - 1, y + z.y - 1};
      if (s.size == 48) o.box.y2 += 8;                 // the comma hangs below the line
      break;
    }
    case TFT_LP_SHAPE_ICON: {
      o.img = iconImage(s.ref, LV_MAX(s.size, 24));
      if (o.img) {
        const int32_t w = o.img->header.w, h = o.img->header.h;
        o.box = {s.x - w / 2, s.y - h / 2, s.x - w / 2 + w - 1, s.y - h / 2 + h - 1};
        break;
      }
      o.text = iconSymbol(s.ref);
      if (!o.text) { o.box = {0, 0, -1, -1}; break; }
      o.font = lpFont(s.size >= 28 ? 28 : s.size >= 22 ? 22 : s.size >= 16 ? 16 : s.size >= 14 ? 14 : 12, false);
      // the middle of the glyph itself comes to x, y
      lv_font_glyph_dsc_t g;
      int32_t x = s.x - s.size / 2, y = s.y - lv_font_get_line_height(o.font) / 2, w = s.size;
      if (lv_font_get_glyph_dsc(o.font, &g, firstChar(o.text), 0)) {
        x = s.x - g.ofs_x - g.box_w / 2;
        y = s.y - (lv_font_get_line_height(o.font) - o.font->base_line - g.ofs_y - g.box_h / 2);
        w = LV_MAX(static_cast<int32_t>(g.adv_w), g.ofs_x + g.box_w);
      }
      o.box = {x, y, x + w - 1, y + lv_font_get_line_height(o.font) - 1};
      break;
    }
    default:
      o.box = {0, 0, -1, -1};
      break;
  }
}

void drawCb(lv_event_t* e) {
  const Canvas* c = static_cast<const Canvas*>(lv_event_get_user_data(e));
  lv_obj_t* obj = lv_event_get_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  if (!c || !layer) return;
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  const int32_t all = lv_obj_get_style_opa_recursive(obj, LV_PART_MAIN);
  // the display is drawn in strips: skip what is outside this one
  lv_area_t clip = layer->_clip_area;
  lv_area_move(&clip, -a.x1, -a.y1);

  for (uint8_t k = 0; k < c->n; ++k) {
    const Shape& o = c->shapes[k];
    const TftLpShape& s = o.s;
    if (!s.opacity || o.box.x2 < o.box.x1 || o.box.y2 < o.box.y1 || o.box.x1 > clip.x2 || o.box.x2 < clip.x1 ||
        o.box.y1 > clip.y2 || o.box.y2 < clip.y1) continue;
    const lv_opa_t opa = static_cast<lv_opa_t>(all * s.opacity / 100);
    const lv_color_t color = from565(s.color);
    lv_area_t box = o.box;
    lv_area_move(&box, a.x1, a.y1);
    switch (s.kind) {
      case TFT_LP_SHAPE_LINE: {
        lv_draw_line_dsc_t l;
        lv_draw_line_dsc_init(&l);
        l.p1.x = a.x1 + s.x; l.p1.y = a.y1 + s.y;
        l.p2.x = a.x1 + s.a; l.p2.y = a.y1 + s.b;
        l.width = s.width;
        l.color = color;
        l.opa   = opa;
        l.round_start = l.round_end = s.width > 2;     // so that the parts of a longer line join
        lv_draw_line(layer, &l);
        break;
      }
      case TFT_LP_SHAPE_RECT:
      case TFT_LP_SHAPE_CIRCLE: {
        lv_draw_rect_dsc_t r;
        lv_draw_rect_dsc_init(&r);
        r.radius = s.kind == TFT_LP_SHAPE_CIRCLE ? LV_RADIUS_CIRCLE : s.size;
        if (s.width) {
          r.bg_opa = LV_OPA_TRANSP;
          r.border_width = s.width;
          r.border_color = color;
          r.border_opa = opa;
        } else {
          r.bg_color = color;
          r.bg_opa = opa;
        }
        lv_draw_rect(layer, &r, &box);
        break;
      }
      case TFT_LP_SHAPE_ARC: {
        const int32_t span = s.c - s.b;
        if (span <= 0 || s.a < 1) break;
        lv_draw_arc_dsc_t r;
        lv_draw_arc_dsc_init(&r);
        r.center.x = a.x1 + s.x;
        r.center.y = a.y1 + s.y;
        r.radius = static_cast<uint16_t>(s.a);
        r.width  = LV_MIN(static_cast<int32_t>(s.width), static_cast<int32_t>(s.a));
        r.color  = color;
        r.opa    = opa;
        const int32_t from = ((s.b - 90) % 360 + 360) % 360;      // LVGL: 0 = right
        r.start_angle = span >= 360 ? 0 : from;
        r.end_angle   = span >= 360 ? 360 : from + span;
        lv_draw_arc(layer, &r);
        break;
      }
      case TFT_LP_SHAPE_TRIANGLE: {
        lv_draw_triangle_dsc_t t;
        lv_draw_triangle_dsc_init(&t);
        t.p[0].x = a.x1 + s.x; t.p[0].y = a.y1 + s.y;
        t.p[1].x = a.x1 + s.a; t.p[1].y = a.y1 + s.b;
        t.p[2].x = a.x1 + s.c; t.p[2].y = a.y1 + s.d;
        t.color = color;
        t.opa   = opa;
        lv_draw_triangle(layer, &t);
        break;
      }
      default:
        if (o.img) {
          lv_draw_image_dsc_t i;
          lv_draw_image_dsc_init(&i);
          i.src = o.img;
          i.opa = opa;
          lv_draw_image(layer, &i, &box);
        } else if (o.text && o.text[0]) {
          lv_draw_label_dsc_t l;
          lv_draw_label_dsc_init(&l);
          l.text  = o.text;                            // stays until the object goes
          l.font  = o.font;
          l.color = color;
          l.opa   = opa;
          l.flag  = LV_TEXT_FLAG_EXPAND;               // one line
          lv_draw_label(layer, &l, &box);
        }
        break;
    }
  }
}

void freeCb(lv_event_t* e) { lv_free(lv_event_get_user_data(e)); }

// Distance of a point from what the finger aims at
float distance(const Shape& o, float x, float y) {
  if (o.box.x2 < o.box.x1 || o.box.y2 < o.box.y1) return INFINITY;
  const TftLpShape& s = o.s;
  if (s.kind == TFT_LP_SHAPE_LINE) {
    const float dx = s.a - s.x, dy = s.b - s.y, len = dx * dx + dy * dy;
    const float t = len > 0 ? fmaxf(0, fminf(1, ((x - s.x) * dx + (y - s.y) * dy) / len)) : 0;
    return fmaxf(0, hypotf(x - s.x - t * dx, y - s.y - t * dy) - s.width / 2.0f);
  }
  if (s.kind == TFT_LP_SHAPE_CIRCLE || s.kind == TFT_LP_SHAPE_ARC)
    return fmaxf(0, hypotf(x - s.x, y - s.y) - s.a);
  const float dx = fmaxf(0, fmaxf(o.box.x1 - x, x - o.box.x2)), dy = fmaxf(0, fmaxf(o.box.y1 - y, y - o.box.y2));
  return hypotf(dx, dy);
}

}  // namespace

lv_obj_t* canvasCreate(lv_obj_t* parent, const TftLpCanvas& src, int32_t w, int32_t h) {
  const uint8_t n = LV_MIN(src.n, TFT_LP_SHAPES);
  const size_t bytes = sizeof(Canvas) + n * sizeof(Shape);
  // many canvases on one page: leave the rest of the display its memory
  lv_mem_monitor_t mon{};
  lv_mem_monitor(&mon);
  if (mon.free_biggest_size < bytes + 32U * 1024U) return nullptr;
  Canvas* c = static_cast<Canvas*>(lv_malloc_zeroed(bytes));
  if (!c) return nullptr;
  memcpy(c->text, src.text, sizeof(c->text));
  c->n = n;
  for (uint8_t i = 0; i < n; ++i) {
    c->shapes[i].s = src.shapes[i];
    prepare(c->shapes[i], *c);
  }
  lv_obj_t* o = lv_obj_create(parent);
  if (!o) { lv_free(c); return nullptr; }
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, -1, -1);                           // children start inside the border
  lv_obj_set_size(o, w, h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);        // the block takes the tap
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_user_data(o, c);
  lv_obj_add_event_cb(o, drawCb, LV_EVENT_DRAW_MAIN, c);
  lv_obj_add_event_cb(o, freeCb, LV_EVENT_DELETE, c);
  return o;
}

void canvasHit(lv_obj_t* canvas, const lv_point_t& p, TftLpTap& t) {
  const Canvas* c = static_cast<const Canvas*>(lv_obj_get_user_data(canvas));
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  t.has_xy = true;
  t.x = static_cast<int16_t>(p.x - a.x1);
  t.y = static_cast<int16_t>(p.y - a.y1);
  float best = NEAR + 0.5f;
  for (int32_t i = c->n - 1; i >= 0; --i) {            // the topmost of equally near ones
    const Shape& o = c->shapes[i];
    if (!o.s.id) continue;
    const float d = distance(o, t.x, t.y);
    if (d >= best) continue;
    best = d;
    strncpy(t.text, c->text + o.s.id, sizeof(t.text) - 1);
  }
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
