// ============================================================================
// Z2S TFT - pages filled by the Lua script (z2s.tft_page): value, list,
// cards, chart, text, icon and image blocks on a 4 x 4 grid. UI task only; the data
// comes from tft_pages.h.
//
// A page is rebuilt when the script describes it again; after z2s.tft_set()
// only that block is drawn again.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tft_ui_internal.h"
#include "tft_pages.h"

namespace tftui {

namespace {

// Grid: 4 columns of 110 px and 4 rows of 51 px, 8 px apart
constexpr int32_t CELL_W = 110, CELL_H = 51, GAP = 8;
constexpr int32_t PAD    = 10;

struct BlockUi {
  lv_obj_t* obj    = nullptr;
  uint32_t  rev    = 0;
  uint8_t   type   = 0;
  int32_t   w      = 0, h = 0;
  bool      stale  = false;
  uint8_t   img_slot  = 0;           // image: what is drawn
  uint8_t   img_state = TFT_IMG_MISSING;
  char      id[TFT_LP_ID_LEN] = {};
  // tappable parts (rows, cards, headlines), relative to the block
  uint8_t   items  = 0;
  bool      items_x = false;         // side by side (cards), else stacked
  int16_t   from[TFT_LP_CARDS] = {}, to[TFT_LP_CARDS] = {};
};

BlockUi     s_b[TFT_LP_BLOCKS];
uint8_t     s_n          = 0;
uint8_t     s_page       = 0;        // 1..12
uint32_t    s_layout_rev = 0;
uint32_t    s_changes    = 0;
uint32_t    s_img_changes = 0;
uint16_t    s_tap_mask   = 0;
lv_obj_t*   s_parent     = nullptr;
TftLpBlock* s_data       = nullptr;  // copy of the block being drawn (LVGL pool)

uint32_t rgb(uint32_t color, uint32_t fallback) {
  return color ? (color & 0xFFFFFFUL) : fallback;
}

int32_t textW(const lv_font_t* font, const char* s) {
  lv_point_t p;
  lv_text_get_size(&p, s, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p.x;
}

int32_t lineH(const lv_font_t* font) { return lv_font_get_line_height(font); }

// Next character of '\0'-terminated UTF-8, cleaned by tftLpCopyText()
uint32_t nextChar(const char*& s) {
  const unsigned char c = static_cast<unsigned char>(*s);
  uint32_t cp; uint8_t n;
  if (c < 0x80)      { cp = c;        n = 1; }
  else if (c < 0xE0) { cp = c & 0x1F; n = 2; }
  else if (c < 0xF0) { cp = c & 0x0F; n = 3; }
  else               { cp = c & 0x07; n = 4; }
  for (++s; --n && *s; ++s) cp = (cp << 6) | (*s & 0x3F);
  return cp;
}

bool fontHas(const lv_font_t* font, const char* s) {
  while (*s) {
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(font, &g, nextChar(s), 0)) return false;
  }
  return true;
}

// Largest font that fits; the 48 px one has digits only
const lv_font_t* fitFont(const char* s, int32_t w, int32_t h, const lv_font_t* largest) {
  static const lv_font_t* const F[] = {&z2s_font_48, &z2s_font_28, &z2s_font_22, &z2s_font_16};
  bool on = false;
  for (const lv_font_t* f : F) {
    if (f == largest) on = true;
    if (!on) continue;
    if (lineH(f) <= h && fontHas(f, s) && textW(f, s) <= w) return f;
  }
  return &z2s_font_14;
}

lv_obj_t* label(lv_obj_t* p, const lv_font_t* f, uint32_t color, const char* text,
                int32_t x, int32_t y, int32_t w, lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  lv_obj_t* l = mkLabel(p, f, color, text);
  setOneLine(l, w);
  if (f == &z2s_font_48) lv_obj_set_height(l, lineH(f) + 8);   // room for the comma's tail
  lv_obj_set_pos(l, x, y);
  if (align != LV_TEXT_ALIGN_LEFT) lv_obj_set_style_text_align(l, align, 0);
  return l;
}

// Draws the icon centred in a size x size box; returns false without one
bool icon(lv_obj_t* p, uint16_t id, int32_t x, int32_t y, int32_t size, uint32_t color,
          uint8_t anim = TFT_LP_ANIM_NONE) {
  if (const lv_image_dsc_t* img = iconImage(id, size)) {
    lv_obj_t* o = lv_image_create(p);
    lv_image_set_src(o, img);
    const int32_t s = img->header.w;
    lv_obj_set_pos(o, x + (size - s) / 2, y + (size - s) / 2);
    iconAnimate(o, anim, id);        // an image turns around its centre
    return true;
  }
  if (const char* sym = iconSymbol(id)) {
    const lv_font_t* f = (size >= 40) ? &z2s_font_28 : &z2s_font_16;
    lv_obj_t* l = mkLabel(p, f, color, sym);
    lv_obj_set_width(l, size);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, x, y + (size - lineH(f)) / 2);
    if (anim == TFT_LP_ANIM_SPIN) {
      // turn around the middle of the glyph, not of the line
      const char* c = sym;
      lv_font_glyph_dsc_t g;
      if (lv_font_get_glyph_dsc(f, &g, nextChar(c), 0)) {
        lv_obj_set_style_transform_pivot_x(l, (size - g.adv_w) / 2 + g.ofs_x + g.box_w / 2, 0);
        lv_obj_set_style_transform_pivot_y(l, lineH(f) - f->base_line - g.ofs_y - g.box_h / 2, 0);
      }
    }
    iconAnimate(l, anim, 0);
    return true;
  }
  return false;
}

uint32_t changeColor(const char* s) {
  if (s[0] == '-') return COL_ALERT;
  if (s[0] == '+') return COL_ON;
  return COL_MUTED;
}

// "+1.2%" -> arrow and text, right-aligned at x + w
void changeLabel(lv_obj_t* p, const char* s, int32_t x, int32_t y, int32_t w) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%s%s", (s[0] == '-') ? LV_SYMBOL_DOWN " " :
                                     (s[0] == '+') ? LV_SYMBOL_UP " " : "", s);
  label(p, &z2s_font_14, changeColor(s), buf, x, y, w, LV_TEXT_ALIGN_RIGHT);
}

const lv_font_t* fontOf(uint8_t size, const lv_font_t* fallback) {
  switch (size) {
    case 14: return &z2s_font_14;
    case 16: return &z2s_font_16;
    case 22: return &z2s_font_22;
    case 28: return &z2s_font_28;
    case 48: return &z2s_font_48;
    default: return fallback;
  }
}

// The largest font a value may use: the script's, never above the layout's
const lv_font_t* maxFont(const TftLpBlock& d, const lv_font_t* largest) {
  // by size: the line of the digits-only 48 px font is lower than the 28 px one
  const uint8_t size = (largest == &z2s_font_48) ? 48 : (largest == &z2s_font_28) ? 28 : 22;
  return (d.font && d.font < size) ? fontOf(d.font, largest) : largest;
}

const lv_font_t* titleFont(const TftLpBlock& d) { return fontOf(d.title_font, &z2s_font_14); }

// ---- alignment: the script's, else the one of the layout ------------------
lv_text_align_t alignOf(uint8_t own, uint8_t block, lv_text_align_t fallback) {
  switch (own ? own : block) {
    case TFT_LP_ALIGN_START:  return LV_TEXT_ALIGN_LEFT;
    case TFT_LP_ALIGN_CENTER: return LV_TEXT_ALIGN_CENTER;
    case TFT_LP_ALIGN_END:    return LV_TEXT_ALIGN_RIGHT;
    default:                  return fallback;
  }
}

