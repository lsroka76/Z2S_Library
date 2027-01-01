#pragma once

// ============================================================================
// Z2S TFT - pages filled by a Lua script (z2s.tft_page / z2s.tft_set)
//
// Writer: the Lua worker task (z2s_lua_tft.cpp). Reader: the UI task
// (tft_ui_lpage.cpp). A page is a list of blocks on a 4 x 4 grid; the script
// sends data only, the UI task does all the drawing.
//
// Page numbers are the custom page numbers 1..12 of the /tft editor: page n
// shows what the script sent for page n when its layout is "Lua page".
//
// Storage: one TftLpPage and its blocks (about 70 KB, 35 KB with 2 MB of PSRAM)
// per used page in PSRAM, allocated on first use and kept. A mutex guards the copies; nothing here calls LVGL.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

static constexpr uint8_t TFT_LP_GRID       = 4;    // columns and rows, unless the page says 8 or 12
static constexpr uint8_t TFT_LP_BLOCKS     = 12;   // per page
static constexpr size_t  TFT_LP_ID_LEN     = 16;
static constexpr size_t  TFT_LP_TITLE_LEN  = 48;
static constexpr uint8_t TFT_LP_ROWS       = 8;    // list
static constexpr uint8_t TFT_LP_CARDS      = 8;    // cards
static constexpr uint8_t TFT_LP_ITEMS      = 6;    // text
static constexpr uint8_t TFT_LP_POINTS     = 96;   // chart
static constexpr uint8_t TFT_LP_SERIES     = 2;
static constexpr uint8_t TFT_LP_CICONS     = 48;   // icons above a chart
static constexpr uint8_t TFT_LP_TCOLS      = 24;   // table
static constexpr uint8_t TFT_LP_TROWS      = 18;
static constexpr uint16_t TFT_LP_TCELLS    = 432;  // rows x columns
static constexpr uint8_t TFT_LP_TCOLS_SMALL  = 12; // the same with 2 MB of PSRAM
static constexpr uint8_t TFT_LP_TROWS_SMALL  = 14;
static constexpr uint16_t TFT_LP_TCELLS_SMALL = 112;
static constexpr size_t  TFT_LP_TTEXT      = 1536; // bytes of all cell texts
static constexpr uint8_t TFT_LP_GAP        = 8;    // px between blocks, unless the page says
static constexpr int     TFT_LP_PAGE_W     = 480;  // px
static constexpr int     TFT_LP_TOP_H      = 32;   // px, the bars of the UI
static constexpr int     TFT_LP_BOTTOM_H   = 44;
static constexpr uint8_t TFT_LP_HIDE_TOP    = 1;   // TftLpPage::hide
static constexpr uint8_t TFT_LP_HIDE_BOTTOM = 2;
static constexpr uint8_t TFT_LP_GAP_MAX    = 16;
static constexpr uint8_t TFT_LP_BLOCK_MIN_H = 8;   // px, for a page with its own gap
static constexpr uint8_t TFT_LP_SHAPES     = 180;  // canvas
static constexpr uint8_t TFT_LP_SHAPES_SMALL = 80; // the same with 2 MB of PSRAM
static constexpr size_t  TFT_LP_CTEXT      = 1152; // bytes of all its texts and ids
static constexpr uint8_t TFT_LP_MONTHS     = 4;    // calendar
static constexpr uint8_t TFT_LP_DATES      = 32;   // holidays, and marked days

enum TftLpType : uint8_t {
  TFT_LP_NONE = 0,
  TFT_LP_VALUE,
  TFT_LP_LIST,
  TFT_LP_CARD_ROW,
  TFT_LP_CHART,
  TFT_LP_TEXT,
  TFT_LP_ICON,
  TFT_LP_IMAGE,
  TFT_LP_TABLE,
  TFT_LP_CALENDAR,
  TFT_LP_CANVAS,
  TFT_LP_KNOB,                       // from here on: controls
  TFT_LP_SLIDER,
  TFT_LP_GAUGE,
  TFT_LP_BUTTON,
  TFT_LP_BLIND,
  TFT_LP_COLOR,
  TFT_LP_TYPE_COUNT
};

// How an icon moves (tft_ui_anim.cpp)
enum TftLpAnim : uint8_t {
  TFT_LP_ANIM_NONE = 0,
  TFT_LP_ANIM_PULSE,
  TFT_LP_ANIM_BLINK,
  TFT_LP_ANIM_SPIN,
  TFT_LP_ANIM_WEATHER,               // rain falls, the sun turns...: weather images only
  TFT_LP_ANIM_COUNT
};

