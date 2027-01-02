// ============================================================================
// Z2S TFT host simulator
//
// Runs the real UI code (tft_ui*.cpp, tft_power.cpp, tft_config.cpp) on a PC
// with a fake gateway, drives it with scripted taps and writes a screenshot
// (binary PPM, 480x320) after each step. Build: see Makefile.
// ============================================================================

#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <string>
#include <set>
#include <vector>

#include <lvgl.h>

#include "tft_touch.h"
#include "tft_config.h"
#include "tft_driver.h"
#include "tft_ui.h"
#include "tft_z2s_bridge.h"
#include "tft_lua.h"
#include "tft_pages.h"
#include "tft_images.h"
#include "sim_lua.h"
#include <zlib.h>
#include "tft_remote.h"
#include "tft_scenes.h"
#include "tft_scripts.h"
#include "z2s_share_core.h"

// ---------------------------------------------------------------------------
// fake gateway
// ---------------------------------------------------------------------------
struct FakeCh {
  TftChSnap   s;
  const char* name;
  uint8_t     dev;
};

struct FakeDev {
  uint8_t     index;
  const char* name;
  uint8_t     battery;
  int8_t      rssi;
};

static std::vector<FakeCh>  g_ch;
static std::vector<FakeDev> g_dev;
static time_t   g_now = 0;             // 0 = the PC's clock
static bool     g_zb_open = false;
static bool     g_zb_disabled = false;   // "nozb": no-Zigbee mode (coprocessor mode none)
static uint32_t g_zb_open_until = 0;
static uint8_t  g_backlight = 0;
static std::vector<std::string> g_log;

static void addCh(uint8_t ch, uint8_t kind, const char* name, uint8_t dev,
                  bool on = false, uint8_t style = TFT_STYLE_GENERIC) {
  FakeCh c;
  c.s.ch = ch;
  c.s.kind = kind;
  c.s.style = style;
  c.s.online = true;
  c.s.on = on;
  c.s.readonly = (kind == TFT_CK_BINARY || kind == TFT_CK_THERMOMETER ||
                  kind == TFT_CK_TEMP_HUMI || kind == TFT_CK_PRESSURE ||
                  kind == TFT_CK_GPM || kind == TFT_CK_EM || kind == TFT_CK_LOGIC);
  c.s.battery = 0xFF;
  c.s.rssi = -62;
  c.name = name;
  c.dev = dev;
  g_ch.push_back(c);
}

static void setV(uint8_t ch, uint8_t i, float v) {
  for (auto& c : g_ch) {
    if (c.s.ch == ch) { c.s.v[i] = v; c.s.v_valid |= (1U << i); }
  }
}

static FakeCh* findCh(uint8_t ch) {
  for (auto& c : g_ch) if (c.s.ch == ch) return &c;
  return nullptr;
}

static void buildFakeGateway() {
  g_dev = {
    {0, "Salon - gniazdko", 0xFF, -58},
    {1, "Sypialnia czujnik T/H", 87, -71},
    {2, "Głowica łazienka", 64, -77},
    {3, "Żarówka kuchnia", 0xFF, -55},
    {4, "Roleta taras", 0xFF, -66},
    {5, "Drzwi wejściowe", 92, -80},
  };
  addCh(0, TFT_CK_RELAY, "Gniazdko TV", 0, true, TFT_STYLE_POWER);
  addCh(1, TFT_CK_EM, "Gniazdko TV energia", 0);
  setV(1, 0, 86.4f); setV(1, 1, 0.41f); setV(1, 2, 231.2f); setV(1, 3, 152.37f);
  addCh(2, TFT_CK_TEMP_HUMI, "Sypialnia", 1);
  setV(2, 0, 21.4f); setV(2, 1, 48.0f);
  findCh(2)->s.battery = 87;
  addCh(3, TFT_CK_HVAC, "Łazienka termostat", 2, true);
  setV(3, 0, 22.1f); setV(3, 1, 23.0f);
  findCh(3)->s.hvac_mode = 2;  // SUPLA_HVAC_MODE_HEAT
  findCh(3)->s.hvac_heating = true;
  findCh(3)->s.battery = 64;
  addCh(4, TFT_CK_DIMMER, "Kuchnia światło", 3, true, TFT_STYLE_LIGHT);
  setV(4, 0, 70);
  addCh(5, TFT_CK_SHUTTER, "Roleta taras", 4, true);
  setV(5, 0, 35);
  addCh(6, TFT_CK_BINARY, "Drzwi wejściowe", 5, true, TFT_STYLE_OPENING);
  findCh(6)->s.battery = 92;
  addCh(7, TFT_CK_GPM, "CO2 salon", 0xFF);
  setV(7, 0, 612);
  findCh(7)->s.precision = 0;
  strcpy(findCh(7)->s.unit_after, "ppm");
  addCh(8, TFT_CK_RELAY, "Lampka biurko", 0xFF, false, TFT_STYLE_LIGHT);
  addCh(9, TFT_CK_BINARY, "Zalanie pralnia", 0xFF, false, TFT_STYLE_FLOOD);
  addCh(10, TFT_CK_THERMOMETER, "Na zewnątrz", 0xFF);
  setV(10, 0, -3.6f);
  addCh(11, TFT_CK_DIMMER_RGB, "Pasek LED", 0xFF, false);
  setV(11, 0, 0); setV(11, 1, 0);
}

static uint32_t simMs();

void Z2S_copyUtf8(char* dst, size_t cap, const char* src) { snprintf(dst, cap, "%s", src ? src : ""); }

bool tftBridgeReadChannel(uint8_t ch, TftChSnap& out) {
  FakeCh* c = findCh(ch);
  if (!c) { out = TftChSnap(); out.ch = ch; return false; }
  out = c->s;
  return true;
}

bool tftBridgeChannelName(uint8_t ch, char* buf, size_t n) {
  FakeCh* c = findCh(ch);
  if (!c || !n) return false;
  snprintf(buf, n, "%s", c->name);
  return true;
}

bool tftBridgeZigbeeDisabled() { return g_zb_disabled; }

// Config mode: "./z2s_tft_sim out config"
static bool           g_config_mode = false;
static bool           g_cfg_locked  = false;
static TftCfgModeSnap g_cfg;
bool tftBridgeConfigMode() { return g_config_mode; }
void tftBridgeReadCfgMode(TftCfgModeSnap& c) { c = g_cfg; }
static TftSetupSnap                 g_setup;
static std::vector<TftSetupRequest> g_setup_req;
static bool                         g_setup_full = false;   // the last request still waits
void tftBridgeReadSetup(TftSetupSnap& s) { s = g_setup; }
uint16_t tftBridgeSetupRequest(const TftSetupRequest& r) {
  if (g_setup_full) return 0;
  g_setup_req.push_back(r);
  return static_cast<uint16_t>(g_setup_req.size());
}
void tftBridgeSetConfigMode() { g_config_mode = true; }
void tftBridgeConfigModeLoop() {}

void tftBridgeReadSys(TftSysSnap& s, bool) {
  s = TftSysSnap();
  s.cfg_locked = g_cfg_locked;
  s.wifi_up = true;
  s.wifi_rssi = -61;
  strcpy(s.ip, "192.168.1.47");
  s.supla_ready = true;
  s.supla_status = 17;
  s.zb_disabled = g_zb_disabled;
  s.zb_ready = !g_zb_disabled;
  if (g_zb_open && static_cast<int32_t>(g_zb_open_until - simMs()) > 0) {
    s.zb_open = true;
    s.zb_open_left = static_cast<uint16_t>((g_zb_open_until - simMs()) / 1000);
  } else {
    g_zb_open = false;
  }
  s.dev_total = g_dev.size();
  s.dev_online = g_dev.size() - 1;
  s.channels = g_ch.size();
  s.uptime_s = 93784 + simMs() / 1000;
  s.sram_free = 112340; s.sram_min = 80112; s.sram_largest = 61428;
  s.psram_free = 6123456;
  s.now = g_now ? g_now : time(nullptr);   // the night clock reads time() too
  strcpy(s.fw, "Z2S-1.8.13-10/12/26");
  strcpy(s.last_joined, "Drzwi wejściowe");
}

// Online update: the state the Update Center's JSON would give, set by the
// "ota" scenario. Commands are only logged, like a busy loopTask, until
// the scenario raises cmd_seq.
static TftOtaSnap g_ota;
static bool g_ota_supported = true;
bool tftBridgeOtaSupported() { return g_ota_supported; }
bool tftBridgeOtaBusy() { return g_ota.busy; }
void tftBridgeReadOta(TftOtaSnap& o) { o = g_ota; }

static void otaJob(uint8_t job, uint8_t state, const char* msg, uint32_t cur = 0,
                   uint32_t total = 0) {
  g_ota.job = job;
  g_ota.state = state;
  g_ota.busy = (state == TFT_OTA_RUNNING);
  g_ota.cur = cur;
  g_ota.total = total;
  snprintf(g_ota.msg, sizeof(g_ota.msg), "%s", msg);
}

uint16_t tftBridgeDeviceCount() { return g_dev.size(); }

uint8_t tftBridgeListDevices(uint16_t first, TftDevSnap* out, uint8_t max) {
  uint8_t n = 0;
  for (size_t i = first; i < g_dev.size() && n < max; i++, n++) {
    TftDevSnap& d = out[n];
    d = TftDevSnap();
    d.index = g_dev[i].index;
    d.battery = g_dev[i].battery;
    d.rssi = g_dev[i].rssi;
    d.online = (i != 4);
    snprintf(d.name, sizeof(d.name), "%s", g_dev[i].name);
    for (auto& c : g_ch) if (c.dev == d.index) d.channels++;
  }
  return n;
}

uint16_t tftBridgeChannelCount(int16_t dev) {
  uint16_t n = 0;
  for (auto& c : g_ch) if (dev < 0 || c.dev == dev) n++;
  return n;
}

uint8_t tftBridgeListChannels(int16_t dev, uint16_t first, uint8_t* out, uint8_t max) {
  uint16_t pos = 0;
  uint8_t n = 0;
  for (auto& c : g_ch) {
    if (dev >= 0 && c.dev != dev) continue;
    if (pos++ < first) continue;
    out[n++] = c.s.ch;
    if (n >= max) break;
  }
  return n;
}

// The real gateway runs these on loopTask; the simulator applies them at once
void tftBridgeExecute(const TftUiCommand& cmd) {
  char line[96];
  snprintf(line, sizeof(line), "cmd ch=%u action=%u param=%d value=%ld",
           cmd.channel_id, cmd.action, cmd.param, (long)cmd.value);
  g_log.push_back(line);
  FakeCh* c = findCh(cmd.channel_id);
  switch (cmd.action) {
    case TFT_ACT_SCENE: tftScenesStart(static_cast<uint8_t>(cmd.value)); break;
    case TFT_ACT_LUA_RUN:
    case TFT_ACT_LUA_MERGE:
    case TFT_ACT_LUA_STOP:
    case TFT_ACT_LUA_FORM:
    case TFT_ACT_LUA_FORM_SAVE:
      tftScriptsExecute(cmd.action, static_cast<uint8_t>(cmd.value));
      break;
    case TFT_ACT_TOGGLE:
      if (c) c->s.on = !c->s.on;
      if (c && c->s.kind == TFT_CK_DIMMER) setV(c->s.ch, 0, c->s.on ? 100 : 0);
      break;
    case TFT_ACT_SET_VALUE:
      if (c) {
        setV(c->s.ch, cmd.param == 1 ? 1 : 0, cmd.value);
        c->s.on = cmd.value > 0 || c->s.kind == TFT_CK_SHUTTER;
      }
      break;
    case TFT_ACT_SET_COLOR:
      if (c) { c->s.rgb = cmd.value; c->s.on = true;
               if (c->s.kind == TFT_CK_DIMMER_RGB) { setV(c->s.ch, 0, 0); if (!c->s.v[1]) setV(c->s.ch, 1, 80); }
               else if (!c->s.v[0]) setV(c->s.ch, 0, 80); }
      break;
    case TFT_ACT_SET_WHITE:
      if (c) { setV(c->s.ch, 0, cmd.value); c->s.on = true; if (cmd.param >= 0) c->s.cct = cmd.param;
               if (c->s.kind == TFT_CK_DIMMER_RGB) setV(c->s.ch, 1, 0); }
      break;
    case TFT_ACT_SET_HVAC_TEMP:
      if (c) setV(c->s.ch, 1, cmd.value / 100.0f);
      break;
    case TFT_ACT_SET_HVAC_MODE:
      if (c) { c->s.hvac_mode = cmd.value == 1 ? 1 : 2; c->s.on = cmd.value != 1;
               c->s.hvac_schedule = cmd.value == 9; }
      break;
    case TFT_ACT_CTL_AUTO:
      if (c) { c->s.ctl_on = true; c->s.ctl_left = 0; }
      break;
    case TFT_ACT_CTL_MANUAL:
      if (c) { c->s.ctl_on = false; c->s.ctl_left = cmd.value; setV(c->s.ch, 0, 0); }
      break;
    case TFT_ACT_CTL_SETPOINT:
      if (c) c->s.ctl_set = cmd.value / 100.0f;
      break;
    case TFT_ACT_PERMIT_JOIN:
      g_zb_open = cmd.value > 0;
      g_zb_open_until = simMs() + cmd.value * 1000;
      break;
    case TFT_ACT_ROTATE:
      if (!tftConfigSetRotation(cmd.value)) g_log.push_back("rotation not stored");
      break;
    default:
      break;
  }
}

void tftBridgeOnNetworkOpen(uint8_t) {}

// Scenes: every Zigbee device (index below 0xFF) answers after 300 ms, but not those in g_mute
static std::vector<uint8_t> g_mute;
uint8_t tftBridgeSceneSend(const TftSceneRow& r, const TftChSnap&) {
  char line[96];
  snprintf(line, sizeof(line), "scene ch=%u action=%u level=%u cct=%u temp=%d rgb=%06lX", r.ch, r.action, r.level,
           r.cct, r.temp, (unsigned long)r.rgb);
  g_log.push_back(line);
  FakeCh* c = findCh(r.ch);
  if (r.action == TFT_SC_OFF || r.action == TFT_SC_ON) c->s.on = r.action == TFT_SC_ON;
  if (r.action == TFT_SC_LEVEL || r.action == TFT_SC_WHITE) setV(r.ch, 0, r.level);
  return c->dev == 0xFF || c->s.kind == TFT_CK_HVAC ? TFT_SR_OK : TFT_SR_WAIT;
}
bool tftBridgeSceneHeard(uint8_t ch, uint32_t sent_ms) {
  for (uint8_t m : g_mute) if (m == ch) return false;
  return simMs() - sent_ms > 300;
}

// ---------------------------------------------------------------------------
// fake driver (tft_driver.h)
// ---------------------------------------------------------------------------
static bool s_reload = false;

bool tftDriverBegin(uint8_t, uint8_t, bool) { return true; }
bool tftDriverIsRunning() { return true; }
void tftDriverApplyBacklightPct(uint8_t pct) { g_backlight = pct; }
static uint8_t s_rotation = 1;      // the picture itself is not turned here
void tftDriverSetRotation(uint8_t r) { s_rotation = r; }
static bool s_invert = false;       // nor are its colours
void tftDriverSetInvert(bool invert) { s_invert = invert; }
void tftMarkChannelDirty(uint8_t) {}
void tftRequestLayoutReload() { s_reload = true; }
void tftSetBacklightPct(uint8_t pct) { g_backlight = pct; }
void tftRequestWake() { tftUiWake(); }
bool tftPushCommand(const TftUiCommand& cmd) { tftBridgeExecute(cmd); return true; }
bool tftPopCommand(TftUiCommand&) { return false; }

// ---------------------------------------------------------------------------
// fake Lua engine (tft_lua.h): the message ring itself is the real tft_lua.cpp
// ---------------------------------------------------------------------------
static uint32_t simMs();
static std::string g_console =
    "[boot] script loaded (2140 B)\n"
    "heating: salon 21.4 -> setpoint 21.5\n"
    "watch 12:on_change registered\n"
    "[ERR humidity] attempt to compare nil with number\n"
    "pump cycle 3/12 done\n";
uint32_t tftSimMs() { return simMs(); }
uint32_t tftSimUptimeS() { return simMs() / 1000U + 3600U; }
uint32_t tftSimMillis() { return simMs(); }
static bool g_lua_safe = false;
bool tftLuaClearSafeMode() { g_lua_safe = false; return true; }
void tftLuaReadStatus(TftLuaStatus& st) {
  st = TftLuaStatus();
  st.available = true;
  if (g_lua_safe) {
    st.state = 4;  // SAFE_MODE
    st.safe_mode = true;
    st.crash_count = 2;
    return;
  }
  st.state = 2;  // RUNNING
  st.used_bytes = 41 * 1024 + 300;
  st.arena_bytes = 512 * 1024;
  st.events = 1234;
  st.dropped = 0;
  st.script_size = 2140;
}
// fake script library (tft_scripts.h): "./z2s_tft_sim out scripts"
static std::vector<TftScript> g_scripts;
static uint8_t     g_script_state = 2;            // RUNNING
static uint32_t    g_return_s = TftReturnTimer::NONE;
static const char* g_script_msg = nullptr;
static bool        g_scripts_busy = false;
static std::string g_script_cmds;                 // "run 2 merge 3 "
bool tftScriptsRead(TftScripts& out) {
  if (g_scripts_busy) return false;
  memset(&out, 0, sizeof(out));
  out.state = g_script_state;
  out.return_s = g_return_s;
  for (const TftScript& t : g_scripts) out.item[out.count++] = t;
  return true;
}
const char* tftScriptsMessage() { const char* m = g_script_msg; g_script_msg = nullptr; return m; }
// settings of a script: the real parser, the saved values in a string
static LuaForm     g_form;
static std::string g_form_text, g_form_json;
static int         g_form_state = 0;              // 1 asked, 2 loaded, 3 put, 4 saved, 5 failed
static bool        g_form_fails = false, g_form_slow = false;
bool tftSettingsAsk(uint8_t slot) { if (g_form_state == 1 || g_form_state == 3) return false; g_form.slot = slot; g_form_state = 1; return true; }
bool tftSettingsTake(LuaForm& out) { if (g_form_state != 2 || g_form_slow) return false; out = g_form; g_form_state = 0; return true; }
bool tftSettingsPut(const LuaForm& f) { if (g_form_state == 1 || g_form_state == 3) return false; g_form = f; g_form_state = 3; return true; }
void tftSettingsCancel() { g_form_state = 0; }
TftFormSaved tftSettingsSaved() {
  if (g_form_state < 4) return TFT_FORM_WAIT;
  const bool ok = g_form_state == 4;
  g_form_state = 0;
  return ok ? TFT_FORM_SAVED : TFT_FORM_FAILED;
}

void tftScriptsExecute(uint8_t action, uint8_t slot) {
  if (action == TFT_ACT_LUA_FORM) {
    Z2S_luaFormParse(g_form_text.c_str(), g_form);
    Z2S_luaFormValues(g_form, g_form_json.c_str());
    g_form_state = 2;
    return;
  }
  if (action == TFT_ACT_LUA_FORM_SAVE) {
    static char out[4097];
    if (!g_form_fails && Z2S_luaFormMerge(g_form, g_form_json.c_str(), out, sizeof(out))) g_form_json = out;
    g_form_state = g_form_fails ? 5 : 4;
    g_script_msg = g_form_fails ? "Not saved: no room in the gateway's file system" : "Saved, the script starts again";
    return;
  }
  const char* what = action == TFT_ACT_LUA_RUN ? "run" : action == TFT_ACT_LUA_MERGE ? "merge" : "stop";
  g_script_cmds += std::string(what) + " " + std::to_string(slot) + " ";
  int n = 0;
  for (TftScript& t : g_scripts) {
    const bool it = t.slot == slot;
    if (action == TFT_ACT_LUA_RUN) t.current = it;
    else if (it) t.current = action == TFT_ACT_LUA_MERGE;
    n += t.current;
  }
  for (TftScript& t : g_scripts) t.merged = t.current && n > 1;
  g_script_msg = "Script started";
}

size_t tftLuaCopyConsole(char* dst, size_t cap) {
  snprintf(dst, cap, "%s", g_console.c_str());
  return strlen(dst);
}
void tftLuaClearConsole() { g_console.clear(); }
static void luaMsg(const char* t, uint8_t lvl, uint16_t ttl = 0) {
  tftLuaPushMsg(t, strlen(t), lvl, ttl);
}

