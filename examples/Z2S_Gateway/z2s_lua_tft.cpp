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
bool Z2S_luaTftTapDispatch(lua_State*, uint8_t) { return false; }
void Z2S_luaTftVmClosed() {}
void Z2S_luaTftClearPages() {}

#else

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "src/tft/tft_pages.h"

/*****************************************************************************/
// Reading fields. A wrong type or an unknown name is a script bug and raises
// an error that names the field; nothing is stored then. Everything goes into
// the store's work buffers first (no allocation to leak on an error).
/*****************************************************************************/

namespace {

char s_tap_key;    // registry key: table page -> handler, 0 = every page

struct Name { const char* name; uint32_t v; };

constexpr Name TYPES[] = {
  {"value", TFT_LP_VALUE}, {"list", TFT_LP_LIST}, {"cards", TFT_LP_CARD_ROW},
  {"chart", TFT_LP_CHART}, {"text", TFT_LP_TEXT}, {"icon", TFT_LP_ICON},
  {"image", TFT_LP_IMAGE},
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
#define Z2S_TFT_COMMON "id|type|at|title|title_color|title_font|stale|"
  Z2S_TFT_COMMON "value|change|sub|sub2|icon|anim|color|font|align|title_align|value_align|sub_align|sub2_align|valign",
  Z2S_TFT_COMMON "rows|font|title_align|valign",
  Z2S_TFT_COMMON "cards|font|align|title_align",
  Z2S_TFT_COMMON "series|x|icons|mark|note",
  Z2S_TFT_COMMON "items|font|gap|align|title_align|valign",
  Z2S_TFT_COMMON "sub|icon|anim|color|align|title_align|sub_align|valign",
  Z2S_TFT_COMMON "src|sub|align|title_align|sub_align|valign",
#undef Z2S_TFT_COMMON
};
constexpr const char* WHAT[TFT_LP_TYPE_COUNT] = {
  "", "a value block", "a list block", "a cards block", "a chart block",
  "a text block", "an icon block", "an image block",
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
      getText(L, e, "text", it.text, sizeof(it.text));
      getText(L, e, "time", it.time, sizeof(it.time));
      getColor(L, e, it.color);
      getColor(L, e, it.time_color, "time_color");
      lua_pop(L, 1);
    } else {
      popText(L, "items[]", it.text, sizeof(it.text));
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

// Reads the fields present in table t into b (b.type is set)
void readBlock(lua_State* L, int t, TftLpBlock& b) {
  luaL_checkstack(L, 12, "tft");
  checkKeys(L, t, WHAT[b.type], FIELDS[b.type]);
  getText(L, t, "title", b.title, sizeof(b.title));
  getColor(L, t, b.title_color, "title_color");
  static constexpr uint8_t SIZES[] = {14, 16, 22, 28, 48, 0}, TITLE[] = {14, 16, 22, 0},
                           TEXT[] = {14, 16, 22, 28, 0};
  getFont(L, t, "title_font", b.title_font, TITLE, "14, 16 or 22");
  if (b.type == TFT_LP_VALUE) getFont(L, t, "font", b.font, SIZES, "14, 16, 22, 28 or 48");
  else                        getFont(L, t, "font", b.font, TEXT, "14, 16, 22 or 28");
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
  if (lua_isnoneornil(L, 2)) {
    tftLpClearPage(page);
    lua_pushboolean(L, 1);
    return 1;
  }
  luaL_checktype(L, 2, LUA_TTABLE);
  lua_settop(L, 2);
  TftLpPage* p = tftLpScratchPage();
  if (!p) return fail(L, "low memory");
  memset(p, 0, sizeof(*p));

  checkKeys(L, 2, "a page", "title|title_color|blocks");
  getText(L, 2, "title", p->title, sizeof(p->title));
  getColor(L, 2, p->title_color, "title_color");
  if (lua_getfield(L, 2, "blocks") != LUA_TTABLE)
    return luaL_error(L, "tft: blocks must be a list of tables");
  const lua_Integer n = luaL_len(L, -1);
  if (n < 1 || n > TFT_LP_BLOCKS)
    return luaL_error(L, "tft: a page holds 1..%d blocks", (int)TFT_LP_BLOCKS);

  uint16_t used = 0;                                // grid cells taken
  for (int i = 1; i <= n; ++i) {
    TftLpBlock& b = p->b[i - 1];
    const int t = pushRow(L, i, "blocks");

    if (lua_getfield(L, t, "id") != LUA_TSTRING || !lua_rawlen(L, -1) ||
        lua_rawlen(L, -1) >= sizeof(b.id))
      return luaL_error(L, "tft: blocks[%d]: id must be a string of 1..%d characters", i,
                        (int)sizeof(b.id) - 1);
    memcpy(b.id, lua_tostring(L, -1), lua_rawlen(L, -1));
    lua_pop(L, 1);
    for (int k = 0; k < i - 1; ++k) {
      if (strcmp(p->b[k].id, b.id) == 0) return luaL_error(L, "tft: id '%s' used twice", b.id);
    }

    lua_getfield(L, t, "type");
    const Name* ty = (lua_type(L, -1) == LUA_TSTRING) ? find(TYPES, lua_tostring(L, -1)) : nullptr;
    if (!ty) return luaL_error(L, "tft: '%s': type must be value, list, cards, chart, text, icon or image", b.id);
    b.type = static_cast<uint8_t>(ty->v);
    lua_pop(L, 1);

    if (lua_getfield(L, t, "at") != LUA_TTABLE)
      return luaL_error(L, "tft: '%s': at must be {column, row, width, height}", b.id);
    int at[4];
    for (int k = 0; k < 4; ++k) {
      lua_rawgeti(L, -1, k + 1);
      const lua_Number v = (lua_type(L, -1) == LUA_TNUMBER) ? lua_tonumber(L, -1) : 0;
      at[k] = (v >= 1 && v <= TFT_LP_GRID) ? static_cast<int>(v) : 0;
      lua_pop(L, 1);
    }
    lua_pop(L, 1);
    if (!at[0] || !at[1] || !at[2] || !at[3] ||
        at[0] + at[2] > TFT_LP_GRID + 1 || at[1] + at[3] > TFT_LP_GRID + 1)
      return luaL_error(L, "tft: '%s': at is outside the 4 x 4 grid", b.id);
    b.col = static_cast<uint8_t>(at[0] - 1);
    b.row = static_cast<uint8_t>(at[1] - 1);
    b.w   = static_cast<uint8_t>(at[2]);
    b.h   = static_cast<uint8_t>(at[3]);
    for (int r = b.row; r < b.row + b.h; ++r) {
      for (int c = b.col; c < b.col + b.w; ++c) {
        const uint16_t bit = static_cast<uint16_t>(1U << (r * TFT_LP_GRID + c));
        if (used & bit) return luaL_error(L, "tft: '%s' overlaps another block", b.id);
        used |= bit;
      }
    }

    readBlock(L, t, b);
    lua_pop(L, 1);
  }
  p->n = static_cast<uint8_t>(n);

  if (!tftLpStorePage(page, *p)) return fail(L, "low memory");
  return stored(L, page);
}

int Z2S_luaTftSet(lua_State* L) {
  const uint8_t page = checkPage(L, 1);
  const char* id = luaL_checkstring(L, 2);
  luaL_checktype(L, 3, LUA_TTABLE);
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

int Z2S_luaOnTap(lua_State* L) {
  int page = 0;                                     // 0 = every page
  int fn = 1;
  if (lua_type(L, 1) == LUA_TNUMBER) { page = checkPage(L, 1); fn = 2; }
  if (!lua_isnoneornil(L, fn)) luaL_checktype(L, fn, LUA_TFUNCTION);
  lua_settop(L, fn);

  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_tap_key) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_tap_key);
  }
  lua_pushvalue(L, fn);
  lua_rawseti(L, -2, page);

