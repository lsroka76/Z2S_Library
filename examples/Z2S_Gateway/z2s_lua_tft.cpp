#include "z2s_lua_tft.h"

#if Z2S_ENABLE_LUA

#if !defined(USE_TFT_DISPLAY)

/*****************************************************************************/
// No display: accept everything, do nothing
/*****************************************************************************/

static int noDisplay(lua_State* L) {
  lua_pushboolean(L, 0);
  lua_pushliteral(L, "no display");
  return 2;
}
int  Z2S_luaTftPage(lua_State* L) { return noDisplay(L); }
int  Z2S_luaTftSet(lua_State* L)  { return noDisplay(L); }
int  Z2S_luaTftShow(lua_State* L) { return noDisplay(L); }
int  Z2S_luaOnTap(lua_State* L)   { return noDisplay(L); }
int  Z2S_luaOnDoubleTap(lua_State* L) { return noDisplay(L); }
int  Z2S_luaOnSwipe(lua_State* L)     { return noDisplay(L); }
int  Z2S_luaOnSet(lua_State* L)       { return noDisplay(L); }
int  Z2S_luaTftTitle(lua_State* L)    { return noDisplay(L); }
int  Z2S_luaTftBrightness(lua_State* L) { return noDisplay(L); }
int  Z2S_luaTftTextWidth(lua_State* L) { lua_pushinteger(L, 0); return 1; }
int  Z2S_luaTftSize(lua_State* L) { lua_pushinteger(L, 0); lua_pushinteger(L, 0); return 2; }
bool Z2S_luaTftTapDispatch(lua_State*, uint8_t) { return false; }
void Z2S_luaTftAddOwned(lua_State*, uint8_t) {}
void Z2S_luaTftForgetOwner(uint8_t) {}
void Z2S_luaTftVmClosed() {}
void Z2S_luaTftClearPages() {}

#else

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "src/tft/tft_driver.h"
#include "src/tft/tft_pages.h"

/*****************************************************************************/
// Reading fields. A wrong type or an unknown name is a script bug and raises
// an error that names the field; nothing is stored then. Everything goes into
// the store's work buffers first (no allocation to leak on an error).
/*****************************************************************************/

