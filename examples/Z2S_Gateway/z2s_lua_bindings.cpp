#include "z2s_lua_bindings.h"

#if Z2S_ENABLE_LUA

#include <Arduino.h>
#include <WiFi.h>
#include <cmath>
#include <cstring>
#include <ctime>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/control/hvac_base.h>
#include <supla/control/roller_shutter_interface.h>
#include <supla/sensor/electricity_meter.h>
#include <supla/sensor/general_purpose_channel_base.h>

#include <Z2S_common.h>
#include <Z2S_custom_actions_events.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_rgbcct_interface.h>
#include <Z2S_control/Z2S_remote_action.h>
#include <Z2S_solar.h>

#include "z2s_devices_table.h"
#include "z2s_channel_value.h"
#include "z2s_channel_control.h"
#include "z2s_clock.h"
#include "z2s_pushover.h"
#include "z2s_http.h"
#include "z2s_lua_data.h"
#include "z2s_lua_http.h"
#include "z2s_lua_link.h"
#include "z2s_lua_engine.h"
#include "z2s_lua_tft.h"
#include "z2s_lua_timers.h"

#if defined(USE_TFT_DISPLAY)
#include "src/tft/tft_lua.h"
#endif

/*****************************************************************************/
// Pure C++ snapshot types & native enum tables (ZERO Lua calls under mutex)
/*****************************************************************************/

namespace {

// 2024-01-01 00:00:00 UTC — anything older means RTC/clock has not synced yet
static constexpr time_t Z2S_LUA_MIN_VALID_TIME = 1704067200;

using LuaValKind = Z2S_ValKind;
using LuaValSnapshot = Z2S_ValSnapshot;

struct NameIdEntry {
  const char* name;
  uint32_t    id;
};

static constexpr NameIdEntry ACTION_ALIASES[] = {
  {"on",            static_cast<uint32_t>(Supla::Action::TURN_ON)},
  {"off",           static_cast<uint32_t>(Supla::Action::TURN_OFF)},
  {"toggle",        static_cast<uint32_t>(Supla::Action::TOGGLE)},
  {"set",           static_cast<uint32_t>(Supla::Action::SET)},
  {"clear",         static_cast<uint32_t>(Supla::Action::CLEAR)},
  {"open",          static_cast<uint32_t>(Supla::Action::OPEN)},
  {"close",         static_cast<uint32_t>(Supla::Action::CLOSE)},
  {"stop",          static_cast<uint32_t>(Supla::Action::STOP)},
  {"open_or_stop",  static_cast<uint32_t>(Supla::Action::OPEN_OR_STOP)},
  {"close_or_stop", static_cast<uint32_t>(Supla::Action::CLOSE_OR_STOP)},
  {"brighten",      static_cast<uint32_t>(Supla::Action::BRIGHTEN_W)},
  {"dim",           static_cast<uint32_t>(Supla::Action::DIM_W)},
  // lights - native Supla actions (resolved at compile time, never stored)
  {"on_w",          static_cast<uint32_t>(Supla::Action::TURN_ON_W)},
  {"off_w",         static_cast<uint32_t>(Supla::Action::TURN_OFF_W)},
  {"toggle_w",      static_cast<uint32_t>(Supla::Action::TOGGLE_W)},
  {"on_rgb",        static_cast<uint32_t>(Supla::Action::TURN_ON_RGB)},
  {"off_rgb",       static_cast<uint32_t>(Supla::Action::TURN_OFF_RGB)},
  {"toggle_rgb",    static_cast<uint32_t>(Supla::Action::TOGGLE_RGB)},
  {"brighten_rgb",  static_cast<uint32_t>(Supla::Action::BRIGHTEN_RGB)},
  {"dim_rgb",       static_cast<uint32_t>(Supla::Action::DIM_RGB)},
  {"brighten_all",  static_cast<uint32_t>(Supla::Action::BRIGHTEN_ALL)},
  {"dim_all",       static_cast<uint32_t>(Supla::Action::DIM_ALL)},
  // lights - Z2S actions (fixed IDs)
  {"switch_white_rgb", Z2S_SUPLA_ACTION_SWITCH_WHITE_RGB},
  {"set_red",       Z2S_SUPLA_ACTION_SET_RED},
  {"set_green",     Z2S_SUPLA_ACTION_SET_GREEN},
  {"set_blue",      Z2S_SUPLA_ACTION_SET_BLUE},
  {"next_cct",      Z2S_SUPLA_ACTION_NEXT_COLOR_TEMPERATURE_PRESET},
  {"next_scene",    Z2S_SUPLA_ACTION_ACTIVATE_NEXT_SCENE},
  {"prev_scene",    Z2S_SUPLA_ACTION_ACTIVATE_PREV_SCENE},
  {"next_music",    Z2S_SUPLA_ACTION_ACTIVATE_NEXT_MUSIC_MODE},
  {"prev_music",    Z2S_SUPLA_ACTION_ACTIVATE_PREV_MUSIC_MODE},
  {"enable",        static_cast<uint32_t>(Supla::Action::ENABLE)},
  {"disable",       static_cast<uint32_t>(Supla::Action::DISABLE)},
  {"reset",         static_cast<uint32_t>(Supla::Action::RESET)},
  {"temp_up",       static_cast<uint32_t>(Supla::Action::INCREASE_TEMPERATURE)},
  {"temp_down",     static_cast<uint32_t>(Supla::Action::DECREASE_TEMPERATURE)},
  {"manual",        static_cast<uint32_t>(Supla::Action::SWITCH_TO_MANUAL_MODE)},
  {"heat",          static_cast<uint32_t>(Supla::Action::SWITCH_TO_MANUAL_MODE_HEAT)},
  {"cool",          static_cast<uint32_t>(Supla::Action::SWITCH_TO_MANUAL_MODE_COOL)},
  {"heat_cool",     static_cast<uint32_t>(Supla::Action::SWITCH_TO_MANUAL_MODE_HEAT_COOL)},
  {"schedule",      static_cast<uint32_t>(Supla::Action::SWITCH_TO_WEEKLY_SCHEDULE_MODE)},
};

static constexpr NameIdEntry EVENT_ALIASES[] = {
  {"change",        static_cast<uint32_t>(Supla::Event::ON_CHANGE)},
  {"on",            static_cast<uint32_t>(Supla::Event::ON_TURN_ON)},
  {"off",           static_cast<uint32_t>(Supla::Event::ON_TURN_OFF)},
  {"open",          static_cast<uint32_t>(Supla::Event::ON_OPEN)},
  {"close",         static_cast<uint32_t>(Supla::Event::ON_CLOSE)},
  {"press",         static_cast<uint32_t>(Supla::Event::ON_PRESS)},
  {"release",       static_cast<uint32_t>(Supla::Event::ON_RELEASE)},
  {"hold",          static_cast<uint32_t>(Supla::Event::ON_HOLD)},
  {"hold_release",  static_cast<uint32_t>(Supla::Event::ON_HOLD_RELEASE)},
  {"click1",        static_cast<uint32_t>(Supla::Event::ON_CLICK_1)},
  {"click2",        static_cast<uint32_t>(Supla::Event::ON_CLICK_2)},
  {"click3",        static_cast<uint32_t>(Supla::Event::ON_CLICK_3)},
  {"click4",        static_cast<uint32_t>(Supla::Event::ON_CLICK_4)},
  {"click5",        static_cast<uint32_t>(Supla::Event::ON_CLICK_5)},
  {"online",        static_cast<uint32_t>(Supla::Event::ON_CHANNEL_ONLINE)},
  {"offline",       static_cast<uint32_t>(Supla::Event::ON_CHANNEL_OFFLINE)},
  {"hvac_heating",  static_cast<uint32_t>(Supla::Event::ON_HVAC_HEATING)},
  {"hvac_cooling",  static_cast<uint32_t>(Supla::Event::ON_HVAC_COOLING)},
  {"hvac_standby",  static_cast<uint32_t>(Supla::Event::ON_HVAC_STANDBY)},
  {"tick1",         Z2S_SUPLA_EVENT_ON_EVERY_SECOND},
  {"tick5",         Z2S_SUPLA_EVENT_ON_EVERY_5_SECONDS},
  {"tick30",        Z2S_SUPLA_EVENT_ON_EVERY_30_SECONDS},
  {"tick60",        Z2S_SUPLA_EVENT_ON_EVERY_60_SECONDS},
  {"tick24h",       Z2S_SUPLA_EVENT_ON_EVERY_24_HOURS},
  {"minute",        Z2S_SUPLA_EVENT_ON_EVERY_MINUTE},
  {"hour",          Z2S_SUPLA_EVENT_ON_EVERY_HOUR},
  {"midnight",      Z2S_SUPLA_EVENT_ON_MIDNIGHT},
  {"sunrise",       Z2S_SUPLA_EVENT_ON_SUNRISE},
  {"sunset",        Z2S_SUPLA_EVENT_ON_SUNSET},
  // gateway state (z2s.GATEWAY)
  {"supla_ready",   Z2S_SUPLA_EVENT_ON_SUPLA_REGISTERED_AND_READY},
  {"supla_lost",    Z2S_SUPLA_EVENT_ON_SUPLA_CONNECTION_LOST},
  {"network_ready", Z2S_SUPLA_EVENT_ON_NETWORK_READY},
  {"network_lost",  Z2S_SUPLA_EVENT_ON_NETWORK_LOST},
  {"zigbee_started", Z2S_SUPLA_EVENT_ON_ZIGBEE_STARTED},
  {"pairing_on",    Z2S_SUPLA_EVENT_ON_ZIGBEE_OPEN_NETWORK},
  {"pairing_off",   Z2S_SUPLA_EVENT_ON_ZIGBEE_CLOSE_NETWORK},
  {"gui_started",   Z2S_SUPLA_EVENT_ON_GUI_STARTED},
  {"time_synced",   Z2S_SUPLA_EVENT_ON_TIME_SYNCED},
  {"script_started", Z2S_SUPLA_EVENT_ON_LUA_SCRIPT_STARTED},
  {"user1",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 0},
  {"user2",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 1},
  {"user3",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 2},
  {"user4",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 3},
  {"user5",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 4},
  {"user6",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 5},
  {"user7",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 6},
  {"user8",         Z2S_SUPLA_EVENT_ON_USER_EVENT_1 + 7},
};

static bool lookupAlias(const NameIdEntry* table, size_t count,
                        const char* key, uint32_t& out_id) {
  if (!key) return false;
  for (size_t i = 0; i < count; ++i) {
    if (strcmp(table[i].name, key) == 0) {
      out_id = table[i].id;
      return true;
    }
  }
  return false;
}

// Numeric IDs are restricted to stable Z2S custom ranges (0x4000..0x5FFF, 0x8000..0xFFFF),
// excluding raw <0x4000 Supla enums and 0x6000..0x6065 LittleFS persistence IDs.
static bool isCustomZ2SActionId(uint32_t id) {
  return (id >= Z2S_SUPLA_ACTION_FIRST_ACTION) &&
         (id <= 0xFFFFUL) &&
         !(id >= Z2S_SUPLA_ACTION_CORE_ACTIONS_FIRST_ACTION &&
           id <= Z2S_SUPLA_ACTION_CORE_ACTIONS_LAST_ACTION);
}

static bool isCustomZ2SEventId(uint32_t id) {
  return (id >= Z2S_SUPLA_EVENT_FIRST_EVENT) &&
         (id <= 0xFFFFUL) &&
         !(id >= Z2S_SUPLA_EVENT_CORE_EVENT_FIRST_EVENT &&
           id <= Z2S_SUPLA_EVENT_CORE_EVENTS_LAST_EVENT);
}

static bool fieldEq(const char* field, const char* literal) {
  return field && (strcmp(field, literal) == 0);
}

static inline void luaSetIntField(lua_State* L, const char* key, lua_Integer val) {
  lua_pushinteger(L, val);
  lua_setfield(L, -2, key);
}

// Pure C++ channel reader: holds TimerAccessMutex strictly inside this scope
static inline LuaValSnapshot readChannelSnapshot(
    uint8_t ch_num, const char* field, int32_t phase_arg) {
  return Z2S_readChannelValue(ch_num, field, phase_arg);
}

static inline LuaValSnapshot readGatePinSnapshot(uint8_t gate_ch, uint8_t pin) {
  return Z2S_readGatePinValue(gate_ch, pin);
}

static void pushSnapshot(lua_State* L, const LuaValSnapshot& s) {
  switch (s.kind) {
    case LuaValKind::BOOL:   lua_pushboolean(L, s.u.b ? 1 : 0); break;
    case LuaValKind::INT:    lua_pushinteger(L, s.u.i); break;
    case LuaValKind::NUMBER: lua_pushnumber(L, s.u.f); break;
    default:                 lua_pushnil(L); break;
  }
}

}  // namespace