// ---------------------------------------------------------------------------
// display, touch, clock
// ---------------------------------------------------------------------------
static constexpr int W = 480, H = 320;
static uint16_t s_fb[W * H];
static uint8_t  s_draw_buf[W * 40 * 2];
static uint32_t s_ms = 0;
static bool     s_touch = false;
static int32_t  s_tx = 0, s_ty = 0;

static uint32_t simMs() { return s_ms; }
static uint32_t tickCb() { return s_ms; }

// The display takes byte-swapped RGB565 and LVGL renders that directly
static uint32_t s_sent_px = 0;      // pixels sent to the display

static void flushCb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  s_sent_px += lv_area_get_size(a);
  const uint16_t* src = reinterpret_cast<const uint16_t*>(px);
  for (int32_t y = a->y1; y <= a->y2; y++) {
    for (int32_t x = a->x1; x <= a->x2; x++, src++) {
      s_fb[y * W + x] = static_cast<uint16_t>((*src << 8) | (*src >> 8));
    }
  }
  lv_display_flush_ready(d);
}

// Arg "touch": readings of the chip through tft_touch.h, as tft_driver.cpp does it
static bool              s_chip = false, s_chip_ok = true, s_chip_cancel = false;
static tft_touch::Frame  s_chip_frame;             // here in screen coordinates
static tft_touch::Filter s_chip_filter;

static void touchResetCb(lv_event_t* e) {
  lv_obj_t* obj = static_cast<lv_obj_t*>(lv_event_get_param(e));
  if (s_chip_cancel && obj) lv_obj_send_event(obj, LV_EVENT_PRESS_LOST, nullptr);
}

static void touchCb(lv_indev_t* indev, lv_indev_data_t* data) {
  if (s_chip) {
    const tft_touch::Out o = s_chip_filter.step(s_chip_ok ? &s_chip_frame : nullptr, s_ms);
    if (o.cancel) {
      s_chip_cancel = true;
      lv_indev_reset(indev, nullptr);
      s_chip_cancel = false;
    }
    s_touch = o.down;
    if (o.down) { s_tx = o.p.x; s_ty = o.p.y; }
  }
  const bool pressed = tftUiFilterTouch(s_touch, s_tx, s_ty);
  data->point.x = s_tx;
  data->point.y = s_ty;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10) {
    s_ms += 10;
    if (s_ms % 50 == 0) {
      if (s_reload) {
        s_reload = false;
        TftDisplaySettings d;
        tftConfigCopyDisplayOut(d);
        tftDriverSetRotation(d.rotation);
        tftDriverSetInvert((d.flags & TFT_DISP_FLAG_INVERT) != 0);
        tftUiReloadLayout();
      }
      tftUiTick50ms();
    }
    tftImagesLoop();
    tftScenesLoop();
    lv_timer_handler();
    simLuaTaps();
  }
}

// A finger that moves from one point to the other in 200 ms
static void swipe(int x0, int y0, int x1, int y1) {
  s_tx = x0; s_ty = y0; s_touch = true;
  run(60);
  for (int k = 1; k <= 10; ++k) {
    s_tx = x0 + (x1 - x0) * k / 10;
    s_ty = y0 + (y1 - y0) * k / 10;
    run(20);
  }
  s_touch = false;
  run(400);
}

static void tap(int x, int y, uint32_t hold_ms = 80) {
  s_tx = x; s_ty = y; s_touch = true;
  run(hold_ms);
  s_touch = false;
  run(400);
}

static int s_shot = 0;
static void shot(const char* dir, const char* name) {
  lv_refr_now(nullptr);
  char path[256];
  snprintf(path, sizeof(path), "%s/%02d_%s.ppm", dir, ++s_shot, name);
  FILE* f = fopen(path, "wb");
  if (!f) { perror(path); return; }
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  // dim the image like the real backlight, so DIMMED / night clock look right
  const unsigned bl = g_backlight > 100 ? 100 : g_backlight;
  const unsigned k = 40 + bl * 215 / 100;
  for (int i = 0; i < W * H; i++) {
    uint16_t c = s_fb[i];
    uint8_t rgb[3] = { (uint8_t)(((c >> 11) & 0x1F) * 255 / 31 * k / 255),
                       (uint8_t)(((c >> 5) & 0x3F) * 255 / 63 * k / 255),
                       (uint8_t)((c & 0x1F) * 255 / 31 * k / 255) };
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  printf("%s (backlight %u%%)\n", path, g_backlight);
}

// ---------------------------------------------------------------------------
// a demo layout, as the web editor would store it
// ---------------------------------------------------------------------------
static void slot(TftConfigFile& c, int p, int s, uint8_t ch, uint8_t kind = TFT_TILE_AUTO,
                 const char* label = nullptr, uint8_t color = 0) {
  TftSlotConfig& x = c.pages[p].slots[s];
  x.primary_ch = ch;
  x.tile_kind = kind;
  x.color_id = color;
  if (label) snprintf(x.label, sizeof(x.label), "%s", label);
}

static void demoLayout() {
  TftConfigFile c;
  tftConfigSetDefaults(c);
  c.display.home_ch[0] = 2;
  c.display.home_ch[1] = 10;
  c.display.flags |= TFT_DISP_FLAG_WAKE_ON_ALERT;

  c.pages[0].template_id = TFT_TPL_GRID_2X2;
  strcpy(c.pages[0].title, "Salon");
  slot(c, 0, 0, 0);
  slot(c, 0, 1, 4);
  slot(c, 0, 2, 3);
  slot(c, 0, 3, 1);

  c.pages[1].template_id = TFT_TPL_GRID_3X2;
  strcpy(c.pages[1].title, "Czujniki");
  slot(c, 1, 0, 2);
  slot(c, 1, 1, 10);
  slot(c, 1, 2, 7, TFT_TILE_AUTO, nullptr, 3);
  slot(c, 1, 3, 6);
  slot(c, 1, 4, 9);
  slot(c, 1, 5, 8);
  c.pages[1].slots[0].field_sel = tftPackFields(TFT_FLD_DEFAULT, TFT_FLD_SECONDARY);

  c.pages[2].template_id = TFT_TPL_SPLIT_1_2;
  strcpy(c.pages[2].title, "Łazienka");
  slot(c, 2, 0, 3, TFT_TILE_THERMOSTAT);
  slot(c, 2, 1, 5);
  slot(c, 2, 2, 0xFF, TFT_TILE_SYS_ACTION, "Parowanie");
  c.pages[2].slots[2].param = TFT_ACT_PERMIT_JOIN;
  c.pages[2].slots[2].tap_action = TFT_TAP_SYS_CMD;

  c.pages[3].template_id = TFT_TPL_LIST_4;
  strcpy(c.pages[3].title, "Lista");
  slot(c, 3, 0, 0);
  slot(c, 3, 1, 5);
  slot(c, 3, 2, 11);
  slot(c, 3, 3, 0xFF, TFT_TILE_CLOCK);

  if (!tftConfigCommit(c)) printf("commit failed\n");
}

// nav buttons (bottom bar, 5 x 96 px)
static void nav(int i) { tap(48 + i * 96, 298); }
// System view, tab Actions
static void sysActions() { nav(3); tap(8 + 104 + 50, 32 + 21); }

// Pages filled by Lua scripts (z2s.tft_page): "./z2s_tft_sim out lua"
static int luaPages(const char* dir) {
  auto page = [](uint8_t n) { tftLpRequestShow(n, true); run(600); };
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (int p = 0; p < TFT_MAX_PAGES; ++p) c.pages[p].template_id = TFT_TPL_LUA;
  strcpy(c.pages[1].title, "Nazwa z edytora");
  tftConfigCommit(c);
  run(600);

  nav(1);  shot(dir, "waiting");
  simLuaLoad("../lua/weather.lua");
  run(300); shot(dir, "weather_no_data");
  simLuaRunHttp();
  run(300); shot(dir, "weather");
  tap(100, 100); run(300); shot(dir, "weather_24h");
  tap(240, 150); run(300); shot(dir, "weather_back");
  tap(100, 100, 900);                                  // hold: refresh, the web fails
  simLuaSet("http_fail", "timeout");
  simLuaRunHttp();
  run(7300 * 1000UL); tap(240, 160); page(1); shot(dir, "weather_stale");

  simLuaLoad("../lua/channels.lua");
  page(3);
  for (int i = 0; i < 45; ++i) {
    setV(1, 0, i == 20 ? 1980.0f : 80.0f + 9.0f * (i % 7));
    simLuaEvent("tick60");
  }
  run(300); shot(dir, "channels");
  tap(360, 32 + 8 + 59 + 25); run(300); shot(dir, "channels_tapped");

  simLuaLoad("lua/blocks.lua");
  page(4); shot(dir, "stocks");
  page(5); shot(dir, "news");
  page(6); shot(dir, "energy");

  // text block: 14, 16, 22, 28, back to the default
  simLuaLoad("lua/fonts.lua");
  page(4); shot(dir, "text_font14");
  for (const char* n : {"text_font16", "text_font22", "text_font28", "text_default"}) {
    simLuaEvent("tick1");
    run(300); shot(dir, n);
  }

  // chart axes
  simLuaLoad("lua/axes.lua");
  page(5); shot(dir, "axes");
  for (const char* n : {"axes_step", "axes_no_left", "axes_no_right", "axes_same", "axes_fixed_right",
                        "axes_bars", "axes_flat", "axes_extreme"}) {
    simLuaEvent("tick1");
    run(300); shot(dir, n);
  }

  // titles, fonts and gap
  simLuaLoad("lua/style.lua");
  for (int i = 1; i <= 16; ++i) {
    char n[16];
    snprintf(n, sizeof(n), "style%02d", i);
    simLuaEvent("tick1");
    page(6); shot(dir, n);
  }

  // align, title_align, value_align, sub_align, sub2_align, valign
  simLuaLoad("lua/align.lua");
  for (int i = 1; i <= 12; ++i) {
    char n[16];
    snprintf(n, sizeof(n), "align%02d", i);
    simLuaEvent("tick1");
    page(6); shot(dir, n);
  }

  // twelve pages: hold Pages for the list, open the last one, tap its block
  simLuaLoad("lua/pages12.lua");
  run(300);
  tap(48 + 96, 298, 900); run(300); shot(dir, "page_list");
  tap(7 + 157 * 2 + 74, 32 + 8 + 59 * 3 + 26); run(300); shot(dir, "page12");
  tap(240, 150); run(300); shot(dir, "page12_tapped");

  printf("\nLua errors: %d\n", simLuaErrors());
  return simLuaErrors() ? 1 : 0;
}

namespace tftui {                                      // tft_ui_internal.h
bool modalIsOpen();
void channelTap(uint8_t gw, uint8_t ch, const char* title, uint8_t tap_action);
}
using tftui::channelTap;
using tftui::modalIsOpen;

// ---------------------------------------------------------------------------
// Channels of another gateway: "./z2s_tft_sim out remote". The real Source and
// Viewer (z2s_share_core.h) with a wire in between; the other gateway "pietro"
// has channels of its own.
// ---------------------------------------------------------------------------
struct FarPort : z2s_share::SourcePort {
  struct Msg { std::vector<uint8_t> d; uint16_t id; bool to_far; };
  std::vector<FakeCh> ch;
  std::vector<Msg>    wire;
  bool alive = true, old = false, allowed = false;
  int  commands = 0;
  size_t packets = 0;
  bool send(uint32_t, const uint8_t* d, size_t n, uint16_t id) override {
    wire.push_back({{d, d + n}, id, false});
    return true;
  }
  bool read(uint8_t c, TftChSnap& out) override {
    for (auto& x : ch) if (x.s.ch == c) { out = x.s; return true; }
    return false;
  }
  void name(uint8_t c, char* out, size_t cap) override {
    for (auto& x : ch) if (x.s.ch == c) snprintf(out, cap, "%s", x.name);
  }
  uint16_t count() override { return ch.size(); }
  uint8_t list(uint16_t first, uint8_t* out, uint8_t max) override {
    uint8_t n = 0;
    for (size_t i = first; i < ch.size() && n < max; ++i) out[n++] = ch[i].s.ch;
    return n;
  }
  bool controlAllowed() override { return allowed; }
  std::string last;                    // command, part, value
  bool control(uint32_t, uint8_t c, z2s_share::Control what, uint8_t part, int32_t v) override {
    commands++;
    last = std::to_string(c) + ":" + std::to_string(what) + ":" + std::to_string(part) + ":" + std::to_string(v);
    for (auto& x : ch) {
      if (x.s.ch != c) continue;
      if (what == z2s_share::CTL_SWITCH) x.s.on = !x.s.on;
      else if (what == z2s_share::CTL_VALUE) { x.s.v[part == 1] = v; if (x.s.kind != TFT_CK_SHUTTER) x.s.on = v > 0; }
      else if (what == z2s_share::CTL_HVAC_TEMP) x.s.v[1] = v / 100.0f;
      else if (what == z2s_share::CTL_COLOR) { x.s.rgb = v; x.s.on = true; x.s.v[0] = 0; if (!x.s.v[1]) x.s.v[1] = 80; }
      else if (what == z2s_share::CTL_WHITE) { x.s.v[0] = v; x.s.v[1] = 0; x.s.on = true; if (part <= 100) x.s.cct = part; }
      else x.s.hvac_mode = v == 1 ? 1 : 2;
      return true;
    }
    return false;
  }
};
static FarPort            g_far;
void tftSimLinkCancel(uint16_t id) {
  for (size_t i = 0; i < g_far.wire.size(); ++i)
    if (g_far.wire[i].id == id) { g_far.wire.erase(g_far.wire.begin() + i); return; }
}
static z2s_share::Source* g_far_source = nullptr;
bool g_sim_link_key = true;

bool tftSimLinkSend(const char* to, const uint8_t* d, size_t n, uint16_t id) {
  if (!g_sim_link_key) return false;
  if (strcmp(to, "pietro") != 0) { printf("unknown gateway %s\n", to); return false; }
  g_far.wire.push_back({{d, d + n}, id, true});
  return true;
}

static void runFar(uint32_t ms) {
  using z2s_link::Result;
  using z2s_link::Status;
  for (uint32_t t = 0; t < ms; t += 50) {
    auto wire = std::move(g_far.wire);
    g_far.wire.clear();
    for (auto& m : wire) {
      g_far.packets++;
      Result r = Result::TIMEOUT;
      uint32_t extra = 0;
      if (g_far.alive) {
        const Status st = !m.to_far ? tftRemoteReceived(m.d.data(), m.d.size())
                        : g_far.old ? Status::BAD
                        : g_far_source->received(7, m.d.data(), m.d.size(), s_ms, &extra);
        r = st == Status::OK ? Result::OK : st == Status::BAD ? Result::BAD
          : st == Status::BUSY ? Result::BUSY : Result::NO_CHANNEL;
      }
      if (m.to_far) tftRemoteFinished(m.id, r, extra);
      else          g_far_source->finished(m.id, r, s_ms);
    }
    tftRemoteLoop();
    if (g_far.alive) g_far_source->loop(s_ms);
    run(50);
  }
}

static int remoteScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto trouble = [](const char* t) {
    const char* is = tftRemoteTrouble(1);
    return t ? is && strcmp(is, t) == 0 : is == nullptr;
  };
  // the other gateway: the same channels, other names and values
  g_far.ch = g_ch;
  const char* names[] = {"Lampa korytarz", "Pralka", "Pokój Zosi", "Grzejnik sypialnia", "Lampki nocne",
                         "Roleta sypialnia", "Okno łazienka", "CO2 sypialnia", "Wentylator", "Zalanie łazienka",
                         "Strych", "Taśma LED"};
  for (size_t i = 0; i < g_far.ch.size(); ++i) g_far.ch[i].name = names[i];
  g_far.ch[2].s.v[0] = 19.7f;
  g_far.ch[10].s.v[0] = 7.5f;
  g_far_source = new z2s_share::Source(g_far);

  TftConfigFile c;
  tftConfigSetDefaults(c);
  auto page = [&](int p, uint8_t tpl, const char* title, std::initializer_list<int> chs) {
    c.pages[p].template_id = tpl;
    strcpy(c.pages[p].title, title);
    int s = 0;
    for (int ch : chs) { c.pages[p].slots[s].primary_ch = ch; c.pages[p].slots[s++].gateway = 1; }
  };
  page(0, TFT_TPL_GRID_3X2, "Piętro", {0, 2, 3, 5, 6, 1});
  page(1, TFT_TPL_GRID_2X2, "Piętro 2", {7, 4, 77, 9});
  c.pages[1].slots[3].gateway = 0;                      // one of our own
  page(2, TFT_TPL_GRID_2X2, "Światła", {40, 41});
  tftConfigCommit(c);
  tftRemoteBegin();
  nav(1);
  runFar(1000); shot(dir, "not_set");
  expect("no gateway: nothing sent", g_far.packets == 0 && trouble("gateway not set"));

  char hosts[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN] = {};
  expect("bad names refused", !tftRemoteCleanHost(hosts[0], "http://1.2.3.4") &&
                              !tftRemoteCleanHost(hosts[0], "much-too-long-name-here"));
  expect("name cleaned", tftRemoteCleanHost(hosts[0], " mdns://pietro.local ") && !strcmp(hosts[0], "pietro"));

  g_sim_link_key = false;
  tftRemoteSetHosts(hosts); runFar(1000); shot(dir, "no_key");
  g_sim_link_key = true;
  runFar(3000); shot(dir, "tiles");
  expect("connected", trouble(nullptr));
  TftChSnap s; char name[TFT_NAME_LEN];
  expect("every kind arrives", tftRemoteRead(1, 5, s) && s.kind == TFT_CK_SHUTTER && s.v[0] == 35.0f &&
         tftRemoteRead(1, 3, s) && s.hvac_heating && s.hvac_max == 3000 && s.v[1] == 23.0f &&
         tftRemoteRead(1, 7, s) && !strcmp(s.unit_after, "ppm") && s.precision == 0);
  expect("names arrive", tftRemoteName(1, 3, name, sizeof(name)) && !strcmp(name, "Grzejnik sypialnia"));
  expect("a channel that isn't there", tftRemoteRead(1, 77, s) && s.kind == TFT_CK_NONE);

  // control: refused first, then allowed there
  tap(80, 90); shot(dir, "tap_waiting");
  expect("a tap waits for the answer", tftRemoteWaiting(1, 0));
  runFar(600); shot(dir, "tap_refused");
  expect("not allowed: nothing happens", g_far.commands == 0 && !tftRemoteWaiting(1, 0));
  g_far.allowed = true;
  const bool was = g_far.ch[0].s.on;
  tap(80, 90); runFar(600); shot(dir, "tap_done");
  expect("allowed: switched, and shown", g_far.commands == 1 && g_far.ch[0].s.on != was &&
         tftRemoteRead(1, 0, s) && s.on != was && !tftRemoteWaiting(1, 0));
  tap(240, 90); runFar(300); expect("a sensor stays read-only", g_far.commands == 1);
  runFar(3000);
  tap(400, 90); runFar(500); shot(dir, "thermostat");
  g_far.ch[3].s.v[3] = 45; g_far.ch[3].s.v_valid |= 8; runFar(1500); shot(dir, "thermostat_valve");
  expect("the valve opening arrives", tftRemoteRead(1, 3, s) && s.has(3) && s.v[3] == 45.0f);
  tap(20 + 332 + 45, 26 + 56 + 32); runFar(1500);
  expect("+ raises the set temperature by 0.5", g_far.commands == 2 && g_far.ch[3].s.v[1] == 23.5f);
  tap(430, 50); runFar(300);
  tap(80, 220); runFar(500); shot(dir, "shutter");
  tap(20 + 30 + 260 + 60, 26 + 180 + 25); runFar(800);
  expect("shutter closes", g_far.commands == 3 && g_far.ch[5].s.v[0] == 100.0f &&
         tftRemoteRead(1, 5, s) && s.v[0] == 100.0f);
  tap(430, 50); runFar(300);
  g_far.ch[0].s.on = true; runFar(1500);
  g_far.packets = 0;
  runFar(25000);
  printf("  %zu messages in 25 s without a change\n", g_far.packets);
  expect("quiet without changes", g_far.packets <= 2);
  g_far.ch[0].s.on = false; g_far.ch[2].s.v[0] = 21.2f;
  runFar(1500); shot(dir, "changed");
  expect("a change arrives", tftRemoteRead(1, 0, s) && !s.on && tftRemoteRead(1, 2, s) && s.v[0] == 21.2f);

  nav(1); runFar(500); shot(dir, "page2");
  tftRemoteRequestList(1); runFar(2000);
  TftRemoteItem it; int n = 0;
  while (tftRemoteListItem(1, n, it)) { if (it.name != std::string(names[n])) errors++; ++n; }
  expect("the editor gets the channel list", tftRemoteListState(1) == TFT_REMOTE_LIST_READY && n == 12);

  // colour of its lights
  const auto far = [](int ch, uint8_t kind, const char* nm, bool color, uint8_t cct, float v0, float v1) {
    FakeCh f = g_far.ch[0];
    f.name = nm;
    f.s = TftChSnap();
    f.s.ch = ch; f.s.kind = kind; f.s.online = f.s.on = true; f.s.v_valid = 3; f.s.v[0] = v0; f.s.v[1] = v1;
    f.s.can_color = color; f.s.can_white = true; f.s.cct = cct; f.s.rgb = color ? 0xFF6A00 : 0;
    g_far.ch.push_back(f);
  };
  far(40, TFT_CK_DIMMER_RGB, "Lampa RGBCCT", true, 30, 0, 70);
  far(41, TFT_CK_DIMMER, "Kinkiet", false, 0xFF, 45, 0);
  nav(1); runFar(2000); shot(dir, "lights");
  const auto light = [&]() -> TftChSnap& { for (auto& x : g_far.ch) if (x.s.ch == 40) return x.s; abort(); };
  expect("what the light can arrives", tftRemoteRead(1, 40, s) && s.can_color && s.can_white && s.cct == 30 &&
         s.rgb == 0xFF6A00 && tftRemoteRead(1, 41, s) && !s.can_color && s.can_white && s.cct == 0xFF);
  tap(360, 90); runFar(300); shot(dir, "light_plain");
  int before = g_far.commands;
  tap(105, 102); runFar(300);
  expect("no Colour button for a light without colours", modalIsOpen() && g_far.commands == before);
  tap(446, 50); runFar(300);
  tap(120, 90); runFar(300); shot(dir, "light_slider");
  tap(105, 102); runFar(300); shot(dir, "light_colour");
  tap(32 + 311 * 2 / 3, 76 + 1); runFar(200);
  printf("      %s\n", g_far.last.c_str());
  expect("a colour goes to the other gateway", g_far.commands == before + 1 && g_far.last.rfind("40:15:0:", 0) == 0 &&
         (light().rgb & 0xFF) > 0xF0 && (light().rgb >> 16) < 0x10);
  runFar(3500); shot(dir, "light_colour_set");
  expect("and its state comes back", tftRemoteRead(1, 40, s) && s.rgb == light().rgb);
  before = g_far.commands;
  s_tx = 60; s_ty = 90; s_touch = true; runFar(100);
  for (int i = 0; i < 40; ++i) { s_tx = 60 + 6 * i; s_ty = 90 + i; runFar(50); }
  s_touch = false; runFar(500);
  expect("a few commands while the finger moves", g_far.commands - before >= 4 && g_far.commands - before <= 7);
  expect("the last colour is the one that stays", tftRemoteRead(1, 40, s) && s.rgb == light().rgb && (s.rgb & 0xFF) > 0xF0);
  runFar(3000);
  tap(400, 76 + 180); runFar(300);                      // White
  before = g_far.commands;
  tap(32 + 234, 76 + 41); runFar(300);
  printf("      %s\n", g_far.last.c_str());
  expect("white with its temperature", g_far.commands == before + 1 && g_far.last == "40:16:75:75" && light().cct == 75);
  runFar(3000); shot(dir, "light_white");
  light().rgb = 0x00FF00; light().v[0] = 0; light().v[1] = 40; runFar(1500); shot(dir, "light_followed");
  g_far.allowed = false;
  tap(200, 100); runFar(600); shot(dir, "light_refused");
  runFar(3500); shot(dir, "light_refused_back");
  expect("refused: nothing changes", light().rgb == 0x00FF00);
  g_far.allowed = true;
  light().online = false; runFar(1500); before = g_far.commands; shot(dir, "light_offline");
  tap(200, 100); runFar(300); expect("nothing to a light that is offline", g_far.commands == before);
  light().online = true; runFar(1500);
  light().can_color = false; runFar(1500);
  expect("closes when it has no colours any more", !modalIsOpen());
  light().can_color = true; runFar(1500);
  // opened and closed many times: no memory is left behind
  lv_mem_monitor_t m0, m1;
  for (int i = 0; i < 25; ++i) {
    tap(120, 90); runFar(200); tap(105, 102); runFar(200); tap(446, 50); runFar(200);
    if (i == 4) lv_mem_monitor(&m0);
  }
  lv_mem_monitor(&m1);
  expect("closed, and no memory left behind", !modalIsOpen() && m1.free_size + 512 >= m0.free_size);
  g_far.commands = 3;

  // the Devices page: all channels of the other gateway, also those on no tile
  nav(2); runFar(300); shot(dir, "browse_devices");
  tap(263, 53); runFar(300); shot(dir, "browse_gateways");
  tap(200, 96); runFar(100); shot(dir, "browse_loading");
  runFar(2500); shot(dir, "browse_channels");
  expect("all 14 channels have a state", [&] {
    for (auto& x : g_far.ch) if (!tftRemoteRead(1, x.s.ch, s) || s.kind != x.s.kind) return false;
    return g_far.ch.size() == 14; }());
  before = g_far.commands; const bool lamp = g_far.ch[0].s.on;
  tap(200, 96); runFar(600);
  expect("a tap on a row switches it there", g_far.commands == before + 1 && g_far.ch[0].s.on != lamp);
  tap(448, 53); runFar(300); shot(dir, "browse_channels2");
  tap(200, 96); runFar(300);
  tap(448, 53); runFar(300); tap(448, 53); runFar(300); shot(dir, "browse_channels4");
  nav(0); runFar(1000);
  expect("only the tiles' channels after leaving", tftRemoteRead(1, 0, s) && !tftRemoteRead(1, 10, s));
  // a gateway with more channels than one display can follow
  const auto few = g_far.ch;
  for (int ch = 100; ch < 190; ++ch) far(ch, TFT_CK_DIMMER, "Dużo", false, 0xFF, ch - 100, 0);
  nav(2); runFar(200); tap(263, 53); runFar(200); tap(200, 96); runFar(6000);
  tap(396, 53); runFar(5000); shot(dir, "browse_many_last");
  expect("the last of 104 channels", tftRemoteRead(1, 189, s) && s.v[0] == 89.0f && !tftRemoteRead(1, 110, s));
  g_far.ch = few;
  // the web editor asks for a list at the same moment
  tap(50, 53); runFar(300); tap(200, 96); tftRemoteRequestList(2); runFar(9000);
  expect("the web editor in between: asks again", tftRemoteListState(1) == TFT_REMOTE_LIST_READY);
  shot(dir, "browse_back_to_14");
  lv_mem_monitor(&m0);
  for (int i = 0; i < 10; ++i) { tap(50, 53); runFar(200); tap(200, 96); runFar(1500); }
  lv_mem_monitor(&m1);
  expect("no memory left behind", m1.free_size + 512 >= m0.free_size);
  g_far.alive = false; runFar(60000); tap(5, 5); runFar(300); shot(dir, "browse_lost");
  g_far.alive = true; runFar(35000); shot(dir, "browse_found");
  tap(50, 53); runFar(300); g_far.alive = false; tftRemoteSetHosts(hosts);
  nav(1); runFar(200); g_far.alive = true; runFar(35000);
  g_far.commands = 3;

  nav(1); g_far.alive = false;
  runFar(60000); tap(5, 5); runFar(300); shot(dir, "lost");
  expect("a lost gateway shows", trouble("no connection"));
  g_far.packets = 0; tap(80, 90); runFar(200); shot(dir, "lost_tap");
  expect("a tap on it isn't sent", !tftRemoteWaiting(1, 0) && g_far.commands == 3);
  tftRemoteRequestList(1); runFar(2000);
  expect("no list from a lost gateway", tftRemoteListState(1) == TFT_REMOTE_LIST_FAILED);
  delete g_far_source; g_far_source = new z2s_share::Source(g_far);   // restarted
  g_far.wire.clear(); g_far.alive = true; g_far.ch[0].s.on = true;
  runFar(35000);
  expect("back again after its restart", trouble(nullptr) && tftRemoteRead(1, 0, s) && s.on);

  g_far.old = true;
  runFar(35000); expect("old firmware there", trouble("old firmware there"));
  g_far.old = false; runFar(65000); expect("and updated", trouble(nullptr));

  for (auto& p : c.pages) for (auto& sl : p.slots) sl.gateway = 0;
  tftConfigCommit(c); tftRemoteLayoutChanged(); runFar(1000);
  expect("nothing shown: the other gateway stops", g_far_source->watchers() == 0 && !tftRemoteInUse(1));
  printf("\nremote errors: %d\n", errors);
  return errors ? 1 : 0;
}