lv_text_align_t titleAlign(const TftLpBlock& d) {
  return alignOf(d.title_align, d.align, LV_TEXT_ALIGN_LEFT);
}

// Offset of something that leaves <room> px free
int32_t shiftX(lv_text_align_t a, int32_t room) {
  return (a == LV_TEXT_ALIGN_CENTER) ? room / 2 : (a == LV_TEXT_ALIGN_RIGHT) ? room : 0;
}

int32_t shiftY(uint8_t valign, int32_t room) {
  return (valign == TFT_LP_ALIGN_CENTER) ? room / 2 : (valign == TFT_LP_ALIGN_END) ? room : 0;
}

// Distance of a text from the edge: a centred one may use a little more room,
// the others stand under the title
int32_t edgeOf(lv_text_align_t a) { return (a == LV_TEXT_ALIGN_CENTER) ? 6 : PAD; }

// Space between a value and the line under it: the comma of the 48 px font
// hangs below its line
int32_t under(const lv_font_t* f, int32_t room) {
  return (f == &z2s_font_48) ? LV_CLAMP(0, room, 5) : 0;
}

uint8_t valignOf(const TftLpBlock& d, uint8_t fallback) { return d.valign ? d.valign : fallback; }

// Title line at the top; returns the y below it
int32_t titleLine(BlockUi& b, const TftLpBlock& d) {
  if (!d.title[0]) return 8;
  const lv_font_t* f = titleFont(d);
  label(b.obj, f, rgb(d.title_color, COL_MUTED), d.title, PAD, 5, b.w - 2 * PAD, titleAlign(d));
  return 5 + lineH(f) + 3;
}

void addItem(BlockUi& b, int32_t from, int32_t to) {
  if (b.items >= TFT_LP_CARDS) return;
  b.from[b.items] = static_cast<int16_t>(from);
  b.to[b.items]   = static_cast<int16_t>(to);
  b.items++;
}

// ---------------------------------------------------------------------------
// value
// ---------------------------------------------------------------------------
void drawValue(BlockUi& b, const TftLpBlock& d) {
  const TftLpValue& v = d.u.value;
  const uint32_t color = rgb(v.color, COL_TEXT);
  const int32_t h14 = lineH(&z2s_font_14);
  const char* val = v.value[0] ? v.value : "--";
  const int32_t iw = b.w - 2 * PAD;
  // a value centred by the layout (narrow blocks) takes its lines along
  const lv_text_align_t base = (b.h >= 80 && b.w < 200) ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
  const lv_text_align_t va = alignOf(d.value_align, d.align, base);
  const lv_text_align_t sa[2] = {alignOf(d.sub_align, d.align, base),
                                 alignOf(d.sub2_align, d.align, base)};

  // one row high, nothing but the value: it may stand anywhere
  const bool alone = !d.title[0] && !v.sub[0] && !v.sub2[0] && !v.change[0];
  if (b.h < 80 && b.w >= 200 && alone && (d.value_align || d.align || d.valign)) {
    const int32_t is = v.icon ? 40 + 8 : 0;
    const lv_font_t* f = fitFont(val, iw - is, b.h, maxFont(d, &z2s_font_28));
    const int32_t vw = LV_MIN(textW(f, val) + 2, iw - is);
    // without align the value keeps its place on the right, the icon on the left
    const bool moved = d.value_align || d.align;
    const int32_t x = PAD + (moved ? shiftX(va, iw - is - vw) : 0);
    if (v.icon) icon(b.obj, v.icon, moved ? x : 8, (b.h - 40) / 2, 40, color, v.anim);
    label(b.obj, f, color, val, moved ? x + is : b.w - PAD - vw,
          3 + shiftY(valignOf(d, TFT_LP_ALIGN_CENTER), b.h - 6 - lineH(f)), vw,
          moved ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT);
    return;
  }

  if (b.h < 80 && b.w >= 200) {
    // one row high: icon | title / sub | value (and change)
    int32_t x = PAD;
    if (v.icon && icon(b.obj, v.icon, 8, (b.h - 40) / 2, 40, color, v.anim)) x = 54;
    const int32_t vh = v.change[0] ? b.h - h14 - 8 : b.h;
    const lv_font_t* f = fitFont(val, (b.w - x) * 3 / 5, vh, maxFont(d, &z2s_font_28));
    const char* top = d.title[0] ? d.title : v.sub;
    const char* low = d.title[0] ? v.sub : v.sub2;
    int32_t vw, tw;
    for (;;) {
      vw = LV_MAX(textW(f, val), v.change[0] ? 70 : 0) + 2;
      tw = b.w - PAD - vw - 8 - x;
      if (f != &z2s_font_28 || (textW(&z2s_font_16, top) <= tw && textW(&z2s_font_14, low) <= tw)) break;
      f = &z2s_font_22;                                // more room for the text
    }
    const lv_font_t* tf = fitFont(top, tw, low[0] ? b.h - h14 - 10 : b.h,
                                  d.title[0] ? fontOf(d.title_font, &z2s_font_16) : &z2s_font_16);
    label(b.obj, f, color, val, b.w - PAD - vw, v.change[0] ? 5 : (b.h - lineH(f)) / 2, vw,
          LV_TEXT_ALIGN_RIGHT);
    if (v.change[0]) changeLabel(b.obj, v.change, b.w - PAD - vw - 20, b.h - h14 - 5, vw + 20);
    label(b.obj, tf, d.title[0] ? rgb(d.title_color, COL_TEXT) : COL_TEXT, top, x, low[0] ? 5 : (b.h - lineH(tf)) / 2, tw,
          d.title[0] ? titleAlign(d) : sa[0]);
    if (low[0]) label(b.obj, &z2s_font_14, COL_MUTED, low, x, b.h - h14 - 5, tw - (v.change[0] ? 20 : 0),
                      sa[d.title[0] ? 0 : 1]);
    return;
  }

  if (b.h < 80) {
    // a single cell: title over value
    int32_t x = 8;
    if (v.icon && icon(b.obj, v.icon, 5, (b.h - 24) / 2, 24, color, v.anim)) x = 33;
    const int32_t w = b.w - x - 6;
    if (d.title[0] || v.change[0]) {
      const lv_font_t* tf = d.title[0] ? titleFont(d) : &z2s_font_14;
      if (d.title[0]) label(b.obj, tf, rgb(d.title_color, COL_MUTED), d.title, x, 4, w, titleAlign(d));
      else            changeLabel(b.obj, v.change, x, 4, w);
      const lv_font_t* f = fitFont(val, w, b.h - lineH(tf) - 4, maxFont(d, &z2s_font_22));
      const int32_t y = 4 + lineH(tf);
      label(b.obj, f, color, val, x,
            y + shiftY(valignOf(d, TFT_LP_ALIGN_END), b.h - 3 - y - lineH(f)), w, va);
    } else {
      const lv_font_t* f = fitFont(val, w, b.h, maxFont(d, &z2s_font_28));
      label(b.obj, f, color, val, x,
            3 + shiftY(valignOf(d, TFT_LP_ALIGN_CENTER), b.h - 6 - lineH(f)), w, va);
    }
    return;
  }

  // lines at the bottom
  int32_t bottom = b.h - 7;
  const char* subs[2] = {v.sub, v.sub2};

  if (b.w < 200) {
    // narrow: everything centred
    int32_t y = titleLine(b, d);
    const int32_t lines = (subs[0][0] ? 1 : 0) + (subs[1][0] ? 1 : 0) + (v.change[0] ? 1 : 0);
    bottom -= lines * h14;
    // the value comes first: no icon when it would only fit in a small font
    const int32_t room = bottom - y, h28 = lineH(&z2s_font_28);
    int32_t is = 0;
    if (v.icon && (room >= 24 + h28 || room < h28)) {
      is = (bottom - y >= 64 + 32) ? 64 : (bottom - y >= 40 + 24) ? 40 : 24;
    }
    const lv_font_t* f = fitFont(val, b.w - 12, bottom - y - is, maxFont(d, &z2s_font_48));
    const int32_t tail = (d.valign && lines) ? under(f, bottom - y - is - lineH(f)) : 0;
    const int32_t left = bottom - y - is - lineH(f) - tail;
    // valign keeps icon, value and lines together; without it the icon stands
    // at the top, the lines at the bottom and the value between them
    const bool group = d.valign && left > 0;
    const int32_t off = group ? shiftY(d.valign, left) : 0;
    if (is) icon(b.obj, v.icon, edgeOf(va) + shiftX(va, b.w - 2 * edgeOf(va) - is), y + off, is,
                 color, v.anim);
    const int32_t vx = (textW(f, val) > b.w - 2 * PAD) ? 6 : edgeOf(va);
    label(b.obj, f, color, val, vx, y + is + (group ? off : left / 2), b.w - 2 * vx, va);
    int32_t ly = group ? y + is + off + lineH(f) + tail : bottom;
    if (v.change[0]) {
      label(b.obj, &z2s_font_14, changeColor(v.change), v.change, edgeOf(va), ly, b.w - 2 * edgeOf(va), va);
      ly += h14;
    }
    for (int i = 0; i < 2; ++i) {
      if (!subs[i][0]) continue;
      label(b.obj, &z2s_font_14, COL_MUTED, subs[i], edgeOf(sa[i]), ly, b.w - 2 * edgeOf(sa[i]), sa[i]);
      ly += h14;
    }
    return;
  }

  // normal: title and change on top, icon | value, lines below
  int32_t y = 8;
  if (d.title[0] || v.change[0]) {
    const int32_t cw = v.change[0] ? textW(&z2s_font_14, v.change) + 26 : 0;
    const lv_font_t* tf = d.title[0] ? titleFont(d) : &z2s_font_14;
    if (d.title[0]) {
      // in the middle of the block, not of the space the change leaves
      const bool mid = cw && titleAlign(d) == LV_TEXT_ALIGN_CENTER && textW(tf, d.title) <= iw - 2 * cw;
      label(b.obj, tf, rgb(d.title_color, COL_MUTED), d.title, PAD + (mid ? cw : 0), 5,
            iw - (mid ? 2 : 1) * cw, titleAlign(d));
    }
    if (v.change[0]) changeLabel(b.obj, v.change, b.w - PAD - cw, 5, cw);
    y = 5 + lineH(tf) + 3;
  }
  const int32_t is = v.icon ? ((b.h - y >= 70) ? 64 : 40) : 0;
  int32_t x = is ? 6 + is + 8 : PAD;
  int32_t w = b.w - x - PAD;

  const lv_font_t* sf[2] = {&z2s_font_14, &z2s_font_14};
  int32_t sh = 0;                                      // height of the lines
  for (int i = 1; i >= 0; --i) {
    if (!subs[i][0]) continue;
    // the first line gets the larger font when there is room for it
    if (i == 0 && bottom - sh - y >= 72) sf[0] = &z2s_font_16;
    sh += lineH(sf[i]) + 1;
  }
  bottom -= sh;
  const lv_font_t* f = fitFont(val, w, bottom - y, maxFont(d, &z2s_font_48));

  // the icon stands beside the value and the lines below it
  int32_t ix = 6, iy = y + (b.h - 6 - y - is) / 2;
  int32_t vy = y + LV_MAX((bottom - y - lineH(f)) / 2 - 2, 0);
  int32_t ly = bottom;
  if (d.valign) {
    // icon, value and lines together at the top, in the middle or at the bottom
    const int32_t tail = sh ? under(f, bottom - y - lineH(f)) : 0;
    const int32_t th = lineH(f) + tail + sh, uh = LV_MAX(th, is);
    const int32_t uy = y + LV_MAX(shiftY(d.valign, b.h - 7 - y - uh), 0);
    iy = uy + (uh - is) / 2;
    vy = uy + (uh - th) / 2;
    ly = vy + lineH(f) + tail;
  }
  if (is && va != LV_TEXT_ALIGN_LEFT && (!v.sub[0] || sa[0] == va) && (!v.sub2[0] || sa[1] == va)) {
    // all to one side: the icon goes with the texts
    int32_t tw = textW(f, val);
    for (int i = 0; i < 2; ++i) if (subs[i][0]) tw = LV_MAX(tw, textW(sf[i], subs[i]));
    const int32_t dx = shiftX(va, LV_MAX(w - tw - 2, 0));
    ix += dx;
    x += dx;
    w -= dx;
    if (va == LV_TEXT_ALIGN_CENTER) w = LV_MIN(tw + 2, w);
  }
  if (is) icon(b.obj, v.icon, ix, iy, is, color, v.anim);
  label(b.obj, f, color, val, x, vy, w, va);
  for (int i = 0; i < 2; ++i) {
    if (!subs[i][0]) continue;
    label(b.obj, sf[i], i == 0 ? 0xCBD5E1 : COL_MUTED, subs[i], x, ly, w, sa[i]);
    ly += lineH(sf[i]) + 1;
  }
}