/*****************************************************************************/
// Lifecycle & Queue Plumbing
/*****************************************************************************/

const char* Z2S_LuaBridge::eventAlias(uint16_t supla_evt) {
  for (const auto& entry : EVENT_ALIASES) {
    if (entry.id == supla_evt) {
      return entry.name;
    }
  }
  return nullptr;
}

void Z2S_LuaBridge::begin(void (*event_sink)(const Z2S_LuaEvent& ev)) {
  _event_sink = event_sink;
  if (!_cmd_queue) {
    _cmd_queue = xQueueCreateStatic(
        CMD_QUEUE_DEPTH, sizeof(Z2S_LuaCmd),
        _cmd_queue_storage, &_cmd_queue_struct);
  }
}

bool Z2S_LuaBridge::enqueueCmd(const Z2S_LuaCmd& cmd, TickType_t wait_ticks) {
  if (!_cmd_queue) return false;
  return xQueueSend(_cmd_queue, &cmd, wait_ticks) == pdTRUE;
}

bool Z2S_LuaBridge::enqueueUnwatchAll() {
  // Watches of the old script must never be replayed after the unwatch
  _pending_count      = 0;
  _script_watch_count = 0;

  Z2S_LuaCmd cmd{};
  cmd.type = Z2S_LuaCmdType::UNWATCH_ALL;
  // Worker task context: loop() drains the queue, so a short block is safe
  // and guarantees the old watches are really disabled before new ones.
  if (!enqueueCmd(cmd, pdMS_TO_TICKS(100))) {
    log_e("[LUA] UNWATCH_ALL could not be queued - old watches stay active");
    return false;
  }
  return true;
}

bool Z2S_LuaBridge::flushPendingWatches(TickType_t wait_ticks) {
  uint8_t sent = 0;
  while (sent < _pending_count) {
    if (!enqueueCmd(_pending_watches[sent], wait_ticks)) break;
    ++sent;
  }
  if (sent > 0) {
    // Keep FIFO order of the remaining entries
    for (uint8_t i = sent; i < _pending_count; ++i) {
      _pending_watches[i - sent] = _pending_watches[i];
    }
    _pending_count -= sent;
  }
  if (_pending_count > 0 && wait_ticks > 0) {
    log_w("[LUA] %u watch(es) still pending (command queue full)",
          static_cast<unsigned>(_pending_count));
  }
  return _pending_count == 0;
}

void Z2S_LuaBridge::WatchReceiver::handleAction(int event, int action) {
  auto& br = Z2S_LuaBridge::instance();
  if (!br._event_sink) return;
  if (action < 0 || static_cast<size_t>(action) >= MAX_WATCHES) return;

  const auto& slot = br._watches[action];
  if (!slot.active) return;

  Z2S_LuaEvent ev{};
  ev.channel    = slot.channel;
  ev.watch_slot = static_cast<uint8_t>(action);
  ev.event_id   = static_cast<uint16_t>(event);
  br._event_sink(ev);
}

