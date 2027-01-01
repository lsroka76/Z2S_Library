// ============================================================================
// Z2S TFT - store of the Lua-filled pages (Lua worker task -> UI task), tap
// events (UI task -> Lua worker task), text clean-up, icon names. No LVGL.
//
// Also builds on the host simulator (TFT_HOST_SIM).
// ============================================================================

#include "tft_pages.h"

#if defined(USE_TFT_DISPLAY)

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include "tft_driver.h"
#include "tft_icons.h"
#include "tft_lua.h"

#if defined(TFT_HOST_SIM)
  bool tftSimPostTapEvent(uint8_t slot);          // sim_main.cpp
  #define LP_LOCK()     true
  #define LP_UNLOCK()   do {} while (0)
  #define LP_ALLOC(n)   calloc(1, (n))
  #define LP_FREE(p)    free(p)
#else
  #include <Arduino.h>
  #include <esp_heap_caps.h>
  #include <freertos/FreeRTOS.h>
  #include <freertos/semphr.h>
  #include <Z2S_Lua_Config.h>
  #if Z2S_ENABLE_LUA
    #include <Z2S_custom_actions_events.h>
    #include <Z2S_control/Z2S_local_action_handlers.h>
    #include "../../z2s_lua_engine.h"
  #endif

  // A mutex, not a spinlock: a page is ~30 KB of PSRAM, too long to copy with
  // interrupts off. Created on first use by either task.
  static SemaphoreHandle_t lpMutex() {
    static StaticSemaphore_t buf;
    static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
    return m;
  }
  #define LP_LOCK()     (xSemaphoreTake(lpMutex(), pdMS_TO_TICKS(100)) == pdTRUE)
  #define LP_UNLOCK()   xSemaphoreGive(lpMutex())
  #define LP_ALLOC(n)   heap_caps_calloc(1, (n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  #define LP_FREE(p)    heap_caps_free(p)
#endif

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------
static TftLpPage*            s_pages[TFT_MAX_PAGES] = {};   // under the lock
static uint32_t              s_rev = 0;                     // under the lock
static std::atomic<uint32_t> s_changes{0};
static TftLpPage*            s_scratch_page  = nullptr;     // Lua task only
static TftLpBlock*           s_scratch_block = nullptr;

static inline bool pageOk(uint8_t page) { return page >= 1 && page <= TFT_MAX_PAGES; }
static inline void changed() { s_changes.fetch_add(1, std::memory_order_release); }

// S3 with 2 MB of PSRAM: small tables, so a page takes half the memory
static bool smallTables() {
#if defined(TFT_HOST_SIM)
  static const bool small = getenv("SIM_SMALL_PSRAM") != nullptr;
#else
  static const bool small = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) < 4U * 1024U * 1024U;
#endif
  return small;
}

size_t tftLpBlockSize() {
  constexpr size_t SMALL = offsetof(TftLpBlock, u) + offsetof(TftLpTable, cells) +
                           TFT_LP_TCELLS_SMALL * sizeof(TftLpCell);
  constexpr size_t ALIGNED = (SMALL + alignof(TftLpBlock) - 1) / alignof(TftLpBlock) * alignof(TftLpBlock);
  constexpr size_t BODY = ALIGNED - offsetof(TftLpBlock, u);
  static_assert(sizeof(TftLpChart) <= BODY && sizeof(TftLpText) <= BODY && sizeof(TftLpList) <= BODY &&
                sizeof(TftLpCards) <= BODY && sizeof(TftLpCalendar) <= BODY && sizeof(TftLpCtl) <= BODY &&
                sizeof(TftLpValue) <= BODY, "only a table or a canvas may be cut");
  static_assert(offsetof(TftLpCanvas, shapes) + TFT_LP_SHAPES_SMALL * sizeof(TftLpShape) <= BODY &&
                sizeof(TftLpCanvas) <= sizeof(TftLpTable), "a canvas makes no page bigger");
  static_assert(sizeof(TftLpPage) % alignof(TftLpBlock) == 0, "blocks follow the page");
  return smallTables() ? ALIGNED : sizeof(TftLpBlock);
}