// ---------------------------------------------------------------------------
// icon
// ---------------------------------------------------------------------------
void drawIcon(BlockUi& b, const TftLpBlock& d) {
  const TftLpValue& v = d.u.value;
  int32_t y = d.title[0] ? titleLine(b, d) : 4;
  int32_t bottom = b.h - 4;
  if (v.sub[0]) bottom -= lineH(&z2s_font_14) + 2;
  const int32_t room = LV_MIN(bottom - y, b.w - 8);
  const int32_t s = (room >= 64) ? 64 : (room >= 40) ? 40 : 24;
  const lv_text_align_t al = alignOf(0, d.align, LV_TEXT_ALIGN_CENTER);
  int32_t iy = y + (bottom - y - s) / 2;
  if (d.valign) {                                      // the line stays with the icon
    iy = y + shiftY(d.valign, LV_MAX(bottom - y - s, 0));
    bottom = LV_MIN(iy + s, bottom);
  }
  const int32_t side = (al == LV_TEXT_ALIGN_CENTER) ? 0 : PAD;
  icon(b.obj, v.icon, side + shiftX(al, b.w - 2 * side - s), iy, s, rgb(v.color, COL_TEXT), v.anim);
  if (v.sub[0]) {
    const lv_text_align_t sa = alignOf(d.sub_align, d.align, LV_TEXT_ALIGN_CENTER);
    label(b.obj, &z2s_font_14, COL_TEXT, v.sub, edgeOf(sa), bottom, b.w - 2 * edgeOf(sa), sa);
  }
}