// Where a text (left / center / right) or the content (top / center / bottom)
// stands; 0 = as the block lays it out itself
enum TftLpAlign : uint8_t {
  TFT_LP_ALIGN_AUTO = 0,
  TFT_LP_ALIGN_START,                // left, top
  TFT_LP_ALIGN_CENTER,
  TFT_LP_ALIGN_END                   // right, bottom
};

// All strings are '\0'-terminated UTF-8. Colours: 0 = default, otherwise
// 0x01RRGGBB. Icons: 0 = none, otherwise an id from tftIconByName().
// Zeroed memory is a valid empty block of every type.
struct TftLpValue {
  char     value[24];
  char     change[20];
  char     sub[TFT_LP_TITLE_LEN];
  char     sub2[TFT_LP_TITLE_LEN];
  uint32_t color;
  uint16_t icon;
  uint8_t  anim;                     // TftLpAnim, of the icon
};

struct TftLpRow {
  char     label[40];
  char     value[24];
  uint32_t color;
};

struct TftLpList {
  uint8_t  n;
  TftLpRow rows[TFT_LP_ROWS];
};

struct TftLpCard {
  char     title[20];
  char     value[16];
  char     value2[16];
  char     sub[20];
  uint32_t color;
  uint16_t icon;
  uint8_t  anim;                     // TftLpAnim, of the icon
};

struct TftLpCards {
  uint8_t   n;
  TftLpCard cards[TFT_LP_CARDS];
};

struct TftLpSeries {
  uint8_t  n;
  bool     bars;                     // false = line
  bool     has_min, has_max;
  float    min, max;                 // fixed scale ends
  float    axis_step;                // between axis labels, 0 = automatic
  uint8_t  axis_dec;                 // decimals of the labels + 1, 0 = automatic
  bool     axis_hide;                // no axis labels
  uint32_t color;
  char     name[24];
  float    v[TFT_LP_POINTS];         // NaN = gap
  uint32_t colors[TFT_LP_POINTS];    // per bar, 0 = color
};

struct TftLpChart {
  uint8_t     ns;
  uint8_t     nx;                    // x labels, one per point
  uint8_t     ni;                    // icons, spread over the width
  uint8_t     mark;                  // highlighted point, 1-based, 0 = none
  char        note[TFT_LP_TITLE_LEN];
  char        x[TFT_LP_POINTS][8];
  uint16_t    icons[TFT_LP_CICONS];
  TftLpSeries s[TFT_LP_SERIES];
};

struct TftLpItem {
  char     time[12];
  char     text[196];                // may hold line feeds and colour marks
  uint32_t color;
  uint32_t time_color;
};

// A text of several colours: this mark, then the colour as 6 hex digits; "------"
// = back to the item's colour. tftLpCopyText() lets no such character through.
static constexpr char TFT_LP_COLOR_MARK = '\x01';

struct TftLpText {
  uint8_t   n;
  uint8_t   gap;                     // px between items + 1, 0 = default (6)
  TftLpItem items[TFT_LP_ITEMS];
};

// Colours of cells are RGB565 to keep a table as small as a chart
enum TftLpCellFlag : uint8_t {
  TFT_LP_CELL_ALIGN = 0x03,          // TftLpAlign
  TFT_LP_CELL_COLOR = 0x04,          // color is set
  TFT_LP_CELL_BG    = 0x08           // bg is set
};

struct TftLpCell {
  uint16_t text;                     // offset in TftLpTable::text, 0 = empty
  uint16_t color, bg;
  uint8_t  flags;
};

struct TftLpCol {
  char     title[20];
  uint32_t color;
  uint8_t  width;                    // share of the table's width, 0 = not given
  uint8_t  align;                    // TftLpAlign
};

enum TftLpLines : uint8_t { TFT_LP_LINES_ROWS = 0, TFT_LP_LINES_ALL, TFT_LP_LINES_NONE };

struct TftLpTable {
  uint8_t   ncol;                    // columns described
  uint8_t   nr, nc;                  // rows, and cells per row
  uint8_t   lines;                   // TftLpLines
  TftLpCol  cols[TFT_LP_TCOLS];
  char      text[TFT_LP_TTEXT];      // text[0] = '\0', then the texts
  TftLpCell cells[TFT_LP_TCELLS];    // row by row, nc per row. Last: stored blocks
                                     // end early with 2 MB of PSRAM (tftLpBlockSize)
};