// Table and calendar blocks: "./z2s_tft_sim out grid"
static int gridScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto pixel = [](int x, int y) { lv_refr_now(nullptr); return s_fb[y * W + x]; };
  setenv("TZ", "UTC", 1);
  g_now = 1798243140;                                  // 2026-12-25 23:59:00 UTC
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (auto& p : c.pages) p.template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  simLuaLoad("lua/grid.lua");
  tftLpRequestShow(6, true); run(600);
  auto next = [&]() { simLuaEvent("tick1"); run(600); };
  next(); shot(dir, "table_columns"); tap(300, 160);   // row and column in the log
  next(); shot(dir, "table_hours");
  next(); shot(dir, "table_widths");
  next(); shot(dir, "table_tight");

  next(); shot(dir, "calendar");
  tap(304, 192);                                       // a day
  const auto day25 = pixel(295, 187);
  g_now += 120; run(1500); shot(dir, "calendar_next_day");
  expect("today moves on at midnight", pixel(295, 187) != day25);
  tap(450, 50); shot(dir, "calendar_next_month");
  tap(450, 50); tap(30, 50); tap(30, 50); tap(30, 50); shot(dir, "calendar_prev_month");
  tap(240, 50); shot(dir, "calendar_back");
  tap(450, 50); run(125000); tap(10, 5); shot(dir, "calendar_timeout");
  swipe(300, 150, 180, 150); shot(dir, "calendar_swiped"); swipe(180, 150, 300, 150);
  for (const char* n : {"calendar3", "calendar_two", "calendar4", "calendar_small"}) { next(); shot(dir, n); }

  tftLpRequestShow(7, true); run(600); shot(dir, "table_long");
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);
  printf("  LVGL memory: %u of %u B used\n", (unsigned)(m0.total_size - m0.free_size), (unsigned)m0.total_size);
  for (int i = 0; i < 40; ++i) { tftLpRequestShow(6 + i % 2, true); run(400); }
  tftLpRequestShow(7, true); run(600);
  lv_mem_monitor(&m1);
  expect("40 page changes leave no memory behind", m1.free_size + 512 >= m0.free_size);
  simLuaLoad("../lua/calendar.lua");                   // the example of the user guide
  tftLpRequestShow(4, true); run(600);
  tap(230, 194); shot(dir, "calendar_example");
  g_now = 0;
  printf("\ngrid errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Tables as one surface: gap, pad 0, 24 x 18 cells: "./z2s_tft_sim out surface".
// With SIM_SMALL_PSRAM=1 the board has 2 MB of PSRAM: the big table is refused.
static int surfaceScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  // the page area as drawn, below the top bar
  auto grab = []() {
    lv_refr_now(nullptr);
    return std::vector<uint16_t>(s_fb + 32 * W, s_fb + (32 + 244) * W);
  };
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (auto& p : c.pages) p.template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  simLuaLoad("lua/surface.lua");
  tftLpRequestShow(1, true); run(600);
  if (getenv("SIM_SMALL_PSRAM")) {
    TftLpBlock b;
    expect("2 MB of PSRAM: no big table", !tftLpCopyBlock(1, 0, b));
    expect("and a page of about 40 KB", tftLpPageSize() < 40000);
    return errors || simLuaErrors() ? 1 : 0;
  }
  auto next = [&]() { simLuaEvent("tick1"); run(600); };
  auto surface = [&](const std::vector<uint16_t>& px) {   // the three colours of the cells only
    std::set<uint16_t> seen(px.begin(), px.end());
    return seen.size();
  };
  const auto one = grab(); shot(dir, "surface_one");
  printf("  colours: %u\n", (unsigned)surface(one));
  expect("one table covers the page to the last pixel", surface(one) == 3);
  tap(475, 32 + 240);                                  // the last cell, in the log
  next();
  const auto six = grab(); shot(dir, "surface_six");
  expect("six tables too, without seams", surface(six) == 3);
  next(); shot(dir, "surface_gap2");
  next(); shot(dir, "surface_gap16");
  next(); shot(dir, "surface_twelve");
  lv_mem_monitor_t m;
  lv_mem_monitor(&m);
  expect("twelve big tables leave the display some memory", m.free_biggest_size > 20000);
  next(); shot(dir, "surface_again");
  expect("an update moves the cells", grab() != one && surface(grab()) == 3);
  // a script that sends every 50 ms: drawn about 10 times a second
  simLuaEvent("tick1");
  int drawn = 0;
  auto last = grab();
  for (int i = 0; i < 200; ++i) {
    run(10);
    auto now = grab();
    if (now != last) ++drawn;
    last = now;
  }
  printf("  drawn in 2 s: %d\n", drawn);
  expect("up to 10 drawings a second", drawn >= 12 && drawn <= 20);
  printf("\nsurface errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Canvas blocks: "./z2s_tft_sim out canvas". With SIM_SMALL_PSRAM=1 the board has
// 2 MB of PSRAM: fewer shapes.
static int canvasScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto pixel = [](int x, int y) { lv_refr_now(nullptr); return s_fb[y * W + x]; };
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (auto& p : c.pages) p.template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  simLuaLoad("lua/canvas.lua");
  tftLpRequestShow(1, true); run(600); shot(dir, "canvas_shapes");
  expect("0, 0 is the corner of the page", pixel(10, 32 + 10) != pixel(9, 32 + 9) && pixel(9, 32 + 10) == pixel(9, 32 + 9));
  for (int i = 0; i < 2; ++i) {                        // a double tap, in the log
    s_tx = 310; s_ty = 32 + 35; s_touch = true; run(60);
    s_touch = false; run(120);
  }
  run(400);
  auto next = [&]() { simLuaEvent("tick1"); run(600); };
  const uint16_t before = pixel(20, 32 + 20);
  next(); expect("wrong shapes change nothing", pixel(20, 32 + 20) == before);
  next(); shot(dir, "canvas_many");
  TftLpBlock b;
  tftLpCopyBlock(1, 0, b);
  if (getenv("SIM_SMALL_PSRAM")) {
    expect("2 MB of PSRAM: 80 shapes at most", b.u.canvas.n < 80);
    expect("and a page of about 40 KB", tftLpPageSize() < 40000);
    return errors || simLuaErrors() ? 1 : 0;
  }
  expect("180 shapes", b.u.canvas.n == 180);

  tftLpRequestShow(2, true); run(600); shot(dir, "canvas_plan");
  // the block starts at 4 + 119 = 123, 36
  const uint16_t off = pixel(123 + 215 - 12, 36 + 75);
  tap(123 + 215, 36 + 75); shot(dir, "canvas_plan_tapped");
  expect("a tap on a lamp turns it on", pixel(123 + 215 - 12, 36 + 75) != off);
  tap(123 + 215 + 24, 36 + 75);                        // beside the lamp, near enough
  expect("and one just beside it", pixel(123 + 215 - 12, 36 + 75) == off);
  tap(123 + 100, 36 + 40);                             // room1
  tap(123 + 206, 36 + 180);                            // the pipe
  tap(123 + 300, 36 + 60);                             // nothing: nil
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);
  for (int i = 0; i < 40; ++i) { tftLpRequestShow(1 + i % 2, true); run(400); }
  lv_mem_monitor(&m1);
  expect("40 page changes leave no memory behind", m1.free_size + 512 >= m0.free_size);
  tftLpRequestShow(1, true); run(600);
  next(); shot(dir, "canvas_empty");
  next(); shot(dir, "canvas_twelve");
  lv_mem_monitor(&m0);
  printf("  LVGL memory: %u of %u B used\n", (unsigned)(m0.total_size - m0.free_size), (unsigned)m0.total_size);
  expect("twelve full canvases leave the display some memory", m0.free_biggest_size > 20000);
  printf("\ncanvas errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Small animations: "./z2s_tft_sim out anim"
static int animScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto sent = [](uint32_t ms) { const uint32_t p = s_sent_px; run(ms); return s_sent_px - p; };
  auto pixel = [](int x, int y) { lv_refr_now(nullptr); return s_fb[y * W + x]; };
  auto flags = [](uint8_t set, uint8_t clear) {
    TftConfigFile c;
    tftConfigCopyOut(c);
    c.display.flags = (c.display.flags | set) & ~clear;
    tftConfigCommit(c);
    run(600);
  };

  // page tile (dimmer): the bar passes the middle on its way
  demoLayout();
  run(600);
  nav(1);
  const int BX = 244 + 114, BY = 32 + 8 + 110 - 9;      // middle of the bar
  const uint16_t on = pixel(BX, BY);
  setV(4, 0, 10); run(350);
  const uint16_t off = pixel(BX, BY);
  expect("the bar ends at the new value", on != off);
  run(1000); setV(4, 0, 100);
  while (pixel(BX - 60, BY) == off && s_ms % 5000) run(10);
  shot(dir, "bar_glides");
  expect("the bar is on its way", pixel(BX + 90, BY) == off);
  run(400); shot(dir, "bar_there");
  expect("the bar arrives", pixel(BX + 90, BY) == on);

  // thermostat arc, then a drag that starts during a glide
  tap(124, 32 + 181); run(300); shot(dir, "arc_before");
  setV(3, 1, 12.0f); run(250); shot(dir, "arc_glides"); run(500); shot(dir, "arc_there");
  const uint32_t rest = sent(900);
  expect("nothing is redrawn after the glide", rest < 20000);
  tap(431, 50); run(300);

  // slider: "50%" glides, a drag right after it wins
  tap(360, 32 + 63); run(300);
  s_tx = 240; s_ty = 232; s_touch = true; run(60); s_touch = false; run(80);
  shot(dir, "slider_glides");
  s_tx = 390; s_ty = 26 + 139; s_touch = true; run(700); s_touch = false; run(400);
  shot(dir, "slider_dragged");
  expect("the dragged value is sent and kept", findCh(4)->s.v[0] > 80 && findCh(4)->s.v[0] < 100);
  tap(431, 50); run(300);

  // banner
  nav(0);
  luaMsg("ZALANIE! Czujnik w łazience wykrył wodę", TFT_LUA_ALERT);
  const uint16_t bar = pixel(300, 2);
  for (int i = 0; i < 50 && pixel(300, 2) == bar; ++i) run(10);
  shot(dir, "banner_slides"); expect("the banner comes from the top", pixel(300, 2) != bar);
  run(400); shot(dir, "banner_there");
  expect("and leaves the top bar free", pixel(300, 2) == bar);
  run(21000);

  // icons
  TftConfigFile c;
  tftConfigSetDefaults(c);
  c.pages[0].template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  run(600);
  simLuaLoad("lua/anim.lua");
  tftLpRequestShow(1, true); run(600);
  for (int i = 0; i < 8; ++i) {
    char n[16];
    snprintf(n, sizeof(n), "icons%d", i);
    run(200); shot(dir, n);
  }
  uint32_t px = sent(4000);
  printf("  icons: %u px/s = %u ms of SPI per second at 40 MHz\n", px / 4, px / 4 * 16 / 40000);
  expect("icons move", px > 100000);
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);
  for (int i = 0; i < 40; ++i) { simLuaEvent("tick1"); run(300); }
  lv_mem_monitor(&m1);
  expect("40 redraws leave no memory behind", m1.free_size + 512 >= m0.free_size);
  run(300);

  // rest: dimmed, asleep, switched off
  run(62000); shot(dir, "icons_dimmed");
  expect("still while dimmed", sent(5000) < 60000);
  run(250000);
  expect("still while asleep", sent(5000) == 0);
  tap(240, 160); tftLpRequestShow(1, true); run(600);
  expect("moving again after the wake-up", sent(4000) > 100000);
  flags(TFT_DISP_FLAG_NO_ANIM, 0);
  tftLpRequestShow(1, true); run(600); shot(dir, "icons_off");
  expect("still when switched off", sent(4000) < 60000);
  flags(0, TFT_DISP_FLAG_NO_ANIM);
  tftLpRequestShow(1, true); run(600);
  expect("moving when switched on", sent(4000) > 100000);

  printf("\nanimation errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Animated weather images: "./z2s_tft_sim out weather". With "frames" added
// it saves every icon at 20 fps instead, to look at or to make a GIF from.
static int weatherScreens(const char* dir, bool frames) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto sent = [](uint32_t ms) { const uint32_t p = s_sent_px; run(ms); return s_sent_px - p; };
  static uint16_t kept[W * H];
  auto keep = []() { lv_refr_now(nullptr); memcpy(kept, s_fb, sizeof(kept)); };
  auto awake = []() { tap(470, 10); };
  // Pixels that changed, without the top bar and its clock. LVGL rounds the
  // edges of a turned image differently when it draws a smaller area: a step
  // or two per colour are no change.
  auto diff = []() {
    lv_refr_now(nullptr);
    int n = 0;
    for (int i = 26 * W; i < W * H; ++i) {
      const int a = kept[i], b = s_fb[i];
      n += abs((a >> 11) - (b >> 11)) > 2 || abs((a >> 5 & 63) - (b >> 5 & 63)) > 2 ||
           abs((a & 31) - (b & 31)) > 2;
    }
    return n;
  };
  TftConfigFile c;
  tftConfigSetDefaults(c);
  c.pages[0].template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  run(600);
  simLuaLoad("lua/weather_anim.lua");
  simLuaEvent("tick1");
  tftLpRequestShow(1, true); run(600);
  char n[24];

  if (frames) {
    for (int g = 0; g < 5; ++g) {
      awake();
      while (s_ms % 12000) run(10);              // every group from the same moment
      for (int i = 0; i < 120; ++i) { snprintf(n, sizeof(n), "g%d_%03d", g, i); shot(dir, n); run(50); }
      simLuaEvent("tick1"); run(300);
    }
    return 0;
  }

  // Only what moved is drawn again: does that ever differ from a full redraw?
  int ghosts = 0, still = 0;
  for (int round = 0; round < 2; ++round) {
    for (int g = 0; g < 5; ++g) {
      if (round || g) { simLuaEvent(round ? "tick2" : "tick1"); run(400); }
      awake();
      snprintf(n, sizeof(n), "%s%d", round ? "sizes" : "icons", g);
      shot(dir, n);
      for (int i = 0; i < 60; ++i) {
        run(70); keep();
        lv_obj_invalidate(lv_screen_active());
        const int d = diff();
        if (d > 2) { ghosts++; if (ghosts < 4) printf("    %s: %d px differ\n", n, d); }
      }
      keep(); run(350);
      still += diff() == 0;
      const uint32_t px = sent(12000) / 12;
      printf("  %s: %u px/s = %u ms of SPI per second at 40 MHz\n", n, px, px * 16 / 40000);
    }
    simLuaEvent("tick4"); simLuaEvent("tick4");  // back to the first icons
  }
  expect("no traces of earlier frames", ghosts == 0);
  expect("every page moves", still == 0);

  lv_mem_monitor_t m0, m1;
  simLuaEvent("tick1"); run(300);
  lv_mem_monitor(&m0);
  for (int i = 0; i < 40; ++i) { simLuaEvent("tick1"); run(200); awake(); }
  lv_mem_monitor(&m1);
  expect("40 redraws leave no memory behind", m1.free_size + 512 >= m0.free_size);

  // the limits: ten icons on a page, four of them redrawn as a whole
  auto moved = [&](int x1, int y1, int x2, int y2) {
    keep();
    for (int t = 0; t < 1500; t += 50) {
      run(50); lv_refr_now(nullptr);
      for (int y = y1; y < y2; ++y) {
        if (memcmp(kept + y * W + x1, s_fb + y * W + x1, (x2 - x1) * 2)) return true;
      }
    }
    return false;
  };
  awake(); simLuaEvent("tick5"); run(300); shot(dir, "limit");
  const int row = (H - 32 - 36) / 4;             // height of a grid row, about
  expect("the fourth bell moves", moved(364, 34, 476, 30 + row));
  expect("the fifth bell stays still", !moved(4, 36 + row, 116, 28 + 2 * row));
  expect("the sixth weather icon moves", moved(345, 40 + 2 * row, 400, 24 + 4 * row));
  expect("the seventh stays still", !moved(415, 40 + 2 * row, 470, 24 + 4 * row));
  for (const char* t : {"tick6", "tick7"}) {
    awake(); simLuaEvent(t); run(300); shot(dir, t[4] == '6' ? "ten" : "forecast");
    for (int i = 0; i < 60; ++i) {
      run(70); keep();
      lv_obj_invalidate(lv_screen_active());
      const int d = diff();
      if (d > 4) { ghosts++; printf("    %s: %d px differ\n", t, d); }
    }
    const uint32_t px = sent(12000) / 12;
    printf("  %s: %u px/s = %u ms of SPI per second at 40 MHz\n", t[4] == '6' ? "ten icons" : "forecast",
           px, px * 16 / 40000);
  }
  expect("no traces with many icons", ghosts == 0);

  // at rest the plain image shows, the same as without anim
  auto flags = [](uint8_t set, uint8_t clear) {
    TftConfigFile f;
    tftConfigCopyOut(f);
    f.display.flags = (f.display.flags | set) & ~clear;
    tftConfigCommit(f);
    run(600);
    tftLpRequestShow(1, true); run(600);
  };
  int other = 0;
  for (int g = 0; g < 5; ++g) {
    awake();
    simLuaEvent("tick4"); simLuaEvent("tick4");
    for (int i = 0; i <= g; ++i) simLuaEvent("tick1");
    run(300);
    flags(TFT_DISP_FLAG_NO_ANIM, 0);
    keep();
    simLuaEvent("tick4");                        // anim = false
    for (int i = 0; i <= g; ++i) simLuaEvent("tick1");
    run(300);
    const int d = diff();
    if (d) printf("    group %d: %d px differ\n", g, d);
    other += d;
    simLuaEvent("tick4");
    flags(0, TFT_DISP_FLAG_NO_ANIM);
  }
  expect("switched off = the plain images", other == 0);

  simLuaEvent("tick4"); simLuaEvent("tick4"); simLuaEvent("tick1"); run(300); awake();
  simLuaEvent("tick3"); run(3000); shot(dir, "stale");
  expect("and still moves", sent(4000) > 60000);
  run(62000);
  expect("still while dimmed", sent(5000) < 60000);

  printf("\nweather animation errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Uploaded pictures: "./z2s_tft_sim out image"
extern size_t g_sim_img_ram;          // tft_images.cpp: free PSRAM and LittleFS
extern size_t g_sim_img_fs;
extern size_t g_sim_img_fs_total;
extern int    g_sim_img_low;

// A test picture as the browser sends it: a ring with a bar, on nothing
// (alpha) or on a colour gradient
static const char* upload(const char* name, int w, int h, bool alpha, int packed = 0) {   // 1 = compressed, 2 = and damaged, 3 = and cut
  TftImageInfo i;
  snprintf(i.name, sizeof(i.name), "%s", name);
  i.w = w; i.h = h; i.alpha = alpha;
  if (const char* e = tftImageCheck(i)) return e;
  uint8_t* px = tftImageAlloc(i.bytes());
  const float r = (w < h ? w : h) / 2.0f;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const float dx = x + 0.5f - w / 2.0f, dy = y + 0.5f - h / 2.0f, d = sqrtf(dx * dx + dy * dy);
      const float edge = fminf(r - d, d - r * 0.72f);               // the ring, smooth edges
      const float bar  = fminf(r * 0.12f - fabsf(dx), r * 0.5f - fabsf(dy));
      const float a = fmaxf(0.0f, fminf(1.0f, fmaxf(edge, bar) + 0.5f));
      const int bg[3] = {x * 31 / w, y * 40 / h, 12}, fg[3] = {2, 52, 8};   // 5, 6, 5 bits
      int c[3];
      for (int k = 0; k < 3; ++k) c[k] = alpha ? fg[k] : static_cast<int>(bg[k] + (fg[k] - bg[k]) * a);
      const uint16_t p = static_cast<uint16_t>(c[0] << 11 | c[1] << 5 | c[2]);
      memcpy(px + (y * w + x) * 2, &p, 2);
      if (alpha) px[w * h * 2 + y * w + x] = static_cast<uint8_t>(a * 255);
    }
  }
  if (packed) {
    uLongf n = compressBound(i.bytes());
    uint8_t* z = tftImageAlloc(n);
    compress2(z, &n, px, i.bytes(), 6);
    if (packed == 2) memset(z + n / 2, 0xFF, n - n / 2);   // the CRC of the file is fine
    if (packed == 3) { n /= 2; }
    tftImageFree(px);
    px = z;
    i.packed = n;
    if (const char* e = tftImageCheck(i)) { tftImageFree(px); return e; }
  }
  const char* e = tftImageSubmit(i, px);
  if (e) tftImageFree(px);
  return e;
}

// Fine grid, colours, backgrounds, fonts, texts, touch and z2s.after: "./z2s_tft_sim out look"
static int lookScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  tftImagesBegin();
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (auto& p : c.pages) p.template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  expect("a background picture", !upload("back", 480, 244, false)); run(1500);
  expect("a logo", !upload("logo", 120, 120, true)); run(1500);
  simLuaLoad("lua/look.lua");
  tftLpRequestShow(6, true); run(600);
  auto next = [&]() { simLuaEvent("tick1"); run(900); };
  for (const char* n : {"look_grid12", "look_grid8", "look_background", "look_panels", "look_text",
                        "look_fit", "look_mono", "look_fonts", "look_symbols", "look_symbols2"}) {
    next(); shot(dir, n);
  }
  printf("  -- touch --\n");
  tftLpRequestShow(8, true); run(600);
  tap(100, 100); run(400);
    s_tx = 100; s_ty = 100;
  for (int k = 0; k < 2; ++k) { s_touch = true; run(60); s_touch = false; run(80); }   // double tap
  run(600);
  s_touch = true; run(900); s_touch = false; run(400);                                 // hold
  swipe(300, 100, 100, 100); swipe(100, 100, 300, 100); swipe(200, 200, 200, 90); swipe(200, 90, 200, 220);
  shot(dir, "look_touch");
  simLuaEvent("check_touch");
  run(1500);
  simLuaEvent("check_timers");
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);
  for (int i = 0; i < 40; ++i) { tftLpRequestShow(6 + i % 3, true); run(400); }
  tftLpRequestShow(8, true); run(600);
  lv_mem_monitor(&m1);
  expect("40 page changes leave no memory behind", m1.free_size + 512 >= m0.free_size);
  printf("\nlook errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Lua pages without the bars: "./z2s_tft_sim out full"
extern std::string g_lua_printed;
static uint32_t fbSum() {
  lv_refr_now(nullptr);
  uint32_t h = 2166136261u;
  for (int i = 0; i < W * H; ++i) h = (h ^ s_fb[i]) * 16777619u;
  return h;
}
static int fullScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (auto& p : c.pages) p.template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  simLuaLoad("lua/full.lua");
  // the top bar is there when its left end has its colour, the lower one likewise
  constexpr uint16_t BAR = (0x10 >> 3) << 11 | (0x16 >> 2) << 5 | (0x1E >> 3);
  auto bars = []() {
    lv_refr_now(nullptr);
    return (s_fb[3 * W + 3] == BAR ? 1 : 0) | (s_fb[(H - 3) * W + 3] == BAR ? 2 : 0);
  };
  auto show = [](int page) { tftLpRequestShow(page, true); run(700); };
  auto printed = []() { simLuaTaps(); std::string s; s.swap(g_lua_printed); return s; };
  const int want[] = {3, 0, 2, 1, 1};
  for (int p = 1; p <= 5; ++p) {
    show(p);
    char name[32];
    snprintf(name, sizeof(name), "full_%d", p);
    shot(dir, name);
    expect(name, bars() == want[p - 1]);
  }
  show(2); run(3000); printed();
  tap(470, 5);
  expect("a tap in the corner goes to the script, whole screen", printed() == "tap\t2\tc\tcorner\t470\t5\n" && bars() == 0);
  swipe(300, 100, 100, 100);
  expect("a swipe goes to the script", printed() == "swipe\t2\tleft\n" && bars() == 0);
  swipe(240, 100, 240, 220);
  expect("down from the middle too", printed() == "swipe\t2\tdown\n" && bars() == 0);
  swipe(240, 31, 240, 90);
  expect("just below the edge zone: the script's", printed() == "swipe\t2\tdown\n" && bars() == 0);
  swipe(240, 28, 240, 90);
  expect("inside it: the bars", printed().empty() && bars() == 3);
  run(5600);
  swipe(240, 291, 240, 220);
  expect("the same at the lower edge", printed().empty() && bars() == 3);
  run(5600);
  swipe(240, 4, 240, 90); shot(dir, "full_peek");
  expect("from the upper edge: the bars, nothing for the script", printed().empty() && bars() == 3);
  run(5600);
  expect("they go by themselves", bars() == 0);
  swipe(100, 316, 110, 220);
  expect("from the lower edge", printed().empty() && bars() == 3);
  tap(240, 160);
  expect("a tap on the page closes them, and is no tap", printed().empty() && bars() == 0);
  tap(240, 160);
  expect("the next one is", !printed().empty() && bars() == 0);
  swipe(240, 4, 240, 90); tap(48 + 96, 300); run(300);
  expect("Pages: the next page, one bar", bars() == 3);
  run(5600);
  expect("page 3 has only the lower bar", bars() == 2);
  show(2); swipe(240, 4, 240, 90); tap(48, 300); run(300);
  expect("Home keeps both", bars() == 3);
  run(6000);
  expect("for good", bars() == 3);

  show(6); printed(); shot(dir, "full_controls");
  const uint32_t before = fbSum();
  swipe(300, 312, 300, 200); printed(); run(5600);
  expect("the swipe over a slider changes nothing", fbSum() == before && printed().empty());
  swipe(420, 312, 420, 200); printed(); run(5600);
  expect("nor over a colour", fbSum() == before && printed().empty());
  swipe(300, 200, 300, 120); run(800);
  expect("a slider still works", printed().find("set\t6\ts") == 0);
  show(8); printed(); shot(dir, "full_slider100");
  swipe(62, 26, 62, 150); run(800);
  expect("a slider at 100 close to the edge can be pulled down", printed().find("set\t8\tv0") == 0 && bars() == 0);
  swipe(300, 26, 300, 120);
  expect("beside it the bars come", printed().empty() && bars() == 3);
  run(5600);
  show(7); shot(dir, "full_grid12");

  lv_mem_monitor_t m0, m1;
  show(2); lv_mem_monitor(&m0);
  for (int i = 0; i < 40; ++i) show(1 + i % 6);
  show(2); lv_mem_monitor(&m1);
  expect("40 page changes leave no memory behind", m1.free_size + 512 >= m0.free_size);
  tftLpClearPage(2); run(600);
  expect("an empty page has the bars", bars() == 3);
  printf("\nfull errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Dimming hours and z2s.tft_brightness()
static int brightScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s (backlight %u%%)\n", ok ? "ok" : "FAILED", what, g_backlight);
    if (!ok) errors++;
  };
  static_assert(tftInQuarters(88, 24, 22 * 60) && tftInQuarters(88, 24, 1439) && tftInQuarters(88, 24, 0) &&
                tftInQuarters(88, 24, 359) && !tftInQuarters(88, 24, 360) && !tftInQuarters(88, 24, 1319), "over midnight");
  static_assert(tftInQuarters(4, 8, 60) && !tftInQuarters(4, 8, 59) && !tftInQuarters(4, 8, 120), "within a day");
  static_assert(!tftInQuarters(0, 0, 0) && !tftInQuarters(40, 40, 600), "equal = never");

  const time_t now = time(nullptr);
  struct tm t{};
  localtime_r(&now, &t);
  const uint8_t q = static_cast<uint8_t>((t.tm_hour * 60 + t.tm_min) / 15);
  auto hours = [](int from, int to, uint16_t sleep_s) {
    TftConfigFile c;
    tftConfigCopyOut(c);
    c.display.dim2_brightness = 4;
    c.display.dim2_from = static_cast<uint8_t>((from + 96) % 96);
    c.display.dim2_to = static_cast<uint8_t>((to + 96) % 96);
    c.display.sleep_timeout_s = sleep_s;
    tftConfigCommit(c);
    run(600);
  };
  auto wake = []() { tap(240, 160); };
  auto event = [](const char* e) { simLuaEvent(e); run(2000); };

  hours(q - 2, q + 2, 0);
  expect("active as before", g_backlight == 85);
  run(63000); shot(dir, "bright_in_hours");
  expect("dimmed within the hours", g_backlight == 4);
  hours(q + 2, q - 2, 0); run(2000);
  expect("dimmed outside them", g_backlight == 15);
  hours(q, q, 0); run(2000);
  expect("equal hours: not used", g_backlight == 15);
  hours(q - 2, q + 2, 0); run(2000);
  expect("the hours begin while dimmed", g_backlight == 4);

  simLuaLoad("lua/bright.lua");
  event("dark");    expect("a script goes before the hours", g_backlight == 2);
  event("light");   expect("over 100 is 100", g_backlight == 100);
  event("partly");  expect("false: the setting again", g_backlight == 4);
  wake();           expect("active level of the script", g_backlight == 100);
  event("low");     expect("active is at least 10", g_backlight == 10);
  event("wrong");   expect("errors change nothing", g_backlight == 10);
  event("setting"); expect("everything as in the settings", g_backlight == 85);

  hours(q, q, 120);
  run(123000);      expect("night clock", g_backlight == 3);
  event("light");   expect("its level from the script", g_backlight == 20); shot(dir, "bright_clock");
  event("black");   expect("0: black", g_backlight == 0); shot(dir, "bright_black");
  event("light");   expect("the clock is back", g_backlight == 20); shot(dir, "bright_clock_back");
  wake();           expect("awake", g_backlight == 100);
  simLuaLoad("lua/bright.lua"); run(600);
  expect("a new script begins with the settings", g_backlight == 85);
  printf("\nbright errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

static int imageScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto refused = [&](const char* what, const char* e) {
    printf("  %s: %s (%s)\n", e ? "ok" : "FAILED", what, e ? e : "accepted");
    if (!e) errors++;
  };
  auto sent = [](uint32_t ms) { const uint32_t p = s_sent_px; run(ms); return s_sent_px - p; };
  auto lit = []() {                                        // where the picture is
    lv_refr_now(nullptr);
    int x0 = W, y0 = H, x1 = -1, y1 = -1;
    for (int i = 0; i < W * H; ++i) if (s_fb[i]) {
      x0 = LV_MIN(x0, i % W); x1 = LV_MAX(x1, i % W); y0 = LV_MIN(y0, i / W); y1 = LV_MAX(y1, i / W);
    }
    return lv_area_t{x0, y0, x1, y1};
  };
  auto settings = [](uint8_t saver, uint8_t night, uint8_t set, uint8_t clear) {
    TftConfigFile c;
    tftConfigCopyOut(c);
    c.display.saver_image = saver;
    c.display.night_brightness = night;
    c.display.flags = (c.display.flags | set) & ~clear;
    tftConfigCommit(c);
    run(600);
  };
  auto sleep = []() { run(301000); };
  auto wake  = []() { tap(240, 160); };

  // ---- store -------------------------------------------------------------
  tftImagesBegin();
  refused("a bad name", upload("Logo!", 10, 10, false));
  refused("no name", upload("", 10, 10, false));
  refused("too wide", upload("wide", 481, 10, false));
  expect("a logo", !upload("logo", 120, 120, true));
  refused("a second upload while the first is stored", upload("photo", 20, 20, false));
  run(600);
  expect("stored in slot 1", tftImageFind("logo") == 1);
  expect("a full-screen photo", !upload("photo", 480, 320, false)); run(1500);
  expect("stored in slot 2", tftImageFind("photo") == 2);
  g_sim_img_fs = 300 * 1024;
  expect("another one", !upload("big2", 480, 320, true)); run(300);
  TftImagesStatus st;
  tftImagesStatus(st);
  expect("not stored: file system full", !tftImageFind("big2") && !st.busy && st.error[0]);
  g_sim_img_fs = 3000 * 1024;
  expect("again with space", !upload("big2", 480, 320, true)); run(1500);
  refused("over 1 MB in total", upload("big3", 480, 320, true));
  expect("delete", tftImageDelete(3)); run(100);
  expect("deleted", !tftImageFind("big2"));

  // ---- image blocks ------------------------------------------------------
  TftConfigFile c;
  tftConfigSetDefaults(c);
  c.pages[0].template_id = c.pages[1].template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  run(600);
  simLuaLoad("lua/image.lua");
  tftLpRequestShow(1, true); run(800); shot(dir, "blocks");
  expect("late upload", !upload("later", 60, 60, true)); run(800);
  shot(dir, "blocks_late_upload");
  simLuaEvent("tick1"); run(600); shot(dir, "blocks_changed");
  tftLpRequestShow(2, true); run(800); shot(dir, "full_page");
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);
  for (int i = 0; i < 40; ++i) { tftLpRequestShow(1 + i % 2, true); run(400); }
  lv_mem_monitor(&m1);
  expect("40 page changes leave no memory behind", m1.free_size + 512 >= m0.free_size);
  expect("replace", !upload("logo", 90, 90, false)); run(800);
  expect("keeps its slot", tftImageFind("logo") == 1);
  tftLpRequestShow(1, true); run(600); shot(dir, "blocks_replaced");
  expect("a deleted picture leaves the page", tftImageDelete(1)); run(600);
  shot(dir, "blocks_deleted");

  // little PSRAM: dropped when nobody shows it, a message when it does not fit
  g_sim_img_ram = 900 * 1024;
  nav(0); run(15000);
  g_sim_img_ram = 500 * 1024;
  tftLpRequestShow(2, true); run(600); shot(dir, "low_memory");
  TftImagePtr img;
  expect("no memory", tftImageGet(2, img) == TFT_IMG_NO_MEMORY);
  refused("no memory for an upload", upload("big3", 480, 320, false));
  g_sim_img_ram = 900 * 1024;
  run(31000); shot(dir, "memory_back");
  expect("loaded when there is memory again", tftImageGet(2, img) == TFT_IMG_READY);
  img.reset();
  g_sim_img_ram = 4096 * 1024;

  // ---- screensaver -------------------------------------------------------
  expect("logo again", !upload("logo", 120, 120, true)); run(800);
  const uint8_t logo = tftImageFind("logo");
  settings(logo, 20, 0, 0);
  sleep(); shot(dir, "saver");
  const lv_area_t a0 = lit();
  expect("only the logo is shown", a0.x2 - a0.x1 < 120 && a0.y2 - a0.y1 < 120 && a0.x2 > a0.x1);
  const uint32_t px = sent(10000);
  const lv_area_t a1 = lit();
  printf("  %d,%d -> %d,%d in 10 s, %u px/s = %u ms of SPI per second at 40 MHz\n",
         (int)a0.x1, (int)a0.y1, (int)a1.x1, (int)a1.y1, px / 10, px / 10 * 16 / 40000);
  expect("it moves", a0.x1 != a1.x1 && a0.y1 != a1.y1);
  expect("slowly", px / 10 < 200000);
  bool inside = true;
  for (int i = 0; i < 600; ++i) {
    run(1000);
    const lv_area_t a = lit();
    inside &= a.x2 - a.x1 == a0.x2 - a0.x1 && a.y2 - a.y1 == a0.y2 - a0.y1;
  }
  expect("ten minutes inside the screen", inside);
  shot(dir, "saver_10min");
  wake(); shot(dir, "saver_woken");
  expect("the tap wakes the display", g_backlight == 85);

  settings(logo, 20, TFT_DISP_FLAG_NO_ANIM, 0);
  sleep();
  expect("animations off: it rests", sent(50000) < 30000 && lit().x2 > 0);
  expect("and hops once a minute", sent(62000) > 0);
  wake();
  settings(tftImageFind("photo"), 30, 0, TFT_DISP_FLAG_NO_ANIM);
  sleep(); shot(dir, "saver_full");
  expect("a full-screen picture is drawn rarely", sent(60000) < 7 * W * H + 1000);
  wake();
  settings(7, 20, 0, 0);
  sleep(); shot(dir, "saver_missing");
  expect("a missing picture: the night clock", lit().x2 > 0 && sent(5000) == 0);
  wake();
  settings(logo, 0, 0, 0);
  sleep();
  expect("brightness 0: black", lit().x2 < 0 && g_backlight == 0);
  wake();
  settings(logo, 20, 0, TFT_DISP_FLAG_NIGHT_CLOCK);
  tftImageDelete(logo);
  sleep();
  expect("no picture and no night clock: black", lit().x2 < 0 && g_backlight == 0);
  wake();

  // ---- 16 MB of flash: eight full-screen pictures ------------------------
  g_sim_img_fs_total = 3968 * 1024;
  tftImagesBegin();
  for (uint8_t i = 1; i <= TFT_IMAGES_MAX; ++i) { tftImageDelete(i); run(100); }
  tftImagesStatus(st);
  expect("limit of 2.5 MB", st.used == 0 && st.max_total == 2560 * 1024);
  bool all = true;
  for (int i = 1; i <= 8; ++i) {
    char name[8];
    snprintf(name, sizeof(name), "full%d", i);
    all &= !upload(name, 480, 320, false); run(1500);
    all &= tftImageFind(name) == i;
  }
  expect("eight full-screen pictures", all);
  refused("a ninth", upload("full9", 480, 320, false));
  expect("replaced by a transparent one", !upload("full8", 480, 320, true)); run(1500);
  refused("over 2.5 MB in total", upload("full7", 480, 320, true));
  g_sim_img_fs = 700 * 1024;
  expect("replacing one", !upload("full8", 480, 320, false)); run(1500);
  tftImagesStatus(st);
  expect("not stored: less than 512 KB would stay free", !st.busy && st.error[0]);
  g_sim_img_fs = 3000 * 1024;

  // ---- compressed --------------------------------------------------------
  auto load = [&](const char* name, TftImagePtr& out) {
    TftImageState s = TFT_IMG_LOADING;
    for (int i = 0; i < 40 && s == TFT_IMG_LOADING; ++i) { s = tftImageGet(tftImageFind(name), out); run(50); }
    return s;
  };
  TftImagePtr p0, p1;
  expect("the same picture uncompressed", load("full1", p0) == TFT_IMG_READY);
  expect("replaced by a compressed one", !upload("full1", 480, 320, false, 1)); run(1500);
  TftImageInfo zi;
  tftImageInfo(1, zi);
  printf("  480 x 320: %u of %u bytes\n", (unsigned)zi.packed, (unsigned)zi.bytes());
  expect("loaded", load("full1", p1) == TFT_IMG_READY && p1 != p0);
  expect("pixel for pixel the same", p0 && p1 && !memcmp(p0->px, p1->px, zi.bytes()));
  p0.reset(); p1.reset();
  tftImagesBegin(); run(100);
  TftImageInfo zj;
  expect("found again after a restart", tftImageInfo(1, zj) && zj.packed == zi.packed);
  for (uint8_t i = 1; i <= TFT_IMAGES_MAX; ++i) { tftImageDelete(i); run(100); }
  all = true;
  for (int i = 1; i <= TFT_IMAGES_MAX; ++i) {
    char name[8];
    snprintf(name, sizeof(name), "z%d", i);
    all &= !upload(name, 480, 320, i % 2, 1); run(1500);
    all &= tftImageFind(name) == i && load(name, img) == TFT_IMG_READY;
  }
  expect("16 compressed full-screen pictures, half of them transparent", all);
  refused("a 17th", upload("z17", 10, 10, false));
  tftImagesStatus(st);
  printf("  %u bytes together\n", (unsigned)st.used);
  expect("delete slot 16", tftImageDelete(16)); run(100);
  expect("only that one", !tftImageFind("z16") && tftImageFind("z15") == 15);
  expect("garbage in the stream", !upload("bad", 480, 320, false, 2)); run(1500);
  expect("damaged", load("bad", img) == TFT_IMG_DAMAGED);
  expect("half a stream", !upload("bad", 480, 320, false, 3)); run(1500);
  expect("damaged", load("bad", img) == TFT_IMG_DAMAGED);

  // PSRAM runs short: the one asked for longest ago goes first
  for (uint8_t i = 4; i <= TFT_IMAGES_MAX; ++i) { tftImageDelete(i); run(100); }
  uint8_t kept = 0;
  load("z1", img); run(3000); load("z2", img); run(3000); load("z3", img); img.reset();
  load("z1", img); img.reset();
  g_sim_img_low = 1;                                   // short until one was let go
  run(12000);
  for (int i = 1; i <= 3; ++i) {
    char name[8];
    snprintf(name, sizeof(name), "z%d", i);
    if (tftImageGet(tftImageFind(name), img) == TFT_IMG_READY) kept |= 1 << i;
    img.reset();
  }
  printf("  kept: %s%s%s\n", kept & 2 ? "z1 " : "", kept & 4 ? "z2 " : "", kept & 8 ? "z3" : "");
  expect("z2 goes, z1 and z3 stay", kept == (2 | 8));
  run(500); shot(dir, "home_after");

  printf("\nimage errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Online update: "./z2s_tft_sim out ota"
// Ready-made panels: "./z2s_tft_sim out panel"
// A PI controller with a PWM output, a linear map, a PI with a thermostat and a relay
static void controllerChannels() {
  addCh(20, TFT_CK_THERMOMETER, "Szklarnia temp.", 0xFF);  setV(20, 0, 21.3f);
  addCh(21, TFT_CK_DIMMER, "Grzałka PWM", 0xFF, true);     setV(21, 0, 43);
  addCh(22, TFT_CK_GPM, "Regulator PI", 0xFF);             setV(22, 0, 43);
  TftChSnap& pi = findCh(22)->s;
  strcpy(pi.unit_after, " %");
  pi.ctl = TFT_CTL_PID; pi.ctl_on = true; pi.ctl_src = 20; pi.ctl_dst = 21; pi.ctl_set = 22.5f;
  addCh(23, TFT_CK_GPM, "Mapa liniowa", 0xFF);             setV(23, 0, 60);
  TftChSnap& lin = findCh(23)->s;
  lin.ctl = TFT_CTL_LINEAR; lin.ctl_on = true; lin.ctl_src = 20; lin.ctl_dst = 21;
  addCh(24, TFT_CK_GPM, "Regulator TPI", 0xFF);            setV(24, 0, 30);
  TftChSnap& tpi = findCh(24)->s;
  tpi.ctl = TFT_CTL_PID; tpi.ctl_on = true; tpi.ctl_src = 3; tpi.ctl_dst = 0;
}

static int panelScreens(const char* dir) {
  int bad = 0;
  auto expect = [&](const char* what, bool ok) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++bad; };
  auto sent = [&](const char* line) {
    for (const auto& l : g_log) if (l == line) return true;
    return false;
  };
  auto page = [](int p) { tap(48 + 96, 298, 900); tap(80 + (p % 3) * 157, 32 + 34 + (p / 3) * 59); g_log.clear(); };
  controllerChannels();
  TftChSnap& pi = findCh(22)->s;

  TftConfigFile c;
  tftConfigSetDefaults(c);
  auto set = [&](int p, uint8_t tpl, const char* title, uint8_t ch) {
    c.pages[p].template_id = tpl;
    strcpy(c.pages[p].title, title);
    c.pages[p].slots[0].primary_ch = ch;
  };
  set(0, TFT_TPL_PANEL_CTL, "Szklarnia", 22);
  set(1, TFT_TPL_PANEL_HVAC, "Łazienka", 3);
  c.pages[1].slots[2].primary_ch = 10;
  set(2, TFT_TPL_PANEL_LEVEL, "Kuchnia", 4);
  slot(c, 2, 1, 2); slot(c, 2, 2, 7); slot(c, 2, 3, 0);
  set(3, TFT_TPL_PANEL_GAUGES, "Wentylacja", 2);
  slot(c, 3, 1, 7); slot(c, 3, 2, 1); slot(c, 3, 3, 21); slot(c, 3, 4, 5); slot(c, 3, 5, 0);
  c.pages[3].slots[0].icon_id = (1 << 5) | 2;             // 10
  c.pages[3].slots[0].param   = (1 << 5) | 7;             // 35
  set(4, TFT_TPL_PANEL_CTL, "Liniowa", 23);
  set(5, TFT_TPL_PANEL_CTL, "Podlogowka", 24);
  set(6, TFT_TPL_PANEL_LEVEL, "Roleta", 5);
  set(7, TFT_TPL_PANEL_CTL, "Zly kanal", 7);
  TftPanelSettings& ps = *reinterpret_cast<TftPanelSettings*>(&c.pages[0].slots[TFT_PANEL_SETTINGS_SLOT]);
  ps.min10 = 100; ps.max10 = 300;
  tftConfigCommit(c);
  run(600);

  const int K = 32 + 8, bx = 8;                           // the big card
  page(0); shot(dir, "panel_pi_auto");
  tap(bx + 222, K + 206); tap(bx + 222, K + 206); run(300);
  expect("- / + wait for the last tap", !sent("cmd ch=22 action=13 param=0 value=2300"));
  run(1200);
  expect("+ twice: one setpoint, 1 degree up", sent("cmd ch=22 action=13 param=0 value=2350") && g_log.size() == 1);
  g_log.clear();
  swipe(bx + 126, K + 12, bx + 126 + 91, K + 100); run(300);
  expect("turning the ring sends once", g_log.size() == 1);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  shot(dir, "panel_pi_turned");
  g_log.clear();
  tap(bx + 126, K + 104); run(1000);
  expect("a tap in the middle sends nothing", g_log.empty());
  tap(268 + 151, 32 + 210); run(600);
  expect("MANUAL for 2 h", sent("cmd ch=22 action=12 param=0 value=120"));
  shot(dir, "panel_pi_manual");
  expect("MANUAL keeps the output", findCh(21)->s.v[0] == 43);
  g_log.clear();
  tap(bx + 222, K + 206); run(1200);
  expect("+ goes to the next 5 %", sent("cmd ch=21 action=2 param=0 value=45"));
  tap(bx + 222, K + 206); nav(0); run(200);
  expect("leaving the page doesn't lose a tap", sent("cmd ch=21 action=2 param=0 value=50"));
  page(0); tap(268 + 40, 32 + 210); run(600);
  expect("AUTO", sent("cmd ch=22 action=11 param=0 value=0") && pi.ctl_on);
  findCh(20)->s.online = false; run(500); shot(dir, "panel_pi_no_reading"); findCh(20)->s.online = true;
  page(1); shot(dir, "panel_thermostat");
  tap(268 + 30, 32 + 210); run(600); shot(dir, "panel_thermostat_off");
  expect("thermostat OFF", sent("cmd ch=3 action=4 param=0 value=1"));
  tap(268 + 100, 32 + 210); run(600);
  page(2); shot(dir, "panel_level");
  tap(268 + 100, 32 + 210); run(900);
  expect("50 %", sent("cmd ch=4 action=2 param=0 value=50"));
  page(3); shot(dir, "panel_gauges");
  page(4); shot(dir, "panel_linear");
  page(5); shot(dir, "panel_relay_auto");
  tap(268 + 151, 32 + 210); run(600); shot(dir, "panel_relay_manual");
  page(6); shot(dir, "panel_shutter");
  page(7); shot(dir, "panel_wrong_channel");
  printf("%s\n", bad ? "FAILED" : "all ok");
  return bad ? 1 : 0;
}

// Roller shutters: the panel, and blind / slider / button blocks: "./z2s_tft_sim out blinds"
static int blindScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) { printf("  %s: %s\n", ok ? "ok" : "FAILED", what); if (!ok) errors++; };
  auto sent = [&](const char* line) {
    int n = 0;
    for (const auto& l : g_log) n += l == line;
    return n;
  };
  auto page = [](int p) { tap(48 + 96, 298, 900); tap(80 + (p % 3) * 157, 32 + 34 + (p / 3) * 59); g_log.clear(); };
  auto settle = [](uint32_t ms) { run(ms); simLuaTaps(); run(300); };
  const char* NAMES[6] = {"Salon", "Taras", "Kuchnia", "Sypialnia", "Pokój dzieci", "Gabinet"};
  const int POS[6] = {60, 60, 25, 100, 0, 45};
  for (int i = 0; i < 6; ++i) { addCh(30 + i, TFT_CK_SHUTTER, NAMES[i], 0xFF, true); setV(30 + i, 0, POS[i]); }

  TftConfigFile c;
  tftConfigSetDefaults(c);
  auto blinds = [&](int p, const char* title, std::initializer_list<int> ch) {
    c.pages[p].template_id = TFT_TPL_PANEL_BLINDS;
    strcpy(c.pages[p].title, title);
    int s = 0;
    for (int k : ch) c.pages[p].slots[s++].primary_ch = k;
  };
  blinds(0, "Rolety", {30, 31, 32, 33});
  blinds(1, "Sześć", {30, 31, 32, 33, 34, 35});
  blinds(2, "Jedna", {255, 30});
  blinds(3, "Bez kanałów", {});
  blinds(4, "Zły kanał", {30, 7});
  strcpy(c.pages[4].slots[0].label, "Duże okno");
  c.pages[4].slots[0].color_id = 3;
  c.pages[5].template_id = TFT_TPL_LUA;
  c.pages[6].template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  run(600);

  page(0); shot(dir, "blinds_four");
  swipe(50, 157, 50, 100); run(300);                     // the first one, from 60 % up
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("a drag sends once, to one blind", g_log.size() == 1 && g_log[0].rfind("cmd ch=30 action=2", 0) == 0);
  shot(dir, "blinds_dragged");
  g_log.clear();
  tap(430, 32 + 34 + 85); run(300);                       // "All"
  int n = 0;
  for (auto& l : g_log) if (l.find("action=2 ") != std::string::npos) ++n;
  expect("All moves every blind", n == 4 && g_log.size() == 4);
  g_log.clear(); tap(60, 32 + 210);
  expect("up opens all", g_log.size() == 4 && sent("cmd ch=33 action=2 param=0 value=0") == 1);
  g_log.clear(); tap(180, 32 + 210);
  expect("stop goes to all", g_log.size() == 4 && sent("cmd ch=31 action=14 param=0 value=0") == 1);
  g_log.clear(); tap(300, 32 + 210); expect("50 %", sent("cmd ch=32 action=2 param=0 value=50") == 1);
  findCh(31)->s.online = false;
  g_log.clear(); tap(420, 32 + 210); run(600);
  expect("not to one that is offline", g_log.size() == 3 && sent("cmd ch=31 action=2 param=0 value=100") == 0);
  shot(dir, "blinds_offline");
  findCh(31)->s.online = true;
  findCh(32)->s.v_valid = 0; run(600); shot(dir, "blinds_unknown"); setV(32, 0, 25);
  for (int i = 0; i < 6; ++i) setV(30 + i, 0, POS[i]);
  page(1); shot(dir, "blinds_six");
  page(2); shot(dir, "blinds_one");
  page(3); shot(dir, "blinds_none");
  page(4); shot(dir, "blinds_wrong_channel");

  simLuaLoad("lua/blinds.lua");
  page(5); run(600); shot(dir, "blinds_lua");
  swipe(60, 32 + 80, 60, 32 + 50); settle(300);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("Lua blind with a channel", g_log.size() == 1 && g_log[0].rfind("cmd ch=30 action=2", 0) == 0);
  g_log.clear(); tap(60, 32 + 158); settle(300);
  expect("its stop button", sent("cmd ch=30 action=14 param=0 value=0") == 1);
  swipe(180, 32 + 50, 180, 32 + 110); settle(300);        // no channel: only the script
  tap(180, 32 + 158); settle(300);
  swipe(275, 32 + 110, 275, 32 + 60); settle(300);
  shot(dir, "blinds_lua_set");
  // buttons with a confirmation
  g_log.clear();
  tap(60, 32 + 205); settle(300); shot(dir, "blinds_confirm");
  simLuaEvent("tick1");
  expect("nothing after one tap", g_log.empty());
  tap(60, 32 + 205); settle(300);
  simLuaEvent("tick2"); shot(dir, "blinds_confirmed");
  tap(180, 32 + 205); run(300);
  expect("a relay waits too", sent("cmd ch=0 action=1 param=0 value=0") == 0);
  run(4500);
  tap(180, 32 + 205); run(300);
  expect("a late second tap asks again", sent("cmd ch=0 action=1 param=0 value=0") == 0);
  tap(180, 32 + 205); run(600);
  expect("the second tap switches it", sent("cmd ch=0 action=1 param=0 value=0") == 1);
  tap(440, 32 + 205); settle(300); tap(320, 32 + 205); settle(300);          // another option / the chosen one
  shot(dir, "blinds_confirm_option");
  simLuaEvent("tick3");
  tap(440, 32 + 205); settle(300); tap(440, 32 + 205); settle(300);
  simLuaEvent("tick4");
  page(6); run(600); shot(dir, "blinds_lua_small");
  nav(0); page(0); nav(4);
  printf("\nblind errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Colour of a light: the panel, and "color" blocks: "./z2s_tft_sim out color"
static int colorScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) { printf("  %s: %s\n", ok ? "ok" : "FAILED", what); if (!ok) errors++; };
  auto last = [&](const char* line) { return !g_log.empty() && g_log.back() == line; };
  auto page = [](int p) { tap(48 + 96, 298, 900); tap(80 + (p % 3) * 157, 32 + 34 + (p / 3) * 59); g_log.clear(); };
  auto settle = [](uint32_t ms) { run(ms); simLuaTaps(); run(300); };
  auto light = [](int ch, uint8_t kind, const char* name, bool color, bool white, int cct, float v0, float v1, uint32_t rgb) {
    addCh(ch, kind, name, 0xFF, v0 > 0 || v1 > 0);
    TftChSnap& s = findCh(ch)->s;
    s.can_color = color; s.can_white = white; s.cct = cct; s.rgb = rgb;
    setV(ch, 0, v0);
    if (kind == TFT_CK_DIMMER_RGB) setV(ch, 1, v1);
  };
  light(40, TFT_CK_DIMMER_RGB, "Pasek LED", true, true, 30, 0, 70, 0xFF6A00);
  light(41, TFT_CK_RGB, "Kula", true, false, 0xFF, 55, 0, 0x4060FF);
  light(42, TFT_CK_DIMMER, "Lampa CCT", false, true, 60, 45, 0, 0);
  light(43, TFT_CK_DIMMER, "Zwykła", false, true, 0xFF, 45, 0, 0);
  light(44, TFT_CK_DIMMER_RGB, "Nowa", true, true, 0, 0, 0, 0);

  TftConfigFile c;
  tftConfigSetDefaults(c);
  const int CH[6] = {40, 41, 42, 43, 44, 7};
  for (int p = 0; p < 7; ++p) {
    c.pages[p].template_id = TFT_TPL_PANEL_LIGHT;
    snprintf(c.pages[p].title, sizeof(c.pages[p].title), "%s", p < 6 ? findCh(CH[p])->name : "Nic");
    if (p < 6) c.pages[p].slots[0].primary_ch = CH[p];
  }
  c.pages[7].template_id = c.pages[8].template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  run(600);

  page(0); shot(dir, "color_panel");
  s_tx = 8 + 120; s_ty = 32 + 8 + 2; s_touch = true; run(100);
  for (int i = 0; i <= 40; ++i) { s_tx = 128 + 3 * i; s_ty = 42 + i; run(30); }
  shot(dir, "color_drag");
  const size_t live = g_log.size();
  s_touch = false; run(200);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("a few commands while the finger moves", live >= 2 && live <= 4 && g_log.size() == live + 1);
  expect("the last colour is where the finger was", last("cmd ch=40 action=15 param=0 value=5197311"));
  run(3000); shot(dir, "color_dragged");
  g_log.clear(); tap(8 + 180, 32 + 8 + 140 + 8 + 18); run(300);
  expect("brightness of the colour", last("cmd ch=40 action=2 param=1 value=50"));
  g_log.clear(); tap(8 + 20 + 3 * 45, 32 + 8 + 210); run(300);
  expect("a ready colour", last("cmd ch=40 action=15 param=0 value=65280"));
  run(3000); shot(dir, "color_ready");
  g_log.clear(); tap(424, 32 + 215); run(1000);
  expect("the switch alone sends nothing", g_log.empty());
  shot(dir, "color_white_look");
  tap(8 + 270, 32 + 8 + 46); run(300);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("white: temperature and brightness", last("cmd ch=40 action=16 param=75 value=75"));
  run(3000); shot(dir, "color_white");
  findCh(40)->s.rgb = 0xFF00FF; setV(40, 0, 0); setV(40, 1, 40); run(600);
  shot(dir, "color_followed");
  g_log.clear(); tap(424, 32 + 60); run(300);
  expect("on / off", last("cmd ch=40 action=1 param=0 value=0"));
  run(400); shot(dir, "color_off");
  findCh(40)->s.on = true; findCh(40)->s.online = false; run(600); shot(dir, "color_offline");
  g_log.clear(); tap(8 + 270, 32 + 8 + 46); tap(8 + 20, 32 + 8 + 210); tap(424, 72); run(300);
  expect("nothing to a light that is offline", g_log.empty());
  findCh(40)->s.online = true;
  page(1); shot(dir, "color_rgb_only");
  g_log.clear(); tap(8 + 180, 32 + 8 + 140 + 8 + 18); run(300);
  expect("brightness of an RGB channel", last("cmd ch=41 action=2 param=0 value=50"));
  page(2); shot(dir, "color_cct_only");
  page(3); shot(dir, "color_dimmer");
  g_log.clear(); tap(8 + 270, 32 + 8 + 46); run(300);
  expect("a dimmer without temperature", last("cmd ch=43 action=16 param=-1 value=75"));
  page(4); shot(dir, "color_new");
  page(5); shot(dir, "color_wrong_channel");
  page(6); shot(dir, "color_none");

  // the "Colour" button of a tile
  nav(0); nav(2); run(300);
  channelTap(0, 40, "Pasek LED", TFT_TAP_AUTO); run(300); shot(dir, "color_tile_slider");
  g_log.clear(); tap(415, 102);
  tap(105, 102); run(300); shot(dir, "color_tile");
  expect("opens without a command", g_log.empty());
  tap(32 + 104, 76 + 1); run(300);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("colour from a tile", g_log.size() == 1 && g_log[0].rfind("cmd ch=40 action=15", 0) == 0);
  g_log.clear(); tap(400, 100); run(300);
  expect("on / off from a tile", last("cmd ch=40 action=1 param=0 value=0"));
  tap(446, 50); run(200);
  channelTap(0, 41, "Kula", TFT_TAP_AUTO); run(300); tap(105, 102); run(300); shot(dir, "color_tile_rgb");
  tap(446, 50); run(200);
  channelTap(0, 7, "", TFT_TAP_AUTO); run(3000);
  expect("closed", !modalIsOpen());

  simLuaLoad("lua/color.lua");
  page(7); run(600); shot(dir, "color_lua");
  tap(60, 32 + 60); settle(300);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("Lua block with a light", g_log.size() == 1 && g_log[0].rfind("cmd ch=40 action=15", 0) == 0);
  g_log.clear();
  tap(120, 32 + 190); settle(300);
  expect("without a channel only the script", g_log.empty());
  shot(dir, "color_lua_set");
  simLuaEvent("tick1");
  page(8); run(600); shot(dir, "color_lua_small");
  nav(0); page(0); nav(4);
  printf("\ncolor errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

// Knob, slider, gauge and button of a Lua page
static int controlScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) { printf("  %s: %s\n", ok ? "ok" : "FAILED", what); if (!ok) errors++; };
  auto sent = [&](const char* line) {
    int n = 0;
    for (const auto& l : g_log) n += l == line;
    return n;
  };
  auto settle = [](uint32_t ms) { run(ms); simLuaTaps(); run(300); };
  controllerChannels();
  TftConfigFile c;
  tftConfigSetDefaults(c);
  for (int p = 0; p < 3; ++p) c.pages[p].template_id = TFT_TPL_LUA;
  tftConfigCommit(c);
  run(600);

  // the example of the user guide: blocks with channels
  simLuaLoad("../lua/controls.lua");
  nav(1); run(600); shot(dir, "controls_channels");
  g_log.clear();
  tap(12 + 200, 32 + 8 + 150); settle(1200);
  for (auto& l : g_log) printf("      %s\n", l.c_str());
  expect("+ raises the setpoint", sent("cmd ch=22 action=13 param=0 value=2300") == 1);
  tap(8 + 170, 32 + 210); run(600); shot(dir, "controls_manual");
  expect("MANUAL for 60 minutes", sent("cmd ch=22 action=12 param=0 value=60") == 1);
  tap(8 + 60, 32 + 210); run(600);
  expect("AUTO", sent("cmd ch=22 action=11 param=0 value=0") == 1);
  g_log.clear();
  tap(240 + 200, 32 + 210); settle(300);
  expect("FULL: the script drives the fan", sent("cmd ch=4 action=2 param=0 value=100") == 1);
  setV(21, 0, 92); setV(20, 0, 27.4f); run(900); shot(dir, "controls_changed");

  simLuaLoad("lua/controls.lua");
  nav(1); run(600); shot(dir, "controls_plain");
  g_log.clear();
  swipe(69, 86, 96, 78); settle(300);                                   // knob: 20 -> 25
  swipe(355, 32 + 46, 450, 32 + 46); settle(300); shot(dir, "controls_plain_set");
  tap(60, 32 + 200); settle(300); tap(180, 32 + 200); settle(300); tap(430, 32 + 200); settle(300);
  shot(dir, "controls_buttons");
  simLuaEvent("tick5");
  expect("no command without a channel", g_log.empty());
  simLuaEvent("tick1"); run(600); shot(dir, "controls_new_text");        // the knob stays where the user left it
  simLuaEvent("tick2"); run(600); shot(dir, "controls_script_values");
  // a script that writes all the time doesn't disturb the finger
  s_tx = 125; s_ty = 160; s_touch = true; run(100);
  for (int i = 0; i < 5; ++i) { simLuaEvent("tick2"); run(300); }
  s_touch = false; settle(700); shot(dir, "controls_held");
  simLuaEvent("tick3"); run(600); shot(dir, "controls_new_scale");
  nav(1); run(600); shot(dir, "controls_small");
  nav(0); nav(1); nav(4); nav(1); run(300);
  printf("\ncontrol errors: %d, Lua errors: %d\n", errors, simLuaErrors());
  return errors || simLuaErrors() ? 1 : 0;
}