// ---------------------------------------------------------------------------
// image: a picture uploaded in the web editor. It arrives a moment after it is
// asked for (lpagePoll draws the block again then).
// ---------------------------------------------------------------------------
void drawImage(BlockUi& b, const TftLpBlock& d) {
  const TftLpValue& v = d.u.value;
  // on its own it needs no panel around it
  const bool bare = !d.title[0] && !v.sub[0];
  lv_obj_set_style_bg_opa(b.obj, bare ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(b.obj, bare ? 0 : 1, 0);
  const int32_t edge = bare ? 0 : 1;                  // children start inside the border
  int32_t y = d.title[0] ? titleLine(b, d) : (bare ? 0 : 6);
  int32_t bottom = b.h - (bare ? 0 : 6);
  if (v.sub[0]) {
    bottom -= lineH(&z2s_font_14);
    const lv_text_align_t sa = alignOf(d.sub_align, d.align, LV_TEXT_ALIGN_CENTER);
    label(b.obj, &z2s_font_14, COL_TEXT, v.sub, edgeOf(sa), bottom, b.w - 2 * edgeOf(sa), sa);
    bottom -= 2;
  }

  TftImagePtr img;
  b.img_slot = tftImageFind(v.value);
  b.img_state = tftImageGet(b.img_slot, img);
  if (b.img_state == TFT_IMG_LOADING) return;
  if (b.img_state == TFT_IMG_READY) {
    if (lv_obj_t* o = pictureCreate(b.obj, img, b.w - (bare ? 0 : 12), bottom - y)) {
      const int32_t w = lv_image_get_src_width(o), h = lv_image_get_src_height(o);
      const int32_t side = bare ? 0 : 6;
      lv_obj_set_pos(o, side + shiftX(alignOf(0, d.align, LV_TEXT_ALIGN_CENTER), b.w - 2 * side - w) - edge,
                     y + shiftY(valignOf(d, TFT_LP_ALIGN_CENTER), bottom - y - h) - edge);
      return;
    }
  }
  char msg[48];
  if (b.img_state == TFT_IMG_DAMAGED) snprintf(msg, sizeof(msg), "%s: damaged file", v.value);
  else if (b.img_state != TFT_IMG_MISSING) snprintf(msg, sizeof(msg), "%s: low memory", v.value);
  else if (v.value[0]) snprintf(msg, sizeof(msg), "No image \"%s\"", v.value);
  else return;
  label(b.obj, &z2s_font_14, COL_DIM, msg, 2, y + (bottom - y - lineH(&z2s_font_14)) / 2, b.w - 4,
        LV_TEXT_ALIGN_CENTER);
}

// ---------------------------------------------------------------------------
// list
// ---------------------------------------------------------------------------
void drawList(BlockUi& b, const TftLpBlock& d) {
  const TftLpList& l = d.u.list;
  const int32_t top = d.title[0] ? titleLine(b, d) : 6;
  const lv_font_t* vf = fontOf(d.font, &z2s_font_16);
  const lv_font_t* lf = (d.font == 28) ? &z2s_font_22 : (d.font == 22) ? &z2s_font_16 : &z2s_font_14;
  const int32_t room = b.h - 6 - top;
  const int32_t min_h = lineH(vf);
  int32_t n = LV_MIN(static_cast<int32_t>(l.n), room / min_h);
  if (n <= 0) return;
  const int32_t rh = LV_MIN(room / n, LV_MAX(34, min_h + 6));
  const uint8_t valign = valignOf(d, d.title[0] ? TFT_LP_ALIGN_START : TFT_LP_ALIGN_CENTER);
  const int32_t y0 = top + shiftY(valign, room - rh * n);
  for (int32_t i = 0; i < n; ++i) {
    const TftLpRow& r = l.rows[i];
    const int32_t y = y0 + i * rh;
    const int32_t vw = LV_MIN(textW(vf, r.value) + 2, (b.w - 2 * PAD) * 2 / 3);
    label(b.obj, lf, COL_MUTED, r.label, PAD, y + (rh - lineH(lf)) / 2,
          b.w - 2 * PAD - vw - 6);
    label(b.obj, vf, rgb(r.color, COL_TEXT), r.value, b.w - PAD - vw,
          y + (rh - lineH(vf)) / 2, vw, LV_TEXT_ALIGN_RIGHT);
    addItem(b, y, y + rh);
  }
}

// ---------------------------------------------------------------------------
// cards
// ---------------------------------------------------------------------------
void drawCards(BlockUi& b, const TftLpBlock& d) {
  const TftLpCards& c = d.u.cards;
  if (!c.n) return;
  const int32_t cw = (b.w + 6) / c.n - 6;
  const int32_t h14 = lineH(&z2s_font_14);
  int32_t top = 0;
  if (d.title[0]) {
    label(b.obj, titleFont(d), rgb(d.title_color, COL_MUTED), d.title, 2, 0, b.w - 4, titleAlign(d));
    top = lineH(titleFont(d)) + 2;
  }
  const int32_t ch = b.h - top;
  b.items_x = true;

  // what fits: value first, then title, icon, last line
  bool any_icon = false, any_sub = false, any_title = false;
  for (uint8_t i = 0; i < c.n; ++i) {
    any_icon  |= c.cards[i].icon != 0;
    any_sub   |= c.cards[i].sub[0] != '\0';
    any_title |= c.cards[i].title[0] != '\0';
  }
  int32_t left = 0, is = 0;
  bool title = false, sub = false;
  auto arrange = [&](const lv_font_t* f) {
    left = ch - 6 - lineH(f);
    title = any_title && left >= h14;
    if (title) left -= h14;
    is = 0;
    if (any_icon && cw >= 24) {
      if (left >= 64 + (any_sub ? h14 : 0) && cw >= 68) is = 64;
      else if (left >= 40 && cw >= 40)                  is = 40;
      else if (left >= 24)                              is = 24;
    }
    left -= is;
    sub = any_sub && left >= h14 - 2;
    if (sub) left -= h14;
  };
  const int32_t w = cw - 4;
  auto pairW = [](const lv_font_t* f, const TftLpCard& k) {
    return textW(f, k.value) + (k.value2[0] ? textW(f, k.value2) + 7 : 0);
  };
  // a font above 16 only when every value fits and nothing has to go for it
  const lv_font_t* vf = (d.font == 14) ? &z2s_font_14 : &z2s_font_16;
  arrange(vf);
  if (d.font > 16) {
    const bool title0 = title, sub0 = sub, icon0 = is != 0;
    static const lv_font_t* const BIG[] = {&z2s_font_28, &z2s_font_22};
    for (const lv_font_t* f : BIG) {
      if (f == &z2s_font_28 && d.font < 28) continue;
      arrange(f);
      bool fits = left >= 0 && title == title0 && sub == sub0 && (is != 0) == icon0;
      for (uint8_t i = 0; i < c.n && fits; ++i) fits = pairW(f, c.cards[i]) <= w;
      if (fits) { vf = f; break; }
    }
    arrange(vf);
  }
  const int32_t hv = lineH(vf);
  const int32_t parts = 1 + (title ? 1 : 0) + (is ? 1 : 0) + (sub ? 1 : 0);
  const int32_t gap = LV_MAX(left, 0) / (parts + 1);
  const lv_text_align_t al = alignOf(0, d.align, LV_TEXT_ALIGN_CENTER);
  const int32_t side = (al == LV_TEXT_ALIGN_CENTER || cw < 60) ? 1 : 6;   // off the edge of the card

  for (uint8_t i = 0; i < c.n; ++i) {
    const TftLpCard& k = c.cards[i];
    const int32_t x = i * (cw + 6);
    lv_obj_t* o = mkPanel(b.obj, x, top, cw, ch);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);     // the block takes the tap
    lv_obj_set_style_bg_color(o, lv_color_hex(COL_PANEL), 0);
    int32_t y = 2 + gap;
    if (title) {
      label(o, &z2s_font_14, COL_MUTED, k.title, side, y, cw - 2 - 2 * side, al);
      y += h14 + gap;
    }
    if (is) {
      const int32_t in = (al == LV_TEXT_ALIGN_CENTER) ? 0 : 3;
      icon(o, k.icon, in + shiftX(al, cw - 2 - 2 * in - is), y, is, rgb(k.color, COL_TEXT), k.anim);
      y += is + gap;
    }
    const uint32_t vc = rgb(k.color, COL_TEXT);
    if (k.value2[0]) {
      // both values as one centred group
      const lv_font_t* f = (pairW(vf, k) <= w) ? vf : &z2s_font_14;
      const int32_t w1 = textW(f, k.value) + 1, w2 = textW(f, k.value2) + 1;
      const int32_t in = (al == LV_TEXT_ALIGN_CENTER) ? 0 : side;
      const int32_t x0 = in + LV_MAX(shiftX(al, cw - 2 - 2 * in - w1 - 6 - w2), 0);
      const int32_t dy = (hv - lineH(f)) / 2;
      label(o, f, vc, k.value, x0, y + dy, w1);
      label(o, f, COL_COOL, k.value2, x0 + w1 + 6, y + dy, w2);
    } else {
      const lv_font_t* f = fitFont(k.value, w, hv, vf);
      label(o, f, vc, k.value, side, y + (hv - lineH(f)) / 2, cw - 2 - 2 * side, al);
    }
    y += hv + gap;
    if (sub) label(o, &z2s_font_14, COL_MUTED, k.sub, side, y, cw - 2 - 2 * side, al);
    addItem(b, x, x + cw);
  }
}