  constexpr uint16_t ALL_PAGES = (1U << (TFT_MAX_PAGES + 1)) - 2U;   // bits 1..12
  uint16_t mask = 0;
  for (int p = 0; p <= TFT_MAX_PAGES; ++p) {
    if (lua_rawgeti(L, -1, p) == LUA_TFUNCTION) mask |= p ? (1U << p) : ALL_PAGES;
    lua_pop(L, 1);
  }
  tftLpSetTapMask(mask);
  lua_pushboolean(L, 1);
  return 1;
}

bool Z2S_luaTftTapDispatch(lua_State* L, uint8_t slot) {
  TftLpTap t;
  if (!tftLpTakeTap(slot, t)) return false;
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_tap_key) != LUA_TTABLE) { lua_pop(L, 1); return false; }
  if (lua_rawgeti(L, -1, t.page) != LUA_TFUNCTION) {
    lua_pop(L, 1);
    if (lua_rawgeti(L, -1, 0) != LUA_TFUNCTION) { lua_pop(L, 2); return false; }
  }
  lua_pushinteger(L, t.page);
  lua_pushstring(L, t.id);
  if (t.item) lua_pushinteger(L, t.item); else lua_pushnil(L);
  lua_pushboolean(L, t.hold);
  lua_call(L, 4, 0);
  lua_pop(L, 1);
  return true;
}

void Z2S_luaTftVmClosed()   { tftLpSetTapMask(0); }
void Z2S_luaTftClearPages() { tftLpClearAll(); }

#endif  // USE_TFT_DISPLAY
#endif  // Z2S_ENABLE_LUA