static int otaScreens(const char* dir) {
  const int CHECK_X = 244 + 10 + 46, UPDATE_X = 244 + 108 + 51, BTN_Y = 32 + 44 + 10 + 38 + 20;
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto installs = []() {
    int n = 0;
    for (auto& l : g_log) if (l.find("action=8 ") != std::string::npos) n++;
    return n;
  };
  auto update2 = [&]() { tap(UPDATE_X, BTN_Y); tap(UPDATE_X, BTN_Y); };

  sysActions(); shot(dir, "ota_not_checked");
  update2();
  expect("Update is off before a check", installs() == 0);
  tap(CHECK_X, BTN_Y); shot(dir, "ota_checking");
  g_ota.cmd_seq++;
  otaJob(TFT_OTA_JOB_CHECK, TFT_OTA_RUNNING, "Checking GitHub..."); run(500);
  g_ota.checked = true;
  strcpy(g_ota.check_err, "GitHub connection failed");
  otaJob(TFT_OTA_JOB_CHECK, TFT_OTA_FAILED, "Check failed: GitHub connection failed"); run(500);
  shot(dir, "ota_check_failed");
  g_ota.check_ok = true; g_ota.check_err[0] = 0;
  strcpy(g_ota.gw_latest, "v1.9.39"); strcpy(g_ota.ncp_latest, "ncp-v1.4.2");
  otaJob(TFT_OTA_JOB_CHECK, TFT_OTA_SUCCESS, "Everything is up to date"); run(3000);
  shot(dir, "ota_up_to_date");
  update2();
  expect("Update is off when up to date", installs() == 0);
  strcpy(g_ota.gw_latest, "v1.9.40"); strcpy(g_ota.ncp_latest, "ncp-v1.4.3");
  g_ota.gw_newer = g_ota.ncp_newer = true; run(500);
  shot(dir, "ota_both_newer");

  tap(UPDATE_X, BTN_Y); shot(dir, "ota_tap_again");
  run(4500);
  tap(UPDATE_X, BTN_Y);
  expect("a late second tap only arms again", installs() == 0);
  tap(UPDATE_X, BTN_Y); shot(dir, "ota_starting");
  expect("two taps send one install", installs() == 1);

  const size_t sent = g_log.size();
  g_ota.cmd_seq++;
  otaJob(TFT_OTA_JOB_NCP, TFT_OTA_RUNNING, "Updating C6 NCP...", 310000, 720000); run(500);
  shot(dir, "ota_c6");
  nav(0); tap(100, 60);
  expect("taps do nothing while updating", g_log.size() == sent);
  otaJob(TFT_OTA_JOB_GATEWAY, TFT_OTA_RUNNING, "Starting gateway update..."); run(500);
  shot(dir, "ota_connecting");
  otaJob(TFT_OTA_JOB_GATEWAY, TFT_OTA_RUNNING, "Updating gateway...", 2411724, 3862528); run(500);
  shot(dir, "ota_gateway");
  run(400 * 1000UL); shot(dir, "ota_gateway_still_awake");
  const TftOtaSnap running = g_ota;
  otaJob(TFT_OTA_JOB_GATEWAY, TFT_OTA_FAILED, "Gateway update failed (-104): File Not Found (404)"); run(500);
  shot(dir, "ota_failed_after_c6");
  tap(130, 274); run(300); shot(dir, "ota_closed");

  // gateway only: the old failure must not show before the command is handled
  g_ota.ncp_newer = false; run(500);
  shot(dir, "ota_gw_newer");
  update2(); run(1000); shot(dir, "ota_retry_starting");
  g_ota.cmd_seq++;
  g_ota.job = running.job; g_ota.state = running.state; g_ota.busy = true; run(500);
  otaJob(TFT_OTA_JOB_GATEWAY, TFT_OTA_FAILED, "Gateway update failed (-104): File Not Found (404)"); run(500);
  shot(dir, "ota_failed_404");
  tap(240, 274); run(300);
  update2(); run(16000); shot(dir, "ota_no_answer");
  tap(240, 274); run(300);
  // refused, a check was running
  update2(); g_ota.cmd_seq++;
  otaJob(TFT_OTA_JOB_CHECK, TFT_OTA_RUNNING, "Checking GitHub..."); run(500);
  shot(dir, "ota_refused");

  // the result of a check arrives while the Info tab is shown
  otaJob(TFT_OTA_JOB_CHECK, TFT_OTA_SUCCESS, "Update available"); run(3000);
  tap(CHECK_X, BTN_Y); tap(8 + 50, 32 + 21);
  g_ota.cmd_seq++; run(2000); shot(dir, "ota_info_tab");
  tap(8 + 104 + 50, 32 + 21); shot(dir, "ota_back_to_actions");

  // started from the web page, on another view
  nav(0);
  otaJob(TFT_OTA_JOB_GATEWAY, TFT_OTA_RUNNING, "Updating gateway...", 100000, 3862528); run(500);
  shot(dir, "ota_from_web");
  otaJob(TFT_OTA_JOB_GATEWAY, TFT_OTA_SUCCESS, "Gateway updated - restarting..."); run(500);
  shot(dir, "ota_done");
  run(31000); shot(dir, "ota_done_no_restart");
  tap(340, 274);
  expect("Reboot sends one reboot", !g_log.empty() && g_log.back().find("action=6 ") != std::string::npos);
  printf("\nupdate errors: %d\n", errors);
  return errors ? 1 : 0;
}