TftLpTableMax tftLpTableMax() {
  if (smallTables()) return {TFT_LP_TCOLS_SMALL, TFT_LP_TROWS_SMALL, TFT_LP_TCELLS_SMALL};
  return {TFT_LP_TCOLS, TFT_LP_TROWS, TFT_LP_TCELLS};
}

uint8_t tftLpShapesMax() { return smallTables() ? TFT_LP_SHAPES_SMALL : TFT_LP_SHAPES; }

TftLpPage* tftLpScratchPage() {
  if (!s_scratch_page) {
    s_scratch_page = static_cast<TftLpPage*>(LP_ALLOC(tftLpPageSize()));
  }
  return s_scratch_page;
}

TftLpBlock* tftLpScratchBlock() {
  if (!s_scratch_block) {
    s_scratch_block = static_cast<TftLpBlock*>(LP_ALLOC(sizeof(TftLpBlock)));
  }
  return s_scratch_block;
}

bool tftLpStorePage(uint8_t page, const TftLpPage& p) {
  if (!pageOk(page)) return false;
  TftLpPage* fresh = nullptr;
  if (!s_pages[page - 1]) {          // only this task sets the pointers
    fresh = static_cast<TftLpPage*>(LP_ALLOC(tftLpPageSize()));
    if (!fresh) return false;
  }
  if (!LP_LOCK()) { if (fresh) LP_FREE(fresh); return false; }
  if (fresh) s_pages[page - 1] = fresh;
  TftLpPage& d = *s_pages[page - 1];
  const uint8_t n = (p.n > TFT_LP_BLOCKS) ? TFT_LP_BLOCKS : p.n;
  memcpy(d.title, p.title, sizeof(d.title));
  d.title_color = p.title_color;
  d.bg = p.bg;
  memcpy(d.background, p.background, sizeof(d.background));
  d.grid = p.grid;
  d.gap = p.gap;
  d.hide = p.hide;
  memcpy(&tftLpBlockAt(d, 0), &tftLpBlockAt(p, 0), tftLpBlockSize() * n);
  d.n = n;
  const uint32_t now = tftLuaUptimeS();
  for (uint8_t i = 0; i < n; ++i) {
    tftLpBlockAt(d, i).rev = ++s_rev;
    tftLpBlockAt(d, i).updated_s = now;
  }
  d.layout_rev = ++s_rev;
  LP_UNLOCK();
  changed();
  return true;
}

static TftLpBlock* findBlock(uint8_t page, const char* id) {
  if (!pageOk(page) || !s_pages[page - 1] || !s_pages[page - 1]->layout_rev) return nullptr;
  TftLpPage& p = *s_pages[page - 1];
  for (uint8_t i = 0; i < p.n; ++i) {
    if (strcmp(tftLpBlockAt(p, i).id, id) == 0) return &tftLpBlockAt(p, i);
  }
  return nullptr;
}

bool tftLpGetBlock(uint8_t page, const char* id, TftLpBlock& out) {
  if (!LP_LOCK()) return false;
  const TftLpBlock* b = findBlock(page, id);
  if (b) memcpy(&out, b, tftLpBlockSize());
  LP_UNLOCK();
  return b != nullptr;
}

bool tftLpStoreBlock(uint8_t page, const TftLpBlock& in) {
  if (!LP_LOCK()) return false;
  TftLpBlock* b = findBlock(page, in.id);
  if (b) {
    // the user may have turned the control since the script read the block
    const float value = b->u.ctl.value;
    const bool  has   = b->u.ctl.has_value;
    memcpy(b, &in, tftLpBlockSize());
    if (in.type >= TFT_LP_KNOB && !in.u.ctl.value_new) {
      b->u.ctl.value     = value;
      b->u.ctl.has_value = has;
    }
    if (in.type >= TFT_LP_KNOB) b->u.ctl.value_new = false;
    b->rev = ++s_rev;
    b->updated_s = tftLuaUptimeS();
  }
  LP_UNLOCK();
  if (b) changed();
  return b != nullptr;
}