namespace {

// registry keys, one per TftLpTouch: table key -> handler, key = page + 16 x
// script, page 0 = every page of that script (z2s.on_set also "key:id")
char s_touch_key[TFT_LP_TOUCH_COUNT];

// Which of the scripts that run together filled a page
constexpr uint8_t NOBODY = 0xFF;
uint8_t s_owner[TFT_MAX_PAGES + 1] = {};     // [1..12]; 0 = the first script
uint8_t s_bright_owner = NOBODY;             // whose z2s.tft_brightness() is in force

// the calling script: upvalue of Z2S_luaTftAddOwned(), none (0) = the first one
uint8_t caller(lua_State* L) {
  return static_cast<uint8_t>(lua_tointeger(L, lua_upvalueindex(1)));
}
uint8_t ownerOf(uint8_t page) { return s_owner[page] == NOBODY ? 0 : s_owner[page]; }
int touchKey(uint8_t owner, int page) { return page + 16 * owner; }

struct Name { const char* name; uint32_t v; };

constexpr Name TYPES[] = {
  {"value", TFT_LP_VALUE}, {"list", TFT_LP_LIST}, {"cards", TFT_LP_CARD_ROW},
  {"chart", TFT_LP_CHART}, {"text", TFT_LP_TEXT}, {"icon", TFT_LP_ICON},
  {"image", TFT_LP_IMAGE}, {"table", TFT_LP_TABLE}, {"calendar", TFT_LP_CALENDAR},
  {"canvas", TFT_LP_CANVAS},
  {"knob", TFT_LP_KNOB}, {"slider", TFT_LP_SLIDER}, {"gauge", TFT_LP_GAUGE}, {"button", TFT_LP_BUTTON},
  {"blind", TFT_LP_BLIND}, {"color", TFT_LP_COLOR},
};

constexpr Name ANIMS[] = {
  {"pulse", TFT_LP_ANIM_PULSE}, {"blink", TFT_LP_ANIM_BLINK}, {"spin", TFT_LP_ANIM_SPIN},
  {"weather", TFT_LP_ANIM_WEATHER},
};

constexpr Name ALIGNS[] = {
  {"left", TFT_LP_ALIGN_START}, {"center", TFT_LP_ALIGN_CENTER}, {"right", TFT_LP_ALIGN_END},
};
constexpr Name VALIGNS[] = {
  {"top", TFT_LP_ALIGN_START}, {"center", TFT_LP_ALIGN_CENTER}, {"bottom", TFT_LP_ALIGN_END},
};

// gauge: values of a channel besides the main one, named as in z2s.get()
constexpr Name CH_FIELDS[] = {
  {"humidity", 1}, {"humi", 1}, {"setpoint", 1}, {"current", 1}, {"cool", 2}, {"voltage", 2}, {"energy", 3},
};

constexpr Name LINES[] = {
  {"rows", TFT_LP_LINES_ROWS}, {"all", TFT_LP_LINES_ALL}, {"none", TFT_LP_LINES_NONE},
};

// the accent palette of the display
constexpr Name COLORS[] = {
  {"blue", 0x38BDF8},  {"green", 0x22C55E}, {"amber", 0xF59E0B}, {"red", 0xEF4444},
  {"violet", 0xA78BFA}, {"pink", 0xF472B6}, {"teal", 0x2DD4BF},  {"white", 0xE6EDF3},
  {"orange", 0xF97316}, {"grey", 0x8B98A9}, {"gray", 0x8B98A9},
};

template <size_t N>
const Name* find(const Name (&t)[N], const char* s) {
  for (const auto& e : t) if (strcmp(e.name, s) == 0) return &e;
  return nullptr;
}

// Raises an error for a key that is not in the '|'-separated list
void checkKeys(lua_State* L, int t, const char* what, const char* allowed) {
  lua_pushnil(L);
  while (lua_next(L, t) != 0) {
    lua_pop(L, 1);
    if (lua_type(L, -1) == LUA_TSTRING) {
      const char* k = lua_tostring(L, -1);
      const size_t n = strlen(k);
      bool ok = false;
      for (const char* p = allowed; *p && !ok;) {
        const char* e = strchr(p, '|');
        const size_t len = e ? static_cast<size_t>(e - p) : strlen(p);
        ok = (len == n) && memcmp(p, k, n) == 0;
        p += len + (e ? 1 : 0);
      }
      if (!ok) luaL_error(L, "tft: unknown field '%s' in %s", k, what);
    }
  }
}

// Text at the top of the stack (string or number; false = ""), popped
void popText(lua_State* L, const char* key, char* dst, size_t cap) {
  switch (lua_type(L, -1)) {
    case LUA_TSTRING:
    case LUA_TNUMBER: {
      size_t len;
      const char* s = lua_tolstring(L, -1, &len);   // the copy on the stack
      tftLpCopyText(dst, cap, s, len);
      break;
    }
    case LUA_TNIL:
      dst[0] = '\0';
      break;
    case LUA_TBOOLEAN:
      if (!lua_toboolean(L, -1)) { dst[0] = '\0'; break; }
      [[fallthrough]];
    default:
      luaL_error(L, "tft: '%s' must be a string or a number", key);
  }
  lua_pop(L, 1);
}

// Fields: nil = keep what is there, false = clear
void getText(lua_State* L, int t, const char* key, char* dst, size_t cap) {
  if (lua_getfield(L, t, key) == LUA_TNIL) { lua_pop(L, 1); return; }
  popText(L, key, dst, cap);
}

uint32_t popColor(lua_State* L) {
  uint32_t c = 0;
  if (lua_type(L, -1) == LUA_TSTRING) {
    const char* s = lua_tostring(L, -1);
    if (const Name* n = find(COLORS, s)) {
      c = 0x01000000UL | n->v;
    } else {
      char* end = nullptr;
      const unsigned long v = (s[0] == '#' && strlen(s) == 7) ? strtoul(s + 1, &end, 16) : 0;
      if (!end || *end) luaL_error(L, "tft: unknown color '%s'", s);
      c = 0x01000000UL | static_cast<uint32_t>(v);
    }
  } else if (lua_toboolean(L, -1)) {
    luaL_error(L, "tft: color must be a name or \"#RRGGBB\"");
  }
  lua_pop(L, 1);
  return c;
}

void getColor(lua_State* L, int t, uint32_t& dst, const char* key = "color") {
  if (lua_getfield(L, t, key) == LUA_TNIL) { lua_pop(L, 1); return; }
  dst = popColor(L);
}

// Font size: one of allowed (0-terminated), false = default
void getFont(lua_State* L, int t, const char* key, uint8_t& dst, const uint8_t* allowed,
             const char* names) {
  if (lua_getfield(L, t, key) != LUA_TNIL) {
    uint8_t size = 0;
    if (lua_toboolean(L, -1)) {
      const lua_Number f = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
      for (const uint8_t* a = allowed; *a; ++a) if (f == *a) size = *a;
      if (!size) luaL_error(L, "tft: %s must be %s", key, names);
    }
    dst = size;
  }
  lua_pop(L, 1);
}

// name, or a WMO weather code (+100 = night). An unknown code is data from a
// server, not a script bug: no icon.
uint16_t popIcon(lua_State* L) {
  uint16_t id = 0;
  if (lua_type(L, -1) == LUA_TNUMBER) {
    id = tftIconByWmo(static_cast<int>(lua_tonumber(L, -1)));
  } else if (lua_type(L, -1) == LUA_TSTRING) {
    const char* s = lua_tostring(L, -1);
    id = tftIconByName(s);
    if (!id && s[0]) luaL_error(L, "tft: unknown icon '%s'", s);
  } else if (lua_toboolean(L, -1)) {
    luaL_error(L, "tft: icon must be a name or a weather code");
  }
  lua_pop(L, 1);
  return id;
}

void getIcon(lua_State* L, int t, uint16_t& dst) {
  if (lua_getfield(L, t, "icon") == LUA_TNIL) { lua_pop(L, 1); return; }
  dst = popIcon(L);
}

// Whole number lo..hi, stored + 1 (0 = default); false = default
void getNumber(lua_State* L, int t, const char* key, int lo, int hi, uint8_t& dst) {
  if (lua_getfield(L, t, key) != LUA_TNIL) {
    dst = 0;
    if (lua_toboolean(L, -1)) {
      const lua_Number v = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : -1;
      if (!(v >= lo && v <= hi)) luaL_error(L, "tft: %s must be %d..%d", key, lo, hi);
      dst = static_cast<uint8_t>(static_cast<int>(v) + 1);
    }
  }
  lua_pop(L, 1);
}

// How the icon moves: a name, false = still
void getAnim(lua_State* L, int t, uint8_t& dst) {
  if (lua_getfield(L, t, "anim") != LUA_TNIL) {
    const Name* n = (lua_type(L, -1) == LUA_TSTRING) ? find(ANIMS, lua_tostring(L, -1)) : nullptr;
    if (!n && lua_toboolean(L, -1)) luaL_error(L, "tft: anim must be pulse, blink, spin or weather");
    dst = n ? static_cast<uint8_t>(n->v) : static_cast<uint8_t>(TFT_LP_ANIM_NONE);
  }
  lua_pop(L, 1);
}

// Alignment: a name from the table, false = default
template <size_t N>
void getAlign(lua_State* L, int t, const char* key, uint8_t& dst, const Name (&names)[N],
              const char* allowed) {
  if (lua_getfield(L, t, key) != LUA_TNIL) {
    const Name* n = (lua_type(L, -1) == LUA_TSTRING) ? find(names, lua_tostring(L, -1)) : nullptr;
    if (!n && lua_toboolean(L, -1)) luaL_error(L, "tft: %s must be %s", key, allowed);
    dst = n ? static_cast<uint8_t>(n->v) : static_cast<uint8_t>(TFT_LP_ALIGN_AUTO);
  }
  lua_pop(L, 1);
}

// Pushes the array t[key]; false (nothing pushed) when the field is absent.
// n = its length, at most max; false in the script = empty array.
bool pushArray(lua_State* L, int t, const char* key, int max, int& n) {
  n = 0;
  const int ty = lua_getfield(L, t, key);
  if (ty == LUA_TNIL) { lua_pop(L, 1); return false; }
  if (ty == LUA_TBOOLEAN && !lua_toboolean(L, -1)) return true;
  if (ty != LUA_TTABLE) luaL_error(L, "tft: '%s' must be a table", key);
  const lua_Integer len = luaL_len(L, -1);
  n = (len > max) ? max : static_cast<int>(len);
  return true;
}

// Element i (1-based) of the array on top, as a table; pushed
int pushRow(lua_State* L, int i, const char* key) {
  if (lua_rawgeti(L, -1, i) != LUA_TTABLE)
    luaL_error(L, "tft: %s[%d] must be a table", key, i);
  return lua_gettop(L);
}

/*****************************************************************************/

constexpr const char* FIELDS[TFT_LP_TYPE_COUNT] = {
  "",
#define Z2S_TFT_COMMON "id|type|at|title|title_color|title_font|stale|bg|opacity|border|radius|"
  Z2S_TFT_COMMON "value|change|sub|sub2|icon|anim|color|font|align|title_align|value_align|sub_align|sub2_align|valign|"
                 "sub_font|font_family|pad",
  Z2S_TFT_COMMON "rows|font|title_align|valign|label_font|font_family|fit|pad",
  Z2S_TFT_COMMON "cards|font|align|title_align|sub_font|font_family",
  Z2S_TFT_COMMON "series|x|icons|mark|note|font_family|pad",
  Z2S_TFT_COMMON "items|font|gap|align|title_align|valign|font_family|fit|pad",
  Z2S_TFT_COMMON "sub|icon|anim|color|align|title_align|sub_align|valign|sub_font|font_family|pad",
  Z2S_TFT_COMMON "src|sub|align|title_align|sub_align|valign|sub_font|font_family",
  Z2S_TFT_COMMON "columns|rows|lines|font|align|title_align|valign|font_family|pad",
  Z2S_TFT_COMMON "months|month|lang|week_numbers|nav|holidays|marks|today_color|sunday_color|"
                 "saturday_color|holiday_color|font|title_align|font_family|pad",
  Z2S_TFT_COMMON "shapes|title_align|font|font_family",
  Z2S_TFT_COMMON "value|min|max|step|unit|decimals|color|buttons|ch|sub|mark|zones|enabled|title_align",
  Z2S_TFT_COMMON "value|min|max|step|unit|decimals|color|buttons|ch|zones|enabled|title_align|vertical",
  Z2S_TFT_COMMON "value|min|max|unit|decimals|color|ch|field|sub|mark|zones|title_align",
  Z2S_TFT_COMMON "value|text|options|color|ch|minutes|enabled|font|title_align|confirm",
  Z2S_TFT_COMMON "value|step|unit|color|buttons|ch|enabled|title_align",
  Z2S_TFT_COMMON "value|white|ch|enabled|title_align",
#undef Z2S_TFT_COMMON
};
constexpr const char* WHAT[TFT_LP_TYPE_COUNT] = {
  "", "a value block", "a list block", "a cards block", "a chart block",
  "a text block", "an icon block", "an image block", "a table block", "a calendar block",
  "a canvas block",
  "a knob block", "a slider block", "a gauge block", "a button block",
  "a blind block", "a color block",
};

void readValue(lua_State* L, int t, TftLpValue& v) {
  getText(L, t, "value",  v.value,  sizeof(v.value));
  getText(L, t, "change", v.change, sizeof(v.change));
  getText(L, t, "sub",    v.sub,    sizeof(v.sub));
  getText(L, t, "sub2",   v.sub2,   sizeof(v.sub2));
  getIcon(L, t, v.icon);
  getAnim(L, t, v.anim);
  getColor(L, t, v.color);
}

void readList(lua_State* L, int t, TftLpList& l) {
  int n;
  if (!pushArray(L, t, "rows", TFT_LP_ROWS, n)) return;
  memset(&l, 0, sizeof(l));
  for (int i = 1; i <= n; ++i) {
    TftLpRow& r = l.rows[i - 1];
    const int e = pushRow(L, i, "rows");       // {label, value, color=}
    checkKeys(L, e, "a list row", "color");
    lua_rawgeti(L, e, 1); popText(L, "rows[][1]", r.label, sizeof(r.label));
    lua_rawgeti(L, e, 2); popText(L, "rows[][2]", r.value, sizeof(r.value));
    getColor(L, e, r.color);
    lua_pop(L, 1);
  }
  l.n = static_cast<uint8_t>(n);
  lua_pop(L, 1);
}

void readCards(lua_State* L, int t, TftLpCards& c) {
  int n;
  if (!pushArray(L, t, "cards", TFT_LP_CARDS, n)) return;
  memset(&c, 0, sizeof(c));
  for (int i = 1; i <= n; ++i) {
    TftLpCard& k = c.cards[i - 1];
    const int e = pushRow(L, i, "cards");
    checkKeys(L, e, "a card", "title|value|value2|sub|icon|anim|color");
    getText(L, e, "title",  k.title,  sizeof(k.title));
    getText(L, e, "value",  k.value,  sizeof(k.value));
    getText(L, e, "value2", k.value2, sizeof(k.value2));
    getText(L, e, "sub",    k.sub,    sizeof(k.sub));
    getIcon(L, e, k.icon);
    getAnim(L, e, k.anim);
    getColor(L, e, k.color);
    lua_pop(L, 1);
  }
  c.n = static_cast<uint8_t>(n);
  lua_pop(L, 1);
}

// Text of a text item, popped: line feeds stay; a list of pieces, each a text
// or {text, color=}, becomes one text with colour marks
void popItemText(lua_State* L, char* dst, size_t cap) {
  if (lua_type(L, -1) != LUA_TTABLE) {
    if (lua_type(L, -1) == LUA_TSTRING) {
      size_t len;
      const char* s = lua_tolstring(L, -1, &len);
      tftLpCopyText(dst, cap, s, len, true);
      lua_pop(L, 1);
    } else {
      popText(L, "text", dst, cap);
    }
  } else {
    const int list = lua_gettop(L);
    const lua_Integer n = luaL_len(L, list);
    size_t used = 0;
    dst[0] = '\0';
    for (lua_Integer i = 1; i <= n; ++i) {
      uint32_t color = 0;
      if (lua_rawgeti(L, list, i) == LUA_TTABLE) {
        const int e = lua_gettop(L);
        checkKeys(L, e, "a piece of text", "color");
        getColor(L, e, color);
        lua_rawgeti(L, e, 1);
        lua_remove(L, e);
      }
      size_t len;
      const char* s = lua_tolstring(L, -1, &len);
      if (!s) luaL_error(L, "tft: a piece of text must be a string, a number or {text, color=}");
      if (color && used + 9 < cap)
        used += snprintf(dst + used, cap - used, "%c%06lX", TFT_LP_COLOR_MARK,
                         static_cast<unsigned long>(color & 0xFFFFFFUL));
      tftLpCopyText(dst + used, cap - used, s, len, true);
      used += strlen(dst + used);
      if (color && used + 9 < cap)
        used += snprintf(dst + used, cap - used, "%c------", TFT_LP_COLOR_MARK);
      lua_pop(L, 1);
    }
    lua_pop(L, 1);
  }
  for (size_t n = strlen(dst); n && (dst[n - 1] == ' ' || dst[n - 1] == '\n'); --n) dst[n - 1] = '\0';
}

void readText(lua_State* L, int t, TftLpText& x) {
  if (lua_getfield(L, t, "gap") != LUA_TNIL) {
    const lua_Number g = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : -1;
    if (lua_toboolean(L, -1) && !(g >= 0 && g <= 20)) luaL_error(L, "tft: gap must be 0..20");
    x.gap = lua_toboolean(L, -1) ? static_cast<uint8_t>(g) + 1 : 0;    // false = default
  }
  lua_pop(L, 1);

  int n;
  if (!pushArray(L, t, "items", TFT_LP_ITEMS, n)) return;
  memset(x.items, 0, sizeof(x.items));
  for (int i = 1; i <= n; ++i) {
    TftLpItem& it = x.items[i - 1];
    if (lua_rawgeti(L, -1, i) == LUA_TTABLE) {
      const int e = lua_gettop(L);
      checkKeys(L, e, "a text item", "text|time|color|time_color");
      lua_getfield(L, e, "text");
      popItemText(L, it.text, sizeof(it.text));
      getText(L, e, "time", it.time, sizeof(it.time));
      getColor(L, e, it.color);
      getColor(L, e, it.time_color, "time_color");
      lua_pop(L, 1);
    } else {
      popItemText(L, it.text, sizeof(it.text));
    }
  }
  x.n = static_cast<uint8_t>(n);
  lua_pop(L, 1);
}

bool getScaleEnd(lua_State* L, int t, const char* key, float& dst) {
  bool has = false;
  if (lua_getfield(L, t, key) == LUA_TNUMBER) {
    dst = static_cast<float>(lua_tonumber(L, -1));
    has = std::isfinite(dst);
  } else if (lua_toboolean(L, -1)) {
    luaL_error(L, "tft: '%s' must be a number", key);
  }
  lua_pop(L, 1);
  return has;
}

void readChart(lua_State* L, int t, TftLpChart& c) {
  int n;
  getText(L, t, "note", c.note, sizeof(c.note));

  if (lua_getfield(L, t, "mark") != LUA_TNIL) {
    const lua_Number m = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
    c.mark = (m >= 1 && m <= TFT_LP_POINTS) ? static_cast<uint8_t>(m) : 0;
  }
  lua_pop(L, 1);

  if (pushArray(L, t, "x", TFT_LP_POINTS, n)) {
    memset(c.x, 0, sizeof(c.x));
    for (int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      popText(L, "x[]", c.x[i - 1], sizeof(c.x[0]));
    }
    c.nx = static_cast<uint8_t>(n);
    lua_pop(L, 1);
  }

  if (pushArray(L, t, "icons", TFT_LP_CICONS, n)) {
    memset(c.icons, 0, sizeof(c.icons));
    for (int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      c.icons[i - 1] = popIcon(L);
    }
    c.ni = static_cast<uint8_t>(n);
    lua_pop(L, 1);
  }

  if (pushArray(L, t, "series", TFT_LP_SERIES, n)) {
    memset(c.s, 0, sizeof(c.s));
    for (int i = 1; i <= n; ++i) {
      TftLpSeries& s = c.s[i - 1];
      const int e = pushRow(L, i, "series");
      checkKeys(L, e, "a chart series", "data|kind|name|color|colors|min|max|axis_step|axis_decimals|axis_labels");
      getText(L, e, "name", s.name, sizeof(s.name));
      getColor(L, e, s.color);
      char kind[8] = "line";
      getText(L, e, "kind", kind, sizeof(kind));
      s.bars = strcmp(kind, "bar") == 0;
      if (!s.bars && strcmp(kind, "line") != 0)
        luaL_error(L, "tft: kind must be \"line\" or \"bar\"");
      s.has_min = getScaleEnd(L, e, "min", s.min);
      s.has_max = getScaleEnd(L, e, "max", s.max);
      if (getScaleEnd(L, e, "axis_step", s.axis_step) && s.axis_step <= 0)
        luaL_error(L, "tft: axis_step must be above 0");
      float dec;
      if (getScaleEnd(L, e, "axis_decimals", dec)) {
        if (!(dec >= 0 && dec <= 4)) luaL_error(L, "tft: axis_decimals must be 0..4");
        s.axis_dec = static_cast<uint8_t>(dec) + 1;
      }
      s.axis_hide = lua_getfield(L, e, "axis_labels") == LUA_TBOOLEAN && !lua_toboolean(L, -1);
      lua_pop(L, 1);
      int m;
      if (pushArray(L, e, "data", TFT_LP_POINTS, m)) {
        for (int k = 1; k <= m; ++k) {
          // anything that is not a number (false from a JSON null) is a gap
          const int ty = lua_rawgeti(L, -1, k);
          const float f = (ty == LUA_TNUMBER) ? static_cast<float>(lua_tonumber(L, -1)) : NAN;
          s.v[k - 1] = (std::isfinite(f) && std::fabs(f) < 1e9f) ? f : NAN;
          lua_pop(L, 1);
        }
        s.n = static_cast<uint8_t>(m);
        lua_pop(L, 1);
      }
      if (pushArray(L, e, "colors", TFT_LP_POINTS, m)) {
        for (int k = 1; k <= m; ++k) {
          lua_rawgeti(L, -1, k);
          s.colors[k - 1] = popColor(L);
        }
        lua_pop(L, 1);
      }
      lua_pop(L, 1);
    }
    c.ns = static_cast<uint8_t>(n);
    lua_pop(L, 1);
  }
}

// Boolean field; nil = keep
void getBool(lua_State* L, int t, const char* key, bool& dst) {
  const int ty = lua_getfield(L, t, key);
  if (ty != LUA_TNIL) {
    if (ty != LUA_TBOOLEAN) luaL_error(L, "tft: %s must be true or false", key);
    dst = lua_toboolean(L, -1) != 0;
  }
  lua_pop(L, 1);
}

uint16_t to565(uint32_t c) {
  return static_cast<uint16_t>(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

// color, bg and align of a cell or a row, over those already in c
void readCellStyle(lua_State* L, int t, TftLpCell& c) {
  uint32_t color = 0;
  getColor(L, t, color);
  if (color) { c.color = to565(color); c.flags |= TFT_LP_CELL_COLOR; }
  color = 0;
  getColor(L, t, color, "bg");
  if (color) { c.bg = to565(color); c.flags |= TFT_LP_CELL_BG; }
}

void readTable(lua_State* L, int t, TftLpTable& tb) {
  const TftLpTableMax most = tftLpTableMax();
  if (lua_getfield(L, t, "lines") != LUA_TNIL) {
    const Name* l = (lua_type(L, -1) == LUA_TSTRING) ? find(LINES, lua_tostring(L, -1)) : nullptr;
    if (!l && lua_toboolean(L, -1)) luaL_error(L, "tft: lines must be rows, all or none");
    tb.lines = l ? static_cast<uint8_t>(l->v) : static_cast<uint8_t>(TFT_LP_LINES_ROWS);
  }
  lua_pop(L, 1);

  int n;
  if (pushArray(L, t, "columns", most.cols, n)) {
    memset(tb.cols, 0, sizeof(tb.cols));
    for (int i = 1; i <= n; ++i) {
      TftLpCol& c = tb.cols[i - 1];
      const int e = pushRow(L, i, "columns");
      checkKeys(L, e, "a table column", "title|width|align|color");
      getText(L, e, "title", c.title, sizeof(c.title));
      getColor(L, e, c.color);
      getAlign(L, e, "align", c.align, ALIGNS, "left, center or right");
      if (lua_getfield(L, e, "width") != LUA_TNIL) {
        const lua_Number w = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
        if (!(w >= 1 && w <= 100)) luaL_error(L, "tft: width of a column must be 1..100");
        c.width = static_cast<uint8_t>(w);
      }
      lua_pop(L, 2);
    }
    tb.ncol = static_cast<uint8_t>(n);
    lua_pop(L, 1);
  }

  if (!pushArray(L, t, "rows", most.rows, n)) return;
  memset(tb.cells, 0, most.cells * sizeof(tb.cells[0]));   // not sizeof: see tftLpBlockSize()
  size_t nc = 0;
  for (int i = 1; i <= n; ++i) {                       // the longest row
    const int e = pushRow(L, i, "rows");
    checkKeys(L, e, "a table row", "color|bg");
    const size_t len = static_cast<size_t>(luaL_len(L, e));
    if (len > nc) nc = len;
    lua_pop(L, 1);
  }
  if (nc > most.cols || nc * n > most.cells)
    luaL_error(L, "tft: a table holds up to %d columns and %d cells",
               static_cast<int>(most.cols), static_cast<int>(most.cells));
  size_t used = 1;                                     // text[0] = the empty text
  tb.text[0] = '\0';
  for (int i = 1; i <= n; ++i) {
    const int e = pushRow(L, i, "rows");
    TftLpCell row = {};
    readCellStyle(L, e, row);
    for (size_t k = 1; k <= nc; ++k) {
      TftLpCell& c = tb.cells[(i - 1) * nc + k - 1];
      c = row;
      if (lua_rawgeti(L, e, static_cast<lua_Integer>(k)) == LUA_TTABLE) {
        const int s = lua_gettop(L);                   // {text, color=, bg=, align=}
        checkKeys(L, s, "a table cell", "color|bg|align");
        readCellStyle(L, s, c);
        uint8_t align = 0;
        getAlign(L, s, "align", align, ALIGNS, "left, center or right");
        c.flags |= align;
        lua_rawgeti(L, s, 1);
        lua_remove(L, s);                              // the text takes its place
      }
      // when the texts of the table are too long together, the last ones are cut
      popText(L, "rows[][]", tb.text + used, sizeof(tb.text) - used);
      if (tb.text[used]) {
        c.text = static_cast<uint16_t>(used);
        used += strlen(tb.text + used) + 1;
        if (used >= sizeof(tb.text)) used = sizeof(tb.text) - 1;
      }
    }
    lua_pop(L, 1);
  }
  tb.nr = static_cast<uint8_t>(n);
  tb.nc = static_cast<uint8_t>(nc);
  lua_pop(L, 1);
}

// "2026-12-25", or "12-25" = every year; popped
TftLpDate popDate(lua_State* L, const char* key) {
  const char* s = (lua_type(L, -1) == LUA_TSTRING) ? lua_tostring(L, -1) : "";
  auto digits = [](const char* p, int n) {
    int v = 0;
    for (int i = 0; i < n; ++i) {
      if (p[i] < '0' || p[i] > '9') return -1;
      v = v * 10 + p[i] - '0';
    }
    return v;
  };
  const size_t len = strlen(s);
  int y = 0;
  const char* md = s;
  if (len == 10 && s[4] == '-') { y = digits(s, 4); md = s + 5; }
  const bool ok = (len == 10 || len == 5) && md[2] == '-' && y >= 0 && (len == 5 || y >= 1970);
  const int m = ok ? digits(md, 2) : 0, d = ok ? digits(md + 3, 2) : 0;
  if (m < 1 || m > 12 || d < 1 || d > 31)
    luaL_error(L, "tft: %s: a date must be \"YYYY-MM-DD\" or \"MM-DD\"", key);
  lua_pop(L, 1);
  return {static_cast<uint16_t>(y), static_cast<uint8_t>(m), static_cast<uint8_t>(d)};
}

void readCalendar(lua_State* L, int t, TftLpCalendar& c) {
  if (lua_getfield(L, t, "months") != LUA_TNIL) {
    const lua_Number m = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
    if (lua_toboolean(L, -1) && !(m >= 1 && m <= TFT_LP_MONTHS))
      luaL_error(L, "tft: months must be 1..%d", static_cast<int>(TFT_LP_MONTHS));
    c.months = static_cast<uint8_t>(m);
  }
  lua_pop(L, 1);

  if (lua_getfield(L, t, "month") != LUA_TNIL) {
    c.year = 0;
    c.month = 0;
    if (lua_toboolean(L, -1)) {
      // "2026-12": read as the first day of that month
      const char* s = (lua_type(L, -1) == LUA_TSTRING) ? lua_tostring(L, -1) : "";
      if (strlen(s) != 7) luaL_error(L, "tft: month must be \"YYYY-MM\"");
      lua_pushfstring(L, "%s-01", s);
      const TftLpDate d = popDate(L, "month");
      c.year = d.year;
      c.month = d.month;
    }
  }
  lua_pop(L, 1);

  if (lua_getfield(L, t, "lang") != LUA_TNIL) {
    const char* s = (lua_type(L, -1) == LUA_TSTRING) ? lua_tostring(L, -1) : "";
    if (lua_toboolean(L, -1) && strcmp(s, "en") != 0 && strcmp(s, "pl") != 0)
      luaL_error(L, "tft: lang must be en or pl");
    c.lang = (strcmp(s, "pl") == 0) ? 1 : 0;
  }
  lua_pop(L, 1);

  getBool(L, t, "week_numbers", c.weeks);
  bool nav = !c.no_nav;
  getBool(L, t, "nav", nav);
  c.no_nav = !nav;
  getColor(L, t, c.today_color,    "today_color");
  getColor(L, t, c.sunday_color,   "sunday_color");
  getColor(L, t, c.saturday_color, "saturday_color");
  getColor(L, t, c.holiday_color,  "holiday_color");

  int n;
  if (pushArray(L, t, "holidays", TFT_LP_DATES, n)) {
    c.nh = 0;
    for (int i = 1; i <= n; ++i) {
      lua_rawgeti(L, -1, i);
      c.holidays[i - 1] = popDate(L, "holidays");
    }
    c.nh = static_cast<uint8_t>(n);
    lua_pop(L, 1);
  }
  if (pushArray(L, t, "marks", TFT_LP_DATES, n)) {
    memset(c.mark_colors, 0, sizeof(c.mark_colors));
    for (int i = 1; i <= n; ++i) {
      if (lua_rawgeti(L, -1, i) == LUA_TTABLE) {       // {"2026-12-25", color=}
        const int e = lua_gettop(L);
        checkKeys(L, e, "a marked day", "color");
        getColor(L, e, c.mark_colors[i - 1]);
        lua_rawgeti(L, e, 1);
        lua_remove(L, e);
      }
      c.marks[i - 1] = popDate(L, "marks");
    }
    c.nm = static_cast<uint8_t>(n);
    lua_pop(L, 1);
  }
}

// Any number; false = not given. True when the field is there.
bool getFloat(lua_State* L, int t, const char* key, float& dst, bool& has) {
  const int ty = lua_getfield(L, t, key);
  if (ty != LUA_TNIL) {
    has = lua_toboolean(L, -1) != 0;
    dst = 0;
    if (has) {
      if (!lua_isnumber(L, -1)) luaL_error(L, "tft: %s must be a number or false", key);
      const float v = static_cast<float>(lua_tonumber(L, -1));
      has = std::isfinite(v);                          // nan: no reading
      if (has) dst = v;
    }
  }
  lua_pop(L, 1);
  return ty != LUA_TNIL;
}

// Whole number lo..hi, stored + 1; false = 0
template <typename T>
void getWhole(lua_State* L, int t, const char* key, int lo, int hi, T& dst) {
  float v = 0;
  bool has = false;
  if (!getFloat(L, t, key, v, has)) return;
  if (has && !(v >= lo && v <= hi)) luaL_error(L, "tft: %s must be %d..%d", key, lo, hi);
  dst = has ? static_cast<T>(static_cast<int>(v) + 1) : 0;
}

void readControl(lua_State* L, int t, uint8_t type, TftLpCtl& c) {
  c.value_new = false;
  if (type == TFT_LP_BUTTON) {
    getText(L, t, "text", c.sub, sizeof(c.sub));
    getWhole(L, t, "minutes", 0, 3825, c.minutes);
    if (lua_getfield(L, t, "confirm") == LUA_TBOOLEAN) {
      snprintf(c.confirm, sizeof(c.confirm), "%s", lua_toboolean(L, -1) ? "Tap again" : "");
      lua_pop(L, 1);
    } else {
      lua_pop(L, 1);
      getText(L, t, "confirm", c.confirm, sizeof(c.confirm));
    }
    int n;
    if (pushArray(L, t, "options", TFT_LP_OPTIONS, n)) {
      if (n == 1) luaL_error(L, "tft: options must be 2..%d texts", static_cast<int>(TFT_LP_OPTIONS));
      memset(c.opt, 0, sizeof(c.opt));
      for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        popText(L, "options", c.opt[i - 1], sizeof(c.opt[0]));
      }
      c.no = static_cast<uint8_t>(n);
      lua_pop(L, 1);
    }
    if (lua_getfield(L, t, "value") != LUA_TNIL) {
      c.value_new = c.has_value = true;
      c.value = 0;
      if (!c.no) {
        c.value = lua_toboolean(L, -1);
      } else if (lua_toboolean(L, -1)) {               // the text of an option, or its number
        char text[sizeof(c.opt[0])] = "";
        if (lua_type(L, -1) == LUA_TSTRING) {
          size_t len;
          const char* s = lua_tolstring(L, -1, &len);
          tftLpCopyText(text, sizeof(text), s, len);
          for (uint8_t i = 0; i < c.no; ++i) if (strcmp(c.opt[i], text) == 0) c.value = i + 1;
        } else if (lua_type(L, -1) == LUA_TNUMBER) {
          c.value = static_cast<float>(lua_tonumber(L, -1));
        }
        if (!(c.value >= 1 && c.value <= c.no)) luaL_error(L, "tft: value must be one of the options");
      }
    }
    lua_pop(L, 1);
  } else if (type == TFT_LP_COLOR) {
    if (lua_getfield(L, t, "value") != LUA_TNIL) {   // as every color; false = none
      const uint32_t v = popColor(L);
      c.value_new = true;
      c.has_value = v != 0;
      c.value = static_cast<float>(v & 0xFFFFFFUL);  // 24 bits fit a float
    } else {
      lua_pop(L, 1);
    }
    getBool(L, t, "white", c.white);
  } else {
    c.value_new = getFloat(L, t, "value", c.value, c.has_value);
    getFloat(L, t, "min", c.min, c.has_min);
    getFloat(L, t, "max", c.max, c.has_max);
    if (c.has_min && c.has_max && !(c.max > c.min)) luaL_error(L, "tft: max must be greater than min");
    getFloat(L, t, "mark", c.mark, c.has_mark);
    bool has = false;
    if (getFloat(L, t, "step", c.step, has) && has && !(c.step > 0)) luaL_error(L, "tft: step must be above 0");
    getWhole(L, t, "decimals", 0, 3, c.dec);
    getBool(L, t, "vertical", c.vertical);
    getText(L, t, "sub", c.sub, sizeof(c.sub));
    if (lua_getfield(L, t, "unit") != LUA_TNIL) {
      size_t len = 0;
      const char* s = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &len) : "";
      tftLpCopyText(c.unit, sizeof(c.unit), s, len, true);
      c.has_unit = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);
    if (lua_getfield(L, t, "buttons") != LUA_TNIL) c.buttons = lua_toboolean(L, -1) ? 2 : 1;
    lua_pop(L, 1);
    if (lua_getfield(L, t, "field") != LUA_TNIL) {
      const Name* f = (lua_type(L, -1) == LUA_TSTRING) ? find(CH_FIELDS, lua_tostring(L, -1)) : nullptr;
      if (!f && lua_toboolean(L, -1))
        luaL_error(L, "tft: field must be humidity, setpoint, cool, current, voltage or energy");
      c.field = f ? static_cast<uint8_t>(f->v) : 0;
    }
    lua_pop(L, 1);
    int n;
    if (pushArray(L, t, "zones", TFT_LP_ZONES, n)) {   // {{upto, colour}, ...}
      for (int i = 1; i <= n; ++i) {
        const int e = pushRow(L, i, "zones");
        lua_rawgeti(L, e, 1);
        if (!lua_isnumber(L, -1)) luaL_error(L, "tft: zones[%d] must be {number, color}", i);
        c.zone_to[i - 1] = static_cast<float>(lua_tonumber(L, -1));
        if (i > 1 && !(c.zone_to[i - 1] > c.zone_to[i - 2])) luaL_error(L, "tft: zones must go up");
        lua_pop(L, 1);
        lua_rawgeti(L, e, 2);
        c.zone_color[i - 1] = popColor(L);
        lua_pop(L, 1);
      }
      c.nz = static_cast<uint8_t>(n);
      lua_pop(L, 1);
    }
  }
  getWhole(L, t, "ch", 0, 254, c.ch);
  getColor(L, t, c.color);
  bool on = !c.disabled;
  getBool(L, t, "enabled", on);
  c.disabled = !on;
  if (type == TFT_LP_COLOR && c.white && !c.ch) luaL_error(L, "tft: white needs ch");
}

// Reads the fields present in table t into b (b.type is set)
// ---- canvas ---------------------------------------------------------------
struct ShapeType { const char* name; uint8_t kind; uint8_t numbers; const char* fields; };
constexpr ShapeType SHAPES[] = {
  {"line",     TFT_LP_SHAPE_LINE,     4, "id|color|opacity|width"},
  {"rect",     TFT_LP_SHAPE_RECT,     4, "id|color|opacity|width|radius"},
  {"circle",   TFT_LP_SHAPE_CIRCLE,   3, "id|color|opacity|width"},
  {"arc",      TFT_LP_SHAPE_ARC,      5, "id|color|opacity|width"},
  {"triangle", TFT_LP_SHAPE_TRIANGLE, 6, "id|color|opacity"},
  {"text",     TFT_LP_SHAPE_TEXT,     2, "id|color|opacity|font|font_family|align|valign"},
  {"icon",     TFT_LP_SHAPE_ICON,     2, "id|color|opacity|size"},
};

// Text or id on top of the stack into the canvas, popped; returns its offset, 0 = empty
uint16_t popShapeText(lua_State* L, TftLpCanvas& c, size_t& used, int i, const char* what) {
  const int ty = lua_type(L, -1);
  if (ty != LUA_TSTRING && ty != LUA_TNUMBER)
    luaL_error(L, "tft: shapes[%d]: %s must be a string or a number", i, what);
  size_t len;
  lua_tolstring(L, -1, &len);
  if (used + len + 1 > sizeof(c.text))
    luaL_error(L, "tft: shapes[%d]: all texts and ids of a canvas may take %d bytes", i,
               static_cast<int>(sizeof(c.text)) - 1);
  popText(L, what, c.text + used, sizeof(c.text) - used);
  if (!c.text[used]) return 0;
  const uint16_t at = static_cast<uint16_t>(used);
  used += strlen(c.text + used) + 1;
  return at;
}

// Element k of the shape at e: px or degrees, rounded
int16_t shapeNumber(lua_State* L, int e, int k, int i) {
  lua_rawgeti(L, e, k);
  const lua_Number v = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : NAN;
  if (!(v >= -4000 && v <= 4000)) luaL_error(L, "tft: shapes[%d][%d] must be a number, -4000..4000", i, k);
  lua_pop(L, 1);
  return static_cast<int16_t>(lroundf(static_cast<float>(v)));
}

void readCanvas(lua_State* L, int t, TftLpBlock& b) {
  TftLpCanvas& c = b.u.canvas;
  const int ty = lua_getfield(L, t, "shapes");
  if (ty == LUA_TNIL) { lua_pop(L, 1); return; }
  if (ty != LUA_TTABLE && lua_toboolean(L, -1)) luaL_error(L, "tft: 'shapes' must be a table");
  const int most = tftLpShapesMax();
  const lua_Integer len = (ty == LUA_TTABLE) ? luaL_len(L, -1) : 0;
  size_t used = 1;                                     // text[0] = none
  c.text[0] = '\0';
  c.n = 0;
  for (int i = 1; i <= len; ++i) {
    // false is left out: shapes = {..., on and {"circle", ...}, ...}
    if (lua_rawgeti(L, -1, i) == LUA_TBOOLEAN && !lua_toboolean(L, -1)) { lua_pop(L, 1); continue; }
    if (lua_type(L, -1) != LUA_TTABLE) luaL_error(L, "tft: shapes[%d] must be a table", i);
    const int e = lua_gettop(L);
    const ShapeType* st = nullptr;
    if (lua_rawgeti(L, e, 1) == LUA_TSTRING)
      for (const auto& k : SHAPES) if (strcmp(k.name, lua_tostring(L, -1)) == 0) st = &k;
    if (!st) luaL_error(L, "tft: shapes[%d][1] must be line, rect, circle, arc, triangle, text or icon", i);
    lua_pop(L, 1);
    checkKeys(L, e, "a shape", st->fields);

    TftLpShape s = {};
    s.kind = st->kind;
    int16_t v[6] = {};
    for (int k = 0; k < st->numbers; ++k) v[k] = shapeNumber(L, e, k + 2, i);
    s.x = v[0]; s.y = v[1]; s.a = v[2]; s.b = v[3]; s.c = v[4]; s.d = v[5];

    uint32_t color = 0;
    getColor(L, e, color);
    if (!color) color = 0xE6EDF3;                      // as COL_TEXT
    s.color = static_cast<uint16_t>(((color >> 8) & 0xF800) | ((color >> 5) & 0x07E0) | ((color >> 3) & 0x1F));
    uint8_t opacity = 0, width = 0;
    getNumber(L, e, "opacity", 0, 100, opacity);
    s.opacity = opacity ? opacity - 1 : 100;
    getNumber(L, e, "width", 1, 100, width);
    if (width) s.width = width - 1;
    else if (s.kind == TFT_LP_SHAPE_LINE) s.width = 1;
    else if (s.kind == TFT_LP_SHAPE_ARC)  s.width = 4;
    switch (s.kind) {
      case TFT_LP_SHAPE_RECT: {
        uint8_t radius = 0;
        getNumber(L, e, "radius", 0, 200, radius);
        s.size = radius ? radius - 1 : 0;
        break;
      }
      case TFT_LP_SHAPE_TEXT: {
        static constexpr uint8_t SIZES[] = {12, 14, 16, 22, 28, 48, 0};
        s.size = b.font;
        s.mono = b.mono;
        getFont(L, e, "font", s.size, SIZES, "12, 14, 16, 22, 28 or 48");
        if (lua_getfield(L, e, "font_family") != LUA_TNIL) {
          s.mono = lua_type(L, -1) == LUA_TSTRING && strcmp(lua_tostring(L, -1), "mono") == 0;
          if (!s.mono && lua_toboolean(L, -1)) luaL_error(L, "tft: font_family must be \"mono\" or false");
        }
        lua_pop(L, 1);
        uint8_t align = 0, valign = 0;
        getAlign(L, e, "align", align, ALIGNS, "left, center or right");
        getAlign(L, e, "valign", valign, VALIGNS, "top, center or bottom");
        s.align = static_cast<uint8_t>(align | valign << 4);
        lua_rawgeti(L, e, 4);
        s.ref = popShapeText(L, c, used, i, "text");
        break;
      }
      case TFT_LP_SHAPE_ICON: {
        uint8_t size = 0;
        getNumber(L, e, "size", 12, 64, size);
        s.size = size ? size - 1 : 24;
        lua_rawgeti(L, e, 4);
        s.ref = popIcon(L);
        break;
      }
      default: break;
    }
    if (lua_getfield(L, e, "id") != LUA_TNIL) {
      if (lua_type(L, -1) != LUA_TSTRING || !lua_rawlen(L, -1) || lua_rawlen(L, -1) >= sizeof(TftLpTap::text))
        luaL_error(L, "tft: shapes[%d]: id must be a string of 1..%d characters", i,
                   static_cast<int>(sizeof(TftLpTap::text)) - 1);
      s.id = popShapeText(L, c, used, i, "id");
    } else {
      lua_pop(L, 1);
    }

    // a line may go on through more points; each part counts as a shape
    const int points = (s.kind == TFT_LP_SHAPE_LINE) ? static_cast<int>(lua_rawlen(L, e)) - 1 : 4;
    if (points % 2) luaL_error(L, "tft: shapes[%d]: a line needs pairs of x, y", i);
    for (int k = 4;; k += 2) {
      if (c.n >= most) luaL_error(L, "tft: a canvas holds up to %d shapes", most);
      c.shapes[c.n++] = s;
      if (k >= points) break;
      s.x = s.a; s.y = s.b;
      s.a = shapeNumber(L, e, k + 2, i);
      s.b = shapeNumber(L, e, k + 3, i);
    }
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
}

void readBlock(lua_State* L, int t, TftLpBlock& b) {
  luaL_checkstack(L, 12, "tft");
  checkKeys(L, t, WHAT[b.type], FIELDS[b.type]);
  getText(L, t, "title", b.title, sizeof(b.title));
  getColor(L, t, b.title_color, "title_color");
  static constexpr uint8_t SIZES[] = {12, 14, 16, 22, 28, 48, 0}, TITLE[] = {12, 14, 16, 22, 0},
                           TEXT[] = {12, 14, 16, 22, 28, 0};
  getFont(L, t, "title_font", b.title_font, TITLE, "12, 14, 16 or 22");
  if (b.type == TFT_LP_VALUE) getFont(L, t, "font", b.font, SIZES, "12, 14, 16, 22, 28 or 48");
  else                        getFont(L, t, "font", b.font, TEXT, "12, 14, 16, 22 or 28");
  getFont(L, t, b.type == TFT_LP_LIST ? "label_font" : "sub_font", b.sub_font, TITLE, "12, 14, 16 or 22");
  if (lua_getfield(L, t, "font_family") != LUA_TNIL) {
    b.mono = lua_type(L, -1) == LUA_TSTRING && strcmp(lua_tostring(L, -1), "mono") == 0;
    if (!b.mono && lua_toboolean(L, -1)) luaL_error(L, "tft: font_family must be \"mono\" or false");
  }
  lua_pop(L, 1);
  getBool(L, t, "fit", b.fit);
  getColor(L, t, b.bg, "bg");
  getNumber(L, t, "opacity", 0, 100, b.opacity);
  getNumber(L, t, "radius", 0, 30, b.radius);
  getNumber(L, t, "pad", b.type == TFT_LP_TABLE ? 0 : 4, 30, b.pad);
  // false = none, a colour, true = the usual one
  if (lua_getfield(L, t, "border") == LUA_TBOOLEAN) {
    b.no_border = !lua_toboolean(L, -1);
    b.border_color = 0;
    lua_pop(L, 1);
  } else if (!lua_isnil(L, -1)) {
    b.border_color = popColor(L);
    b.no_border = false;
  } else {
    lua_pop(L, 1);
  }
  // checkKeys() let through only those this type has
  for (const auto& a : {std::pair<const char*, uint8_t*>{"align", &b.align},
                        {"title_align", &b.title_align}, {"value_align", &b.value_align},
                        {"sub_align", &b.sub_align}, {"sub2_align", &b.sub2_align}})
    getAlign(L, t, a.first, *a.second, ALIGNS, "left, center or right");
  getAlign(L, t, "valign", b.valign, VALIGNS, "top, center or bottom");
  if (lua_getfield(L, t, "stale") != LUA_TNIL) {
    const lua_Number s = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
    b.stale_s = (s < 0) ? 0 : (s > 65535) ? 65535 : static_cast<uint16_t>(s);
  }
  lua_pop(L, 1);
  switch (b.type) {
    case TFT_LP_VALUE:    readValue(L, t, b.u.value); break;
    case TFT_LP_LIST:     readList(L, t, b.u.list);   break;
    case TFT_LP_CARD_ROW: readCards(L, t, b.u.cards); break;
    case TFT_LP_CHART:    readChart(L, t, b.u.chart); break;
    case TFT_LP_TEXT:     readText(L, t, b.u.text);   break;
    case TFT_LP_TABLE:    readTable(L, t, b.u.table); break;
    case TFT_LP_CALENDAR: readCalendar(L, t, b.u.cal); break;
    case TFT_LP_CANVAS:   readCanvas(L, t, b); break;
    case TFT_LP_KNOB:
    case TFT_LP_SLIDER:
    case TFT_LP_GAUGE:
    case TFT_LP_BLIND:
    case TFT_LP_COLOR:
    case TFT_LP_BUTTON:   readControl(L, t, b.type, b.u.ctl); break;
    case TFT_LP_ICON:
      getText(L, t, "sub", b.u.value.sub, sizeof(b.u.value.sub));
      getIcon(L, t, b.u.value.icon);
      getAnim(L, t, b.u.value.anim);
      getColor(L, t, b.u.value.color);
      break;
    case TFT_LP_IMAGE:
      // the name of a picture uploaded in the TFT editor; a missing one is not
      // a script bug, the block says so
      getText(L, t, "src", b.u.value.value, sizeof(b.u.value.value));
      getText(L, t, "sub", b.u.value.sub, sizeof(b.u.value.sub));
      break;
    default: break;
  }
}

uint8_t checkPage(lua_State* L, int arg) {
  const lua_Integer p = luaL_checkinteger(L, arg);
  luaL_argcheck(L, p >= 1 && p <= TFT_MAX_PAGES, arg, "page must be 1..12");
  return static_cast<uint8_t>(p);
}

int fail(lua_State* L, const char* err) {
  lua_pushboolean(L, 0);
  lua_pushstring(L, err);
  return 2;
}

bool mine(lua_State* L, uint8_t page) {
  return s_owner[page] == NOBODY || s_owner[page] == caller(L);
}
int notMine(lua_State* L, uint8_t page) {
  char name[32];
  Z2S_luaScriptName(s_owner[page], name, sizeof(name));
  lua_pushboolean(L, 0);
  lua_pushfstring(L, "page %d is used by %s", static_cast<int>(page), name);
  return 2;
}

// Stored: true, or false + a hint when the page can't be seen yet
int stored(lua_State* L, uint8_t page) {
  if (!tftLpPageEnabled(page))
    return fail(L, "page is not set to \"Lua page\" in the TFT editor");
  lua_pushboolean(L, 1);
  return 1;
}

}  // namespace

/*****************************************************************************/

int Z2S_luaTftPage(lua_State* L) {
  const uint8_t page = checkPage(L, 1);
  if (!mine(L, page)) return notMine(L, page);
  if (lua_isnoneornil(L, 2)) {
    tftLpClearPage(page);
    s_owner[page] = NOBODY;
    lua_pushboolean(L, 1);
    return 1;
  }
  luaL_checktype(L, 2, LUA_TTABLE);
  lua_settop(L, 2);
  TftLpPage* p = tftLpScratchPage();
  if (!p) return fail(L, "low memory");
  memset(p, 0, tftLpPageSize());

  checkKeys(L, 2, "a page", "title|title_color|blocks|grid|gap|background|background_color|"
                          "fullscreen|hide_top|hide_bottom");
  getText(L, 2, "title", p->title, sizeof(p->title));
  getColor(L, 2, p->title_color, "title_color");
  getColor(L, 2, p->bg, "background_color");
  getText(L, 2, "background", p->background, sizeof(p->background));
  int grid = TFT_LP_GRID;
  if (lua_getfield(L, 2, "grid") != LUA_TNIL) {
    const lua_Number g = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
    if (g != 4 && g != 8 && g != 12) return luaL_error(L, "tft: grid must be 4, 8 or 12");
    grid = static_cast<int>(g);
  }
  lua_pop(L, 1);
  p->grid = static_cast<uint8_t>(grid);
  getNumber(L, 2, "gap", 0, TFT_LP_GAP_MAX, p->gap);
  bool full = false;
  getBool(L, 2, "fullscreen", full);
  bool top = full, bottom = full;                    // these two say it for one bar
  getBool(L, 2, "hide_top", top);
  getBool(L, 2, "hide_bottom", bottom);
  p->hide = (top ? TFT_LP_HIDE_TOP : 0) | (bottom ? TFT_LP_HIDE_BOTTOM : 0);
  if (lua_getfield(L, 2, "blocks") != LUA_TTABLE)
    return luaL_error(L, "tft: blocks must be a list of tables");
  const lua_Integer n = luaL_len(L, -1);
  if (n < 1 || n > TFT_LP_BLOCKS)
    return luaL_error(L, "tft: a page holds 1..%d blocks", (int)TFT_LP_BLOCKS);

  for (int i = 1; i <= n; ++i) {
    TftLpBlock& b = tftLpBlockAt(*p, static_cast<uint8_t>(i - 1));
    const int t = pushRow(L, i, "blocks");

    if (lua_getfield(L, t, "id") != LUA_TSTRING || !lua_rawlen(L, -1) ||
        lua_rawlen(L, -1) >= sizeof(b.id))
      return luaL_error(L, "tft: blocks[%d]: id must be a string of 1..%d characters", i,
                        (int)sizeof(b.id) - 1);
    memcpy(b.id, lua_tostring(L, -1), lua_rawlen(L, -1));
    lua_pop(L, 1);
    for (int k = 0; k < i - 1; ++k) {
      if (strcmp(tftLpBlockAt(*p, static_cast<uint8_t>(k)).id, b.id) == 0) return luaL_error(L, "tft: id '%s' used twice", b.id);
    }

    lua_getfield(L, t, "type");
    const Name* ty = (lua_type(L, -1) == LUA_TSTRING) ? find(TYPES, lua_tostring(L, -1)) : nullptr;
    if (!ty) return luaL_error(L, "tft: '%s': type must be value, list, cards, chart, text, icon, image, table, calendar, canvas, "
                               "knob, slider, gauge, button, blind or color", b.id);
    b.type = static_cast<uint8_t>(ty->v);
    lua_pop(L, 1);

    if (lua_getfield(L, t, "at") != LUA_TTABLE)
      return luaL_error(L, "tft: '%s': at must be {column, row, width, height}", b.id);
    int at[4];
    for (int k = 0; k < 4; ++k) {
      lua_rawgeti(L, -1, k + 1);
      const lua_Number v = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
      at[k] = (v >= 1 && v <= grid) ? static_cast<int>(v) : 0;
      lua_pop(L, 1);
    }
    lua_pop(L, 1);
    if (!at[0] || !at[1] || !at[2] || !at[3] ||
        at[0] + at[2] > grid + 1 || at[1] + at[3] > grid + 1)
      return luaL_error(L, "tft: '%s': at is outside the %d x %d grid", b.id, grid, grid);
    b.col = static_cast<uint8_t>(at[0] - 1);
    b.row = static_cast<uint8_t>(at[1] - 1);
    b.w   = static_cast<uint8_t>(at[2]);
    b.h   = static_cast<uint8_t>(at[3]);
    for (int k = 0; k < i - 1; ++k) {
      const TftLpBlock& o = tftLpBlockAt(*p, static_cast<uint8_t>(k));
      if (b.col < o.col + o.w && o.col < b.col + b.w && b.row < o.row + o.h && o.row < b.row + b.h)
        return luaL_error(L, "tft: '%s' overlaps another block", b.id);
    }

    if (p->gap) {
      if (tftLpSpan(tftLpPageHeight(p->hide), p->gap - 1, grid, b.row, b.h).len < TFT_LP_BLOCK_MIN_H)
        return luaL_error(L, "tft: '%s' is too low for a gap of %d", b.id, p->gap - 1);
    }

    readBlock(L, t, b);
    lua_pop(L, 1);
  }
  p->n = static_cast<uint8_t>(n);

  if (!tftLpStorePage(page, *p)) return fail(L, "low memory");
  s_owner[page] = caller(L);
  return stored(L, page);
}

int Z2S_luaTftSet(lua_State* L) {
  const uint8_t page = checkPage(L, 1);
  const char* id = luaL_checkstring(L, 2);
  luaL_checktype(L, 3, LUA_TTABLE);
  if (!mine(L, page)) return notMine(L, page);
  lua_settop(L, 3);
  TftLpBlock* b = tftLpScratchBlock();
  if (!b) return fail(L, "low memory");
  if (!tftLpGetBlock(page, id, *b)) return fail(L, "no such block");
  if (lua_getfield(L, 3, "type") != LUA_TNIL || lua_getfield(L, 3, "at") != LUA_TNIL ||
      lua_getfield(L, 3, "id") != LUA_TNIL)
    return luaL_error(L, "tft: id, type and at are set by z2s.tft_page()");
  lua_settop(L, 3);
  readBlock(L, 3, *b);
  if (!tftLpStoreBlock(page, *b)) return fail(L, "display busy");
  return stored(L, page);
}

int Z2S_luaTftShow(lua_State* L) {
  const uint8_t page = checkPage(L, 1);
  if (!tftLpPageEnabled(page)) return stored(L, page);
  tftLpRequestShow(page, lua_toboolean(L, 2) != 0);
  lua_pushboolean(L, 1);
  return 1;
}

int Z2S_luaTftTitle(lua_State* L) {
  const uint8_t page = checkPage(L, 1);
  luaL_checkany(L, 2);
  if (!mine(L, page)) return notMine(L, page);
  lua_settop(L, 3);
  char title[TFT_LP_TITLE_LEN];
  uint32_t color = 0;
  const bool colored = !lua_isnil(L, 3);
  if (colored) color = popColor(L); else lua_pop(L, 1);
  popText(L, "title", title, sizeof(title));
  if (!tftLpSetTitle(page, title, colored ? &color : nullptr)) return fail(L, "no such page");
  return stored(L, page);
}

int Z2S_luaTftTextWidth(lua_State* L) {
  size_t len;
  const char* s = luaL_checklstring(L, 1, &len);
  const lua_Integer size = luaL_optinteger(L, 2, 16);
  luaL_argcheck(L, size == 12 || size == 14 || size == 16 || size == 22 || size == 28 || size == 48,
                2, "size must be 12, 14, 16, 22, 28 or 48");
  const char* family = lua_toboolean(L, 3) ? luaL_checkstring(L, 3) : "";
  luaL_argcheck(L, !family[0] || strcmp(family, "mono") == 0, 3, "\"mono\" or nothing");
  char text[sizeof(TftLpItem::text)];                 // the longest text of a block
  tftLpCopyText(text, sizeof(text), s, len, true);
  lua_pushinteger(L, tftLpTextWidth(text, static_cast<uint8_t>(size), family[0] != '\0'));
  return 1;
}

int Z2S_luaTftSize(lua_State* L) {
  const uint8_t page = checkPage(L, 1);
  const char* id = luaL_optstring(L, 2, nullptr);
  int w, h;
  if (!tftLpSize(page, id, w, h)) return fail(L, "no such block");
  lua_pushinteger(L, w);
  lua_pushinteger(L, h);
  return 2;
}

// One level: absent = as it is, false = back to the setting. A number out of
// range is no bug: it may be computed from a light sensor.
static void readLevel(lua_State* L, const char* name, uint8_t lo, uint8_t& out) {
  const int type = lua_getfield(L, 1, name);
  if (type == LUA_TBOOLEAN && !lua_toboolean(L, -1)) {
    out = TFT_BL_SETTING;
  } else if (type == LUA_TNUMBER) {
    const float v = static_cast<float>(lua_tonumber(L, -1));
    if (std::isnan(v)) luaL_error(L, "tft_brightness: %s is not a number", name);
    out = v <= lo ? lo : v >= 100 ? 100 : static_cast<uint8_t>(lroundf(v));
  } else if (type != LUA_TNIL) {
    luaL_error(L, "tft_brightness: %s must be a number or false", name);
  }
  lua_pop(L, 1);
}

static void resetBrightness() {
  tftSetBrightness({TFT_BL_SETTING, TFT_BL_SETTING, TFT_BL_SETTING});
  s_bright_owner = NOBODY;
}

int Z2S_luaTftBrightness(lua_State* L) {
  if (lua_isnoneornil(L, 1)) {
    resetBrightness();
  } else {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {          // a typing error would go unnoticed
      lua_pop(L, 1);
      const char* k = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?";
      if (strcmp(k, "active") && strcmp(k, "dimmed") && strcmp(k, "clock"))
        return luaL_error(L, "tft_brightness: unknown field \"%s\" (active, dimmed, clock)", k);
    }
    TftBrightness b = tftGetBrightness();
    readLevel(L, "active", 10, b.active);
    readLevel(L, "dimmed", 0, b.dimmed);
    readLevel(L, "clock", 0, b.clock);
    tftSetBrightness(b);
    s_bright_owner = caller(L);
  }
  lua_pushboolean(L, 1);
  return 1;
}

// z2s.on_tap() and its relatives: [page,] fn | nil
static int setTouchHandler(lua_State* L, TftLpTouch kind) {
  int page = 0;                                     // 0 = every page
  int fn = 1;
  if (lua_type(L, 1) == LUA_TNUMBER) { page = checkPage(L, 1); fn = 2; }
  if (!lua_isnoneornil(L, fn)) luaL_checktype(L, fn, LUA_TFUNCTION);
  lua_settop(L, fn);

  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_touch_key[kind]) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_touch_key[kind]);
  }
  lua_pushvalue(L, fn);
  lua_rawseti(L, -2, touchKey(caller(L), page));

  constexpr uint16_t ALL_PAGES = (1U << (TFT_MAX_PAGES + 1)) - 2U;   // bits 1..12
  uint16_t mask = 0;
  lua_pushnil(L);
  while (lua_next(L, -2) != 0) {
    lua_pop(L, 1);
    const int p = static_cast<int>(lua_tointeger(L, -1)) & 15;
    mask |= p ? (1U << p) : ALL_PAGES;
  }
  tftLpSetTouchMask(kind, mask);
  lua_pushboolean(L, 1);
  return 1;
}