// Config mode button and screen: "./z2s_tft_sim out config"
static int configScreens(const char* dir, lv_display_t* disp) {
  const int CFG_X = 8 + 114, REBOOT_X = 244 + 114, BTN_Y = 32 + 156 + 8 + 21;
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto sent = [](const char* action) {
    int n = 0;
    for (auto& l : g_log) if (l.find(action) != std::string::npos) n++;
    return n;
  };
  const char* const CONFIG = "action=9 ";
  const char* const REBOOT = "action=6 ";

  nav(3);
  tap(CFG_X, BTN_Y); tap(CFG_X, BTN_Y);
  expect("nothing to tap on the Info tab", g_log.empty());
  sysActions();
  tap(CFG_X, BTN_Y); shot(dir, "config_tap_again");
  expect("one tap sends nothing", g_log.empty());
  run(5000);
  tap(CFG_X, BTN_Y);
  expect("a late second tap only arms again", g_log.empty());
  tap(REBOOT_X, BTN_Y);
  expect("the other button does not count as the second tap", g_log.empty());
  tap(CFG_X, BTN_Y); shot(dir, "config_restarting");
  expect("two taps ask for config mode once", sent(CONFIG) == 1 && g_log.size() == 1);
  tap(CFG_X, BTN_Y); tap(CFG_X, BTN_Y);
  expect("more taps do nothing", g_log.size() == 1);
  run(16000); shot(dir, "config_no_restart");
  tap(REBOOT_X, BTN_Y); tap(REBOOT_X, BTN_Y);
  expect("two taps reboot", sent(REBOOT) == 1 && g_log.size() == 2);
  sysActions();
  g_cfg_locked = true; run(1500);
  tap(CFG_X, BTN_Y); shot(dir, "config_locked");
  tap(CFG_X, BTN_Y);
  expect("not offered with a locked identity", g_log.size() == 2);

  g_cfg_locked = false; run(3000);

  // "Rotate screen": one tap, and nothing else in the layout changes
  g_log.clear();
  TftConfigFile before, after;
  tftConfigCopyOut(before);
  tap(398, 32 + 21); shot(dir, "rotate_actions");
  tftConfigCopyOut(after);
  expect("one tap turns the picture", s_rotation == 3 && after.display.rotation == 3 && g_log.size() == 1);
  after.display.rotation = before.display.rotation;
  expect("the rest of the layout stays", memcmp(&before, &after, sizeof(after)) == 0);
  tap(398, 32 + 21);
  expect("the next tap turns it back", s_rotation == 1 && g_log.size() == 2);
  tap(8 + 50, 32 + 21); tap(398, 32 + 21);
  expect("no button on the Info tab", g_log.size() == 2);

  // "Invert colours" from the web editor, applied with the saved layout
  expect("colours not inverted by default", !s_invert);
  after = before;
  after.display.flags |= TFT_DISP_FLAG_INVERT;
  expect("a layout with inverted colours is saved", tftConfigCommit(after));
  run(200);
  expect("the colours are inverted", s_invert && s_rotation == 1);
  expect("the old layout is saved again", tftConfigCommit(before));
  run(200);
  expect("the colours are back", !s_invert);

  // the gateway restarted into config mode
  g_log.clear();
  lv_obj_clean(lv_screen_active());
  lv_obj_clean(lv_layer_top());
  lv_obj_clean(lv_layer_sys());
  g_config_mode = true;
  tftUiInit(disp);
  run(200); shot(dir, "cfgmode_starting");
  strcpy(g_cfg.ssid, "SUPLA-ZIGBEE-GATE-A1B2C3D4E5F6");
  strcpy(g_cfg.ip, "192.168.4.1");
  g_cfg.ap_up = true;
  run(1000); shot(dir, "cfgmode_first_start");
  g_cfg.configured = true;
  run(1000); shot(dir, "cfgmode_join");
  g_cfg.clients = 1;
  run(1000); shot(dir, "cfgmode_open_page");
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);
  for (int i = 0; i < 100; ++i) { g_cfg.clients = i & 1; run(600); }
  lv_mem_monitor(&m1);
  expect("100 QR codes leave no memory behind", m1.free_size + 512 >= m0.free_size);
  printf("  LVGL pool in config mode: %u%%\n", m1.used_pct);
  run(600 * 1000UL);
  expect("the screen stays on", g_backlight > 50);
  const uint32_t px = s_sent_px;
  run(5000);
  expect("nothing is redrawn while nothing changes", s_sent_px == px);
  g_cfg.clients = 0; run(1000);
  tap(232, 16); shot(dir, "cfgmode_rotated");
  expect("the config mode screen turns too", s_rotation == 3 && g_log.size() == 1);
  tap(232, 16);
  expect("and back", s_rotation == 1 && g_log.size() == 2);
  g_log.clear();
  tap(412, 280); shot(dir, "cfgmode_tap_again");
  expect("one tap does not reboot", g_log.empty());
  tap(412, 280); shot(dir, "cfgmode_restarting");
  expect("two taps reboot once", sent(REBOOT) == 1 && g_log.size() == 1);
  g_cfg.ap_up = false; run(1000); shot(dir, "cfgmode_ap_down");
  printf("\nconfig mode errors: %d\n", errors);
  return errors ? 1 : 0;
}