void tftLpUserValue(uint8_t page, const char* id, float value) {
  if (!LP_LOCK()) return;
  TftLpBlock* b = findBlock(page, id);
  if (b && b->type >= TFT_LP_KNOB) {
    b->u.ctl.value = value;
    b->u.ctl.has_value = true;
  }
  LP_UNLOCK();
}

bool tftLpSetTitle(uint8_t page, const char* title, const uint32_t* color) {
  if (!pageOk(page) || !LP_LOCK()) return false;
  TftLpPage* p = s_pages[page - 1];
  const bool ok = p && p->layout_rev;
  if (ok) {
    strncpy(p->title, title, sizeof(p->title) - 1);
    p->title[sizeof(p->title) - 1] = '\0';
    if (color) p->title_color = *color;
  }
  LP_UNLOCK();
  if (ok) changed();
  return ok;
}

TftLpLook tftLpPageLook(uint8_t page) {
  TftLpLook l = {};
  if (pageOk(page) && LP_LOCK()) {
    const TftLpPage* p = s_pages[page - 1];
    if (p && p->layout_rev) {
      l.bg = p->bg;
      l.grid = p->grid;
      l.gap = p->gap ? p->gap - 1 : TFT_LP_GAP;
      l.hide = p->hide;
      memcpy(l.background, p->background, sizeof(l.background));
    }
    LP_UNLOCK();
  }
  if (!l.grid) { l.grid = TFT_LP_GRID; l.gap = TFT_LP_GAP; }
  return l;
}

bool tftLpSize(uint8_t page, const char* id, int& w, int& h) {
  const TftLpLook l = tftLpPageLook(page);
  w = TFT_LP_PAGE_W;
  h = tftLpPageHeight(l.hide);
  if (!id) return true;
  if (!LP_LOCK()) return false;
  const TftLpBlock* b = findBlock(page, id);
  if (b) {
    w = tftLpSpan(w, l.gap, l.grid, b->col, b->w).len;
    h = tftLpSpan(h, l.gap, l.grid, b->row, b->h).len;
  }
  LP_UNLOCK();
  return b != nullptr;
}

void tftLpClearPage(uint8_t page) {
  if (!pageOk(page) || !s_pages[page - 1] || !LP_LOCK()) return;
  s_pages[page - 1]->layout_rev = 0;
  s_pages[page - 1]->n = 0;
  LP_UNLOCK();
  changed();
}

void tftLpClearAll() {
  tftLpClearTouchMasks();
  for (uint8_t p = 1; p <= TFT_MAX_PAGES; ++p) tftLpClearPage(p);
}

bool tftLpPageEnabled(uint8_t page) {
  if (!pageOk(page)) return false;
  return tftConfigPageTemplate(page - 1) == TFT_TPL_LUA;
}

uint32_t tftLpChangeCount() { return s_changes.load(std::memory_order_acquire); }

uint32_t tftLpLayoutRev(uint8_t page) {
  if (!pageOk(page) || !LP_LOCK()) return 0;
  const uint32_t r = s_pages[page - 1] ? s_pages[page - 1]->layout_rev : 0;
  LP_UNLOCK();
  return r;
}

bool tftLpPageInfo(uint8_t page, char* title, size_t cap, uint8_t& n, uint32_t* title_color) {
  n = 0;
  if (title_color) *title_color = 0;
  if (cap) title[0] = '\0';
  if (!pageOk(page) || !LP_LOCK()) return false;
  const TftLpPage* p = s_pages[page - 1];
  const bool ok = p && p->layout_rev;
  if (ok) {
    strncpy(title, p->title, cap - 1);
    title[cap - 1] = '\0';
    n = p->n;
    if (title_color) *title_color = p->title_color;
  }
  LP_UNLOCK();
  return ok;
}

uint32_t tftLpBlockRev(uint8_t page, uint8_t index, uint32_t* age_s, uint16_t* stale_s) {
  if (!pageOk(page) || !LP_LOCK()) return 0;
  uint32_t r = 0;
  const TftLpPage* p = s_pages[page - 1];
  if (p && p->layout_rev && index < p->n) {
    const TftLpBlock& b = tftLpBlockAt(*p, index);
    r = b.rev;
    if (age_s)   *age_s   = tftLuaUptimeS() - b.updated_s;
    if (stale_s) *stale_s = b.stale_s;
  }
  LP_UNLOCK();
  return r;
}