struct TftLpDate {
  uint16_t year;                     // 0 = every year
  uint8_t  month, day;               // 1-based
};

struct TftLpCalendar {
  uint16_t  year;                    // first month shown, 0 = the current one
  uint8_t   month;
  uint8_t   months;                  // 0 = 1
  uint8_t   lang;                    // 0 = English, 1 = Polish
  bool      weeks;                   // ISO week numbers
  bool      no_nav;                  // no arrows, months not changed by touch
  uint8_t   nh, nm;
  uint32_t  today_color, sunday_color, saturday_color, holiday_color;
  TftLpDate holidays[TFT_LP_DATES];
  TftLpDate marks[TFT_LP_DATES];
  uint32_t  mark_colors[TFT_LP_DATES];
};

enum TftLpShapeKind : uint8_t {
  TFT_LP_SHAPE_LINE = 0,             // x, y - a, b
  TFT_LP_SHAPE_RECT,                 // x, y, width a, height b
  TFT_LP_SHAPE_CIRCLE,               // centre x, y, radius a
  TFT_LP_SHAPE_ARC,                  // centre x, y, radius a, from b to c degrees (0 = top, clockwise)
  TFT_LP_SHAPE_TRIANGLE,             // x, y - a, b - c, d
  TFT_LP_SHAPE_TEXT,                 // x, y, ref = text
  TFT_LP_SHAPE_ICON                  // centre x, y, ref = icon
};

// Coordinates in px from the top left corner of the block
struct TftLpShape {
  uint8_t  kind;                     // TftLpShapeKind
  uint8_t  opacity;                  // 0..100 %
  int16_t  x, y, a, b, c, d;
  uint16_t color;                    // RGB565
  uint16_t ref;                      // text: offset in TftLpCanvas::text; icon: its id
  uint16_t id;                       // offset in TftLpCanvas::text, 0 = takes no taps
  uint8_t  width;                    // of a line, arc or outline, 0 = filled
  uint8_t  size;                     // font, icon size, radius of the corners
  uint8_t  align;                    // text: TftLpAlign, and << 4 the vertical one
  uint8_t  mono;
};

struct TftLpCanvas {
  uint8_t    n;
  char       text[TFT_LP_CTEXT];     // text[0] = '\0', then the texts and ids
  TftLpShape shapes[TFT_LP_SHAPES];  // in the order they are drawn. Last: stored blocks
                                     // end early with 2 MB of PSRAM (tftLpBlockSize)
};

// Knob, slider, gauge, button, blind and color (value = 0xRRGGBB). With a channel the display reads and sets it
// itself, otherwise the script gives the value and hears of a new one (on_set).
static constexpr uint8_t TFT_LP_ZONES   = 4;
static constexpr uint8_t TFT_LP_OPTIONS = 4;
struct TftLpCtl {
  float    value;
  float    min, max, step;           // step 0 = automatic
  float    mark;                     // dot on the scale
  bool     has_value;                // button: value = 0 / 1, it has a state
  bool     has_min, has_max, has_mark;
  bool     value_new;                // the script gave the value (work buffer only)
  bool     disabled;
  uint8_t  ch;                       // channel + 1, 0 = none
  uint8_t  field;                    // gauge: second, third... value of the channel
  uint8_t  dec;                      // decimals + 1, 0 = automatic
  uint8_t  buttons;                  // - / +: 0 = when there is room, 1 = no, 2 = yes
  bool     has_unit;
  char     unit[12];                 // right after the number
  char     sub[32];                  // under the number; button: its text
  uint32_t color;
  uint8_t  nz;                       // colour zones, rising
  float    zone_to[TFT_LP_ZONES];
  uint32_t zone_color[TFT_LP_ZONES];
  uint8_t  no;                       // button: one of several, value = 1..no
  char     opt[TFT_LP_OPTIONS][16];
  bool     vertical;                 // slider: upright
  bool     white;                    // color: only the white of the light
  char     confirm[24];              // button: text before the second tap, empty = one tap
  uint16_t minutes;                  // button of a controller: MANUAL ends after, + 1; 0 = 120
};