// Wi-Fi and Supla data entered on the display: "./z2s_tft_sim out setup"
static void typeText(const char* s) {
  static const char* const LOWER[] = { "1234567890", "qwertyuiop", "asdfghjkl" };
  static const char* const SPECIAL[] = { "1234567890", "!\"#$%&'()*", "+,-./:;<=>" };
  constexpr int KB_Y = 88, ROW = 46;
  auto rowY = [](int r) { return KB_Y + r * ROW + ROW / 2; };
  auto third = [&](const char* keys, char c, int x0, int w) {     // the row with backspace
    const char* p = strchr(keys, c);
    if (!p) return false;
    tap(x0 + static_cast<int>(p - keys) * w + w / 2, rowY(3), 40);
    return true;
  };
  for (; *s; ++s) {
    const char c = *s;
    auto rows = [&](const char* const* r, char k) {
      for (int i = 0; i < 3; ++i) {
        const char* p = strchr(r[i], k);
        if (!p) continue;
        const int n = static_cast<int>(strlen(r[i]));
        tap(static_cast<int>(p - r[i]) * W / n + W / n / 2, rowY(i), 40);
        return true;
      }
      return false;
    };
    auto bottom = [&](const char* keys) {                         // 3 2 2 6 2 2 3 of 20
      static const int X[] = { 96, 144, 240, 336, 384 };
      const char* p = strchr(keys, c);
      if (!p) return false;
      tap(X[p - keys], rowY(4), 40);
      return true;
    };
    const char low = static_cast<char>(tolower(c));
    if (c != low) {
      tap(30, rowY(3), 40);                                       // ABC
      if (!rows(LOWER, low)) third("zxcvbnm", low, 72, 48);
      tap(30, rowY(3), 40);                                       // abc
    } else if (rows(LOWER, c) || third("zxcvbnm", c, 72, 48) || bottom("@- _.")) {
    } else {
      tap(30, rowY(4), 40);                                       // 1#
      if (!rows(SPECIAL, c) && !third("?@[\\]^_`", c, 0, 48)) bottom("{| }~");
      tap(30, rowY(4), 40);                                       // abc
    }
  }
}

