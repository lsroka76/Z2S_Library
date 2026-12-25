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
// Storage: one TftLpPage (about 30 KB) per used page in PSRAM, allocated on
// first use and kept. A mutex guards the copies; nothing here calls LVGL.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

static constexpr uint8_t TFT_LP_GRID       = 4;    // columns and rows
static constexpr uint8_t TFT_LP_BLOCKS     = 12;   // per page
static constexpr size_t  TFT_LP_ID_LEN     = 16;
static constexpr size_t  TFT_LP_TITLE_LEN  = 48;
static constexpr uint8_t TFT_LP_ROWS       = 8;    // list
static constexpr uint8_t TFT_LP_CARDS      = 8;    // cards
static constexpr uint8_t TFT_LP_ITEMS      = 6;    // text
static constexpr uint8_t TFT_LP_POINTS     = 96;   // chart
static constexpr uint8_t TFT_LP_SERIES     = 2;
static constexpr uint8_t TFT_LP_CICONS     = 48;   // icons above a chart

enum TftLpType : uint8_t {
  TFT_LP_NONE = 0,
  TFT_LP_VALUE,
  TFT_LP_LIST,
  TFT_LP_CARD_ROW,
  TFT_LP_CHART,
  TFT_LP_TEXT,
  TFT_LP_ICON,
  TFT_LP_IMAGE,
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
  char     text[196];
  uint32_t color;
  uint32_t time_color;
};

struct TftLpText {
  uint8_t   n;
  uint8_t   gap;                     // px between items + 1, 0 = default (6)
  TftLpItem items[TFT_LP_ITEMS];
};

struct TftLpBlock {
  char     id[TFT_LP_ID_LEN];
  char     title[TFT_LP_TITLE_LEN];
  uint8_t  type;                     // TftLpType
  uint8_t  col, row, w, h;           // grid cells, col / row 0-based
  uint8_t  font;                     // 14, 16, 22, 28 (value: 48), 0 = default
  uint8_t  title_font;               // 14, 16 or 22, 0 = default (14)
  uint32_t title_color;
  uint8_t  align;                    // TftLpAlign, of every text without its own
  uint8_t  title_align, value_align, sub_align, sub2_align;
  uint8_t  valign;                   // TftLpAlign, of the content below the title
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
  } u;
};

struct TftLpPage {
  uint32_t   layout_rev;             // changes with every z2s.tft_page(), 0 = empty
  char       title[TFT_LP_TITLE_LEN];
  uint32_t   title_color;            // in the top bar
  uint8_t    n;
  TftLpBlock b[TFT_LP_BLOCKS];
};

struct TftLpTap {
  uint8_t page;                      // 1..12
  uint8_t item;                      // row / card / headline tapped, 1-based, 0 = none
  bool    hold;
  char    id[TFT_LP_ID_LEN];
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
void tftLpClearPage(uint8_t page);
void tftLpClearAll();                // a new script starts, or the script is deleted

// True when custom page n exists and has the "Lua page" layout
bool tftLpPageEnabled(uint8_t page);
void tftLpRequestShow(uint8_t page, bool wake);

// Pages with a tap handler, bit n = page n (0 = script takes no taps)
void tftLpSetTapMask(uint16_t mask);
bool tftLpTakeTap(uint8_t slot, TftLpTap& out);

// Copies at most cap-1 bytes and never cuts a UTF-8 sequence. Control
// characters become spaces; typographic characters the fonts lack are
// replaced (quotes, dashes, "...", EUR).
void tftLpCopyText(char* dst, size_t cap, const char* src, size_t len);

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
uint32_t tftLpBlockRev(uint8_t page, uint8_t index, uint32_t* age_s, uint16_t* stale_s);
bool     tftLpCopyBlock(uint8_t page, uint8_t index, TftLpBlock& out);
uint16_t tftLpTapMask();
uint8_t  tftLpTakeShow();            // page to open, 0 = none
bool     tftLpPostTap(const TftLpTap& t);   // queues the event to the script

#endif  // USE_TFT_DISPLAY