// ---------------------------------------------------------------------------
// text
// ---------------------------------------------------------------------------
// Wraps s itself. LVGL counts the space at the end of a wrapped line as part of
// it, so centred and right-aligned lines would stand a little too far left.
void breakLines(char* s, const lv_font_t* f, int32_t w) {
  char* space = nullptr;                               // the last one that fits
  for (char* p = s;; ++p) {
    if (*p && *p != ' ') continue;
    const char c = *p;
    *p = '\0';
    if (space && textW(f, s) > w) {
      *space = '\n';
      s = space + 1;
    }
    *p = c;
    if (!c) return;
    space = p;
  }
}

void drawText(BlockUi& b, const TftLpBlock& d) {
  const TftLpText& t = d.u.text;
  int32_t y = d.title[0] ? titleLine(b, d) : 7;
  const lv_font_t* f = fontOf(d.font, &z2s_font_16);
  const int32_t gap = t.gap ? t.gap - 1 : 6;
  const int32_t pad = LV_MIN(gap / 2, 2);              // of the tap area
  int32_t tw = 0;                                      // time column
  for (uint8_t i = 0; i < t.n; ++i) tw = LV_MAX(tw, textW(&z2s_font_14, t.items[i].time));
  if (tw) tw = LV_MIN(tw, b.w / 3) + 8;
  const int32_t w = b.w - 2 * PAD - tw;
  const int32_t lh = lineH(f);
  const lv_text_align_t al = alignOf(0, d.align, LV_TEXT_ALIGN_LEFT);
  char text[sizeof(TftLpItem::text)];                  // of the item being placed
  auto textH = [&](const TftLpItem& it) {
    memcpy(text, it.text, sizeof(text));
    if (al != LV_TEXT_ALIGN_LEFT) breakLines(text, f, w);
    lv_point_t sz;
    lv_text_get_size(&sz, text, f, 0, 0, w, LV_TEXT_FLAG_NONE);
    return static_cast<int32_t>(sz.y);
  };
  if (d.valign && t.n) {
    int32_t used = (t.n - 1) * gap;
    for (uint8_t i = 0; i < t.n; ++i) used += textH(t.items[i]);
    y += LV_MAX(shiftY(d.valign, b.h - 5 - y - used), 0);
  }
  for (uint8_t i = 0; i < t.n; ++i) {
    const TftLpItem& it = t.items[i];
    const int32_t lines = (b.h - 5 - y) / lh;
    if (lines < 1) break;
    if (it.time[0]) {
      label(b.obj, &z2s_font_14, rgb(it.time_color, COL_MUTED), it.time, PAD, y + (lh - lineH(&z2s_font_14)) / 2, tw - 6);
    }
    const int32_t h = LV_MIN(textH(it), lines * lh);
    lv_obj_t* l = mkLabel(b.obj, f, rgb(it.color, COL_TEXT), text);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);      // cuts what does not fit
    lv_obj_set_style_text_line_space(l, 0, 0);
    lv_obj_set_style_text_align(l, al, 0);
    lv_obj_set_size(l, w, h);
    lv_obj_set_pos(l, PAD + tw, y);
    addItem(b, y - pad, y + h + pad);
    y += h + gap;
  }
}

// ---------------------------------------------------------------------------
// chart: bars and lines are drawn straight into the layer, no objects
// ---------------------------------------------------------------------------
struct Scale { float lo, hi, step; };

struct ChartUi {
  uint8_t  n;                       // points across
  uint8_t  mark;
  uint8_t  grid;                    // horizontal lines
  int16_t  grid_y[7];
  struct { uint8_t n; bool bars; uint32_t color; int16_t zero;
           int16_t y[TFT_LP_POINTS]; uint32_t colors[TFT_LP_POINTS]; } s[TFT_LP_SERIES];
};
constexpr int16_t Y_GAP = INT16_MIN;

// The range to show: the data, zero for bars, the ends set by the script
void rawRange(const TftLpSeries& s, bool with_line, float& out_lo, float& out_hi) {
  float lo = INFINITY, hi = -INFINITY;
  for (uint8_t i = 0; i < s.n; ++i) {
    if (isnan(s.v[i])) continue;
    lo = fminf(lo, s.v[i]);
    hi = fmaxf(hi, s.v[i]);
  }
  if (lo > hi) { lo = 0; hi = 1; }
  if (s.bars) {
    lo = fminf(lo, 0);
    hi = fmaxf(hi, 0);
    // bars under a line keep to the lower half
    if (with_line && hi > 0 && !s.has_max) hi *= 1.9f;
  }
  if (s.has_min) lo = s.min;
  if (s.has_max) hi = s.max;
  if (!(hi - lo > fmaxf(fabsf(hi), fabsf(lo)) * 1e-5f)) {   // flat
    const float d = s.bars ? 1.0f : fmaxf(fabsf(hi) * 0.01f, 0.5f);
    hi = lo + d;
    if (!s.bars) lo -= d;
  }
  out_lo = lo;
  out_hi = hi;
}

// 1, 2, 2.5 or 5 x 10^n, not below raw
float niceStep(float raw) {
  const float p = powf(10.0f, floorf(log10f(raw)));
  const float m = raw / p;
  return p * (m <= 1.0f ? 1.0f : m <= 2.0f ? 2.0f : m <= 2.5f ? 2.5f : m <= 5.0f ? 5.0f : 10.0f);
}

Scale niceScale(const TftLpSeries& s, bool with_line) {
  float lo, hi;
  rawRange(s, with_line, lo, hi);
  const float step = (s.axis_step > 0) ? s.axis_step : niceStep((hi - lo) / 4.0f);
  Scale r;
  r.step = step;
  r.lo = s.has_min ? lo : floorf(lo / step + 1e-3f) * step;
  r.hi = s.has_max ? hi : ceilf(hi / step - 1e-3f) * step;
  return r;
}

// Scale of the right axis: its labels stand on the k + 1 grid lines of the
// left axis, so both can be read from the same lines
Scale matchScale(const TftLpSeries& s, bool with_line, uint8_t k) {
  float lo, hi;
  rawRange(s, with_line, lo, hi);
  Scale r;
  r.step = (s.axis_step > 0) ? s.axis_step : niceStep((hi - lo) / k);
  for (uint8_t i = 0; i < 24; ++i) {
    r.lo = floorf(lo / r.step + 1e-3f) * r.step;
    r.hi = r.lo + k * r.step;
    if (r.hi >= hi - r.step * 1e-3f) break;
    r.step = (s.axis_step > 0) ? r.step * 2 : niceStep(r.step * 1.01f);
  }
  return r;
}