static int setupScreens(const char* dir, lv_display_t* disp) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto answer = [](uint8_t state, uint8_t reason = 0) {
    g_setup.seq = static_cast<uint16_t>(g_setup_req.size());
    g_setup.state = state; g_setup.reason = reason;
    run(400);
  };
  auto last = [] { return g_setup_req.empty() ? TftSetupRequest() : g_setup_req.back(); };
  auto net = [](int i, const char* ssid, int rssi) {
    snprintf(g_setup.nets[i].ssid, sizeof(g_setup.nets[i].ssid), "%s", ssid);
    g_setup.nets[i].rssi = static_cast<int8_t>(rssi);
  };
  auto back  = [] { tap(50, 21); };
  auto ok    = [] { tap(450, 295); };
  auto right = [] { tap(358, 288); };
  auto left  = [] { tap(122, 288); };
  auto clear = [] { tap(450, 249, 8000); };                     // hold backspace
  const int ROW_WIFI = 75, ROW_EMAIL = 135, ROW_SERVER = 195;

  lv_obj_clean(lv_screen_active());
  lv_obj_clean(lv_layer_top());
  g_config_mode = true;
  strcpy(g_cfg.ssid, "SUPLA-ZIGBEE-GATE-A1B2C3D4E5F6");
  strcpy(g_cfg.ip, "192.168.4.1");
  g_cfg.ap_up = true;
  tftUiInit(disp);
  run(1000);
  lv_mem_monitor_t m0, m1;
  lv_mem_monitor(&m0);

  g_cfg.locked = true;
  tap(290, 280); shot(dir, "setup_locked");
  g_cfg.locked = false; run(3000);
  shot(dir, "setup_button");
  tap(290, 280); shot(dir, "setup_empty");
  right(); shot(dir, "setup_missing");
  expect("an empty form can't be saved", g_setup_req.empty());
  run(3000);

  // Wi-Fi
  tap(240, ROW_WIFI); shot(dir, "setup_scan_wait");
  expect("no scan yet: one is asked for", g_setup_req.size() == 1 && last().action == TFT_SETUP_SCAN);
  g_setup.scanning = true; answer(TFT_SETUP_IDLE);
  tap(420, 21);
  expect("no second scan while one runs", g_setup_req.size() == 1);
  g_setup.scanning = false; g_setup.scanned = true; g_setup.net_count = 8;
  net(0, "Dom Łukowska 2.4", -48); net(1, "FunBox-7C21", -63); net(2, "UPC1234567", -70);
  net(3, "A network name of 32 characters!", -74); net(4, "Sasiad", -79); net(5, "DIRECT-printer", -82);
  net(6, "TP-Link_88AA", -86); net(7, "guest", -90);
  run(400); shot(dir, "setup_nets");
  s_tx = 240; s_ty = 280; s_touch = true; run(60);
  for (int y = 280; y > 40; y -= 8) { s_ty = y; run(20); }
  s_touch = false; run(1500); shot(dir, "setup_nets_end");
  tap(240, 290); shot(dir, "setup_name");
  back(); back(); tap(240, ROW_WIFI);
  tap(200, 46 + 48 + 22); shot(dir, "setup_password_empty");
  typeText("short"); ok(); shot(dir, "setup_password_short");
  expect("a short password is not tried", g_setup_req.size() == 1);
  clear();
  const char* const PASS = "aZ9 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~qwertyuiopsdfghjklxcvbnm";
  typeText(PASS); shot(dir, "setup_password_hidden");
  tap(444, 62); shot(dir, "setup_password_shown");
  tap(30, 249); shot(dir, "setup_keys_upper"); tap(30, 249);
  tap(30, 295); shot(dir, "setup_keys_special"); tap(30, 295);
  g_setup_full = true; ok(); shot(dir, "setup_busy"); g_setup_full = false;
  expect("a full queue loses nothing", g_setup_req.size() == 1);
  ok(); run(2000); shot(dir, "setup_testing");
  expect("every key types its character", last().action == TFT_SETUP_TEST && strcmp(last().password, PASS) == 0);
  if (strcmp(last().password, PASS)) printf("    got %s\n", last().password);
  expect("the chosen network is tested", strcmp(last().ssid, "FunBox-7C21") == 0);
  g_setup.rssi = -63;
  answer(TFT_SETUP_TESTING); run(3000); shot(dir, "setup_testing_3s");
  answer(TFT_SETUP_WRONG_PASSWORD, 15); shot(dir, "setup_wrong_password");
  size_t n = g_setup_req.size();
  left();
  expect("a wrong password can't be kept", g_setup_req.size() == n);
  back(); shot(dir, "setup_password_again");
  ok(); answer(TFT_SETUP_NOT_FOUND, 201); shot(dir, "setup_not_found");
  right();
  expect("try again sends the test again", last().action == TFT_SETUP_TEST && strcmp(last().password, PASS) == 0);
  answer(TFT_SETUP_NO_IP); shot(dir, "setup_no_ip");
  right(); answer(TFT_SETUP_NO_CONNECTION, 211); shot(dir, "setup_no_connection");
  right(); answer(TFT_SETUP_TESTING); right();
  expect("cancel stops the test", last().action == TFT_SETUP_CANCEL);
  answer(TFT_SETUP_IDLE);
  ok(); answer(TFT_SETUP_NOT_FOUND, 201); left(); shot(dir, "setup_not_tested");
  tap(240, ROW_WIFI); tap(200, 46 + 48 + 22);
  ok(); answer(TFT_SETUP_CONNECTED); shot(dir, "setup_connected");
  right(); shot(dir, "setup_wifi_done");
  right();
  expect("Wi-Fi alone can't be saved on a first start", last().action != TFT_SETUP_SAVE);
  run(3000);

  // leaving asks once
  back(); shot(dir, "setup_discard");
  expect("one tap on Back does not drop the data", last().action == TFT_SETUP_TEST);
  run(5000);

  // e-mail, server
  tap(240, ROW_EMAIL); typeText("jan.kowalski"); ok(); shot(dir, "setup_email_bad");
  typeText("@example.com"); shot(dir, "setup_email"); ok();
  tap(240, ROW_SERVER); shot(dir, "setup_server_empty");
  typeText("https://svr1"); ok(); shot(dir, "setup_server_bad");
  clear(); typeText("svr12.supla.org "); ok(); shot(dir, "setup_complete");
  g_cfg.clients = 1; run(1000);
  right(); shot(dir, "setup_saving");
  const TftSetupRequest r = last();
  expect("everything is saved in one go", r.action == TFT_SETUP_SAVE && !strcmp(r.ssid, "FunBox-7C21") &&
         !strcmp(r.password, PASS) && !strcmp(r.email, "jan.kowalski@example.com") && !strcmp(r.server, "svr12.supla.org"));
  answer(TFT_SETUP_NOT_SAVED); run(1000); shot(dir, "setup_not_saved");
  right(); answer(TFT_SETUP_SAVED); shot(dir, "setup_saved");
  n = g_setup_req.size();
  right(); back(); tap(240, ROW_EMAIL);
  expect("no taps while it restarts", g_setup_req.size() == n);

  // a configured gateway: only the changed field is sent
  answer(TFT_SETUP_NOT_SAVED);
  back(); back(); run(200);
  strcpy(g_setup.ssid, "FunBox-7C21"); g_setup.has_password = true;
  strcpy(g_setup.email, "jan.kowalski@example.com"); strcpy(g_setup.server, "svr12.supla.org");
  g_cfg.configured = true; run(1000);
  tap(290, 280); shot(dir, "setup_configured");
  n = g_setup_req.size();
  right();
  expect("nothing changed, nothing saved", g_setup_req.size() == n);
  tap(240, ROW_SERVER); ok(); right();
  expect("the same text is not a change", g_setup_req.size() == n);
  tap(240, ROW_SERVER); clear(); typeText("svr7.supla.org"); ok(); right();
  expect("only the server is sent", last().action == TFT_SETUP_SAVE && !last().ssid[0] && !last().password[0] &&
         !last().email[0] && !strcmp(last().server, "svr7.supla.org"));
  answer(TFT_SETUP_NOT_SAVED);
  back(); back(); run(500); shot(dir, "setup_left");

  for (int i = 0; i < 30; ++i) {
    tap(290, 280); tap(240, ROW_WIFI); tap(240, 68); back(); back(); back(); run(100);
  }
  run(3000);
  lv_mem_monitor(&m1);
  expect("opening it 30 times leaves no memory behind", m1.free_size + 2048 >= m0.free_size);
  printf("  LVGL pool: most used %u of %u bytes\n", (unsigned)m1.max_used, (unsigned)m1.total_size);
  printf("\nsetup errors: %d\n", errors);
  return errors ? 1 : 0;
}

// ---------------------------------------------------------------------------
// The script library on the Lua page: "./z2s_tft_sim out scripts"
// ---------------------------------------------------------------------------
// A false touch left of a thermostat's dial while a finger taps Close
static int touchScreens(const char* dir) {
  int errors = 0;
  auto check = [&](bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok    " : "FAILED", what);
    if (!ok) errors++;
  };
  const float before = findCh(3)->s.v[1];
  auto setpoint = [] { return findCh(3)->s.v[1]; };
  auto finger = [](int id, int x, int y) {
    s_chip_frame.on[id] = x >= 0;
    s_chip_frame.p[id].x = static_cast<int16_t>(x);
    s_chip_frame.p[id].y = static_cast<int16_t>(y);
  };
  constexpr int GX = 50, GY = 160, CX = 430, CY = 50;     // false touch, Close

  // as it was: LVGL gets both places in turn
  channelTap(0, 3, "Termostat", TFT_TAP_AUTO); run(400);
  s_touch = true;
  for (int k = 0; k < 4; ++k) {
    s_tx = k & 1 ? CX : GX; s_ty = k & 1 ? CY : GY; run(500);
    shot(dir, k & 1 ? "before_finger" : "before_false");
  }
  s_touch = false; run(400);
  check(tftui::modalIsOpen() && setpoint() != before, "without the filter: jumps, doesn't close");
  tap(CX, CY);
  check(!tftui::modalIsOpen(), "closed by a clean tap");
  findCh(3)->s.v[1] = before;

  s_chip = true;
  channelTap(0, 3, "Termostat", TFT_TAP_AUTO); run(3000);
  finger(0, GX, GY); run(1500);
  finger(1, CX, CY); run(200);
  shot(dir, "after_finger");
  finger(1, -1, 0); run(400);
  check(!tftui::modalIsOpen(), "the finger closes the window");
  check(setpoint() == before, "no setpoint sent");
  finger(0, -1, 0); run(200);

  channelTap(0, 3, "Termostat", TFT_TAP_AUTO); run(400);
  finger(0, GX, GY); run(11000);
  finger(0, -1, 0); run(3500);
  check(setpoint() == before && tftui::modalIsOpen(), "false touch alone: given up, nothing sent");
  s_chip_ok = false; run(3000); s_chip_ok = true; run(100);
  finger(0, CX, CY); run(100); finger(0, -1, 0); run(400);
  check(!tftui::modalIsOpen(), "works again after the chip was silent");
  printf("\ntouch errors: %d\n", errors);
  return errors ? 1 : 0;
}

namespace tftui { bool settingsIsOpen(); }
static bool settingsOpenNow() { return tftui::settingsIsOpen(); }
static int scriptScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) {
    printf("  %s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) errors++;
  };
  auto cmds = [] { std::string c; c.swap(g_script_cmds); return c; };
  nav(4); run(300); shot(dir, "messages");
  tap(145, 53); run(300); shot(dir, "console");
  g_scripts_busy = true;
  tap(240, 53); run(300); shot(dir, "off");
  g_scripts_busy = false; run(1200); shot(dir, "none");

  const auto add = [](uint8_t slot, const char* name, uint32_t size) {
    TftScript t; memset(&t, 0, sizeof(t));
    t.slot = slot; t.size = size; snprintf(t.name, sizeof(t.name), "%s", name);
    g_scripts.push_back(t);
  };
  add(1, "Automatyka domu", 38000); add(2, "Szachy", 61440); add(3, "Pogoda i jakość powietrza", 15000);
  add(4, "Wywóz śmieci", 12900); add(5, "Kursy walut", 900); add(7, "Zepsuty", 0);
  g_scripts[0].current = g_scripts[0].main = true; g_scripts[5].damaged = true;
  run(1200); shot(dir, "one_runs");

  tap(430, 146); run(200); shot(dir, "asks");
  expect("Run asks first", cmds().empty());
  run(5000); tap(430, 146); run(200);
  expect("and forgets it after 4 s", cmds().empty());
  tap(430, 146); run(400); expect("the second tap starts it", cmds() == "run 2 ");
  g_return_s = 1750; run(1200); shot(dir, "chess_runs");
  tap(340, 96); run(400); expect("Merge & Run needs one tap", cmds() == "merge 1 ");
  g_return_s = TftReturnTimer::NONE; run(1200); shot(dir, "merged");
  tap(430, 146); run(400); expect("Stop takes one out", cmds() == "stop 2 ");
  run(1200); tap(430, 96); run(400); expect("Restart", cmds() == "run 1 ");
  tap(448, 53); run(400); shot(dir, "page2");
  tap(430, 146); run(400); expect("no buttons on a damaged one", cmds().empty());
  g_script_state = 3; tap(448, 53); run(1400); shot(dir, "error");
  tap(430, 146); run(400); expect("nothing runs: one tap starts", cmds() == "run 2 ");
  g_script_state = 2; g_script_msg = "Not enough free space on the gateway, delete a script first";
  nav(0); run(400); shot(dir, "message_elsewhere");
  nav(4); run(400);
  lv_mem_monitor_t m0, m1;
  for (int i = 0; i < 40; ++i) { tap(448, 53); run(200); if (i == 9) lv_mem_monitor(&m0); }
  lv_mem_monitor(&m1); expect("no memory left behind", m1.free_size + 512 >= m0.free_size);

  // settings of a script
  cmds();
  g_scripts[0].settings = g_scripts[1].settings = true;
  g_form_text = R"x(-- z2s.settings{ {id="no", type="switch", tft=true} }
    local set = z2s.settings({
      {id = "relay", type = "channel",  label = "Przekaźnik", tft = true},
      {id = "temp",  type = "number", label = "Temperatura podczas urlopu", min = 5, max = 30, step = 0.5, default = 16, tft = true},
      {id = "after", type = "number", label = "Temperatura po urlopie", min = 5, max = 30, optional = true, tft = true},
      {id = "from",  type = "time",   label = "Początek nocy", default = "22:00", tft = true},
      {id = "keep",  type = "switch", label = "Cofaj ręczne zmiany", default = true, tft = true},
      {id = "power", type = "number", label = "Próg mocy pralki (W)", min = 0, max = 3000, tft = true},
      {id = "web",   type = "number", default = 1},
      {id = "offset", type = "number", label = "Korekta", step = 0.1, default = 0, tft = true},
    }))x";
  g_form_json = "{\"relay\":7,\"temp\":17.5,\"old\":[1,2],\"keep\":false}";
  for (TftScript& x : g_scripts) x.current = x.slot == 1, x.merged = false;
  run(1200); shot(dir, "settings_list");
  g_form_slow = true;
  tap(364, 96); run(400); shot(dir, "settings_wait");
  expect("the gear opens the settings, nothing is started", settingsOpenNow() && cmds().empty());
  g_form_slow = false; run(400); shot(dir, "settings");
  const std::string before = g_form_json;
  tap(440, 53); run(300); expect("Save without a change writes nothing", g_form_json == before);
  tap(440, 96); tap(440, 96); tap(440, 96);           // 17.5 + 3 x 0.5
  tap(440, 146);                                      // empty: starts at its minimum
  tap(440, 196); tap(317, 196);                       // 22:01, 23:01
  tap(420, 246); run(200); shot(dir, "settings_changed");
  tap(32, 53); run(300); expect("Back asks first", settingsOpenNow());
  tap(370, 53); run(300); shot(dir, "settings_page2");
  tap(440, 96, 2600); run(200); shot(dir, "settings_held");
  tap(320, 53); run(300);
  g_form_fails = true; tap(440, 53); run(600); shot(dir, "settings_failed");
  expect("not saved: the page stays, the values too", settingsOpenNow() && g_form_json == before);
  g_form_fails = false; tap(440, 53); run(600); shot(dir, "settings_saved");
  printf("  %s\n", g_form_json.c_str());
  expect("saved: back in the list", !settingsOpenNow());
  expect("changed values are stored, the others stay",
         g_form_json.find("\"relay\":7") != std::string::npos && g_form_json.find("\"temp\":19,") != std::string::npos &&
         g_form_json.find("\"old\":[1,2]") != std::string::npos && g_form_json.find("\"keep\":true") != std::string::npos &&
         g_form_json.find("\"after\":5") != std::string::npos && g_form_json.find("\"from\":\"23:01\"") != std::string::npos &&
         g_form_json.find("web") == std::string::npos && g_form_json.find("offset") == std::string::npos);
  run(3000); tap(364, 96); run(600); tap(254, 146); run(200); shot(dir, "settings_cleared");
  tap(32, 53); run(200); expect("an emptied field is a change too", settingsOpenNow()); tap(32, 53); run(400); expect("the second tap on Back leaves", !settingsOpenNow());
  g_form_text = "z2s.settings{\n {id='a', type='number', default=60*5, tft=true} }";
  run(3000); tap(364, 96); run(600); shot(dir, "settings_error");
  nav(0); run(300); nav(4); run(300); expect("another view closes them", !settingsOpenNow());
  for (int i = 0; i < 40; ++i) { tap(364, 96); run(500); tap(32, 53); run(200); if (i == 9) lv_mem_monitor(&m0); }
  lv_mem_monitor(&m1); expect("no memory left behind by them", m1.free_size + 512 >= m0.free_size);

  // back to the main script
  TftReturnTimer t;
  constexpr uint32_t NONE = TftReturnTimer::NONE, M = 60000;
  const uint32_t t0 = 0xFFFFF000u;                 // over the end of the millisecond counter
  expect("main runs, or no time set: nothing", t.step(t0, 5, 1, 30, false) == NONE && t.step(t0, 5, 1, 0, true) == NONE);
  expect("30 minutes from the start", t.step(t0, 5, 1, 30, true) == 1800 && t.step(t0 + 29 * M, 5, 1, 30, true) == 60);
  expect("a touch starts them again", t.step(t0 + 29 * M, 6, 1, 30, true) == 1800);
  expect("another script too", t.step(t0 + 40 * M, 6, 2, 30, true) == 1800 && t.step(t0 + 69 * M, 6, 2, 30, true) == 60);
  expect("then it is time", t.step(t0 + 70 * M, 6, 2, 30, true) == 0);
  t.again();
  expect("once in 30 minutes when that failed", t.step(t0 + 70 * M + 1000, 6, 2, 30, true) == 1800);
  expect("a whole day", t.step(t0, 6, 3, 1440, true) == 86400 && t.step(t0 + 1440 * M, 6, 3, 1440, true) == 0);
  printf("\nscript errors: %d\n", errors);
  return errors ? 1 : 0;
}