/*****************************************************************************/
// Main-Loop Command Drainer (runs inside loop() right after SuplaDevice.iterate())
/*****************************************************************************/

void Z2S_LuaBridge::drainCommands() {
  if (!_cmd_queue) return;

  Z2S_LuaCmd cmd{};
  uint8_t processed = 0;
  while (processed < 16 && xQueueReceive(_cmd_queue, &cmd, 0) == pdTRUE) {
    ++processed;
    switch (cmd.type) {
      case Z2S_LuaCmdType::ACTION:
        execAction(cmd.channel, cmd.arg_u32);
        break;
      case Z2S_LuaCmdType::SET_PIN:
        execSetPin(cmd.channel, cmd.arg_u8, cmd.sub_op);
        break;
      case Z2S_LuaCmdType::SET_BRIGHTNESS:
        execSetBrightness(cmd.channel, cmd.arg_u8);
        break;
      case Z2S_LuaCmdType::SET_POSITION:
        execSetPosition(cmd.channel, cmd.arg_u8);
        break;
      case Z2S_LuaCmdType::SET_TEMPERATURE:
        execSetTemperature(cmd.channel, Z2S_luaSetpointHeat(cmd.arg_u32),
                           Z2S_luaSetpointCool(cmd.arg_u32),
                           (cmd.sub_op & 0x01) != 0,
                           (cmd.sub_op & 0x02) != 0);
        break;
      case Z2S_LuaCmdType::WATCH:
        execWatch(cmd.channel, cmd.arg_u32);
        break;
      case Z2S_LuaCmdType::UNWATCH_ALL:
        execUnwatchAll();
        break;
      case Z2S_LuaCmdType::SET_RGB:
        execSetRGB(cmd.channel, cmd.arg_u32, cmd.arg_u8);
        break;
      case Z2S_LuaCmdType::SET_COLOR_BRIGHTNESS:
        execSetColorBrightness(cmd.channel, cmd.arg_u8);
        break;
      case Z2S_LuaCmdType::SET_CCT:
        execSetCCT(cmd.channel, cmd.arg_u8);
        break;
      case Z2S_LuaCmdType::SET_VALUE:
        execSetValue(cmd.channel, cmd.arg_u32);
        break;
      case Z2S_LuaCmdType::SET_HUMIDITY:
        execSetHumidity(cmd.channel, cmd.arg_u32);
        break;
      case Z2S_LuaCmdType::SET_MANUAL:
        if (!Z2S_controllerManual(cmd.channel, static_cast<uint16_t>(cmd.arg_u32)))
          log_w("[LUA] set_manual ignored: ch %u is not a controller", cmd.channel);
        break;
    }
  }
}

// Channel of another SUPLA device (SupLAN). false = ch is not one.
static bool setRemote(uint8_t ch, Z2S_Remote::Op op, int32_t a, int16_t b = 0) {
#if Z2S_SDK_HAS_SUPLAN
  if (auto* remote = getSupLanRemotePtr(ch)) {
    if (!remote->send(op, a, b))
      log_w("[LUA] remote ch %u: not possible with its source", ch);
    return true;
  }
#endif
  return false;
}

void Z2S_LuaBridge::execAction(uint8_t ch, uint32_t native_action_id) {
  Supla::ActionHandler* handler = getActionHandlerPtr(ch);
  if (!handler) {
    log_w("[LUA] action ignored: no ActionHandler for ch %u", ch);
    return;
  }
  handler->handleAction(0, static_cast<int>(native_action_id));
}

void Z2S_LuaBridge::execSetPin(uint8_t gate_ch, uint8_t pin, uint8_t sub_op) {
  if (pin > 31) return;

  Z2S_Core* core = Z2S_Core::getZ2SCoreByChannelNumber(gate_ch);
  if (!core || core->getZ2SLocalChannelType() != LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {
    log_w("[LUA] set_pin ignored: ch %u is not a Logic Gate", gate_ch);
    return;
  }

  uint32_t base = Z2S_SUPLA_ACTION_CLEAR_LOGIC_GATE_PIN_FIRST_ACTION;
  if (sub_op == 1)      base = Z2S_SUPLA_ACTION_SET_LOGIC_GATE_PIN_FIRST_ACTION;
  else if (sub_op == 2) base = Z2S_SUPLA_ACTION_TOGGLE_LOGIC_GATE_PIN_FIRST_ACTION;

  if (auto* handler = getActionHandlerPtr(gate_ch)) {
    handler->handleAction(0, static_cast<int>(base + pin));
  }
}

void Z2S_LuaBridge::execSetBrightness(uint8_t ch, uint8_t pct) {
  if (pct > 100) pct = 100;
  if (setRemote(ch, Z2S_Remote::OP_BRIGHTNESS, pct)) return;

  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel()) return;

  Supla::Channel* sch = el->getChannel();

  if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
    static_cast<Supla::Control::LocalPWM*>(el)->setBrightness(pct);
    return;
  }

  // every Zigbee light (old dimmer channels and new light channels) is the
  // unified light class - goes through its normal state path
  if ((sch->getChannelType() == SUPLA_CHANNELTYPE_DIMMER) ||
      (sch->getChannelType() == SUPLA_CHANNELTYPE_DIMMERANDRGBLED)) {
    static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el)->
      setDimmerBrightness(pct);
  }
}

// Zigbee light channels only (every one is Z2S_RGBCCTInterface); local GPIO
// PWM dimmers are not. with_dimmer: also old dimmer channels (CCT)
static Supla::Control::Z2S_RGBCCTInterface* luaLightElement(
    uint8_t ch, bool with_dimmer) {
  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel() || !core ||
      (core->getZ2SLocalChannelType() != 0)) {
    return nullptr;
  }
  switch (el->getChannel()->getChannelType()) {
    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      return static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el);
    case SUPLA_CHANNELTYPE_DIMMER:
      return with_dimmer ?
        static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el) : nullptr;
    default:
      return nullptr;
  }
}

void Z2S_LuaBridge::execSetRGB(uint8_t ch, uint32_t rgb, uint8_t color_pct) {
  if (setRemote(ch, Z2S_Remote::OP_RGB, rgb, color_pct)) return;
  auto* light = luaLightElement(ch, false);
  if (!light) {
    log_w("[LUA] set_rgb ignored: ch %u is not a Zigbee RGB light", ch);
    return;
  }
  light->setRGBColor((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF,
                     color_pct ? color_pct : -1);
}

void Z2S_LuaBridge::execSetColorBrightness(uint8_t ch, uint8_t pct) {
  if (setRemote(ch, Z2S_Remote::OP_COLOR_BRIGHTNESS, pct)) return;
  auto* light = luaLightElement(ch, false);
  if (!light) {
    log_w("[LUA] set_color_brightness ignored: ch %u is not a Zigbee RGB light",
          ch);
    return;
  }
  light->setColorBrightness(pct > 100 ? 100 : pct);
}

void Z2S_LuaBridge::execSetCCT(uint8_t ch, uint8_t pct) {
  if (setRemote(ch, Z2S_Remote::OP_CCT, pct)) return;
  auto* light = luaLightElement(ch, true);
  if (!light) {
    log_w("[LUA] set_cct ignored: ch %u is not a Zigbee light", ch);
    return;
  }
  light->setColorTemperaturePct(pct > 100 ? 100 : pct);
}

// Only Local virtual GPM: its value is set by actions and never overwritten
// by a device, so a value written here stays until the next one. Zigbee and
// calculated GPMs are refused: their own readings would replace it.
void Z2S_LuaBridge::execSetValue(uint8_t ch, uint32_t float_bits) {
  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel() || !core ||
      (core->getZ2SLocalChannelType() != LOCAL_CHANNEL_TYPE_VIRTUAL_GPM)) {
    log_w("[LUA] set_value ignored: ch %u is not a local virtual GPM", ch);
    return;
  }

  float value;
  memcpy(&value, &float_bits, sizeof(value));

  auto* gpm = static_cast<Supla::Sensor::LocalVirtualGPM*>(el);
  gpm->clearValueRestored();
  gpm->setValue(std::isnan(value) ? NAN : static_cast<double>(value));
}