int Z2S_luaOnTap(lua_State* L)       { return setTouchHandler(L, TFT_LP_TAP); }
int Z2S_luaOnDoubleTap(lua_State* L) { return setTouchHandler(L, TFT_LP_DOUBLE); }
int Z2S_luaOnSwipe(lua_State* L)     { return setTouchHandler(L, TFT_LP_SWIPE); }

// z2s.on_set([page, [id,]] fn | nil): a control was turned or tapped
int Z2S_luaOnSet(lua_State* L) {
  int page = 0;                                     // 0 = every page
  int fn = 1;
  if (lua_type(L, 1) == LUA_TNUMBER) { page = checkPage(L, 1); fn = 2; }
  const bool one = page && lua_type(L, 2) == LUA_TSTRING;
  if (one) fn = 3;
  if (!lua_isnoneornil(L, fn)) luaL_checktype(L, fn, LUA_TFUNCTION);
  lua_settop(L, fn);
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_touch_key[TFT_LP_SET]) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_touch_key[TFT_LP_SET]);
  }
  const int key = touchKey(caller(L), page);
  if (one) lua_pushfstring(L, "%d:%s", key, lua_tostring(L, 2));
  else     lua_pushinteger(L, key);
  lua_pushvalue(L, fn);
  lua_rawset(L, -3);

  uint16_t mask = 0;
  lua_pushnil(L);
  while (lua_next(L, -2) != 0) {
    lua_pop(L, 1);
    const int p = (lua_type(L, -1) == LUA_TSTRING ? atoi(lua_tostring(L, -1))
                                                  : static_cast<int>(lua_tointeger(L, -1))) & 15;
    mask |= p ? (1U << p) : (1U << (TFT_MAX_PAGES + 1)) - 2U;
  }
  tftLpSetTouchMask(TFT_LP_SET, mask);
  lua_pushboolean(L, 1);
  return 1;
}