void fmtTick(char* buf, size_t n, float v, float step, uint8_t dec) {
  int prec = 0;
  float s = step;
  while (prec < 4 && fabsf(s - roundf(s)) > 1e-3f * fmaxf(s, 1e-3f)) { s *= 10.0f; ++prec; }
  if (dec) prec = dec - 1;                       // set by the script
  if (fabsf(v) < step * 1e-3f) v = 0;            // no "-0"
  snprintf(buf, n, "%.*f", prec, static_cast<double>(v));
}

void chartDrawCb(lv_event_t* e) {
  const ChartUi* c = static_cast<const ChartUi*>(lv_event_get_user_data(e));
  lv_obj_t* o = lv_event_get_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  if (!c || !layer || !c->n) return;
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  const int32_t w = lv_area_get_width(&a);
  const lv_opa_t opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);
  // centre of point i, in 1/1 px
  auto px = [&](int32_t i) { return a.x1 + ((2 * i + 1) * w) / (2 * c->n); };

  lv_draw_rect_dsc_t r;
  lv_draw_rect_dsc_init(&r);
  r.bg_opa = opa;
  r.bg_color = lv_color_hex(COL_BORDER);
  for (uint8_t g = 0; g < c->grid; ++g) {
    lv_area_t l = {a.x1, a.y1 + c->grid_y[g], a.x2, a.y1 + c->grid_y[g]};
    lv_draw_rect(layer, &r, &l);
  }

  // the marked point of a line chart: a thin upright line
  bool any_bars = false;
  for (const auto& s : c->s) any_bars |= s.n && s.bars;
  if (c->mark && c->mark <= c->n && !any_bars) {
    r.bg_color = lv_color_hex(COL_DIM);
    const int32_t x = px(c->mark - 1);
    lv_area_t l = {x, a.y1, x, a.y2};
    lv_draw_rect(layer, &r, &l);
  }

  // bars first, lines over them
  for (const auto& s : c->s) {
    if (!s.n || !s.bars) continue;
    const int32_t slot = w / c->n;
    const int32_t bw = LV_CLAMP(1, slot - LV_CLAMP(1, slot / 4, 6), 40);
    r.radius = (bw >= 8) ? 3 : 0;
    for (uint8_t i = 0; i < s.n && i < c->n; ++i) {
      if (s.y[i] == Y_GAP || s.y[i] == s.zero) continue;
      const int32_t x = px(i) - bw / 2;
      lv_area_t b = {x, a.y1 + LV_MIN(s.y[i], s.zero), x + bw - 1, a.y1 + LV_MAX(s.y[i], s.zero) - 1};
      const bool marked = (c->mark == i + 1);
      r.bg_color = lv_color_hex(marked ? COL_TEXT : (s.colors[i] ? s.colors[i] & 0xFFFFFFUL : s.color));
      lv_draw_rect(layer, &r, &b);
    }
  }
  for (const auto& s : c->s) {
    if (!s.n || s.bars) continue;
    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.color = lv_color_hex(s.color);
    l.width = 3;
    l.opa = opa;
    l.round_start = 1;
    l.round_end = 1;
    for (uint8_t i = 0; i < s.n && i < c->n; ++i) {
      if (s.y[i] == Y_GAP) continue;
      const bool next = i + 1 < s.n && i + 1 < c->n && s.y[i + 1] != Y_GAP;
      if (next) {
        l.p1.x = px(i);     l.p1.y = a.y1 + s.y[i];
        l.p2.x = px(i + 1); l.p2.y = a.y1 + s.y[i + 1];
        lv_draw_line(layer, &l);
      } else if (i == 0 || s.y[i - 1] == Y_GAP) {      // a point on its own
        r.radius = LV_RADIUS_CIRCLE;
        r.bg_color = l.color;
        lv_area_t d = {px(i) - 2, a.y1 + s.y[i] - 2, px(i) + 2, a.y1 + s.y[i] + 2};
        lv_draw_rect(layer, &r, &d);
      }
    }
  }
}

void chartFreeCb(lv_event_t* e) { lv_free(lv_event_get_user_data(e)); }