// Local virtual thermhygrometer with no source channel: its values are set
// only from Lua, so nothing overwrites them. With a source it copies that
// channel, and a value set here would be replaced at the next refresh.
static Supla::Sensor::LocalVirtualThermHygroMeter* luaFreeVirtualTH(
    uint8_t ch) {
  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel() || !core ||
      (core->getZ2SLocalChannelType() !=
       LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER)) {
    return nullptr;
  }
  auto* vth = static_cast<Supla::Sensor::LocalVirtualThermHygroMeter*>(el);
  return vth->hasSourceChannel() ? nullptr : vth;
}

void Z2S_LuaBridge::execSetHumidity(uint8_t ch, uint32_t float_bits) {
  auto* vth = luaFreeVirtualTH(ch);
  if (!vth) {
    log_w("[LUA] set_humidity ignored: ch %u is not a local virtual "
          "thermhygrometer without a source", ch);
    return;
  }

  float value;
  memcpy(&value, &float_bits, sizeof(value));
  vth->setValuesFromLua(NAN, std::isnan(value) ?
                        HUMIDITY_NOT_AVAILABLE : static_cast<double>(value));
}

void Z2S_LuaBridge::execSetPosition(uint8_t ch, uint8_t pct) {
  if (pct > 100) pct = 100;
  if (setRemote(ch, Z2S_Remote::OP_POSITION, pct)) return;

  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  if (!el || !el->getChannel()) return;

  if (el->getChannel()->getChannelType() == SUPLA_CHANNELTYPE_RELAY &&
      el->getChannel()->isRollerShutterRelayType()) {
    static_cast<Supla::Control::RollerShutterInterface*>(el)->setTargetPosition(pct);
  }
}

// Same path as a new setpoint from the Supla app/server
// (HvacBase::handleNewValueFromServer -> applyNewRuntimeSettings), and as
// Z2S_TRVInterface::sendHvacTemperatureSetpoint(). A bare
// setTemperatureSetpointHeat() would be overwritten by the weekly schedule
// within seconds and would not update the stored manual setpoints.
//  - weekly schedule: override of the current program (or switch to manual,
//    if the channel is configured that way) - like the app
//  - manual: new setpoint(s), mode kept
//  - OFF without schedule: switches to the last manual mode - like the app
//  - keep_off: a thermostat that is OFF right now (by hand, or by an OFF
//    program of the schedule) is left untouched. HvacBase has no public way
//    to store a manual setpoint without switching on, so nothing is stored.
void Z2S_LuaBridge::execSetTemperature(uint8_t ch, int16_t heat, int16_t cool,
                                       bool keep_off, bool setpoint_only) {
  if (setRemote(ch, keep_off ? Z2S_Remote::OP_SETPOINT_KEEP_OFF
                             : Z2S_Remote::OP_SETPOINT, heat, cool)) return;

  // z2s.set_temperature(): a local virtual thermhygrometer without a source
  auto* vth = setpoint_only ? nullptr : luaFreeVirtualTH(ch);
  if (vth) {
    if (heat == INT16_MIN) {
      log_w("[LUA] set_temperature ignored: ch %u needs a temperature", ch);
      return;
    }
    vth->setValuesFromLua(heat / 100.0, NAN);
    return;
  }

  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  if (!el || !el->getChannel() ||
      el->getChannel()->getChannelType() != SUPLA_CHANNELTYPE_HVAC) {
    // a PI / PID controller has one setpoint; it logs why it can't be set
    if (setpoint_only && heat != INT16_MIN && Z2S_isController(ch)) {
      Z2S_controllerSetpoint(ch, heat);
      return;
    }
    if (setpoint_only)
      log_w("[LUA] set_setpoint ignored: ch %u is not a thermostat or controller", ch);
    else
      log_w("[LUA] set_temperature ignored: ch %u is not a virtual "
            "thermhygrometer without a source (thermostat: z2s.set_setpoint)",
            ch);
    return;
  }

  // old scripts: z2s.set_temperature() on a thermostat still works
  static bool deprecation_logged = false;
  if (!setpoint_only && !deprecation_logged) {
    deprecation_logged = true;
    log_w("[LUA] z2s.set_temperature() on thermostat ch %u is deprecated, "
          "use z2s.set_setpoint()", ch);
  }

  auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
  if (hvac->isMasterThermostatSet()) {
    log_w("[LUA] set_setpoint ignored: ch %u follows a master thermostat", ch);
    return;
  }

  if (keep_off && hvac->getMode() == SUPLA_HVAC_MODE_OFF) {
    log_i("[LUA] set_setpoint skipped: ch %u is off (keep_off)", ch);
    return;
  }

  if (!hvac->applyNewRuntimeSettings(SUPLA_HVAC_MODE_NOT_SET, heat, cool, 0)) {
    log_w("[LUA] set_setpoint rejected by ch %u (heat=%d cool=%d)",
          ch, heat, cool);
  }
}

bool Z2S_LuaBridge::isClientAlive(Supla::ActionHandlerClient* target) {
  if (!target) return false;
  for (auto* p = Supla::LocalAction::getClientListPtr(); p != nullptr; p = p->next) {
    if (p == target) return true;
  }
  return false;
}

void Z2S_LuaBridge::execWatch(uint8_t ch, uint32_t native_event_id) {
  Supla::LocalAction* la = getLocalActionPtr(ch);
  if (!la) {
    log_w("[LUA] watch ignored: ch %u has no LocalAction", ch);
    return;
  }

  uint16_t evt = static_cast<uint16_t>(native_event_id);

  // Auto-start GatewayEvents cyclic timer when watching tick1/5/30/60/24h
  if (ch == GATEWAY_EVENTS_CHANNEL_NUMBER &&
      (evt == Z2S_SUPLA_EVENT_ON_EVERY_SECOND ||
       evt == Z2S_SUPLA_EVENT_ON_EVERY_5_SECONDS ||
       evt == Z2S_SUPLA_EVENT_ON_EVERY_30_SECONDS ||
       evt == Z2S_SUPLA_EVENT_ON_EVERY_60_SECONDS ||
       evt == Z2S_SUPLA_EVENT_ON_EVERY_24_HOURS)) {
    if (!GatewayEventsInstance.isCyclicEventEnabled()) {
      GatewayEventsInstance.handleAction(0, Z2S_SUPLA_ACTION_START_TIMER);
      log_i("[LUA] Auto-started GatewayEvents cyclic timer (evt=0x%04X)", evt);
    }
  }

  // 1. Reuse existing slot for identical (ch, evt) across script reloads
  int free_idx = -1;
  for (size_t i = 0; i < MAX_WATCHES; ++i) {
    if (_watches[i].client_ptr && !isClientAlive(_watches[i].client_ptr)) {
      _watches[i] = {};  // Target channel was deleted at runtime
    }
    if (_watches[i].client_ptr &&
        _watches[i].channel == ch &&
        _watches[i].supla_evt == evt) {
      _watches[i].active = true;
      _watches[i].client_ptr->enable();
      return;
    }
    if (free_idx < 0 && !_watches[i].client_ptr) {
      free_idx = static_cast<int>(i);
    }
  }

  // 2. If full, reclaim an inactive slot
  if (free_idx < 0) {
    for (size_t i = 0; i < MAX_WATCHES; ++i) {
      if (!_watches[i].active) {
        if (isClientAlive(_watches[i].client_ptr)) {
          delete _watches[i].client_ptr;
        }
        _watches[i] = {};
        free_idx = static_cast<int>(i);
        break;
      }
    }
  }

  if (free_idx < 0) {
    log_e("[LUA] watch table full (max %u)", static_cast<unsigned>(MAX_WATCHES));
    return;
  }

  la->addAction(free_idx, &_watch_receiver, evt);

  Supla::ActionHandlerClient* found = nullptr;
  for (auto* p = Supla::LocalAction::getClientListPtr(); p != nullptr; p = p->next) {
    if (p->trigger == la && p->client == &_watch_receiver &&
        p->onEvent == evt && p->action == free_idx) {
      found = p;
      break;
    }
  }

  if (found) {
    _watches[free_idx].channel    = ch;
    _watches[free_idx].supla_evt  = evt;
    _watches[free_idx].active     = true;
    _watches[free_idx].client_ptr = found;
  }
}

