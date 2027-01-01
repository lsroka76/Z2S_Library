#pragma once

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <supla/action_handler.h>
#include <supla/local_action.h>
#include <Z2S_Lua_API.h>

/*****************************************************************************/

struct Z2S_LuaEvent {
  uint8_t  channel;
  uint8_t  watch_slot;
  uint16_t event_id;
};

enum class Z2S_LuaCmdType : uint8_t {
  ACTION = 0,
  SET_PIN,
  SET_BRIGHTNESS,
  SET_POSITION,
  SET_TEMPERATURE,
  WATCH,
  UNWATCH_ALL,
  SET_RGB,
  SET_COLOR_BRIGHTNESS,
  SET_CCT,
  SET_VALUE,
  SET_HUMIDITY,
  SET_MANUAL
};

struct Z2S_LuaCmd {
  Z2S_LuaCmdType type;
  uint8_t        channel;
  uint8_t        arg_u8;   // pin (0..31) or pct (0..100);
                           // SET_RGB: colour brightness 1..100, 0 = keep
  uint8_t        sub_op;   // SET_PIN: 0=clear, 1=set, 2=toggle
                           // SET_TEMPERATURE: bit0 = keep_off,
                           // bit1 = thermostat only (set_setpoint)
  uint32_t       arg_u32;  // action_id, event_id, SET_RGB: r << 16 |
                           // g << 8 | b, or for SET_TEMPERATURE
                           // two int16 setpoints in 0.01 °C (heat low half,
                           // cool high half, INT16_MIN = leave unchanged)
                           // SET_VALUE: float bits (NaN = no value)
                           // SET_HUMIDITY: float bits (NaN = not available)
                           // SET_MANUAL: minutes, 0 = no limit
};

// SET_TEMPERATURE setpoint packing (keeps Z2S_LuaCmd at 8 bytes)
inline uint32_t Z2S_luaPackSetpoints(int16_t heat, int16_t cool) {
  return static_cast<uint32_t>(static_cast<uint16_t>(heat)) |
         (static_cast<uint32_t>(static_cast<uint16_t>(cool)) << 16);
}
inline int16_t Z2S_luaSetpointHeat(uint32_t packed) {
  return static_cast<int16_t>(static_cast<uint16_t>(packed & 0xFFFF));
}
inline int16_t Z2S_luaSetpointCool(uint32_t packed) {
  return static_cast<int16_t>(static_cast<uint16_t>(packed >> 16));
}

/*****************************************************************************/

class Z2S_LuaBridge {
 public:
  static constexpr size_t CMD_QUEUE_DEPTH = 32;
  // distinct (channel, event) pairs, for all scripts that run together
  static constexpr size_t MAX_WATCHES     = Z2S_LUA_LEAN ? 48 : 64;

  static Z2S_LuaBridge& instance() {
    static Z2S_LuaBridge inst;
    return inst;
  }

  // Call once from setup() before starting Z2S_LuaEngine
  void begin(void (*event_sink)(const Z2S_LuaEvent& ev));

  // Register global `z2s` table inside a fresh lua_State (worker task only)
  static void registerBindings(lua_State* L);

  // Name of the i-th built-in z2s.* function, nullptr past the end. Read
  // from the same table registerBindings() uses (GUI channel list header).
  static const char* functionName(size_t i);

  static const char* eventAlias(uint16_t supla_evt);

  // Queue an UNWATCH_ALL command (called by worker before reload/stop).
  // Blocks up to 100 ms (worker task only) and drops pending watches.
  bool enqueueUnwatchAll();

  // Worker task only, called OUTSIDE Lua execution: push watches that did
  // not fit into the command queue while the script was running.
  // Returns true when nothing is left pending.
  bool flushPendingWatches(TickType_t wait_ticks);

  // MUST be called only from Arduino loop() right after SuplaDevice.iterate()
  void drainCommands();

 private:
  Z2S_LuaBridge() = default;

  bool enqueueCmd(const Z2S_LuaCmd& cmd, TickType_t wait_ticks = 0);