bool tftLpCopyBlock(uint8_t page, uint8_t index, TftLpBlock& out) {
  if (!pageOk(page) || !LP_LOCK()) return false;
  const TftLpPage* p = s_pages[page - 1];
  const bool ok = p && p->layout_rev && index < p->n;
  if (ok) memcpy(&out, &tftLpBlockAt(*p, index), tftLpBlockSize());
  LP_UNLOCK();
  return ok;
}

// ---------------------------------------------------------------------------
// z2s.tft_show()
// ---------------------------------------------------------------------------
static constexpr uint32_t SHOW_TTL_S = 10;   // not opened by then (asleep): dropped
static std::atomic<uint8_t>  s_show_page{0};
static std::atomic<uint32_t> s_show_at{0};

void tftLpRequestShow(uint8_t page, bool wake) {
  s_show_at.store(tftLuaUptimeS(), std::memory_order_relaxed);
  s_show_page.store(page, std::memory_order_release);
  if (wake) tftRequestWake();                // honours "wake on alert"
}

uint8_t tftLpTakeShow() {
  if (!s_show_page.load(std::memory_order_acquire)) return 0;
  const uint8_t p = s_show_page.exchange(0, std::memory_order_acq_rel);
  return (tftLuaUptimeS() - s_show_at.load(std::memory_order_relaxed) <= SHOW_TTL_S) ? p : 0;
}

// ---------------------------------------------------------------------------
// Taps: the event carries only a slot number, the details wait here
// ---------------------------------------------------------------------------
static constexpr uint8_t TAP_SLOTS = 8;
static TftLpTap             s_taps[TAP_SLOTS] = {};         // under the lock
static bool                 s_tap_used[TAP_SLOTS] = {};
static uint8_t              s_tap_next = 0;
static std::atomic<uint16_t> s_touch_mask[TFT_LP_TOUCH_COUNT] = {};
static_assert(TFT_MAX_PAGES < 16, "the tap mask has 16 bits, bit n = page n");

void tftLpSetTouchMask(uint8_t kind, uint16_t mask) {
  s_touch_mask[kind].store(mask, std::memory_order_release);
}
void tftLpClearTouchMasks() {
  for (uint8_t k = 0; k < TFT_LP_TOUCH_COUNT; ++k) tftLpSetTouchMask(k, 0);
}
uint16_t tftLpTouchMask(uint8_t kind) { return s_touch_mask[kind].load(std::memory_order_acquire); }

bool tftLpPostTap(const TftLpTap& t) {
  if (!pageOk(t.page) || t.kind >= TFT_LP_TOUCH_COUNT ||
      !(tftLpTouchMask(t.kind) & (1U << t.page))) return false;
  if (!LP_LOCK()) return false;
  const uint8_t slot = s_tap_next;
  s_tap_next = static_cast<uint8_t>((s_tap_next + 1U) % TAP_SLOTS);
  s_taps[slot] = t;
  s_tap_used[slot] = true;
  LP_UNLOCK();
#if defined(TFT_HOST_SIM)
  return tftSimPostTapEvent(slot);
#elif Z2S_ENABLE_LUA
  Z2S_LuaEvent ev{};
  ev.channel    = GATEWAY_EVENTS_CHANNEL_NUMBER;
  ev.watch_slot = slot;
  ev.event_id   = Z2S_SUPLA_EVENT_ON_TFT_TAP;
  return Z2S_LuaEngine::instance().enqueueEvent(ev);
#else
  return false;
#endif
}