void Z2S_LuaBridge::execUnwatchAll() {
  for (size_t i = 0; i < MAX_WATCHES; ++i) {
    if (_watches[i].client_ptr) {
      if (isClientAlive(_watches[i].client_ptr)) {
        _watches[i].client_ptr->disable();
      } else {
        _watches[i].client_ptr = nullptr;
      }
    }
    _watches[i].active = false;
  }
}

/*****************************************************************************/
// Lua C Bindings (NO mutex held while calling any lua_* / luaL_* function)
/*****************************************************************************/

int Z2S_LuaBridge::l_get(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  if (ch < 0 || ch > 254) {
    lua_pushnil(L);
    return 1;
  }

  const char* field = luaL_optstring(L, 2, nullptr);
  lua_Integer phase = luaL_optinteger(L, 3, 0);

  LuaValSnapshot snap = readChannelSnapshot(
      static_cast<uint8_t>(ch), field, static_cast<int32_t>(phase));
  pushSnapshot(L, snap);
  return 1;
}

int Z2S_LuaBridge::l_get_pin(lua_State* L) {
  lua_Integer gate_ch = luaL_checkinteger(L, 1);
  lua_Integer pin     = luaL_checkinteger(L, 2);
  if (gate_ch < 0 || gate_ch > 254 || pin < 0 || pin > 31) {
    lua_pushnil(L);
    return 1;
  }

  LuaValSnapshot snap = readGatePinSnapshot(
      static_cast<uint8_t>(gate_ch), static_cast<uint8_t>(pin));
  pushSnapshot(L, snap);
  return 1;
}