  // Main-loop execution helpers (never called from Lua worker task)
  void execAction(uint8_t ch, uint32_t raw_action_id);
  void execSetPin(uint8_t gate_ch, uint8_t pin, uint8_t sub_op);
  void execSetBrightness(uint8_t ch, uint8_t pct);
  void execSetPosition(uint8_t ch, uint8_t pct);
  void execSetTemperature(uint8_t ch, int16_t heat, int16_t cool, bool keep_off,
                          bool setpoint_only);
  void execSetRGB(uint8_t ch, uint32_t rgb, uint8_t color_pct);
  void execSetColorBrightness(uint8_t ch, uint8_t pct);
  void execSetCCT(uint8_t ch, uint8_t pct);
  void execSetValue(uint8_t ch, uint32_t float_bits);
  void execSetHumidity(uint8_t ch, uint32_t float_bits);
  void execWatch(uint8_t ch, uint32_t raw_event_id);
  void execUnwatchAll();

  static bool isClientAlive(Supla::ActionHandlerClient* target);

  // Single static receiver shared by all z2s.watch() subscriptions
  class WatchReceiver : public Supla::ActionHandler {
   public:
    void handleAction(int event, int action) override;
  };

  struct WatchSlot {
    uint8_t                     channel    = 0xFF;
    uint16_t                    supla_evt  = 0;
    bool                        active     = false;
    Supla::ActionHandlerClient* client_ptr = nullptr;
  };

  // Lua C bindings (called from Core 1 Lua worker task)
  static const luaL_Reg* bindingsTable();

  static int l_get(lua_State* L);
  static int l_get_pin(lua_State* L);
  static int l_set_pin(lua_State* L);
  static int l_action(lua_State* L);
  static int l_set_brightness(lua_State* L);
  static int l_set_position(lua_State* L);
  static int l_set_temperature(lua_State* L);
  static int l_set_setpoint(lua_State* L);
  static int pushSetTemperature(lua_State* L, bool setpoint_only);
  static int l_set_rgb(lua_State* L);
  static int l_set_color_brightness(lua_State* L);
  static int l_set_cct(lua_State* L);
  static int l_set_value(lua_State* L);
  static int l_set_manual(lua_State* L);
  static int l_set_humidity(lua_State* L);
  static int l_watch(lua_State* L);
  static int l_emit(lua_State* L);
  static int l_status(lua_State* L);
  static int l_uptime_s(lua_State* L);
  static int l_time(lua_State* L);
  static int l_sun(lua_State* L);
  static int l_set_location(lua_State* L);
  static int l_location(lua_State* L);
  static int l_tick_ms(lua_State* L);
  static int l_elapsed_ms(lua_State* L);
  static int l_notify(lua_State* L);
  static int l_tft_msg(lua_State* L);
  static int l_tft_clear(lua_State* L);

  QueueHandle_t _cmd_queue = nullptr;
  StaticQueue_t _cmd_queue_struct = {};
  uint8_t       _cmd_queue_storage[CMD_QUEUE_DEPTH * sizeof(Z2S_LuaCmd)] = {};

  // Watches that could not be queued during script execution
  // (worker task only - no locking needed)
  Z2S_LuaCmd    _pending_watches[MAX_WATCHES] = {};
  uint8_t       _pending_count = 0;

  // Distinct (channel, event) pairs watched by the current script - enforces
  // the MAX_WATCHES limit exactly and drops duplicate z2s.watch() calls.
  // Worker task only, cleared by enqueueUnwatchAll().
  struct ScriptWatchKey {
    uint8_t  channel;
    uint16_t supla_evt;
  };
  ScriptWatchKey _script_watches[MAX_WATCHES] = {};
  uint8_t        _script_watch_count = 0;

  WatchReceiver _watch_receiver;
  WatchSlot     _watches[MAX_WATCHES] = {};
  void (*_event_sink)(const Z2S_LuaEvent& ev) = nullptr;
};

#endif  // Z2S_ENABLE_LUA