// Scenes: the panel page, the tile, the runner: "./z2s_tft_sim out scenes"
static int sceneScreens(const char* dir) {
  int errors = 0;
  auto expect = [&](const char* what, bool ok) { printf("  %s: %s\n", ok ? "ok" : "FAILED", what); if (!ok) errors++; };
  auto sentAt = [&](const char* start) {
    for (size_t i = 0; i < g_log.size(); ++i) if (g_log[i].rfind(start, 0) == 0) return (int)i;
    return -1;
  };
  auto scenesSent = [&]() { int n = 0; for (auto& l : g_log) n += l.rfind("scene ", 0) == 0; return n; };
  auto page = [](int p) { tap(48 + 96, 298, 900); tap(80 + (p % 3) * 157, 32 + 34 + (p / 3) * 59); g_log.clear(); };
  auto button = [](int i) { tap(80 + (i % 3) * 157, 32 + 63 + (i / 3) * 118); };
  static TftSceneRun r;
  for (int i = 0; i < 32; ++i) { addCh(40 + i, TFT_CK_RELAY, ("Lampa " + std::to_string(i + 1)).c_str(), 10 + i); }
  addCh(80, TFT_CK_RELAY, "Brama", 0xFF); findCh(80)->s.gate = true;

  static TftSceneFile f;
  memset(&f, 0, sizeof(f));
  f.magic = TFT_SCENE_MAGIC; f.version = TFT_SCENE_VERSION;
  auto row = [&](int s, uint8_t ch, uint8_t action, int level = 0, int16_t temp = 0) {
    TftScene& sc = f.scenes[s];
    TftSceneRow& x = sc.rows[sc.count++];
    x.ch = ch; x.kind = findCh(ch) ? findCh(ch)->s.kind : (uint8_t)TFT_CK_RELAY; x.action = action; x.level = level; x.cct = 255; x.temp = temp;
    if (action == TFT_SC_COLOR) x.rgb = 0xFF8800;
  };
  auto scene = [&](int s, const char* name, int icon, int color, int flags = 0) {
    strcpy(f.scenes[s].name, name); f.scenes[s].icon = icon; f.scenes[s].color_id = color; f.scenes[s].flags = flags;
  };
  scene(0, "Film", 2, 1);
  row(0, 4, TFT_SC_WHITE, 15); row(0, 11, TFT_SC_COLOR, 40); row(0, 5, TFT_SC_LEVEL, 100); row(0, 3, TFT_SC_TEMP, 0, 2150); row(0, 8, TFT_SC_OFF);
  scene(1, "Kolacja", 5, 3);  for (int i = 0; i < 32; ++i) row(1, 40 + i, TFT_SC_ON);
  scene(2, "Noc", 7, 5, TFT_SCENE_FLAG_ASK); row(2, 0, TFT_SC_OFF); row(2, 4, TFT_SC_OFF);
  scene(3, "Poranek", 9, 3);
  row(3, 0, TFT_SC_ON); row(3, 4, TFT_SC_WHITE, 40); row(3, 99, TFT_SC_ON); row(3, 80, TFT_SC_ON); row(3, 8, TFT_SC_ON);
  scene(4, "Sprzątanie całego domu", 18, 2); row(4, 8, TFT_SC_ON);
  scene(17, "Zgaś światła", 15, 0);           // no channels
  // what an editor must not get through
  row(0, 4, TFT_SC_LEVEL, 50); f.scenes[0].rows[0].level = 15;
  f.scenes[4].rows[1] = f.scenes[4].rows[0]; f.scenes[4].rows[1].action = 77; f.scenes[4].count = 200;
  expect("submitted", tftScenesSubmit(f) && tftScenesSaveState() == TFT_SCENE_SAVE_BUSY);
  run(100);
  expect("stored", tftScenesSaveState() == TFT_SCENE_SAVE_IDLE);
  TftSceneInfo info;
  expect("a blind's action for a dimmer is dropped", tftSceneInfo(1, info) && info.count == 5);
  expect("so is an unknown one", tftSceneInfo(5, info) && info.count == 1);
  expect("no scene 6", !tftSceneInfo(6, info) && !tftSceneInfo(0, info) && !tftSceneInfo(19, info));
  f.version = 9; expect("another version is refused", !tftScenesSubmit(f));

  // what the editor is told about the channels
  TftSceneRow now;
  auto cur = [&](uint8_t ch) { tftSceneRowNow(findCh(ch)->s, now); return now.action; };
  expect("sensors and gates can't be chosen", !tftSceneActions(findCh(2)->s) && !tftSceneActions(findCh(80)->s) && tftSceneActions(findCh(0)->s));
  expect("now: dimmer 70 %", cur(4) == TFT_SC_WHITE && now.level == 70);
  expect("now: blind 35 %", cur(5) == TFT_SC_LEVEL && now.level == 35);
  expect("now: thermostat 23 degrees", cur(3) == TFT_SC_TEMP && now.temp == 2300);
  expect("now: light off", cur(11) == TFT_SC_OFF);

  TftConfigFile c;
  tftConfigSetDefaults(c);
  c.pages[0].template_id = TFT_TPL_PANEL_SCENES; strcpy(c.pages[0].title, "Sceny");
  for (int i = 0; i < 5; ++i) c.pages[0].slots[i].param = i + 1;
  c.pages[0].slots[5].param = 18;
  c.pages[1].template_id = TFT_TPL_PANEL_SCENES;
  c.pages[2].template_id = TFT_TPL_PANEL_SCENES; c.pages[2].slots[0].param = 1; c.pages[2].slots[4].param = 7;
  auto tiles = [&](int p, uint8_t tpl) {
    c.pages[p].template_id = tpl;
    slot(c, p, 0, 0xFF, TFT_TILE_SCENE); c.pages[p].slots[0].param = 3;
    slot(c, p, 1, 4);
    slot(c, p, 2, 0xFF, TFT_TILE_SCENE); c.pages[p].slots[2].param = 4;
    slot(c, p, 3, 0xFF, TFT_TILE_SCENE); c.pages[p].slots[3].param = 7;
  };
  tiles(3, TFT_TPL_GRID_2X2); tiles(4, TFT_TPL_GRID_3X2); tiles(5, TFT_TPL_LIST_4); tiles(6, TFT_TPL_SPLIT_1_2);
  tftConfigCommit(c);
  run(600);

  page(0); shot(dir, "scenes_page");
  g_mute = {5};
  button(0); run(200);
  expect("the first command goes at once", sentAt("scene ch=4 action=4 level=15") >= 0);
  tftScenesRead(r); expect("the rest waits", r.state == TFT_SS_SENDING && r.sent < 5);
  run(900);
  expect("all five, in order", scenesSent() == 5 && sentAt("scene ch=11 action=5 level=40 cct=255 temp=0 rgb=FF8800") < sentAt("scene ch=5 action=3 level=100") &&
         sentAt("scene ch=3 action=6 level=0 cct=255 temp=2150") < sentAt("scene ch=8 action=1"));
  shot(dir, "scenes_waiting");
  button(0); expect("a tap while it runs changes nothing", scenesSent() == 5);
  run(5500); tftScenesRead(r);
  expect("one device didn't answer", r.state == TFT_SS_DONE && r.failed == 1 && r.result[2] == TFT_SR_NO_ANSWER);
  shot(dir, "scenes_no_answer");
  g_mute.clear(); g_log.clear();

  button(1); run(1500); shot(dir, "scenes_progress");
  button(4); run(600);
  const int before = scenesSent();
  run(3000); tftScenesRead(r);
  expect("another scene stops the first", r.scene == 5 && scenesSent() == before && sentAt("scene ch=71") < 0);
  g_log.clear();
  const uint32_t t0 = s_ms;
  button(1);
  while (tftScenesRead(r), r.state != TFT_SS_DONE && s_ms - t0 < 20000) run(50);
  printf("      32 channels: %u ms\n", s_ms - t0);
  expect("32 channels", scenesSent() == 32 && r.failed == 0 && s_ms - t0 < 7000);
  run(300); shot(dir, "scenes_done");
  run(9000); g_log.clear();

  button(2); shot(dir, "scenes_confirm");
  expect("nothing after one tap", scenesSent() == 0);
  run(4500); button(2); expect("a late second tap asks again", scenesSent() == 0);
  button(2); run(600); expect("the second tap starts it", scenesSent() == 2);
  run(3000);

  findCh(0)->s.online = false; g_log.clear();
  button(3); run(3000); tftScenesRead(r);
  expect("offline, missing and gate: skipped, the rest is done",
         r.result[0] == TFT_SR_OFFLINE && r.result[1] == TFT_SR_OK && r.result[2] == TFT_SR_SKIPPED && r.result[3] == TFT_SR_SKIPPED &&
         r.result[4] == TFT_SR_OK && r.failed == 3 && scenesSent() == 2);
  shot(dir, "scenes_failed");
  tap(80, 32 + 181, 900); shot(dir, "scenes_failed_list");
  findCh(0)->s.online = true; run(9000); g_log.clear();
  findCh(8)->s.kind = TFT_CK_DIMMER; button(4); run(600); tftScenesRead(r);
  expect("another kind of channel now: skipped", r.result[0] == TFT_SR_SKIPPED && scenesSent() == 0);
  findCh(8)->s.kind = TFT_CK_RELAY;
  button(5); run(300); shot(dir, "scenes_empty_scene");
  run(61000); tap(240, 160); page(0); shot(dir, "scenes_again");

  page(1); shot(dir, "scenes_none");
  page(2); shot(dir, "scenes_two");
  page(3); shot(dir, "scene_tiles_2x2");
  tap(122, 32 + 63); shot(dir, "scene_tile_confirm");
  expect("tile: nothing after one tap", scenesSent() == 0);
  tap(122, 32 + 63); run(800); expect("tile: the second starts it", scenesSent() == 2);
  shot(dir, "scene_tile_done");
  tap(122, 32 + 181); run(300); shot(dir, "scene_tile_runs"); run(3000); shot(dir, "scene_tile_failed");
  page(4); shot(dir, "scene_tiles_3x2");
  page(5); shot(dir, "scene_tiles_list");
  page(6); shot(dir, "scene_tiles_hero");

  static TftScene test;
  memset(&test, 0, sizeof(test)); strcpy(test.name, "Test"); test.count = 1;
  test.rows[0].ch = 8; test.rows[0].kind = TFT_CK_RELAY; test.rows[0].action = TFT_SC_ON;
  g_log.clear();
  expect("a test from the editor", tftScenesTest(test)); run(300); tftScenesRead(r);
  expect("runs as number 0", r.scene == 0 && r.state == TFT_SS_DONE && scenesSent() == 1);
  // deleted while its page is open
  page(0); memset(&f.scenes[0], 0, sizeof(f.scenes[0])); f.version = TFT_SCENE_VERSION; tftScenesSubmit(f); run(600);
  shot(dir, "scenes_deleted");
  printf("\nscene errors: %d\n", errors);
  return errors ? 1 : 0;
}

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : ".";
  g_ota_supported = !(argc > 2 && strcmp(argv[2], "noota") == 0);
  strcpy(g_ota.gw_cur, "Z2S-1.9.39-22/12/26");
  strcpy(g_ota.ncp_cur, "NCP-1.4.2-30/1 R1 U5");
  g_zb_disabled = (argc > 2 && strcmp(argv[2], "nozb") == 0);
  buildFakeGateway();

  lv_init();
  lv_tick_set_cb(tickCb);
  lv_display_t* disp = lv_display_create(W, H);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565_SWAPPED);
  lv_display_set_buffers(disp, s_draw_buf, nullptr, sizeof(s_draw_buf),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flushCb);
  lv_indev_t* ind = lv_indev_create();
  lv_indev_set_type(ind, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(ind, touchCb);
  lv_indev_add_event_cb(ind, touchResetCb, LV_EVENT_INDEV_RESET, nullptr);

  tftConfigLoad();
  tftScenesBegin();
  tftUiInit(disp);
  run(1200);
  shot(dir, "home_defaults");

  if (argc > 2 && strcmp(argv[2], "lua") == 0) return luaPages(dir);

  if (argc > 2 && strcmp(argv[2], "remote") == 0) return remoteScreens(dir);
  if (argc > 2 && strcmp(argv[2], "touch") == 0) return touchScreens(dir);
  if (argc > 2 && strcmp(argv[2], "scripts") == 0) return scriptScreens(dir);
  if (argc > 2 && strcmp(argv[2], "anim") == 0) return animScreens(dir);
  if (argc > 2 && strcmp(argv[2], "grid") == 0) return gridScreens(dir);
  if (argc > 2 && strcmp(argv[2], "surface") == 0) return surfaceScreens(dir);
  if (argc > 2 && strcmp(argv[2], "canvas") == 0) return canvasScreens(dir);
  if (argc > 2 && strcmp(argv[2], "full") == 0) return fullScreens(dir);
  if (argc > 2 && strcmp(argv[2], "look") == 0) return lookScreens(dir);
  if (argc > 2 && strcmp(argv[2], "weather") == 0) return weatherScreens(dir, argc > 3);
  if (argc > 2 && strcmp(argv[2], "bright") == 0) return brightScreens(dir);
  if (argc > 2 && strcmp(argv[2], "image") == 0) return imageScreens(dir);
  if (argc > 2 && strcmp(argv[2], "panel") == 0) return panelScreens(dir);
  if (argc > 2 && strcmp(argv[2], "blinds") == 0) return blindScreens(dir);
  if (argc > 2 && strcmp(argv[2], "color") == 0) return colorScreens(dir);
  if (argc > 2 && strcmp(argv[2], "scenes") == 0) return sceneScreens(dir);
  if (argc > 2 && strcmp(argv[2], "controls") == 0) return controlScreens(dir);
  if (argc > 2 && strcmp(argv[2], "ota") == 0) return otaScreens(dir);
  if (argc > 2 && strcmp(argv[2], "config") == 0) return configScreens(dir, disp);
  if (argc > 2 && strcmp(argv[2], "setup") == 0) return setupScreens(dir, disp);
  if (!g_ota_supported) {       // one app slot: the System view without the update part
    sysActions(); shot(dir, "system_no_ota");
    return 0;
  }

  if (g_zb_disabled) {          // no-Zigbee mode: only the screens that differ
    nav(2);  shot(dir, "nozb_devices");
    nav(3);  shot(dir, "nozb_system");
    sysActions(); shot(dir, "nozb_actions");
    tap(122, 32 + 44 + 10 + 24); run(300); shot(dir, "nozb_pair_tap");
    demoLayout();
    run(600);
    nav(0);  shot(dir, "nozb_home_pinned");
    nav(1); nav(1); nav(1); shot(dir, "nozb_page3_permit_join");
    tap(358, 32 + 181); run(300); shot(dir, "nozb_page3_permit_tap");
    printf("\ncommands sent by the UI:\n");
    for (auto& l : g_log) printf("  %s\n", l.c_str());
    return 0;
  }

  demoLayout();
  run(600);
  shot(dir, "home_pinned");

  nav(1);  shot(dir, "page1_grid2x2");
  tap(124, 32 + 63);  run(300);  shot(dir, "page1_relay_toggled");
  tap(124, 32 + 181); run(300);  shot(dir, "hvac_modal");
  findCh(3)->s.valve_wait = true; run(600); shot(dir, "hvac_modal_valve_wait");
  findCh(3)->s.valve_wait = false;
  setV(3, 3, 45); run(600);      shot(dir, "hvac_modal_valve");
  tap(398, 115); tap(398, 115);  // "+" twice: one debounced send
  run(1200); shot(dir, "hvac_modal_set");
  tap(431, 50); run(300);        // close (X, top right of the card)
  tap(360, 32 + 63); run(300);
  tap(240, 232); run(300);       // "50%"
  shot(dir, "dimmer_modal");
  tap(431, 50); run(300);

  nav(1);  shot(dir, "page2_grid3x2");
  nav(1);  shot(dir, "page3_hero");
  tap(358, 32 + 181); run(300); shot(dir, "page3_permit_join");
  nav(1);  shot(dir, "page4_list");
  tap(48 + 96, 298, 900); run(300); shot(dir, "page_list");
  tap(80, 32 + 34); run(300);          // page 1 from the list

  nav(2);  shot(dir, "devices");
  tap(240, 100); run(300); shot(dir, "device_channels");
  nav(3);  shot(dir, "system");
  sysActions(); shot(dir, "system_actions");
  tap(122, 32 + 44 + 34); run(1500); shot(dir, "system_pairing");
  tap(122, 32 + 44 + 34); run(3000);

  // Lua page: messages, badge, banner, console
  luaMsg("Pompa C.W.U. włączona", TFT_LUA_INFO);
  luaMsg("Bateria czujnika zalania 12% - wymień wkrótce", TFT_LUA_WARN);
  luaMsg("Okno w sypialni otwarte, a ogrzewanie pracuje od 25 minut. Zamknij okno albo wyłącz głowicę.", TFT_LUA_INFO);
  run(600); shot(dir, "lua_badge");
  nav(4);  shot(dir, "lua_messages");
  tap(240, 32 + 42 + 2 + 50 * 2 + 23); run(200); shot(dir, "lua_message_tap");
  run(3000);
  tap(160, 32 + 21); run(300); shot(dir, "lua_console");
  for (int i = 0; i < 40; ++i) {
    char b[64]; snprintf(b, sizeof(b), "loop %d: temp 21.%d C\n", i, i % 10);
    g_console += b;
  }
  if (g_console.size() > 1024) g_console.erase(0, g_console.size() - 1024);
  run(1200); shot(dir, "lua_console_full");
  g_lua_safe = true;
  run(1200); shot(dir, "lua_safe_mode");
  tap(240, 32 + 44 + 158); run(300); shot(dir, "lua_safe_mode_cleared");
  if (g_lua_safe) { printf("FAIL: safe mode not cleared by the button\n"); return 1; }
  run(3000);
  tap(60, 32 + 21); run(300);
  nav(0);
  luaMsg("ZALANIE! Czujnik w łazience wykrył wodę", TFT_LUA_ALERT);
  run(600); shot(dir, "lua_alert_banner");
  for (int i = 0; i < 6; ++i) { char b[32]; snprintf(b, sizeof(b), "Info %d", i); luaMsg(b, TFT_LUA_INFO, 30); }
  tap(240, 32 + 6 + 22); run(300); shot(dir, "lua_from_banner");
  nav(4 - 4); run(35000); nav(4); shot(dir, "lua_ttl_expired");
  nav(0);  shot(dir, "home_after");

  run(61000); shot(dir, "dimmed");
  run(250000); shot(dir, "night_clock");
  tap(240, 160); run(500); shot(dir, "woken");

  printf("\ncommands sent by the UI:\n");
  for (auto& l : g_log) printf("  %s\n", l.c_str());
  return 0;
}