int Z2S_LuaBridge::l_set_pin(lua_State* L) {
  lua_Integer gate_ch = luaL_checkinteger(L, 1);
  lua_Integer pin     = luaL_checkinteger(L, 2);
  luaL_argcheck(L, gate_ch >= 0 && gate_ch <= 254, 1, "channel out of range");
  luaL_argcheck(L, pin >= 0 && pin <= 31, 2, "pin must be 0..31");

  uint8_t sub_op = 2;  // toggle
  if (lua_isboolean(L, 3)) {
    sub_op = lua_toboolean(L, 3) ? 1 : 0;
  } else if (lua_isinteger(L, 3)) {
    sub_op = (lua_tointeger(L, 3) != 0) ? 1 : 0;
  } else if (lua_type(L, 3) == LUA_TSTRING) {
    const char* s = lua_tostring(L, 3);
    if (strcmp(s, "set") == 0 || strcmp(s, "on") == 0)         sub_op = 1;
    else if (strcmp(s, "clear") == 0 || strcmp(s, "off") == 0) sub_op = 0;
    else if (strcmp(s, "toggle") == 0)                         sub_op = 2;
    else return luaL_argerror(L, 3, "expected bool, 0/1, or 'set'/'clear'/'toggle'");
  } else if (!lua_isnoneornil(L, 3)) {
    return luaL_argerror(L, 3, "expected bool, 0/1, or 'toggle'");
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_PIN;
  cmd.channel = static_cast<uint8_t>(gate_ch);
  cmd.arg_u8  = static_cast<uint8_t>(pin);
  cmd.sub_op  = sub_op;

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_action(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");

  uint32_t act_id = 0;
  if (lua_type(L, 2) == LUA_TSTRING) {
    const char* name = lua_tostring(L, 2);
    if (!lookupAlias(ACTION_ALIASES, sizeof(ACTION_ALIASES) / sizeof(ACTION_ALIASES[0]),
                     name, act_id)) {
      return luaL_argerror(L, 2, "unknown action alias");
    }
  } else if (lua_isinteger(L, 2)) {
    act_id = static_cast<uint32_t>(lua_tointeger(L, 2));
    if (!isCustomZ2SActionId(act_id)) {
      return luaL_argerror(
          L, 2, "use string alias for Supla actions; numbers are for Z2S 0x4000+/0x8000+ IDs");
    }
  } else {
    return luaL_argerror(L, 2, "expected action alias string or Z2S custom ID");
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::ACTION;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u32 = act_id;

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_brightness(lua_State* L) {
  lua_Integer ch  = luaL_checkinteger(L, 1);
  lua_Integer pct = luaL_checkinteger(L, 2);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_BRIGHTNESS;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u8  = static_cast<uint8_t>(pct);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_rgb(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  lua_Integer r  = luaL_checkinteger(L, 2);
  lua_Integer g  = luaL_checkinteger(L, 3);
  lua_Integer b  = luaL_checkinteger(L, 4);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");
  luaL_argcheck(L, r >= 0 && r <= 255, 2, "red must be 0..255");
  luaL_argcheck(L, g >= 0 && g <= 255, 3, "green must be 0..255");
  luaL_argcheck(L, b >= 0 && b <= 255, 4, "blue must be 0..255");

  lua_Integer pct = 0;  // keep
  if (!lua_isnoneornil(L, 5)) {
    pct = luaL_checkinteger(L, 5);
    luaL_argcheck(L, pct >= 1 && pct <= 100, 5,
                  "colour brightness must be 1..100 (nil = keep)");
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_RGB;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u8  = static_cast<uint8_t>(pct);
  cmd.arg_u32 = (static_cast<uint32_t>(r) << 16) |
                (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_color_brightness(lua_State* L) {
  lua_Integer ch  = luaL_checkinteger(L, 1);
  lua_Integer pct = luaL_checkinteger(L, 2);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_COLOR_BRIGHTNESS;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u8  = static_cast<uint8_t>(pct);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_cct(lua_State* L) {
  lua_Integer ch  = luaL_checkinteger(L, 1);
  lua_Integer pct = luaL_checkinteger(L, 2);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_CCT;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u8  = static_cast<uint8_t>(pct);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_position(lua_State* L) {
  lua_Integer ch  = luaL_checkinteger(L, 1);
  lua_Integer pct = luaL_checkinteger(L, 2);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_POSITION;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u8  = static_cast<uint8_t>(pct);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

// z2s.set_value(ch, value) - value of a Local virtual GPM; nil = no value.
// The value travels as a float (about 7 significant digits).
// z2s.set_manual(ch [, minutes]): a controller lets go of its output for so
// long (120 by default, 0 = until z2s.action(ch, "on"))
int Z2S_LuaBridge::l_set_manual(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");
  lua_Integer minutes = luaL_optinteger(L, 2, 120);
  luaL_argcheck(L, minutes >= 0 && minutes <= 3825, 2, "minutes must be 0..3825");

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_MANUAL;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u32 = static_cast<uint32_t>(minutes);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_value(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");

  float value = NAN;
  if (!lua_isnoneornil(L, 2)) {
    lua_Number v = luaL_checknumber(L, 2);
    luaL_argcheck(L, std::isfinite(v) && std::fabs(v) <= 1.0e9, 2,
                  "value must be a finite number (|value| <= 1e9)");
    value = static_cast<float>(v);
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_VALUE;
  cmd.channel = static_cast<uint8_t>(ch);
  memcpy(&cmd.arg_u32, &value, sizeof(value));

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

// z2s.set_humidity(ch, pct) - humidity of a Local virtual thermhygrometer
// without a source channel; nil = not available.
int Z2S_LuaBridge::l_set_humidity(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");

  float value = NAN;
  if (!lua_isnoneornil(L, 2)) {
    lua_Number v = luaL_checknumber(L, 2);
    luaL_argcheck(L, std::isfinite(v) && v >= 0.0 && v <= 100.0, 2,
                  "humidity must be 0..100 (%)");
    value = static_cast<float>(v);
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_HUMIDITY;
  cmd.channel = static_cast<uint8_t>(ch);
  memcpy(&cmd.arg_u32, &value, sizeof(value));

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

// Optional setpoint argument in °C -> 0.01 °C, INT16_MIN when nil/absent
static int16_t luaOptSetpoint(lua_State* L, int arg) {
  if (lua_isnoneornil(L, arg)) return INT16_MIN;
  lua_Number c = luaL_checknumber(L, arg);
  luaL_argcheck(L, std::isfinite(c) && c >= -100.0 && c <= 100.0, arg,
                "temperature must be -100..100 (degrees C)");
  return static_cast<int16_t>(std::lround(c * 100.0));
}

// z2s.set_setpoint(ch, heat_c [, cool_c [, keep_off]])
// heat_c may be nil to change only the cooling setpoint.
// keep_off = true: do nothing if the thermostat is off when the command runs
// (checked in the main loop, so the return value still only means "queued").
// Shared with:
// z2s.set_temperature(ch, temp_c) - a virtual thermhygrometer without a
// source; on a thermostat it still sets the setpoint (deprecated, kept for
// scripts written before z2s.set_setpoint()).
int Z2S_LuaBridge::pushSetTemperature(lua_State* L, bool setpoint_only) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");

  int16_t heat = luaOptSetpoint(L, 2);
  int16_t cool = luaOptSetpoint(L, 3);
  if (heat == INT16_MIN && cool == INT16_MIN) {
    return luaL_argerror(L, 2, "expected heat and/or cool temperature");
  }

  bool keep_off = false;
  if (lua_isboolean(L, 4)) {
    keep_off = lua_toboolean(L, 4);
  } else if (!lua_isnoneornil(L, 4)) {
    return luaL_argerror(L, 4, "keep_off must be true or false");
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::SET_TEMPERATURE;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.sub_op  = (keep_off ? 0x01 : 0) | (setpoint_only ? 0x02 : 0);
  cmd.arg_u32 = Z2S_luaPackSetpoints(heat, cool);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

int Z2S_LuaBridge::l_set_temperature(lua_State* L) {
  return pushSetTemperature(L, false);
}

int Z2S_LuaBridge::l_set_setpoint(lua_State* L) {
  return pushSetTemperature(L, true);
}

int Z2S_LuaBridge::l_watch(lua_State* L) {
  lua_Integer ch = luaL_checkinteger(L, 1);
  luaL_argcheck(L, ch >= 0 && ch <= 254, 1, "channel out of range");

  uint32_t evt_id = static_cast<uint32_t>(Supla::Event::ON_CHANGE);
  if (lua_type(L, 2) == LUA_TSTRING) {
    const char* name = lua_tostring(L, 2);
    if (!lookupAlias(EVENT_ALIASES, sizeof(EVENT_ALIASES) / sizeof(EVENT_ALIASES[0]),
                     name, evt_id)) {
      return luaL_argerror(L, 2, "unknown event alias");
    }
  } else if (lua_isinteger(L, 2)) {
    evt_id = static_cast<uint32_t>(lua_tointeger(L, 2));
    if (!isCustomZ2SEventId(evt_id)) {
      return luaL_argerror(
          L, 2, "use string alias for Supla events; numbers are for Z2S 0x4000+ custom IDs");
    }
  } else if (!lua_isnoneornil(L, 2)) {
    return luaL_argerror(L, 2, "expected event alias string or Z2S custom ID");
  }

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::WATCH;
  cmd.channel = static_cast<uint8_t>(ch);
  cmd.arg_u32 = evt_id;

  auto& br = instance();

  // Count distinct (channel, event) pairs of this script: the same limit as
  // the watch table in execWatch(), so z2s.watch() returns false exactly when
  // the watch could never be installed. Duplicates cost nothing.
  const uint8_t  ch_u8  = static_cast<uint8_t>(ch);
  const uint16_t evt_16 = static_cast<uint16_t>(evt_id);
  for (uint8_t i = 0; i < br._script_watch_count; ++i) {
    if ((br._script_watches[i].channel == ch_u8) &&
        (br._script_watches[i].supla_evt == evt_16)) {
      lua_pushboolean(L, 1);   // already watched by this script
      return 1;
    }
  }
  if (br._script_watch_count >= MAX_WATCHES) {
    lua_pushboolean(L, 0);     // limit reached
    return 1;
  }

  // Keep FIFO order: once something is pending, new watches queue behind it.
  // Never block here - we are inside the watchdog-timed Lua execution.
  // _pending_watches can't overflow: it holds at most the MAX_WATCHES
  // distinct watches counted above.
  if (!((br._pending_count == 0) && br.enqueueCmd(cmd))) {
    br._pending_watches[br._pending_count++] = cmd;  // flushed by the worker
  }
  br._script_watches[br._script_watch_count++] = {ch_u8, evt_16};
  lua_pushboolean(L, 1);
  return 1;
}

int Z2S_LuaBridge::l_uptime_s(lua_State* L) {
  lua_pushinteger(L, static_cast<lua_Integer>(SuplaDevice.uptime.getUptime()));
  return 1;
}

// z2s.emit(n): raise gateway user event n (1..8). GUI rules on the gateway
// channel and Lua watches ("user1".."user8") both see it.
int Z2S_LuaBridge::l_emit(lua_State* L) {
  lua_Integer n = luaL_checkinteger(L, 1);
  luaL_argcheck(L, n >= 1 && n <= 8, 1, "user event must be 1..8");

  Z2S_LuaCmd cmd{};
  cmd.type    = Z2S_LuaCmdType::ACTION;
  cmd.channel = GATEWAY_EVENTS_CHANNEL_NUMBER;
  cmd.arg_u32 = Z2S_SUPLA_ACTION_RAISE_USER_EVENT_FIRST_ACTION +
                static_cast<uint32_t>(n - 1);

  lua_pushboolean(L, instance().enqueueCmd(cmd) ? 1 : 0);
  return 1;
}

// z2s.status(): gateway state now, for scripts that start after the boot
// events (supla_ready, zigbee_started, time_synced) have already fired.
// Plain reads only - safe from the Lua task.
int Z2S_LuaBridge::l_status(lua_State* L) {
  const int8_t supla = SuplaDevice.getCurrentStatus();
  lua_createtable(L, 0, 13);
  luaSetIntField(L, "supla", supla);
  lua_pushboolean(L, WiFi.status() == WL_CONNECTED);
  lua_setfield(L, -2, "network");
  Z2S_HttpStats http{};
  Z2S_httpGetStats(http);
  luaSetIntField(L, "http", http.pending);
  luaSetIntField(L, "http_free", Z2S_HTTP_MAX_PENDING - http.pending);
  lua_pushboolean(L, supla == STATUS_REGISTERED_AND_READY);
  lua_setfield(L, -2, "ready");
  lua_pushboolean(L, Zigbee.started());
  lua_setfield(L, -2, "zigbee");
  lua_pushboolean(L, Zigbee.isNetworkOpen());
  lua_setfield(L, -2, "pairing");
  lua_pushboolean(L, time(nullptr) >= Z2S_LUA_MIN_VALID_TIME);
  lua_setfield(L, -2, "time");
  luaSetIntField(L, "uptime", static_cast<lua_Integer>(
      SuplaDevice.uptime.getUptime()));
  luaSetIntField(L, "heap", static_cast<lua_Integer>(
      heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
  luaSetIntField(L, "block", static_cast<lua_Integer>(
      heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
  uint32_t max_instr = 0, max_ms = 0;
  Z2S_LuaEngine::instance().getRunMax(max_instr, max_ms);
  luaSetIntField(L, "max_instr", static_cast<lua_Integer>(max_instr));
  luaSetIntField(L, "max_ms", static_cast<lua_Integer>(max_ms));
  if (lua_type(L, 1) == LUA_TSTRING) {
    lua_getfield(L, -1, lua_tostring(L, 1));   // z2s.status("ready")
  }
  return 1;
}

int Z2S_LuaBridge::l_time(lua_State* L) {
  time_t now, now_utc;
  Z2S_Clock::now(now, now_utc);
  if (now < Z2S_LUA_MIN_VALID_TIME) {
    lua_pushnil(L);
    return 1;
  }

  struct tm tm_local{};
  if (localtime_r(&now, &tm_local) == nullptr) {
    lua_pushnil(L);
    return 1;
  }

  // ISO-8601 weekday: 1 = Monday .. 7 = Sunday
  const int iso_wday = (tm_local.tm_wday == 0) ? 7 : tm_local.tm_wday;

  // Fast path: z2s.time("hour") allocates 0 bytes in Lua PSRAM
  if (!lua_isnoneornil(L, 1)) {
    const char* field = luaL_checkstring(L, 1);
    if (fieldEq(field, "hour")) {
      lua_pushinteger(L, tm_local.tm_hour);
    } else if (fieldEq(field, "minute")) {
      lua_pushinteger(L, tm_local.tm_min);
    } else if (fieldEq(field, "second")) {
      lua_pushinteger(L, tm_local.tm_sec);
    } else if (fieldEq(field, "weekday")) {
      lua_pushinteger(L, iso_wday);
    } else if (fieldEq(field, "day")) {
      lua_pushinteger(L, tm_local.tm_mday);
    } else if (fieldEq(field, "month")) {
      lua_pushinteger(L, tm_local.tm_mon + 1);
    } else if (fieldEq(field, "year")) {
      lua_pushinteger(L, tm_local.tm_year + 1900);
    } else if (fieldEq(field, "unix")) {
      lua_pushinteger(L, static_cast<lua_Integer>(now_utc));
    } else {
      lua_pushnil(L);
    }
    return 1;
  }

  lua_createtable(L, 0, 8);
  luaSetIntField(L, "hour",    tm_local.tm_hour);
  luaSetIntField(L, "minute",  tm_local.tm_min);
  luaSetIntField(L, "second",  tm_local.tm_sec);
  luaSetIntField(L, "weekday", iso_wday);
  luaSetIntField(L, "day",     tm_local.tm_mday);
  luaSetIntField(L, "month",   tm_local.tm_mon + 1);
  luaSetIntField(L, "year",    tm_local.tm_year + 1900);
  luaSetIntField(L, "unix",    static_cast<lua_Integer>(now_utc));
  return 1;
}

int Z2S_LuaBridge::l_sun(lua_State* L) {
  time_t now = time(nullptr);
  if (now < Z2S_LUA_MIN_VALID_TIME) {
    lua_pushnil(L);
    return 1;
  }

  struct tm tm_local{};
  if (localtime_r(&now, &tm_local) == nullptr) {
    lua_pushnil(L);
    return 1;
  }

  Z2S_SunTimes sun{};
  if (!Z2S_Solar::getToday(tm_local, sun, /*use_lua_override=*/true)) {
    lua_pushnil(L);
    return 1;
  }

  const int now_min = tm_local.tm_hour * 60 + tm_local.tm_min;
  const bool is_day = sun.has_rise_set
                          ? (now_min >= sun.rise_min && now_min < sun.set_min)
                          : sun.polar_day;

  auto pushHhmm = [L](uint16_t m) {
    char buf[6];
    snprintf(buf, sizeof(buf), "%02u:%02u",
             static_cast<unsigned>(m / 60),
             static_cast<unsigned>(m % 60));
    lua_pushstring(L, buf);
  };

  // Fast path: z2s.sun("sunset") allocates 0 bytes in Lua PSRAM
  if (!lua_isnoneornil(L, 1)) {
    const char* field = luaL_checkstring(L, 1);
    if (fieldEq(field, "sunrise") || fieldEq(field, "rise")) {
      if (sun.has_rise_set) lua_pushinteger(L, sun.rise_min);
      else lua_pushnil(L);
    } else if (fieldEq(field, "sunset") || fieldEq(field, "set")) {
      if (sun.has_rise_set) lua_pushinteger(L, sun.set_min);
      else lua_pushnil(L);
    } else if (fieldEq(field, "is_day") || fieldEq(field, "day")) {
      lua_pushboolean(L, is_day ? 1 : 0);
    } else if (fieldEq(field, "rise_str") || fieldEq(field, "sunrise_str")) {
      if (sun.has_rise_set) pushHhmm(sun.rise_min);
      else lua_pushnil(L);
    } else if (fieldEq(field, "set_str") || fieldEq(field, "sunset_str")) {
      if (sun.has_rise_set) pushHhmm(sun.set_min);
      else lua_pushnil(L);
    } else {
      lua_pushnil(L);
    }
    return 1;
  }

  lua_createtable(L, 0, 7);
  if (sun.has_rise_set) {
    luaSetIntField(L, "sunrise", sun.rise_min);
    luaSetIntField(L, "rise",    sun.rise_min);
    luaSetIntField(L, "sunset",  sun.set_min);
    luaSetIntField(L, "set",     sun.set_min);
    pushHhmm(sun.rise_min);
    lua_setfield(L, -2, "rise_str");
    pushHhmm(sun.set_min);
    lua_setfield(L, -2, "set_str");
  }
  lua_pushboolean(L, is_day ? 1 : 0);
  lua_setfield(L, -2, "is_day");
  return 1;
}

int Z2S_LuaBridge::l_set_location(lua_State* L) {
  if (lua_isnoneornil(L, 1)) {
    Z2S_Solar::clearLuaOverride();
    lua_pushboolean(L, 1);
    return 1;
  }

  const float lat  = static_cast<float>(luaL_checknumber(L, 1));
  const float lon  = static_cast<float>(luaL_checknumber(L, 2));
  const bool  has3 = !lua_isnoneornil(L, 3);
  const float tz_h = has3 ? static_cast<float>(luaL_checknumber(L, 3)) : 1.0f;
  const bool  dst  = lua_isnoneornil(L, 4) ? (!has3) : (lua_toboolean(L, 4) != 0);

  const bool ok = Z2S_Solar::setLuaOverride(lat, lon, tz_h, dst);
  lua_pushboolean(L, ok ? 1 : 0);
  return 1;
}

// z2s.location(["gateway"]) -> lat, lon, tz_h, eu_dst | nil
// The location this script uses: its z2s.set_location() override if set,
// else the gateway's (Gateway tab). "gateway" skips the override.
int Z2S_LuaBridge::l_location(lua_State* L) {
  Z2S_SolarConfig cfg{};
  bool ok = false;
  const char* which = luaL_optstring(L, 1, nullptr);
  if (which && !fieldEq(which, "gateway")) {
    return luaL_argerror(L, 1, "expected \"gateway\" or nothing");
  }
  if (!which) ok = Z2S_Solar::getLuaOverride(cfg);
  if (!ok) ok = Z2S_Solar::getGatewayConfig(cfg);
  if (!ok) {
    lua_pushnil(L);
    return 1;
  }
  // stored as float: round to 5 decimals (~1 m) so 50.06 prints as 50.06
  auto round5 = [](float v) {
    return static_cast<lua_Number>(lroundf(v * 100000.0f)) / 100000.0;
  };
  lua_pushnumber(L, round5(cfg.lat));
  lua_pushnumber(L, round5(cfg.lon));
  lua_pushnumber(L, round5(cfg.tz_h));
  lua_pushboolean(L, cfg.eu_dst ? 1 : 0);
  return 4;
}

int Z2S_LuaBridge::l_tick_ms(lua_State* L) {
  lua_pushinteger(L, static_cast<lua_Integer>(static_cast<int32_t>(millis())));
  return 1;
}

int Z2S_LuaBridge::l_elapsed_ms(lua_State* L) {
  uint32_t ref  = static_cast<uint32_t>(static_cast<int32_t>(luaL_checkinteger(L, 1)));
  uint32_t diff = static_cast<uint32_t>(millis()) - ref;
  if (diff > 0x7FFFFFFFUL) diff = 0x7FFFFFFFUL;
  lua_pushinteger(L, static_cast<lua_Integer>(diff));
  return 1;
}

int Z2S_LuaBridge::l_notify(lua_State* L) {
  // z2s.notify(text [, title [, priority]]) -> true if queued
  const char* text  = luaL_checkstring(L, 1);
  const char* title = luaL_optstring(L, 2, nullptr);
  int priority = 0x7F;  // not sent
  if (!lua_isnoneornil(L, 3)) {
    lua_Integer p = luaL_checkinteger(L, 3);
    luaL_argcheck(L, p >= -2 && p <= 2, 3, "priority must be -2..2");
    priority = static_cast<int>(p);
  }
  lua_pushboolean(L, Z2S_pushoverNotify(text, title, priority) ? 1 : 0);
  return 1;
}

// z2s.tft_msg(text [, level [, ttl_s]]) -> true if shown
//   level: "info" (default), "warn", "alert" or 0..2. An alert wakes the
//   display and shows a banner on any view. ttl_s > 0 hides it after that
//   many seconds. Without a TFT (other boards) it does nothing and returns
//   false, so one script runs everywhere.
int Z2S_LuaBridge::l_tft_msg(lua_State* L) {
  size_t len = 0;
  const char* text = luaL_checklstring(L, 1, &len);
  int level = 0;
  if (lua_type(L, 2) == LUA_TSTRING) {
    const char* s = lua_tostring(L, 2);
    if      (strcmp(s, "info")  == 0) level = 0;
    else if (strcmp(s, "warn")  == 0) level = 1;
    else if (strcmp(s, "alert") == 0) level = 2;
    else return luaL_argerror(L, 2, "level must be \"info\", \"warn\" or \"alert\"");
  } else if (!lua_isnoneornil(L, 2)) {
    lua_Integer l = luaL_checkinteger(L, 2);
    luaL_argcheck(L, l >= 0 && l <= 2, 2, "level must be 0..2");
    level = static_cast<int>(l);
  }
  lua_Integer ttl = luaL_optinteger(L, 3, 0);
  luaL_argcheck(L, ttl >= 0 && ttl <= 65535, 3, "ttl_s must be 0..65535");
#if defined(USE_TFT_DISPLAY)
  lua_pushboolean(L, tftLuaPushMsg(text, len, static_cast<uint8_t>(level),
                                   static_cast<uint16_t>(ttl)) ? 1 : 0);
#else
  (void)text; (void)len; (void)level; (void)ttl;
  lua_pushboolean(L, 0);
#endif
  return 1;
}

// z2s.tft_clear() - removes every message from the TFT Lua page
int Z2S_LuaBridge::l_tft_clear(lua_State* L) {
#if defined(USE_TFT_DISPLAY)
  tftLuaClearMsgs();
#endif
  (void)L;
  return 0;
}

#if Z2S_LUA_LEAN
// z2s.settings on a C6: saving the form turns this call into a plain table (see
// withValues() in web/lua_library.js), so it only runs before that.
static int l_settings_not_saved(lua_State* L) {
  lua_pushliteral(L, "click Settings, fill in the form and save it");
  return lua_error(L);
}

// z2s.on_setting: nothing to do, every save starts the script again
static int l_on_setting_unused(lua_State*) { return 0; }
#endif

// The z2s.* function table, kept in flash. Shared by registerBindings() and
// functionName() so the GUI channel list always matches the firmware.
const luaL_Reg* Z2S_LuaBridge::bindingsTable() {
  static constexpr luaL_Reg funcs[] = {
    {"get",            l_get},
    {"get_pin",        l_get_pin},
    {"set_pin",        l_set_pin},
    {"action",         l_action},
    {"set_brightness", l_set_brightness},
    {"set_position",   l_set_position},
    {"set_temperature", l_set_temperature},
    {"set_setpoint",   l_set_setpoint},
    {"set_rgb",        l_set_rgb},
    {"set_color_brightness", l_set_color_brightness},
    {"set_cct",        l_set_cct},
    {"set_value",      l_set_value},
    {"set_manual",     l_set_manual},
    {"set_humidity",   l_set_humidity},
    {"watch",         l_watch},
    {"emit",           l_emit},
    {"status",         l_status},
    {"uptime_s",       l_uptime_s},
    {"time",           l_time},
    {"sun",            l_sun},
    {"set_location",   l_set_location},
    {"location",       l_location},
    {"tick_ms",        l_tick_ms},
    {"elapsed_ms",     l_elapsed_ms},
    {"notify",         l_notify},
    {"tft_msg",        l_tft_msg},
    {"tft_clear",      l_tft_clear},
    {"tft_page",       Z2S_luaTftPage},
    {"tft_set",        Z2S_luaTftSet},
    {"tft_show",       Z2S_luaTftShow},
    {"tft_title",      Z2S_luaTftTitle},
    {"tft_text_width", Z2S_luaTftTextWidth},
    {"tft_size",       Z2S_luaTftSize},
    {"tft_brightness", Z2S_luaTftBrightness},
    {"on_tap",         Z2S_luaOnTap},
    {"on_double_tap",  Z2S_luaOnDoubleTap},
    {"on_swipe",       Z2S_luaOnSwipe},
    {"on_set",         Z2S_luaOnSet},
    {"after",          Z2S_luaAfter},
    {"cancel",         Z2S_luaCancel},
    {"http",           Z2S_luaHttp},
    {"urlencode",      Z2S_luaUrlencode},
    {"send",           Z2S_luaSend},
    {"send_fast",      Z2S_luaSendFast},
    {"on_message",     Z2S_luaOnMessage},
#if Z2S_LUA_LEAN
    {"settings",       l_settings_not_saved},
    {"on_setting",     l_on_setting_unused},
#endif
    {nullptr,          nullptr}
  };
  return funcs;
}

const char* Z2S_LuaBridge::functionName(size_t i) {
  const luaL_Reg* funcs = bindingsTable();
  for (size_t n = 0; funcs[n].name; n++) {
    if (n == i) return funcs[n].name;
  }
  return nullptr;
}

void Z2S_LuaBridge::registerBindings(lua_State* L) {
  const luaL_Reg* funcs = bindingsTable();
#if Z2S_LUA_LAZY_LIBS
  // functions looked up in 'funcs' (flash) on use; GATEWAY + the prelude's
  // z2s.on/window/at are stored in the table
  z2s_lua_lazy_newlib(L, funcs, Z2S_LUA_LEAN ? 4 : 6);
#else
  size_t nfuncs = 0;
  while (funcs[nfuncs].name) nfuncs++;
  luaL_checkversion(L);
  lua_createtable(L, 0, static_cast<int>(nfuncs));
  luaL_setfuncs(L, funcs, 0);
#endif

  lua_pushinteger(L, GATEWAY_EVENTS_CHANNEL_NUMBER);
  lua_setfield(L, -2, "GATEWAY");
#if !Z2S_LUA_LEAN
  Z2S_luaAddDataLibs(L);     // z2s.json, z2s.storage
#endif

  lua_setglobal(L, "z2s");
}

#else
typedef int z2s_lua_bindings_disabled_stub_t;
#endif  // Z2S_ENABLE_LUA