struct TftLpBlock {
  char     id[TFT_LP_ID_LEN];
  char     title[TFT_LP_TITLE_LEN];
  uint8_t  type;                     // TftLpType
  uint8_t  col, row, w, h;           // grid cells, col / row 0-based
  uint8_t  font;                     // 12, 14, 16, 22, 28 (value: 48), 0 = default
  uint8_t  title_font;               // 12, 14, 16 or 22, 0 = default (14)
  uint8_t  sub_font;                 // small lines, labels of a list; 0 = default
  bool     mono;                     // font_family = "mono"
  bool     fit;                      // text, list: a smaller font when needed
  uint32_t title_color;
  uint8_t  align;                    // TftLpAlign, of every text without its own
  uint8_t  title_align, value_align, sub_align, sub2_align;
  uint8_t  valign;                   // TftLpAlign, of the content below the title
  uint32_t bg;                       // panel colour
  uint32_t border_color;
  bool     no_border;
  uint8_t  opacity;                  // of the panel in % + 1, 0 = default (100 %)
  uint8_t  radius;                   // of its corners in px + 1, 0 = default (10)
  uint8_t  pad;                      // px left and right of the content + 1, 0 = default (10);
                                     // below 4 only for a table: it fills its block
  uint16_t stale_s;                  // greyed when not updated for so long, 0 = never
  uint32_t rev;                      // set by the store, unique per update
  uint32_t updated_s;                // uptime of the last update, set by the store
  union {
    TftLpValue value;                // also TFT_LP_ICON (icon, anim, color, sub)
                                     // and TFT_LP_IMAGE (value = its name, sub)
    TftLpList  list;
    TftLpCards cards;
    TftLpChart chart;
    TftLpText  text;
    TftLpTable table;
    TftLpCalendar cal;
    TftLpCanvas canvas;
    TftLpCtl   ctl;                  // knob, slider, gauge, button, blind, color
  } u;
};

struct TftLpPage {
  uint32_t   layout_rev;             // changes with every z2s.tft_page(), 0 = empty
  char       title[TFT_LP_TITLE_LEN];
  uint32_t   title_color;            // in the top bar
  uint32_t   bg;                     // behind the blocks
  char       background[24];         // name of an uploaded picture there
  uint8_t    grid;                   // 0 = TFT_LP_GRID
  uint8_t    gap;                    // px between blocks + 1, 0 = TFT_LP_GAP
  uint8_t    hide;                   // TFT_LP_HIDE_*: bars this page does without
  uint8_t    n;
  // then TFT_LP_BLOCKS blocks of tftLpBlockSize() bytes, see tftLpBlockAt()
};

// Height of a page without the bars in 'hide'
constexpr int tftLpPageHeight(uint8_t hide) {
  return 320 - ((hide & TFT_LP_HIDE_TOP) ? 0 : TFT_LP_TOP_H) -
         ((hide & TFT_LP_HIDE_BOTTOM) ? 0 : TFT_LP_BOTTOM_H);
}
// Where the cells from 'at' on begin and how long n of them are, along one side
// of a page. The gap is also around the blocks.
struct TftLpSpan { int from, len; };
constexpr TftLpSpan tftLpSpan(int side, int gap, int grid, int at, int n) {
  return {gap + (side - gap) * at / grid,
          (side - gap) * (at + n) / grid - (side - gap) * at / grid - gap};
}

// Bytes of a block in a page: less than sizeof(TftLpBlock) with 2 MB of PSRAM,
// where a table or a canvas holds less. Never copy or clear a
// block of a page by its sizeof.
size_t tftLpBlockSize();
struct TftLpTableMax { uint8_t cols, rows; uint16_t cells; };
TftLpTableMax tftLpTableMax();
uint8_t tftLpShapesMax();            // of a canvas

inline TftLpBlock& tftLpBlockAt(TftLpPage& p, uint8_t i) {
  return *reinterpret_cast<TftLpBlock*>(reinterpret_cast<uint8_t*>(&p + 1) + i * tftLpBlockSize());
}
inline const TftLpBlock& tftLpBlockAt(const TftLpPage& p, uint8_t i) {
  return tftLpBlockAt(const_cast<TftLpPage&>(p), i);
}
inline size_t tftLpPageSize() { return sizeof(TftLpPage) + TFT_LP_BLOCKS * tftLpBlockSize(); }

