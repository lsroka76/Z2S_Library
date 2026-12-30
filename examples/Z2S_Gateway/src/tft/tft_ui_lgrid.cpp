// ============================================================================
// Z2S TFT - table and calendar blocks of the Lua pages.
//
// A table has up to 112 cells, a calendar of 4 months about 250. As LVGL
// objects they would take too much of its memory, so the block becomes one
// object with a list of items (a rectangle and / or a line of text), worked out
// once and drawn straight into the layer. UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include "tft_ui_internal.h"
#include "tft_pages.h"

namespace tftui {

namespace {

enum ItemFlag : uint8_t {
  IT_FILL   = 0x01,                  // rectangle in color bg
  IT_RING   = 0x02,                  // outline in color bg
  IT_NAV    = 0x04                   // calendar: step = arrow, or month name
};

struct Item {
  int16_t  x, y, w, h;               // relative to the object
  int16_t  tx, ty;                   // of the text
  uint16_t text;                     // offset in Grid::text, 0 = none
  uint8_t  flags;
  uint8_t  radius;
  int8_t   step;
  uint8_t  row, col;                 // table cell; col alone = heading
  TftLpDate date;                    // calendar day
  uint32_t fg, bg;
  const lv_font_t* font;
};

struct Grid {
  uint16_t n, cap;
  uint16_t used, tcap;
  Item*    items;
  char*    text;                     // text[0] = '\0'
};

int32_t lineH(const lv_font_t* f) { return lv_font_get_line_height(f); }

int32_t textW(const lv_font_t* f, const char* s) {
  lv_point_t p;
  lv_text_get_size(&p, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p.x;
}

uint32_t rgb(uint32_t c, uint32_t fallback) { return c ? (c & 0xFFFFFFUL) : fallback; }

uint32_t from565(uint16_t c) {
  const uint32_t r = c >> 11, g = (c >> 5) & 0x3F, b = c & 0x1F;
  return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

void gridFree(Grid* g) {
  if (!g) return;
  lv_free(g->items);
  lv_free(g->text);
  lv_free(g);
}

Grid* gridNew(uint16_t items, uint16_t text) {
  Grid* g = static_cast<Grid*>(lv_malloc_zeroed(sizeof(Grid)));
  if (!g) return nullptr;
  g->items = static_cast<Item*>(lv_malloc_zeroed(items * sizeof(Item)));
  g->text  = static_cast<char*>(lv_malloc_zeroed(text));
  if (!g->items || !g->text) { gridFree(g); return nullptr; }
  g->cap  = items;
  g->tcap = text;
  g->used = 1;
  return g;
}

// The caller sizes the grid for all its items; one too many overwrites the last
Item& add(Grid& g, int32_t x, int32_t y, int32_t w, int32_t h) {
  Item& i = g.items[g.n < g.cap ? g.n++ : g.cap - 1];
  i = Item();
  i.x = static_cast<int16_t>(x); i.y = static_cast<int16_t>(y);
  i.w = static_cast<int16_t>(w); i.h = static_cast<int16_t>(h);
  return i;
}

void fill(Item& i, uint32_t color, uint8_t radius = 0) {
  i.flags |= IT_FILL;
  i.bg = color;
  i.radius = radius;
}

// One line in the middle of the item's height, cut with "..." when too long
void setText(Grid& g, Item& i, const lv_font_t* f, uint32_t color, const char* s,
             lv_text_align_t align = LV_TEXT_ALIGN_CENTER, int32_t pad = 0) {
  size_t len = strlen(s);
  if (!len || g.used + len + 4 > g.tcap) return;
  char* t = g.text + g.used;
  memcpy(t, s, len + 1);
  const int32_t room = i.w - 2 * pad;
  int32_t w = textW(f, t);
  while (w > room && len) {
    do { --len; } while (len && (static_cast<unsigned char>(s[len]) & 0xC0) == 0x80);
    while (len && s[len - 1] == ' ') --len;
    memcpy(t + len, "...", 4);
    w = textW(f, t);
  }
  if (!len && w > room) { t[0] = '\0'; return; }       // not even the dots fit
  i.text = g.used;
  g.used = static_cast<uint16_t>(g.used + strlen(t) + 1);
  i.font = f;
  i.fg = color;
  i.tx = static_cast<int16_t>(i.x + pad + (align == LV_TEXT_ALIGN_CENTER ? (room - w) / 2 :
                                           align == LV_TEXT_ALIGN_RIGHT  ? room - w : 0));
  i.ty = static_cast<int16_t>(i.y + (i.h - lineH(f)) / 2);
}

void drawCb(lv_event_t* e) {
  const Grid* g = static_cast<const Grid*>(lv_event_get_user_data(e));
  lv_obj_t* o = lv_event_get_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  if (!g || !layer) return;
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  const lv_opa_t opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);
  // the display is drawn in strips: skip what is outside this one
  const int32_t top = layer->_clip_area.y1 - a.y1, bottom = layer->_clip_area.y2 - a.y1;

  lv_draw_label_dsc_t l;
  lv_draw_label_dsc_init(&l);
  l.opa  = opa;
  l.flag = LV_TEXT_FLAG_EXPAND;                        // one line
  for (uint16_t k = 0; k < g->n; ++k) {
    const Item& i = g->items[k];
    if (i.y > bottom || i.y + i.h <= top) continue;
    if (i.flags & (IT_FILL | IT_RING)) {
      lv_draw_rect_dsc_t r;
      lv_draw_rect_dsc_init(&r);
      const lv_area_t c = {a.x1 + i.x, a.y1 + i.y, a.x1 + i.x + i.w - 1, a.y1 + i.y + i.h - 1};
      r.radius = i.radius;
      if (i.flags & IT_RING) {
        r.bg_opa = LV_OPA_TRANSP;
        r.border_opa = opa;
        r.border_width = 2;
        r.border_color = lv_color_hex(i.bg);
      } else {
        r.bg_opa = opa;
        r.bg_color = lv_color_hex(i.bg);
      }
      lv_draw_rect(layer, &r, &c);
    }
    if (i.text) {
      l.text  = g->text + i.text;                      // stays until the object goes
      l.font  = i.font;
      l.color = lv_color_hex(i.fg);
      const lv_area_t c = {a.x1 + i.tx, a.y1 + i.ty, a.x2, a.y1 + i.ty + lineH(i.font) - 1};
      lv_draw_label(layer, &l, &c);
    }
  }
}

void freeCb(lv_event_t* e) { gridFree(static_cast<Grid*>(lv_event_get_user_data(e))); }

lv_obj_t* place(lv_obj_t* parent, Grid* g, const LgridArea& a) {
  lv_obj_t* o = lv_obj_create(parent);
  if (!o) { gridFree(g); return nullptr; }
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, a.x - 1, a.y - 1);                 // children start inside the border
  lv_obj_set_size(o, a.w, a.h);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);        // the block takes the tap
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_user_data(o, g);
  lv_obj_add_event_cb(o, drawCb, LV_EVENT_DRAW_MAIN, g);
  lv_obj_add_event_cb(o, freeCb, LV_EVENT_DELETE, g);
  return o;
}

lv_text_align_t alignOf(uint8_t a) {
  return (a == TFT_LP_ALIGN_CENTER) ? LV_TEXT_ALIGN_CENTER :
         (a == TFT_LP_ALIGN_END)    ? LV_TEXT_ALIGN_RIGHT  : LV_TEXT_ALIGN_LEFT;
}

}  // namespace