void drawChart(BlockUi& b, const TftLpBlock& d) {
  const TftLpChart& c = d.u.chart;
  const int32_t h14 = lineH(&z2s_font_14);
  int32_t top = 8;

  // ---- first line: title or series names, note on the right ------------
  bool names = false;
  for (uint8_t i = 0; i < c.ns; ++i) names |= c.s[i].name[0] != '\0';
  auto seriesColor = [&](uint8_t i) {
    return rgb(c.s[i].color, c.s[i].bars ? 0x2F74C0 : COL_HEAT);
  };
  if (d.title[0] || names || c.note[0]) {
    const lv_font_t* tf = d.title[0] ? titleFont(d) : &z2s_font_14;
    const int32_t y = 5 + (lineH(tf) - h14) / 2;       // of the names and the note
    int32_t nx = b.w - PAD;
    if (c.note[0]) {
      const int32_t nw = LV_MIN(textW(&z2s_font_14, c.note) + 2, b.w / 2);
      nx -= nw;
      label(b.obj, &z2s_font_14, COL_MUTED, c.note, nx, y, nw, LV_TEXT_ALIGN_RIGHT);
    }
    int32_t x = PAD;
    if (d.title[0]) {
      const int32_t tw = LV_MIN(textW(tf, d.title) + 2, LV_MAX(nx - x - 6, 10));
      label(b.obj, tf, rgb(d.title_color, COL_TEXT), d.title, x, 5, tw);
      x += tw + 14;
    }
    for (uint8_t i = 0; i < c.ns; ++i) {
      if (!c.s[i].name[0] || nx - x < 40) continue;
      lv_obj_t* m = lv_obj_create(b.obj);
      lv_obj_remove_style_all(m);
      lv_obj_set_pos(m, x, y + (h14 - 10) / 2);
      lv_obj_set_size(m, 10, 10);
      lv_obj_set_style_radius(m, c.s[i].bars ? 2 : 5, 0);
      lv_obj_set_style_bg_color(m, lv_color_hex(seriesColor(i)), 0);
      lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0);
      lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICKABLE);
      const int32_t tw = LV_MIN(textW(&z2s_font_14, c.s[i].name) + 2, nx - x - 20);
      label(b.obj, &z2s_font_14, COL_MUTED, c.s[i].name, x + 15, y, tw);
      x += 15 + tw + 14;
    }
    top = 5 + lineH(tf) + 5;
  }

  uint8_t n = 0;
  bool has_line = false;
  for (uint8_t i = 0; i < c.ns; ++i) {
    n = LV_MAX(n, c.s[i].n);
    has_line |= !c.s[i].bars && c.s[i].n;
  }
  if (!n) {
    label(b.obj, &z2s_font_14, COL_DIM, "no data", PAD, (b.h - h14) / 2, b.w - 2 * PAD,
          LV_TEXT_ALIGN_CENTER);
    return;
  }

  // ---- layout ----------------------------------------------------------
  const int32_t is = c.ni ? ((b.h - top >= 140) ? 40 : 24) : 0;
  const bool icons = is && b.h - top - is >= 60;
  const int32_t py = top + (icons ? is + 4 : 0) + 4;
  const bool xlab = c.nx && b.h - py >= 50;
  const int32_t ph = b.h - py - (xlab ? h14 + 6 : 8);
  if (ph < 16) return;

  Scale sc[TFT_LP_SERIES] = {};
  int8_t axis_l = -1, axis_r = -1;
  for (uint8_t i = 0; i < c.ns; ++i) {
    if (!c.s[i].n) continue;
    sc[i] = niceScale(c.s[i], has_line);
    if (axis_l < 0) axis_l = i;
    else if (b.w >= 300) axis_r = i;
  }

  ChartUi* u = static_cast<ChartUi*>(lv_malloc_zeroed(sizeof(ChartUi)));
  if (!u) return;
  u->n = n;
  u->mark = c.mark;
  auto yOf = [&](uint8_t i, float v) {
    const float k = (sc[i].hi - v) / (sc[i].hi - sc[i].lo);
    return static_cast<int16_t>(lroundf(LV_CLAMP(0.0f, k, 1.0f) * (ph - 1)));
  };

  // axis numbers; thinned when the lines are too close together
  char buf[16];
  const float span = sc[axis_l].hi - sc[axis_l].lo;
  float step = sc[axis_l].step;
  while (step * ph / span < h14 + 1 && step < span) step *= 2;
  int32_t lw = 0, rw = 0;
  uint8_t ng = 0;
  float tick[7];
  const float first = ceilf(sc[axis_l].lo / step - 1e-3f) * step;
  for (; ng < 7; ++ng) {
    const float v = first + ng * step;
    if (v > sc[axis_l].hi + step * 1e-3f) break;
    tick[ng] = v;
    u->grid_y[ng] = yOf(axis_l, v);
    if (c.s[axis_l].axis_hide) continue;
    fmtTick(buf, sizeof(buf), v, step, c.s[axis_l].axis_dec);
    lw = LV_MAX(lw, textW(&z2s_font_14, buf));
  }
  u->grid = ng;
  // the second scale. A line gets labels on the grid lines, or on its own
  // steps when the script fixed the scale. Bars show their top value only
  // (with axis_step: labels too), also a line on the same scale as the left.
  char rtop[16] = "";
  float rmax = -INFINITY;
  float rtick[7];
  int16_t ry[7];
  uint8_t nr = 0;
  if (axis_r >= 0) {
    const TftLpSeries& r = c.s[axis_r];
    const bool fixed = r.has_min || r.has_max;
    const bool same = sc[axis_r].lo == sc[axis_l].lo && sc[axis_r].hi == sc[axis_l].hi;
    if ((!r.bars || r.axis_step > 0) && !same) {
      if (!fixed && ng >= 2) {
        const Scale m = matchScale(r, has_line, ng - 1);
        // the plot may reach beyond the first and the last grid line
        sc[axis_r].lo = m.lo - (tick[0] - sc[axis_l].lo) / step * m.step;
        sc[axis_r].hi = m.hi + (sc[axis_l].hi - tick[ng - 1]) / step * m.step;
        sc[axis_r].step = m.step;
        for (; nr < ng; ++nr) {
          rtick[nr] = m.lo + nr * m.step;
          ry[nr] = u->grid_y[nr];
        }
      } else {
        Scale& m = sc[axis_r];
        while (m.step * ph / (m.hi - m.lo) < h14 + 1 && m.step < m.hi - m.lo) m.step *= 2;
        const float r0 = ceilf(m.lo / m.step - 1e-3f) * m.step;
        for (; nr < 7 && r0 + nr * m.step <= m.hi + m.step * 1e-3f; ++nr) {
          rtick[nr] = r0 + nr * m.step;
          ry[nr] = yOf(axis_r, rtick[nr]);
        }
      }
      if (r.axis_hide) nr = 0;
      for (uint8_t g = 0; g < nr; ++g) {
        fmtTick(buf, sizeof(buf), rtick[g], sc[axis_r].step, r.axis_dec);
        rw = LV_MAX(rw, textW(&z2s_font_14, buf));
      }
    }
  }
  if (axis_r >= 0 && !nr && !c.s[axis_r].axis_hide) {
    for (uint8_t k = 0; k < c.s[axis_r].n; ++k)
      if (!isnan(c.s[axis_r].v[k])) rmax = fmaxf(rmax, c.s[axis_r].v[k]);
    if (rmax > 0) {
      snprintf(rtop, sizeof(rtop), "%.*f", 
               c.s[axis_r].axis_dec ? c.s[axis_r].axis_dec - 1 : rmax < 10 ? 1 : 0,
               static_cast<double>(rmax));
      rw = textW(&z2s_font_14, rtop);
    }
  }
  const int32_t px = PAD + (lw ? lw + 6 : 0);
  const int32_t pw = b.w - px - PAD - (rw ? rw + 6 : 0);
  if (pw < 40) { lv_free(u); return; }
  for (uint8_t g = 0; g < ng && lw; ++g) {
    fmtTick(buf, sizeof(buf), tick[g], step, c.s[axis_l].axis_dec);
    label(b.obj, &z2s_font_14, COL_MUTED, buf, PAD, py + u->grid_y[g] - h14 / 2, lw + 1,
          LV_TEXT_ALIGN_RIGHT);
  }
  for (uint8_t g = 0; g < nr; ++g) {
    fmtTick(buf, sizeof(buf), rtick[g], sc[axis_r].step, c.s[axis_r].axis_dec);
    label(b.obj, &z2s_font_14, seriesColor(axis_r), buf, px + pw + 5, py + ry[g] - h14 / 2, rw + 2,
          LV_TEXT_ALIGN_RIGHT);
  }
  if (rtop[0]) {
    label(b.obj, &z2s_font_14, seriesColor(axis_r), rtop, px + pw + 5,
          py + yOf(axis_r, rmax) - h14 / 2, rw + 2);
  }

  for (uint8_t i = 0; i < c.ns; ++i) {
    auto& s = u->s[i];
    s.n = c.s[i].n;
    s.bars = c.s[i].bars;
    s.color = seriesColor(i);
    if (!s.n) continue;
    s.zero = yOf(i, LV_CLAMP(sc[i].lo, 0.0f, sc[i].hi)) + (sc[i].lo >= 0 ? 1 : 0);
    memcpy(s.colors, c.s[i].colors, sizeof(s.colors));
    for (uint8_t k = 0; k < s.n; ++k) {
      const float v = c.s[i].v[k];
      s.y[k] = (isnan(v) || (s.bars && v == 0)) ? Y_GAP : yOf(i, v);
    }
  }

  // ---- plot ------------------------------------------------------------
  lv_obj_t* plot = lv_obj_create(b.obj);
  lv_obj_remove_style_all(plot);
  lv_obj_set_pos(plot, px, py);
  lv_obj_set_size(plot, pw, ph + 1);
  lv_obj_remove_flag(plot, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(plot, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(plot, chartDrawCb, LV_EVENT_DRAW_MAIN, u);
  lv_obj_add_event_cb(plot, chartFreeCb, LV_EVENT_DELETE, u);

  // ---- icons and x labels, thinned to what fits ------------------------
  int32_t istep = 0;
  if (icons) {
    istep = 1;
    while (istep * pw / c.ni < is + 4 && istep < c.ni) ++istep;
    for (int32_t i = 0; i < c.ni; i += istep) {
      const int32_t cx = px + ((2 * i + 1) * pw) / (2 * c.ni);
      if (cx + is / 2 > b.w) break;
      icon(b.obj, c.icons[i], cx - is / 2, top, is, COL_TEXT);
    }
  }
  if (xlab) {
    int32_t mw = 0;
    for (uint8_t i = 0; i < c.nx; ++i) mw = LV_MAX(mw, textW(&z2s_font_14, c.x[i]));
    int32_t st = (istep && c.ni == n) ? istep : 1;    // under the icons
    const int32_t base = st;
    while (st * pw / n < mw + 8 && st < n) st += base;
    for (int32_t i = 0; i < c.nx && i < n; i += st) {
      const int32_t cx = px + ((2 * i + 1) * pw) / (2 * n);
      if (!c.x[i][0]) continue;
      const int32_t w = mw + 4;
      if (cx + mw / 2 > b.w - 2) break;
      label(b.obj, &z2s_font_14, (c.mark == i + 1) ? COL_TEXT : COL_MUTED, c.x[i], cx - w / 2,
            py + ph + 4, w, LV_TEXT_ALIGN_CENTER);
    }
  }
}

// ---------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------
void blockEventCb(lv_event_t* e) {
  const uint8_t i = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
  if (i >= s_n) return;
  const BlockUi& b = s_b[i];
  const lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_SHORT_CLICKED && code != LV_EVENT_LONG_PRESSED) return;

  TftLpTap t = {};
  t.page = s_page;
  t.hold = (code == LV_EVENT_LONG_PRESSED);
  memcpy(t.id, b.id, sizeof(t.id));
  if (b.items) {
    lv_point_t p = {0, 0};
    if (lv_indev_t* in = lv_indev_active()) lv_indev_get_point(in, &p);
    lv_area_t a;
    lv_obj_get_coords(b.obj, &a);
    const int32_t at = b.items_x ? p.x - a.x1 : p.y - a.y1;
    for (uint8_t k = 0; k < b.items; ++k) {
      if (at >= b.from[k] && at < b.to[k]) { t.item = static_cast<uint8_t>(k + 1); break; }
    }
  }
  if (!tftLpPostTap(t)) toast("Script is not ready - try again");
}

