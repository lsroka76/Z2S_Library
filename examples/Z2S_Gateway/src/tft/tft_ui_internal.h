#pragma once

#include <math.h>

// ============================================================================
// Z2S TFT - shared pieces of the UI files (UI task only, never included by
// gateway code)
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <lvgl.h>
#include "tft_driver.h"
#include "tft_fonts.h"
#include "tft_images.h"
#include "tft_pages.h"
#include "tft_scenes.h"
#include "tft_z2s_bridge.h"

namespace tftui {

// ---------------------------------------------------------------------------
// Geometry (480 x 320 landscape)
// ---------------------------------------------------------------------------
constexpr int32_t SCR_W      = 480;
constexpr int32_t SCR_H      = 320;
constexpr int32_t TOP_H      = 32;
constexpr int32_t NAV_H      = 44;
constexpr int32_t CONTENT_Y  = TOP_H;
constexpr int32_t CONTENT_H  = SCR_H - TOP_H - NAV_H;   // 244

// ---------------------------------------------------------------------------
// Dark palette
// ---------------------------------------------------------------------------
constexpr uint32_t COL_BG      = 0x0B0F14;
constexpr uint32_t COL_BAR     = 0x10161E;
constexpr uint32_t COL_PANEL   = 0x161D26;
constexpr uint32_t COL_PANEL_HI= 0x1E2733;
constexpr uint32_t COL_BORDER  = 0x283342;
constexpr uint32_t COL_TEXT    = 0xE6EDF3;
constexpr uint32_t COL_MUTED   = 0x8B98A9;
constexpr uint32_t COL_DIM     = 0x4B5868;
constexpr uint32_t COL_ACCENT  = 0x38BDF8;
constexpr uint32_t COL_ON      = 0x22C55E;
constexpr uint32_t COL_WARN    = 0xF59E0B;
constexpr uint32_t COL_ALERT   = 0xEF4444;
constexpr uint32_t COL_HEAT    = 0xF97316;
constexpr uint32_t COL_COOL    = 0x60A5FA;

// Accent palette selectable per slot (color_id 1..8, 0 = auto)
uint32_t accentColor(uint8_t color_id, uint32_t fallback);

// ---------------------------------------------------------------------------
// Views
// ---------------------------------------------------------------------------
enum View : uint8_t { VIEW_HOME = 0, VIEW_PAGE, VIEW_BROWSER, VIEW_SYSTEM, VIEW_LUA,
                      VIEW_PAGE_LIST };

// Bottom navigation buttons
enum NavId : uint8_t { NAV_HOME = 0, NAV_PAGES, NAV_DEVICES, NAV_SYSTEM, NAV_LUA, NAV_COUNT };

void showView(View v, uint8_t page = 0);   // rebuilds the content area
View activeView();
void goHome();                             // default page from the layout
void openBrowserChannels(int16_t device_index);
const TftConfigFile& layout();             // UI task copy of the layout
const TftSysSnap&    sys();                // refreshed every second

// ---------------------------------------------------------------------------
// Widgets / helpers
// ---------------------------------------------------------------------------
lv_obj_t* mkPanel(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h,
                  uint32_t bg = COL_PANEL);
lv_obj_t* mkLabel(lv_obj_t* parent, const lv_font_t* font, uint32_t color,
                  const char* text);
lv_obj_t* mkButton(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h,
                   const char* text, const lv_font_t* font, uint32_t bg,
                   lv_event_cb_t cb, void* user_data);
void setText(lv_obj_t* label, const char* text);   // no redraw if unchanged
void setTextColor(lv_obj_t* obj, uint32_t color);  // no redraw if unchanged
// single line, cut with "..." at width w (LONG_DOT alone still wraps)
void setOneLine(lv_obj_t* label, int32_t w);
void setHidden(lv_obj_t* obj, bool hidden);
void toast(const char* text, uint32_t ms = 2500);
bool isDigitsOnly(const char* s);                  // fits z2s_font_48 / 72

// Button that acts on the second tap within 4 s (reboot, config mode)
struct TwoTapBtn {
  lv_obj_t*   btn   = nullptr;
  const char* idle  = "";       // string literals
  const char* armed = "";
  const char* sent  = "";
  uint32_t    until = 0;        // lv_tick when the idle look comes back, 0 = idle
  bool        done  = false;    // confirmed
};
bool twoTapClick(TwoTapBtn& b);      // on LV_EVENT_CLICKED: true = confirmed now
void twoTapTick(TwoTapBtn& b);       // 1 s

// Value formatting ---------------------------------------------------------
// field: TftSubField. Returns false when the value is unknown ("--").
bool fmtField(char* buf, size_t n, const TftChSnap& s, uint8_t field,
              bool with_unit);
void fmtState(char* buf, size_t n, const TftChSnap& s, bool invert);
const char* kindSymbol(const TftChSnap& s);
uint8_t defaultTileKind(const TftChSnap& s);
uint8_t defaultSecondaryField(const TftChSnap& s);
void fmtClock(char* hhmm, size_t n, char* ampm, size_t an, time_t now, bool h24);
void fmtDate(char* buf, size_t n, time_t now);
void fmtUptime(char* buf, size_t n, uint32_t s);

// Commands (queued to loopTask) ----------------------------------------------
bool sendCmd(uint8_t ch, uint8_t action, int32_t value, int16_t param = 0);
// A channel of this gateway (gw = 0) or of another one (1..4)
bool readChannel(uint8_t gw, uint8_t ch, TftChSnap& s);
bool sendChannelCmd(uint8_t gw, uint8_t ch, uint8_t action, int32_t value, int16_t param = 0);

// "Rotate screen" button: turns the picture by 180 degrees on the first tap
lv_obj_t* mkRotateButton(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h);

// ---------------------------------------------------------------------------
// Frame (tft_ui.cpp)
// ---------------------------------------------------------------------------
void topBarSetTitle(const char* title, uint32_t color = COL_TEXT);
// Bars the content does without (TFT_LP_HIDE_*), until the next view. Returns
// the height it has now. A swipe from the edge shows them for a while.
int32_t contentBars(uint8_t hide);
// Small counter on a nav button; count 0 hides it
void navBadge(uint8_t nav_id, uint8_t count, uint32_t color);

// ---------------------------------------------------------------------------
// Custom pages (tft_ui_pages.cpp)
// ---------------------------------------------------------------------------
void pageBuild(lv_obj_t* parent, uint8_t page_index);
void pagePoll();
void pageFastPoll();            // 50 ms, between two pagePoll()
void pageTick1s();
void pageListBuild(lv_obj_t* parent, uint8_t current);   // buttons of all enabled pages
uint8_t enabledPageCount();
int8_t  nextEnabledPage(int8_t after);       // -1 = none

// ---------------------------------------------------------------------------
// Pages filled by the Lua script (tft_ui_lpage.cpp); used by the custom pages
// ---------------------------------------------------------------------------
void lpageBuild(lv_obj_t* parent, uint8_t page_index);
void lpagePoll();               // 250 ms while the page is shown
void lpageChangePoll();         // 50 ms: what the script changed
void lpageTick1s();
void lpageLeave();              // before it goes: a - / + tap just before counts
void lpageGlobalPoll();         // 250 ms on every view: z2s.tft_show()

// Icons (tft_icons.cpp, generated): the largest image not over size px, or
// nullptr; a font symbol, or nullptr
const lv_image_dsc_t* iconImage(uint16_t id, int32_t size);
struct IconPart { const lv_image_dsc_t* img; int8_t x, y; };   // and its place in the icon
const IconPart& iconPart(uint8_t part, int32_t size);          // TftIconPartId; 24, 40 or 64 px
const char* iconSymbol(uint16_t id);

// Font of a Lua page by its size (12, 14, 16, 22, 28, 48; the 48 px one is never mono)
const lv_font_t* lpFont(uint8_t size, bool mono);

// Table and calendar blocks (tft_ui_lgrid.cpp): one object that draws all its
// cells itself. nullptr when there is no memory or no room for it.
struct LgridHit {
  uint8_t   row = 0, col = 0;            // table: 1-based; the heading is row 0
  TftLpDate date = {};                   // calendar: the day, month 0 = none
  bool      nav = false;                 // calendar: arrow or month name
  int8_t    step = 0;                    // -1, +1; 0 = back to the start
};
struct LgridArea { int32_t x, y, w, h; };
// fill: a table without texts takes the whole area, to the last pixel
lv_obj_t* lgridTable(lv_obj_t* parent, const TftLpBlock& d, const LgridArea& a, bool fill_area = false);
// today: month 0 = clock not set; shift: months the user moved away
lv_obj_t* lgridCalendar(lv_obj_t* parent, const TftLpBlock& d, const LgridArea& a,
                        const TftLpDate& today, int16_t shift);
bool lgridHit(lv_obj_t* grid, const lv_point_t& p, LgridHit& out);

// Canvas block (tft_ui_canvas.cpp): one object that draws its shapes itself.
// nullptr when there is no memory.
lv_obj_t* canvasCreate(lv_obj_t* parent, const TftLpCanvas& c, int32_t w, int32_t h);
// Fills x, y and the id of the shape at p (or close to it) into t
void canvasHit(lv_obj_t* canvas, const lv_point_t& p, TftLpTap& t);

// Uploaded picture (tft_ui_image.cpp) as an lv_image that holds on to its
// pixels; scaled down to fit max_w x max_h. nullptr when PSRAM is short.
lv_obj_t* pictureCreate(lv_obj_t* parent, const TftImagePtr& img, int32_t max_w, int32_t max_h);

// ---------------------------------------------------------------------------
// Knob, gauge, slider, blind (tft_ui_controls.cpp)
// ---------------------------------------------------------------------------
enum CtlType : uint8_t { CTL_KNOB = 0, CTL_GAUGE, CTL_SLIDER,
                         CTL_VSLIDER,      // upright, the greatest value at the top
                         CTL_BLIND };      // a window: min = open, at the top
constexpr uint8_t CTL_ZONES = 4;

struct CtlSpec {
  uint8_t  type = CTL_KNOB;
  int32_t  x = 0, y = 0, w = 0, h = 0;
  float    min = 0, max = 100, step = 1;
  uint8_t  dec = 0;                       // decimals shown
  char     unit[12] = "%";                // right after the number
  uint32_t color = COL_ACCENT;
  bool     buttons = false;               // - / +, blind: up, stop, down
  uint8_t  nz = 0;                        // colour zones, in rising order
  float    zone_to[CTL_ZONES] = {};
  uint32_t zone_color[CTL_ZONES] = {};
  int32_t  title_h = 0;                   // sliders, blind: room for a title drawn by the owner
  int32_t  thick = 0;                     // of the ring, set by ctlCreate()
  void   (*set)(void* ud, float v) = nullptr;   // the user's value, once
  void   (*stop)(void* ud) = nullptr;     // blind: its stop button
  void*    ud = nullptr;
};
struct Ctl;                               // goes with its parent object

Ctl* ctlCreate(lv_obj_t* parent, const CtlSpec& spec);     // nullptr = no memory
// NaN = unknown. Ignored while the user turns it, and shortly after (not with force).
void ctlSetValue(Ctl* c, float v, bool force = false);
void ctlSetTexts(Ctl* c, const char* top, const char* sub, uint32_t sub_color = COL_MUTED);
void ctlSetMark(Ctl* c, float v, uint32_t color);          // dot on the scale, NaN = none
void ctlEnable(Ctl* c, bool on);
bool ctlBusy(const Ctl* c);
int32_t ctlRadius(const Ctl* c);          // 0 = no dial
void ctlAccept(Ctl* c);                   // the next ctlSetValue() counts soon after a turn too
void ctlPoll(Ctl* c);                     // 250 ms: sends after the last - / + tap
void ctlFlush(Ctl* c);                    // before it is deleted: don't lose a tap

// ---------------------------------------------------------------------------
// Colour of a light (tft_ui_color.cpp)
// ---------------------------------------------------------------------------
enum ColorWhat : uint8_t { COLOR_RGB = 0, COLOR_LEVEL, COLOR_WHITE };
struct ColorPick {
  uint8_t  what = COLOR_RGB;
  bool     last = true;                   // false: the finger is still on it
  uint32_t rgb = 0;                       // at full brightness
  uint8_t  level = 100;                   // 1..100 %, of the colour or of white
  int8_t   cct = -1;                      // 0 = warm .. 100 = cool, -1 = the light can't
};
struct ColorSpec {
  int32_t  x = 0, y = 0, w = 0, h = 0;
  bool     color = true, white = false, cct = false;   // what the light can
  bool     live = false;                  // commands also while the finger moves
  void   (*set)(void* ud, const ColorPick& p) = nullptr;
  void   (*toggle)(void* ud) = nullptr;   // nullptr: no light, only the colour is picked
  void*    ud = nullptr;
};
struct ColorCtl;                          // goes with its parent object
ColorCtl* colorCreate(lv_obj_t* parent, const ColorSpec& spec);   // nullptr = no memory
// Ignored while the user picks, and shortly after
void colorSetRgb(ColorCtl* c, uint32_t rgb, bool known);
void colorSetLight(ColorCtl* c, const TftChSnap& s);
void colorEnable(ColorCtl* c, bool on);
bool colorBusy(const ColorCtl* c);
void colorSend(uint8_t gw, uint8_t ch, const TftChSnap& s, const ColorPick& p);
void lightBuild(lv_obj_t* parent, const TftPageConfig& pg);       // the panel page
void lightPoll();

// ---------------------------------------------------------------------------
// Panel pages (tft_ui_panel.cpp); used by the custom pages
// ---------------------------------------------------------------------------
void panelBuild(lv_obj_t* parent, uint8_t page_index);
void panelPoll();

// What a knob or a gauge does with a channel
struct ChTarget {
  uint8_t  action = 0;                    // TftUiAction, 0 = only shown
  float    value = NAN;
  float    room  = NAN;                   // measured temperature
  float    lo = 0, hi = 100, step = 5;
  uint8_t  dec = 0;
  char     unit[4] = "%";
  bool     cool = false, enabled = false;
  int32_t  toCmd(float v) const {         // as the command wants it
    return lroundf(action == TFT_ACT_SET_VALUE ? v : v * 100);
  }
};
bool channelTarget(uint8_t ch, ChTarget& out);     // false = nothing to turn there
// Setpoint in charge of a controller, src = its source or nullptr
float controllerSetpoint(const TftChSnap& s, const TftChSnap* src, bool& cool);
void gaugeRange(const TftChSnap& s, uint8_t field, float& lo, float& hi);
// One of its small tiles, at the place of that slot (tft_ui_pages.cpp)
void pageAddTile(lv_obj_t* parent, uint8_t tpl, uint8_t slot, const TftSlotConfig& sc);
void panelLeave();                        // the page is about to go
// The one with blinds (tft_ui_blinds.cpp), used by the panel pages
void blindsBuild(lv_obj_t* parent, const TftPageConfig& pg);
void blindsPoll();

// ---------------------------------------------------------------------------
// Scenes (tft_ui_scenes.cpp): the panel page, and for the scene tile
// ---------------------------------------------------------------------------
void scenesBuild(lv_obj_t* parent, const TftPageConfig& pg);
void scenesPoll();
void scenesLeave();
const char* sceneIcon(uint8_t icon);      // TftScene::icon, "" = none
enum SceneState : uint8_t { SCENE_IDLE = 0, SCENE_ARMED, SCENE_RUNS, SCENE_OK, SCENE_FAILED };
struct SceneLook {
  uint8_t  state   = SCENE_IDLE;
  bool     missing = false;               // no such scene
  uint8_t  percent = 255;                 // while it sends
  uint8_t  failed  = 0;                   // channels
  uint32_t color   = COL_MUTED;
  char     line1[TFT_NAME_LEN] = {};
  char     line2[40] = {};
};
void sceneLook(uint8_t n, bool armed, SceneLook& out);
// Starts it; with ask, or when the scene wants it, on the second tap within 4 s
void sceneTap(uint8_t n, bool ask, uint32_t& armed_until);
void sceneReport(uint8_t n);              // held: which channels failed

// ---------------------------------------------------------------------------
// Modals (tft_ui_modals.cpp) - one shared thermostat, slider and colour overlay
// ---------------------------------------------------------------------------
void modalsInit();
void modalOpenHvac(uint8_t gw, uint8_t ch, const char* title);
void modalOpenSlider(uint8_t gw, uint8_t ch, const char* title);
void modalClose();
bool modalIsOpen();
void modalPoll();

// Opens the right modal or toggles, by channel kind (browser rows, tiles)
void channelTap(uint8_t gw, uint8_t ch, const char* title, uint8_t tap_action);

// ---------------------------------------------------------------------------
// Built-in views (tft_ui_views.cpp)
// ---------------------------------------------------------------------------
void homeBuild(lv_obj_t* parent);
void homePoll();
void homeTick1s();
void browserBuild(lv_obj_t* parent);
void browserPoll();
void browserLeave();
void browserSetFilter(int16_t device_index);   // -1 = device list
enum SysTab : uint8_t { SYS_INFO = 0, SYS_ACTIONS };
void systemSetTab(SysTab tab);                 // before showView(VIEW_SYSTEM)
void systemBuild(lv_obj_t* parent);
void systemTick1s();

// ---------------------------------------------------------------------------
// Online update (tft_ui_ota.cpp)
// ---------------------------------------------------------------------------
void otaSectionBuild(lv_obj_t* parent, int32_t y);   // part of System / Actions, 78 px high
void otaSectionDrop();          // the section is not on screen
void otaSectionRefresh();
void otaGlobalPoll();           // 250 ms on every view: section, "Updating" view
bool otaViewIsOpen();           // the full-screen "Updating" view

// ---------------------------------------------------------------------------
// Config mode screen (tft_ui_config.cpp): the whole UI in config mode
// ---------------------------------------------------------------------------
void cfgModeBuild(lv_obj_t* screen);
void cfgModeTick50ms();

// Wi-Fi and Supla data entered on the display (tft_ui_setup.cpp), on top of it.
// Needs LV_USE_KEYBOARD.
bool setupOpen(lv_obj_t* screen);      // false = no memory
bool setupIsOpen();
void setupTick50ms();

// ---------------------------------------------------------------------------
// Lua page, alert banner, nav badge (tft_ui_lua.cpp)
// ---------------------------------------------------------------------------
void luaBuild(lv_obj_t* parent);
void luaPoll();                 // 250 ms while VIEW_LUA is shown
void luaTick1s();               // 1 s while VIEW_LUA is shown
void luaGlobalPoll();           // 250 ms on every view
void luaBadgeRefresh();         // 1 s on every view

// Settings of a script, in place of the Scripts list (tft_ui_settings.cpp)
bool settingsOpen(uint8_t slot, const char* name);   // false = busy
bool settingsIsOpen();
void settingsBuild(lv_obj_t* parent);
bool settingsPoll();            // 250 ms while it is shown; true = build the view again
void settingsClose();

// ---------------------------------------------------------------------------
// Animations (tft_ui_anim.cpp). Without them (switched off in the settings,
// display dimmed or asleep) everything goes straight to its end state.
// ---------------------------------------------------------------------------
bool animOn();
void barGlide(lv_obj_t* bar, int32_t v, bool glide = true);   // also sliders
void barGlideStop(lv_obj_t* bar);          // before the user drags a slider
void arcGlide(lv_obj_t* arc, int32_t v, bool glide = true);
void arcGlideStop(lv_obj_t* arc);
void slideIn(lv_obj_t* obj, int32_t y);    // from above the screen down to y
// kind: TftLpAnim, until the object is deleted. image: TftIconId of an image,
// 0 for a font symbol
void iconAnimate(lv_obj_t* obj, uint8_t kind, uint16_t image);
void animTick50ms();

// ---------------------------------------------------------------------------
// Power / night clock (tft_power.cpp)
// ---------------------------------------------------------------------------
void powerInit(lv_display_t* disp);
void powerApplySettings();
void powerTick50ms();
bool powerFilterTouch(bool raw_pressed);
bool powerIsAsleep();
bool powerIsActive();           // neither dimmed nor asleep
void powerWake();
void powerNoteActivity();

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