const lv_font_t* lpFont(uint8_t size, bool mono) {
  switch (size) {
    case 12: return mono ? &z2s_font_mono_12 : &z2s_font_12;
    case 14: return mono ? &z2s_font_mono_14 : &z2s_font_14;
    case 22: return mono ? &z2s_font_mono_22 : &z2s_font_22;
    case 28: return mono ? &z2s_font_mono_28 : &z2s_font_28;
    case 48: return &z2s_font_48;
    default: return mono ? &z2s_font_mono_16 : &z2s_font_16;
  }
}

// ---------------------------------------------------------------------------
// Table
// ---------------------------------------------------------------------------
lv_obj_t* lgridTable(lv_obj_t* parent, const TftLpBlock& d, const LgridArea& a, bool fill_area) {
  const TftLpTable& t = d.u.table;
  bool texts = false;                                  // false = coloured cells only
  for (uint16_t k = 0; k < t.nr * t.nc && !texts; ++k) texts = t.cells[k].text != 0;
  const uint8_t nc = LV_MAX(t.nc, t.ncol);
  const lv_font_t* hf = lpFont(d.font == 12 ? 12 : 14, d.mono);   // of the headings
  bool head = false, shares = false;
  for (uint8_t c = 0; c < t.ncol; ++c) {
    head   |= t.cols[c].title[0] != '\0';
    shares |= t.cols[c].width != 0;
  }
  texts |= head;
  const int32_t PAD = texts ? 6 : 0;                   // left and right in a cell
  const uint8_t rows = t.nr + (head ? 1 : 0);
  if (!nc || !rows) return nullptr;
  auto cell = [&](uint8_t r, uint8_t c) -> const TftLpCell* {
    return (c < t.nc) ? &t.cells[r * t.nc + c] : nullptr;
  };

  // ---- font and column widths -------------------------------------------
  int32_t w[TFT_LP_TCOLS] = {};
  // true when every row and every text fits
  auto arrange = [&](const lv_font_t* f) {
    int32_t want[TFT_LP_TCOLS] = {}, sum = 0;
    for (uint8_t c = 0; c < nc; ++c) {
      if (head && c < t.ncol) want[c] = textW(hf, t.cols[c].title);
      for (uint8_t r = 0; r < t.nr; ++r) {
        const TftLpCell* k = cell(r, c);
        if (k && k->text) want[c] = LV_MAX(want[c], textW(f, t.text + k->text));
      }
      want[c] += 2 * PAD;
      sum += want[c];
    }
    bool fits = rows * (lineH(f) + 2) <= a.h;
    if (shares) {
      int32_t total = 0, upto = 0, x = 0;
      for (uint8_t c = 0; c < nc; ++c) total += LV_MAX(t.cols[c].width, 1);
      for (uint8_t c = 0; c < nc; ++c) {
        upto += LV_MAX(t.cols[c].width, 1);
        const int32_t end = a.w * upto / total;
        w[c] = end - x;
        x = end;
        fits &= want[c] <= w[c];
      }
    } else if (sum <= a.w) {
      for (uint8_t c = 0; c < nc; ++c) w[c] = want[c] + (a.w - sum) * (c + 1) / nc - (a.w - sum) * c / nc;
    } else {
      // narrow columns keep their width, the others share the rest
      fits = false;
      int32_t room = a.w;
      uint8_t left = nc;
      bool done[TFT_LP_TCOLS] = {};
      for (bool again = true; again && left;) {
        again = false;
        const int32_t fair = room / left;
        for (uint8_t c = 0; c < nc && left; ++c) {
          if (done[c] || want[c] > fair) continue;
          done[c] = again = true;
          w[c] = want[c];
          room -= w[c];
          --left;
        }
      }
      for (uint8_t c = 0; c < nc; ++c) if (!done[c]) w[c] = room / left;
    }
    return fits;
  };
  // without a font from the script: the largest of 16, 14 and 12 that fits
  const lv_font_t* f = nullptr;
  for (const uint8_t size : {16, 14, 12}) {
    f = lpFont(d.font ? d.font : size, d.mono);
    if (!d.font && size == 12) hf = f;
    if (arrange(f) || d.font) break;
  }

  // ---- rows: those that don't fit are left out --------------------------
  // the 12 px lines may stand closer
  const int32_t min_h = lineH(f) - (f == lpFont(12, d.mono) ? 3 : 0);
  const int32_t n = LV_MIN(static_cast<int32_t>(rows), a.h / (texts ? min_h : 4));
  if (n <= 0) return nullptr;
  const int32_t rh = LV_MIN(a.h / n, LV_MAX(34, min_h + 6));
  const uint8_t valign = d.valign ? d.valign : static_cast<uint8_t>(
                         (d.title[0] || head) ? TFT_LP_ALIGN_START : TFT_LP_ALIGN_CENTER);
  // a surface made of cells: heights that differ by 1 px leave nothing over
  const bool whole = fill_area && !texts;
  const int32_t room = whole ? 0 : a.h - rh * n;
  const int32_t y0 = (valign == TFT_LP_ALIGN_END) ? room : (valign == TFT_LP_ALIGN_CENTER) ? room / 2 : 0;
  auto rowY = [&](int32_t r) { return whole ? a.h * r / n : y0 + r * rh; };

  size_t bytes = 1;
  for (uint8_t c = 0; c < t.ncol; ++c) bytes += strlen(t.cols[c].title) + 4;
  for (uint16_t k = 0; k < t.nr * t.nc; ++k) bytes += t.cells[k].text ? strlen(t.text + t.cells[k].text) + 4 : 0;
  const uint32_t items = n * nc + n + nc + 2;
  // Many big tables on one page: leave the rest of the display its memory
  if (items > 150) {
    lv_mem_monitor_t mon{};
    lv_mem_monitor(&mon);
    if (mon.free_biggest_size < items * sizeof(Item) + 32U * 1024U) return nullptr;
  }
  Grid* g = gridNew(static_cast<uint16_t>(items), static_cast<uint16_t>(bytes + 4));
  if (!g) return nullptr;

  int32_t used = 0;
  for (uint8_t c = 0; c < nc; ++c) used += w[c];
  for (int32_t r = 0; r < n; ++r) {
    const bool title = head && r == 0;
    int32_t x = 0;
    for (uint8_t c = 0; c < nc; ++c) {
      Item& i = add(*g, x, rowY(r), w[c], rowY(r + 1) - rowY(r));
      x += w[c];
      const TftLpCol* col = (c < t.ncol) ? &t.cols[c] : nullptr;
      const uint8_t base = (col && col->align) ? col->align : d.align;
      i.col = c + 1;
      if (title) {
        if (col) setText(*g, i, hf, COL_MUTED, col->title, alignOf(base), PAD);
        continue;
      }
      const uint8_t row = static_cast<uint8_t>(r - (head ? 1 : 0));
      i.row = row + 1;
      const TftLpCell* k = cell(row, c);
      if (!k) continue;
      if (k->flags & TFT_LP_CELL_BG) fill(i, from565(k->bg));
      const uint8_t own = k->flags & TFT_LP_CELL_ALIGN;
      if (k->text) {
        setText(*g, i, f, (k->flags & TFT_LP_CELL_COLOR) ? from565(k->color) : rgb(col ? col->color : 0, COL_TEXT),
                t.text + k->text, alignOf(own ? own : base), PAD);
      }
    }
  }
  // lines over the cells, so a background does not hide them
  if (t.lines != TFT_LP_LINES_NONE) {
    const bool all = t.lines == TFT_LP_LINES_ALL;
    for (int32_t r = all ? 0 : 1; r < n + (all ? 1 : 0); ++r)
      fill(add(*g, 0, LV_MIN(rowY(r), a.h - 1), used, 1), COL_BORDER);
    int32_t x = 0;
    for (uint8_t c = 0; all && c <= nc; ++c) {
      fill(add(*g, LV_MIN(x, a.w - 1), rowY(0), 1, rowY(n) - rowY(0)), COL_BORDER);
      if (c < nc) x += w[c];
    }
  }
  return place(parent, g, a);
}