// fn(value, id, page)
static bool setDispatch(lua_State* L, const TftLpTap& t) {
  const int top = lua_gettop(L);
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_touch_key[TFT_LP_SET]) != LUA_TTABLE) { lua_settop(L, top); return false; }
  const int tab = top + 1;
  const uint8_t owner = ownerOf(t.page);
  lua_pushfstring(L, "%d:%s", touchKey(owner, t.page), t.id);
  bool found = lua_rawget(L, tab) == LUA_TFUNCTION;
  if (!found) found = lua_rawgeti(L, tab, touchKey(owner, t.page)) == LUA_TFUNCTION;
  if (!found) found = lua_rawgeti(L, tab, touchKey(owner, 0)) == LUA_TFUNCTION;
  if (found) {
    switch (t.value_kind) {
      case TFT_LP_V_WHOLE: lua_pushinteger(L, lroundf(t.value)); break;
      case TFT_LP_V_BOOL:  lua_pushboolean(L, t.value != 0); break;
      case TFT_LP_V_TEXT:  lua_pushstring(L, t.text); break;
      default:             lua_pushnumber(L, static_cast<lua_Number>(t.value)); break;
    }
    lua_pushstring(L, t.id);
    lua_pushinteger(L, t.page);
    lua_call(L, 3, 0);
  }
  lua_settop(L, top);
  return found;
}