bool tftLpTakeTap(uint8_t slot, TftLpTap& out) {
  if (slot >= TAP_SLOTS || !LP_LOCK()) return false;
  const bool ok = s_tap_used[slot];
  if (ok) { out = s_taps[slot]; s_tap_used[slot] = false; }
  LP_UNLOCK();
  return ok;
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------
void tftLpCopyText(char* dst, size_t cap, const char* src, size_t len, bool keep_lf) {
  size_t o = 0;
  size_t i = 0;
  while (i < len) {
    const unsigned char c = static_cast<unsigned char>(src[i]);
    size_t n = (c < 0x80) ? 1 : (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 0;
    if (n == 0 || i + n > len) { ++i; continue; }      // stray or cut byte
    for (size_t k = 1; k < n; ++k) {
      if ((static_cast<unsigned char>(src[i + k]) & 0xC0) != 0x80) { n = 0; break; }
    }
    if (n == 0) { ++i; continue; }

    char one[2] = {static_cast<char>(c), '\0'};
    const char* rep = nullptr;
    if (n == 1) {
      if ((c < 0x20 && !(keep_lf && c == '\n')) || c == 0x7F) { one[0] = ' '; rep = one; }
    } else if (n == 3 && c == 0xE2) {
      const uint32_t cp = 0x2000U |
          ((static_cast<uint32_t>(src[i + 1]) & 0x3FU) << 6) |
           (static_cast<uint32_t>(src[i + 2]) & 0x3FU);
      if (cp >= 0x2000 && cp <= 0x200A)      rep = " ";
      else if (cp >= 0x200B && cp <= 0x200F) rep = "";
      else if (cp == 0x2014 || cp == 0x2015) rep = "\xE2\x80\x93";   // en dash
      else if (cp == 0x2010 || cp == 0x2011 || cp == 0x2212) rep = "-";
      else if (cp >= 0x2018 && cp <= 0x201B) rep = "'";
      else if (cp >= 0x201C && cp <= 0x201F) rep = "\"";
      else if (cp == 0x2026)                 rep = "...";
      else if (cp == 0x2028 || cp == 0x2029 || cp == 0x202F) rep = " ";
    }
    const char*  from = rep ? rep : src + i;
    const size_t add  = rep ? strlen(rep) : n;
    if (o + add > cap - 1) break;
    memcpy(dst + o, from, add);
    o += add;
    i += n;
  }
  while (!keep_lf && o > 0 && dst[o - 1] == ' ') --o;
  dst[o] = '\0';
}

// ---------------------------------------------------------------------------
// Icons
// ---------------------------------------------------------------------------
uint16_t tftIconByName(const char* name) {
  if (!name || !name[0]) return 0;
  if (strncmp(name, "wind:", 5) == 0) {
    // "wind:<degrees the wind comes from>": the arrow points downwind
    char* end = nullptr;
    const long deg = strtol(name + 5, &end, 10);
    if (end == name + 5) return 0;
    const int d = static_cast<int>(((deg % 360) + 360) % 360);
    return static_cast<uint16_t>(TFT_ICON_ARROW_N + ((d + 180 + 22) % 360) / 45);
  }
  for (uint16_t i = 0; i < TFT_ICON_NAME_COUNT; ++i) {
    if (strcmp(TFT_ICON_NAMES[i].name, name) == 0) return TFT_ICON_NAMES[i].id;
  }
  return 0;
}

uint16_t tftIconByWmo(int code) {
  const bool night = code >= 100;
  if (night) code -= 100;
  switch (code) {
    case 0:           return night ? TFT_ICON_CLEAR_NIGHT  : TFT_ICON_CLEAR_DAY;
    case 1: case 2:   return night ? TFT_ICON_PARTLY_NIGHT : TFT_ICON_PARTLY_DAY;
    case 3:           return TFT_ICON_CLOUDY;
    case 45: case 48: return TFT_ICON_FOG;
    case 51: case 53: case 55: return TFT_ICON_DRIZZLE;
    case 56: case 57: case 66: case 67: return TFT_ICON_SLEET;
    case 61: case 63: case 65: return TFT_ICON_RAIN;
    case 71: case 73: case 75: case 77: return TFT_ICON_SNOW;
    case 80: case 81: case 82: return night ? TFT_ICON_SHOWERS_NIGHT : TFT_ICON_SHOWERS_DAY;
    case 85: case 86: return night ? TFT_ICON_SNOW_SHOWERS_NIGHT : TFT_ICON_SNOW_SHOWERS_DAY;
    case 95:          return TFT_ICON_THUNDER;
    case 96: case 99: return TFT_ICON_HAIL;
    default:          return 0;
  }
}

#endif  // USE_TFT_DISPLAY