// ---------------------------------------------------------------------------
// Calendar
// ---------------------------------------------------------------------------
namespace {

// Days since 1 March 0000 (proleptic Gregorian); a Wednesday
int32_t dayNumber(int32_t y, int32_t m, int32_t d) {
  if (m <= 2) { y--; m += 12; }
  return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d - 1;
}
int32_t weekday(int32_t day) { return (day + 2) % 7; }   // 0 = Monday

int32_t monthDays(int32_t y, int32_t m) {
  return (m == 12 ? dayNumber(y + 1, 1, 1) : dayNumber(y, m + 1, 1)) - dayNumber(y, m, 1);
}

// ISO 8601: the week belongs to the year of its Thursday
int32_t isoWeek(int32_t y, int32_t m, int32_t d) {
  const int32_t n = dayNumber(y, m, d);
  const int32_t thursday = n - weekday(n) + 3;
  int32_t first = dayNumber(y + 1, 1, 1);
  if (thursday < first) first = dayNumber(y, 1, 1);
  if (thursday < first) first = dayNumber(y - 1, 1, 1);
  return (thursday - first) / 7 + 1;
}

const char* const MONTHS[2][12] = {
  {"January", "February", "March", "April", "May", "June", "July", "August", "September",
   "October", "November", "December"},
  {"Styczeń", "Luty", "Marzec", "Kwiecień", "Maj", "Czerwiec", "Lipiec", "Sierpień", "Wrzesień",
   "Październik", "Listopad", "Grudzień"},
};
const char* const DAYS[2][7] = {
  {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"},
  {"Pn", "Wt", "Śr", "Cz", "Pt", "So", "Nd"},
};

bool sameDay(const TftLpDate& d, int32_t y, int32_t m, int32_t day) {
  return d.day == day && d.month == m && (!d.year || d.year == y);
}

}  // namespace

lv_obj_t* lgridCalendar(lv_obj_t* parent, const TftLpBlock& d, const LgridArea& a,
                        const TftLpDate& today, int16_t shift) {
  const TftLpCalendar& c = d.u.cal;
  const int32_t n = LV_MAX(c.months, 1);
  int32_t cols = c.weeks ? 8 : 7;
  const uint8_t lang = c.lang ? 1 : 0;
  constexpr int32_t GAP_X = 14, GAP_Y = 4, WEEKS = 6;
  const int32_t h12 = lineH(&z2s_font_12);

  // ---- how the months stand: the largest cells win ----------------------
  int32_t across = 1, best = -1;
  for (int32_t k = 1; k <= n; ++k) {
    const int32_t down = (n + k - 1) / k;
    const int32_t cw = (a.w - (k - 1) * GAP_X) / k / cols;
    const int32_t ch = (a.h - (down - 1) * GAP_Y) / down / (WEEKS + 2);
    const int32_t size = LV_MIN(cw * 3 / 4, ch);
    if (size > best) { best = size; across = k; }
  }
  const int32_t down = (n + across - 1) / across;
  const int32_t mw = (a.w - (across - 1) * GAP_X) / across;
  const int32_t mh = (a.h - (down - 1) * GAP_Y) / down;
  int32_t cw = mw / cols;
  if (c.weeks && textW(lpFont(12, d.mono), "30") + 2 > cw) cw = mw / --cols;   // no room for the weeks
  const bool weeks = cols == 8;

  // the row of the days' names goes first when it is tight, then the month
  bool days = true, name = true;
  auto rowH = [&]() { return mh / (WEEKS + (days ? 1 : 0) + (name ? 1 : 0)); };
  if (rowH() < h12 - 2) days = false;
  if (rowH() < h12 - 2) name = false;
  const int32_t rh = rowH();
  if (rh < h12 - 3) return nullptr;                    // the digits still don't touch

  const lv_font_t* f = nullptr;
  uint8_t fs = 0;
  for (const uint8_t size : {28, 22, 16, 14, 12}) {
    if (size > (d.font ? d.font : 22)) continue;
    const lv_font_t* k = lpFont(size, d.mono);
    if ((lineH(k) > rh && size > 12) || textW(k, "30") + 2 > cw) continue;
    f = k;
    fs = size;
    break;
  }
  if (!f) return nullptr;
  // names and week numbers
  const lv_font_t* tiny  = lpFont(LV_MIN(fs, 14), d.mono);
  const lv_font_t* small = lpFont(fs <= 14 ? fs : rh < lineH(&z2s_font_16) ? 14 : 16, d.mono);

  // months x (days, today, week numbers, day names, name), marks and arrows
  Grid* g = gridNew(static_cast<uint16_t>(n * (31 + 1 + WEEKS + 7 + 1) + n * c.nm + 2),
                    static_cast<uint16_t>(n * (31 * 7 + WEEKS * 7 + 7 * 7 + 28) + 24));
  if (!g) return nullptr;

  const uint32_t col_today = rgb(c.today_color, COL_ACCENT);
  const uint32_t col_sun   = rgb(c.sunday_color, COL_ALERT);
  const uint32_t col_sat   = rgb(c.saturday_color, COL_MUTED);
  const uint32_t col_hol   = rgb(c.holiday_color, col_sun);

  const int32_t start = (c.month ? c.year * 12 + c.month - 1 : today.year * 12 + today.month - 1) + shift;
  char buf[32];

  // arrows first: they win over what lies under them
  const bool nav = name && !c.no_nav;
  const int32_t nav_h = LV_MIN(rh * (days ? 2 : 1), 48);
  for (int32_t k = 0; nav && k < 2; ++k) {
    Item& i = add(*g, k ? a.w - 56 : 0, 0, 56, nav_h);
    i.flags |= IT_NAV;
    i.step = k ? 1 : -1;
    setText(*g, i, &z2s_font_16, COL_ACCENT, k ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT,
            k ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, 6);
    i.ty = static_cast<int16_t>((rh - lineH(&z2s_font_16)) / 2);
  }

  for (int32_t k = 0; k < n; ++k) {
    const int32_t y = (start + k) / 12, m = (start + k) % 12 + 1;
    const int32_t x0 = (k % across) * (mw + GAP_X) + (mw - cw * cols) / 2;
    int32_t y0 = (k / across) * (mh + GAP_Y);
    const int32_t dx = x0 + (weeks ? cw : 0);        // first day column

    if (name) {
      // between the arrows, where a month has them on its line
      const int32_t in = (nav && k < across) ? 24 : 0;
      Item& i = add(*g, x0 + in, y0, cw * cols - 2 * in, rh);
      snprintf(buf, sizeof(buf), "%s %d", MONTHS[lang][m - 1], static_cast<int>(y));
      setText(*g, i, small, COL_TEXT, buf);
      if (nav && shift) { i.flags |= IT_NAV; i.step = 0; }
      y0 += rh;
    }
    if (days) {
      for (int32_t w = 0; w < 7; ++w) {
        Item& i = add(*g, dx + w * cw, y0, cw, rh);
        setText(*g, i, tiny, w == 6 ? col_sun : w == 5 ? col_sat : COL_MUTED, DAYS[lang][w]);
      }
      y0 += rh;
    }

    const int32_t first = weekday(dayNumber(y, m, 1)), last = monthDays(y, m);
    for (int32_t w = 0; weeks && w * 7 < first + last; ++w) {
      Item& i = add(*g, x0, y0 + w * rh, cw, rh);
      snprintf(buf, sizeof(buf), "%d", static_cast<int>(isoWeek(y, m, LV_MAX(1, w * 7 - first + 1))));
      setText(*g, i, tiny, COL_DIM, buf);
    }
    for (int32_t day = 1; day <= last; ++day) {
      const int32_t at = first + day - 1, w = at % 7;
      const int32_t x = dx + w * cw, yd = y0 + at / 7 * rh;
      bool holiday = false;
      for (uint8_t q = 0; q < c.nh && !holiday; ++q) holiday = sameDay(c.holidays[q], y, m, day);
      const bool is_today = today.month && sameDay(today, y, m, day);
      // the box around the number
      const int32_t bw = LV_MIN(cw - 1, LV_MAX(textW(f, "30") + 8, rh)), bh = rh - (rh > 22 ? 2 : 0);
      const int32_t bx = x + (cw - bw) / 2, by = yd + (rh - bh) / 2;
      if (is_today) fill(add(*g, bx, by, bw, bh), col_today, 5);
      Item& i = add(*g, x, yd, cw, rh);
      snprintf(buf, sizeof(buf), "%d", static_cast<int>(day));
      setText(*g, i, f, is_today ? COL_BG : holiday ? col_hol : w == 6 ? col_sun : w == 5 ? col_sat : COL_TEXT, buf);
      i.date = {static_cast<uint16_t>(y), static_cast<uint8_t>(m), static_cast<uint8_t>(day)};
      for (uint8_t q = 0; q < c.nm; ++q) {
        if (!sameDay(c.marks[q], y, m, day)) continue;
        Item& r = add(*g, bx, by, bw, bh);
        r.flags |= IT_RING;
        r.bg = rgb(c.mark_colors[q], COL_WARN);
        r.radius = 5;
        break;
      }
    }
  }
  return place(parent, g, a);
}

// ---------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------
bool lgridHit(lv_obj_t* grid, const lv_point_t& p, LgridHit& out) {
  const Grid* g = static_cast<const Grid*>(lv_obj_get_user_data(grid));
  if (!g) return false;
  lv_area_t a;
  lv_obj_get_coords(grid, &a);
  const int32_t x = p.x - a.x1, y = p.y - a.y1;
  for (uint16_t k = 0; k < g->n; ++k) {
    const Item& i = g->items[k];
    if (x < i.x || x >= i.x + i.w || y < i.y || y >= i.y + i.h) continue;
    if (i.flags & IT_NAV) { out.nav = true; out.step = i.step; return true; }
    if (!i.row && !i.col && !i.date.month) continue;   // a line, a box, a name
    out.row = i.row;
    out.col = i.col;
    out.date = i.date;
    return true;
  }
  return false;
}

}  // namespace tftui

// Any task: the font tables are constant and these functions keep no state
int32_t tftLpTextWidth(const char* s, uint8_t size, bool mono) {
  lv_point_t p;
  lv_text_get_size(&p, s, tftui::lpFont(size, mono), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return p.x;
}

#endif  // USE_TFT_DISPLAY