void applyTapMask() {
  s_tap_mask = tftLpTapMask();
  const bool on = (s_tap_mask & (1U << s_page)) != 0;
  for (uint8_t i = 0; i < s_n; ++i) {
    if (!s_b[i].obj) continue;
    if (on) lv_obj_add_flag(s_b[i].obj, LV_OBJ_FLAG_CLICKABLE);
    else    lv_obj_remove_flag(s_b[i].obj, LV_OBJ_FLAG_CLICKABLE);
  }
}

// ---------------------------------------------------------------------------
// Build
// ---------------------------------------------------------------------------
void setStale(BlockUi& b, bool stale) {
  if (b.stale == stale) return;
  b.stale = stale;
  lv_obj_set_style_opa(b.obj, stale ? LV_OPA_40 : LV_OPA_COVER, 0);
}

void drawBlock(uint8_t i) {
  BlockUi& b = s_b[i];
  if (!tftLpCopyBlock(s_page, i, *s_data)) return;
  const TftLpBlock& d = *s_data;
  if (!b.obj) {
    b.type = d.type;
    memcpy(b.id, d.id, sizeof(b.id));
    b.w = d.w * (CELL_W + GAP) - GAP;
    b.h = d.h * (CELL_H + GAP) - GAP;
    b.obj = mkPanel(s_parent, GAP + d.col * (CELL_W + GAP), GAP + d.row * (CELL_H + GAP), b.w, b.h);
    if (d.type == TFT_LP_CARD_ROW) {                 // the cards are the panels
      lv_obj_set_style_bg_opa(b.obj, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(b.obj, 0, 0);
    } else {
      lv_obj_set_style_bg_color(b.obj, lv_color_hex(COL_PANEL_HI), LV_STATE_PRESSED);
    }
    void* ud = reinterpret_cast<void*>(static_cast<uintptr_t>(i));
    lv_obj_add_event_cb(b.obj, blockEventCb, LV_EVENT_SHORT_CLICKED, ud);
    lv_obj_add_event_cb(b.obj, blockEventCb, LV_EVENT_LONG_PRESSED, ud);
  } else {
    lv_obj_clean(b.obj);
  }
  b.rev = d.rev;
  b.items = 0;
  switch (d.type) {
    case TFT_LP_VALUE:    drawValue(b, d); break;
    case TFT_LP_LIST:     drawList(b, d);  break;
    case TFT_LP_CARD_ROW: drawCards(b, d); break;
    case TFT_LP_CHART:    drawChart(b, d); break;
    case TFT_LP_TEXT:     drawText(b, d);  break;
    case TFT_LP_ICON:     drawIcon(b, d);  break;
    case TFT_LP_IMAGE:    drawImage(b, d); break;
    default: break;
  }
}

void buildAll() {
  lv_obj_clean(s_parent);
  for (auto& b : s_b) b = BlockUi();
  s_n = 0;
  s_layout_rev = tftLpLayoutRev(s_page);

  char title[TFT_LP_TITLE_LEN];
  uint8_t n = 0;
  uint32_t color = 0;
  const bool have = tftLpPageInfo(s_page, title, sizeof(title), n, &color);
  if (!title[0]) {
    const char* t = layout().pages[s_page - 1].title;
    if (t[0]) snprintf(title, sizeof(title), "%s", t);
    else      snprintf(title, sizeof(title), "Page %u", s_page);
  }
  topBarSetTitle(title, rgb(color, COL_TEXT));

  if (!s_data) s_data = static_cast<TftLpBlock*>(lv_malloc_zeroed(sizeof(TftLpBlock)));
  if (!have || !s_data) {
    char msg[96];
    snprintf(msg, sizeof(msg), "Waiting for the Lua script.\nIt fills this page with z2s.tft_page(%u, ...).",
             s_page);
    lv_obj_t* l = mkLabel(s_parent, &z2s_font_16, COL_MUTED, msg);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return;
  }
  for (uint8_t i = 0; i < n; ++i) {
    s_n = i + 1;
    drawBlock(i);
  }
  applyTapMask();
}

// A picture was loaded, stored or deleted
void pollImages() {
  const uint32_t c = tftImageChangeCount();
  const bool changed = c != s_img_changes;
  s_img_changes = c;
  for (uint8_t i = 0; i < s_n; ++i) {
    const BlockUi& b = s_b[i];
    if (b.type != TFT_LP_IMAGE) continue;
    bool redraw = changed;
    if (!redraw && b.img_state != TFT_IMG_READY && b.img_slot) {
      TftImagePtr img;
      redraw = tftImageGet(b.img_slot, img) != b.img_state;
      if (redraw) { drawBlock(i); continue; }          // img keeps it alive until then
    }
    if (redraw) drawBlock(i);
  }
}

}  // namespace

// ============================================================================
// Public (tft_ui_internal.h)
// ============================================================================
void lpageBuild(lv_obj_t* parent, uint8_t page_index) {
  s_parent  = parent;
  s_page    = page_index + 1;
  s_changes = tftLpChangeCount();
  s_img_changes = tftImageChangeCount();
  buildAll();
  lpageTick1s();                     // old data is grey from the start
}

void lpagePoll() {
  if (tftLpTapMask() != s_tap_mask) applyTapMask();
  pollImages();
  const uint32_t c = tftLpChangeCount();
  if (c == s_changes) return;
  s_changes = c;
  if (tftLpLayoutRev(s_page) != s_layout_rev) { buildAll(); return; }
  for (uint8_t i = 0; i < s_n; ++i) {
    const uint32_t r = tftLpBlockRev(s_page, i, nullptr, nullptr);
    if (r && r != s_b[i].rev) { drawBlock(i); setStale(s_b[i], false); }
  }
}

void lpageTick1s() {
  for (uint8_t i = 0; i < s_n; ++i) {
    uint32_t age = 0;
    uint16_t limit = 0;
    if (tftLpBlockRev(s_page, i, &age, &limit)) setStale(s_b[i], limit && age > limit);
  }
}

void lpageGlobalPoll() {
  const uint8_t p = tftLpTakeShow();
  if (!p || !tftLpPageEnabled(p)) return;
  modalClose();
  showView(VIEW_PAGE, p - 1);
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