bool Z2S_luaTftTapDispatch(lua_State* L, uint8_t slot) {
  TftLpTap t;
  if (!tftLpTakeTap(slot, t)) return false;
  if (t.page > TFT_MAX_PAGES) return false;
  if (t.kind == TFT_LP_SET) return setDispatch(L, t);
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_touch_key[t.kind]) != LUA_TTABLE) { lua_pop(L, 1); return false; }
  const uint8_t owner = ownerOf(t.page);
  if (lua_rawgeti(L, -1, touchKey(owner, t.page)) != LUA_TFUNCTION) {
    lua_pop(L, 1);
    if (lua_rawgeti(L, -1, touchKey(owner, 0)) != LUA_TFUNCTION) { lua_pop(L, 2); return false; }
  }
  lua_pushinteger(L, t.page);
  if (t.kind == TFT_LP_SWIPE) {
    static constexpr const char* DIRS[] = {"left", "right", "up", "down"};
    lua_pushstring(L, DIRS[t.dir & 3]);
    if (t.id[0]) lua_pushstring(L, t.id); else lua_pushnil(L);
    lua_call(L, 3, 0);
    lua_pop(L, 1);
    return true;
  }
  lua_pushstring(L, t.id);
  if (t.has_xy && t.text[0]) lua_pushstring(L, t.text);
  else if (t.item) lua_pushinteger(L, t.item);
  else lua_pushnil(L);
  if (t.kind == TFT_LP_TAP) lua_pushboolean(L, t.hold);
  // last: the column of a table, the date of a calendar, x and y in a canvas
  if (t.has_xy) {
    lua_pushinteger(L, t.x);
    lua_pushinteger(L, t.y);
  } else if (t.date.month) {
    char d[24];
    snprintf(d, sizeof(d), "%04u-%02u-%02u", static_cast<unsigned>(t.date.year),
             static_cast<unsigned>(t.date.month), static_cast<unsigned>(t.date.day));
    lua_pushstring(L, d);
  } else if (t.col) {
    lua_pushinteger(L, t.col);
  } else {
    lua_pushnil(L);
  }
  lua_call(L, (t.kind == TFT_LP_TAP ? 5 : 4) + (t.has_xy ? 1 : 0), 0);
  lua_pop(L, 1);
  return true;
}