enum TftLpTouch : uint8_t { TFT_LP_TAP = 0, TFT_LP_DOUBLE, TFT_LP_SWIPE, TFT_LP_SET, TFT_LP_TOUCH_COUNT };
enum TftLpValueKind : uint8_t { TFT_LP_V_NUMBER = 0, TFT_LP_V_WHOLE, TFT_LP_V_BOOL, TFT_LP_V_TEXT };
enum TftLpDir : uint8_t { TFT_LP_LEFT = 0, TFT_LP_RIGHT, TFT_LP_UP, TFT_LP_DOWN };

struct TftLpTap {
  uint8_t kind;                      // TftLpTouch
  uint8_t dir;                       // swipe: TftLpDir
  uint8_t page;                      // 1..12
  uint8_t item;                      // row / card / headline tapped, 1-based, 0 = none;
                                     // calendar: day of the month
  uint8_t col;                       // table: column, 0 = none
  bool    has_xy;                    // canvas: where, text = id of the shape there
  int16_t x, y;
  TftLpDate date;                    // calendar, month 0 = none
  bool    hold;
  char    id[TFT_LP_ID_LEN];
  uint8_t value_kind;                // TFT_LP_SET: TftLpValueKind
  float   value;
  char    text[16];                  // the option chosen; "stop" of a blind; "#RRGGBB"
};

// ---------------------------------------------------------------------------
// Lua worker task
// ---------------------------------------------------------------------------
// Work buffers (PSRAM, allocated once): fill them, then store. nullptr when
// PSRAM is short.
TftLpPage*  tftLpScratchPage();
TftLpBlock* tftLpScratchBlock();

bool tftLpStorePage(uint8_t page, const TftLpPage& p);           // whole page
bool tftLpGetBlock(uint8_t page, const char* id, TftLpBlock& out);
bool tftLpStoreBlock(uint8_t page, const TftLpBlock& b);         // same id
// Pixels of a block, or of the page without an id; false = no such block
bool tftLpSize(uint8_t page, const char* id, int& w, int& h);
// title and colour in the top bar only; false = the page is empty
bool tftLpSetTitle(uint8_t page, const char* title, const uint32_t* color);
void tftLpClearPage(uint8_t page);
void tftLpClearAll();                // a new script starts, or the script is deleted

// True when custom page n exists and has the "Lua page" layout
bool tftLpPageEnabled(uint8_t page);
void tftLpRequestShow(uint8_t page, bool wake);

// Pages with a handler for that kind of touch (TftLpTouch), bit n = page n
void tftLpSetTouchMask(uint8_t kind, uint16_t mask);
void tftLpClearTouchMasks();
bool tftLpTakeTap(uint8_t slot, TftLpTap& out);

// Copies at most cap-1 bytes and never cuts a UTF-8 sequence. Control
// characters become spaces; typographic characters the fonts lack are
// replaced (quotes, dashes, "..."). keep_lf: line feeds and spaces
// at the end stay.
void tftLpCopyText(char* dst, size_t cap, const char* src, size_t len, bool keep_lf = false);

// Width of a (cleaned) line in pixels. Any task: only reads the font tables.
int32_t tftLpTextWidth(const char* s, uint8_t size, bool mono);

// Icon id by name ("rain", "wind:230", "bolt" ...), 0 = unknown
uint16_t tftIconByName(const char* name);
// WMO weather code 0..99, +100 = night; 0 = unknown code
uint16_t tftIconByWmo(int code);

// ---------------------------------------------------------------------------
// UI task
// ---------------------------------------------------------------------------
uint32_t tftLpChangeCount();         // bumped by every change: cheap check
uint32_t tftLpLayoutRev(uint8_t page);
// title and block count; false when the page is empty
bool     tftLpPageInfo(uint8_t page, char* title, size_t cap, uint8_t& n,
                       uint32_t* title_color = nullptr);
struct TftLpLook { uint32_t bg; char background[24]; uint8_t grid; uint8_t gap; uint8_t hide; };
TftLpLook tftLpPageLook(uint8_t page);
uint32_t tftLpBlockRev(uint8_t page, uint8_t index, uint32_t* age_s, uint16_t* stale_s);
bool     tftLpCopyBlock(uint8_t page, uint8_t index, TftLpBlock& out);
uint16_t tftLpTouchMask(uint8_t kind);
uint8_t  tftLpTakeShow();            // page to open, 0 = none
bool     tftLpPostTap(const TftLpTap& t);   // queues the event to the script
// The user turned a control: the store keeps the value (no new revision)
void     tftLpUserValue(uint8_t page, const char* id, float value);

#endif  // USE_TFT_DISPLAY