void Z2S_luaTftAddOwned(lua_State* L, uint8_t owner) {
  static constexpr luaL_Reg FUNCS[] = {
    {"tft_page", Z2S_luaTftPage}, {"tft_set", Z2S_luaTftSet}, {"tft_title", Z2S_luaTftTitle},
    {"tft_brightness", Z2S_luaTftBrightness},
    {"on_tap", Z2S_luaOnTap},     {"on_double_tap", Z2S_luaOnDoubleTap},
    {"on_swipe", Z2S_luaOnSwipe}, {"on_set", Z2S_luaOnSet}, {nullptr, nullptr}
  };
  lua_pushinteger(L, owner);
  luaL_setfuncs(L, FUNCS, 1);
}

void Z2S_luaTftForgetOwner(uint8_t owner) {
  if (s_bright_owner == owner) resetBrightness();
  for (uint8_t p = 1; p <= TFT_MAX_PAGES; ++p) {
    if (s_owner[p] != owner) continue;
    tftLpClearPage(p);
    s_owner[p] = NOBODY;
  }
}

void Z2S_luaTftVmClosed() {
  tftLpClearTouchMasks();
  resetBrightness();
}
void Z2S_luaTftClearPages() {
  tftLpClearAll();
  memset(s_owner, NOBODY, sizeof(s_owner));
}

#endif  // USE_TFT_DISPLAY
#endif  // Z2S_ENABLE_LUA
