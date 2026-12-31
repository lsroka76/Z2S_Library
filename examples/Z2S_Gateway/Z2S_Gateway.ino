//#pragma once
#pragma warning(disable: -Wmissing-field-initializers)

#define Z2S_GATEWAY

#include <cstdlib>
#include <new>
#include "multi_heap.h"

#include <esp_task_wdt.h>

#include <ESPmDNS.h>
#include <esp_coexist.h>
#include <esp_heap_caps.h>

#include <esp_littlefs.h>
#include <driver/gpio.h>
#include <esp_private/esp_gpio_reserve.h>

#include <ZigbeeGateway.h>

#include <SuplaDevice.h>
//#include <supla/network/esp_wifi.h>
#include "z2s_esp_wifi.h"
#include <supla/device/supla_ca_cert.h>
#include <supla/io.h>
#include <supla/storage/eeprom.h>
#include <supla/crc16.h>
#include <EEPROM.h>
#include <supla/storage/littlefs_config.h>
#include <z2s_littlefs_config.h>
#include "z2s_clock.h"
//#include <supla/actions.h>
#include <supla/control/button.h>
#include <supla/device/enter_cfg_mode_after_power_cycle.h>
#include <supla/control/virtual_relay.h>
#include <supla/control/roller_shutter_interface.h>
#include <supla/sensor/general_purpose_measurement.h>
#include <supla/control/hvac_base.h>
#include <supla/device/status_led.h>
#include <supla/device/register_device.h>
#include <supla/device/auto_update_policy.h>
#include <supla/storage/config.h>

#include <supla/network/esp_web_server.h>
#include <supla/network/html/device_info.h>
#include <supla/network/html/protocol_parameters.h>
#include <supla/network/html/status_led_parameters.h>
#include <supla/network/html/wifi_parameters.h>
#include <supla/network/html/button_update.h>
#include <supla/network/html/custom_parameter.h>
#include <supla/network/html/custom_text_parameter.h>
#include <supla/network/html/select_input_parameter.h>

#include <Z2S_custom_actions_events.h>  
#include <Z2S_control/action_handler_with_callbacks.h>
#include <Z2S_control/Z2S_remote_relay.h>
#include <Z2S_control/Z2S_virtual_relay.h>

#include <Z2S_solar.h>

#include <Z2S_Lua_Config.h>
#if Z2S_ENABLE_LUA
  #include "z2s_lua_bindings.h"
  #include "z2s_lua_engine.h"
  #include "z2s_lua_link.h"
  #include "z2s_lua_storage.h"
  #include "z2s_secrets.h"
#endif
#include "z2s_link.h"
#include "z2s_remote_link.h"
#include "z2s_config_exit.h"
#include "z2s_auth.h"
#include "z2s_suplan.h"
#include "z2s_restart_info.h"
#include "z2s_task_end.h"

#include "z2s_devices_database.h"
#include "z2s_devices_table.h"
#include "z2s_device_general_purpose_measurement.h"
#include "z2s_device_general_purpose_meter.h"
#include "z2s_device_electricity_meter.h"
#include "z2s_device_iaszone.h"
#include "z2s_version_info.h"
#include "priv_auth_data.h"
#include "z2s_web_gui.h"
#include "web_gui_templates.h"
#include "z2s_little_fs.h"
#include "z2s_values_snapshot.h"

#if defined(USE_GEMINI_PROTOCOL_HOST)
#include <Z2S_control/Z2S_trv_interface.h>
#endif
#include "z2s_diag.h"
#include "z2s_device_tuya_custom_cluster.h"
#include "SalusIt600.h"
#include "task_info.h"

#if defined(USE_TFT_DISPLAY)
  #include "src/tft/tft_gateway.h"   // TFT: display, touch UI, /tft editor
#endif

#ifdef USE_TELNET_CONSOLE

  #include "z2s_telnet_parser.h"

#endif //USE_TELNET_CONSOLE


#if CONFIG_IDF_TARGET_ESP32S3
  #define BUTTON_PIN                  0  // Boot button for ESP32-S3
  #define CFG_BUTTON_PIN              0  // Boot button for ESP32-S3
#else
  #define BUTTON_PIN                  9  // Boot button for C6/H2
  #define CFG_BUTTON_PIN              9  // Boot button for C6/H2
#endif

#define REFRESH_PERIOD              30 * 60 * 1000 //miliseconds

#define TIME_CLUSTER_REFRESH_MS     60 * 1000 //miliseconds

#define Z2S_TCP_CMD_SET_REMOTE_RELAY_OFF  0x00
#define Z2S_TCP_CMD_SET_REMOTE_RELAY_ON   0x01

#define Z2S_TCP_CMD_UPDATE_TEMPERATURE    0x10
#define Z2S_TCP_CMD_UPDATE_HUMIDITY       0x11
#define Z2S_TCP_CMD_UPDATE_PRESSURE       0x12

//alignas(8) static uint8_t custom_heap_buffer[64 * 1024]; 
multi_heap_handle_t _z2s_custom_heap = nullptr;
static portMUX_TYPE custom_heap_spinlock = portMUX_INITIALIZER_UNLOCKED;

static constexpr char *Z2S_TCP_CMD PROGMEM = "Z2SCMD";

static NetworkServer TestServer(REMOTE_RELAY_PORT);
static NetworkClient client2;
char   remote_cmd_request[64];

Supla::Eeprom             eeprom(0, 2048);
//Supla::ESPWifi            wifi;
Z2S_ESPWifi                 wifi;
Z2S_LittleFsConfig        configSupla(4160);

Supla::EspWebServer *suplaServer;

ZbPairingManager *zpm = nullptr;

// Deferred reconnect after pairing a new device. The pairing result sent to
// Cloud is only queued by SRPC and written on a later SuplaDevice.iterate();
// disconnecting in the same loop pass frees SRPC and drops it.
static bool     _pairing_reconnect_pending = false;
static uint32_t _pairing_reconnect_at_ms   = 0;
static constexpr uint32_t Z2S_PAIRING_RECONNECT_DELAY_MS = 2000;

constexpr uint8_t LED_PIN = 8;
constexpr uint8_t NUM_LEDS = 1;

uint32_t refresh_time = 0;
uint8_t refresh_cycle = 0;

uint32_t _z2s_iterate_ms = 0;

uint32_t _time_cluster_last_refresh_ms = 0;

int8_t  _enable_gui_on_start  = 1;
uint32_t _gui_build_flags = 0;
int32_t _gui_start_delay = 0;

uint8_t	_force_config_on_start = 0;
uint8_t _rebuild_Supla_channels_on_start = 0;

uint8_t _use_new_at_model = 1;
uint8_t _enable_cloud_ota = 0;

// read at boot - see Z2S_ZIGBEE_NCP_MODE and Z2S_STATUS_LED_* keys
bool    _zigbee_ncp_disabled = false;  // S3 host: no C6 NCP, no Zigbee
int32_t _status_led_pin      = -1;     // GPIO in use, -1 = no status LED
int8_t  _status_led_type     = Z2S_STATUS_LED_TYPE_NONE;
int32_t _ncp_pin_tx          = Z2S_DEFAULT_NCP_PIN_TX;  // S3 host: link to C6
int32_t _ncp_pin_rx          = Z2S_DEFAULT_NCP_PIN_RX;
int8_t  _c6_antenna          = GEMINI_C6_ANT_EXTERNAL;  // Z2S_C6_ANTENNA
int8_t  _c6_led_type         = GEMINI_C6_LED_RGB;       // S3 host: Z2S_C6_LED_*
int32_t _c6_led_pin          = GEMINI_C6_LED_DEFAULT_PIN;
int8_t  _c6_led_traffic      = 1;

//1.4.81-06/03/26 - 
int32_t _auto_connection_reset_timeout = 0; 

bool _initial_gui_check = true;

uint8_t _z2s_security_level    = 0;

bool sendIASNotifications = false;
Supla::Control::VirtualRelay *toggleNotifications = nullptr;
Supla::Sensor::GeneralPurposeMeasurement *memory_gpm = nullptr;
Supla::Sensor::GeneralPurposeMeasurement *cpu_gpm = nullptr;

bool _restart_scheduled = false;

Z2S_StateRestoreStatus Z2S_stateRestoreStatus = Z2S_StateRestoreStatus::UNKNOWN;
uint32_t Z2S_stateStorageNeededBytes = 0;
uint32_t Z2S_stateStorageAvailableBytes = 0;
static bool _forced_config = false;

// The BOOT button's 10th click: config mode follows, the button is up again
static bool _config_by_clicks = false;

// Why Supla entered config mode, for the restart that follows
static uint8_t configModeReason(Supla::Config *cfg) {

  if (!cfg->isMinimalConfigReady(false)) return Z2S_CONFIG_REASON_NO_SETTINGS;
  if (_config_by_clicks || (digitalRead(CFG_BUTTON_PIN) == LOW))
    return Z2S_CONFIG_REASON_BUTTON;
  // EnterCfgModeAfterPowerCycle: 3 is stored until 10 s after the third start
  uint32_t short_starts = 0;
  cfg->getUInt32("power_cycle", &short_starts);
  return (short_starts >= 3) ? Z2S_CONFIG_REASON_SHORT_STARTS :
                               Z2S_CONFIG_REASON_REQUEST;
}
static bool _start_Zigbee = true;
static bool _zigbee_post_init_done = false;
#if defined(USE_GEMINI_PROTOCOL_HOST)
static bool     _zigbee_sync_pending     = false;
static uint32_t _zigbee_sync_last_try_ms = 0;
#endif

static void onZigbeeSubsystemStarted() {
  if (_zigbee_post_init_done) return;
  _zigbee_post_init_done = true;

  esp_coex_wifi_i154_enable();
  zbGateway.clearLocalBindings();
  handleGatewayEvent(Z2S_SUPLA_EVENT_ON_ZIGBEE_STARTED);

  if (!Z2S_GatewayPreferences.getBool("c6_synced", false)) {
    Z2S_GatewayPreferences.putBool("c6_synced", true);

    if (Z2S_Devices.empty() && !Zigbee.isFactoryStack()) {
      log_i("Fresh S3 install with non-factory C6 stack -> factory resetting C6!");
      Zigbee.factoryReset();
    }
  }
}

SemaphoreHandle_t saveMutex;


/*inline bool is_in_custom_heap(void* ptr) {
    
    uintptr_t p = reinterpret_cast<uintptr_t>(ptr);
    uintptr_t start = reinterpret_cast<uintptr_t>(custom_heap_buffer);
    uintptr_t end = start + sizeof(custom_heap_buffer);
    return (p >= start && p < end);
}*/

/*void* operator new(size_t size) {
   
  void* ptr = nullptr;

  // Try allocating from custom heap if registered
  //if ((size < 256) && (_z2s_custom_heap != nullptr)) {
  if (_z2s_custom_heap != nullptr) {
  
    taskENTER_CRITICAL(&custom_heap_spinlock);
    ptr = multi_heap_malloc(_z2s_custom_heap, size);
    taskEXIT_CRITICAL(&custom_heap_spinlock);
  }

  // Fallback to system heap if custom heap is full or not initialized yet
  if (!ptr) {
    ptr = malloc(size);
  }

  if (!ptr) throw std::bad_alloc();
  
  return ptr;
}

void operator delete(void* ptr) noexcept {
    
  if (!ptr) return;

  // Check which heap owns this memory pointer
  if (is_in_custom_heap(ptr)) {

    taskENTER_CRITICAL(&custom_heap_spinlock);
    multi_heap_free(_z2s_custom_heap, ptr);
    taskEXIT_CRITICAL(&custom_heap_spinlock);
  } 
  else {
    free(ptr); // System heap
  }
}
*/

/*****************************************************************************/
// mDNS (hostname) and the TCP command server need only Wi-Fi, not the Supla
// server: start them once, the first time the network is ready. Until 1.8.38
// they started on STATUS_REGISTERED_AND_READY, so without a server the GUI
// was reachable by IP only. The ESP-IDF mDNS responder follows the STA netif
// by itself, so a later Wi-Fi reconnect re-announces the name.

static bool _network_services_started = false;

void Z2S_startNetworkServices() {

  if (_network_services_started || !Supla::Network::IsReady() ||
      (SuplaDevice.getDeviceMode() == Supla::DEVICE_MODE_CONFIG))
    return;

  _network_services_started = true;

  if (MDNS.begin(GatewayMDNSLocalName)) {

    char actualHostname[MDNS_NAME_BUF_LEN];
    mdns_hostname_get(actualHostname);
    log_i("MDNS hostname = %s", actualHostname);
  } else
    log_e("MDNS start failed (%s)", GatewayMDNSLocalName);
}

void initGUI(gui_modes_t mode = minimal_gui_mode) {

  log_i("GUIstarted = %s", Z2S_isGUIStarted() ? "YES" : "NO");
      
  if (!Z2S_isGUIStarted()) {
    if (Supla::Network::IsReady()) {
        
      Z2S_buildWebGUI(mode);
      Z2S_startWebGUI();
      Z2S_startUpdateServer();
      onTuyaCustomClusterReceive(GUI_onTuyaCustomClusterReceive);
    }
  }
}

void supla_callback_bridge(int event, int action) {

  log_i("event(0x%x), action(0x%x)", event, action);
  
  switch (action) {
    case Z2S_SUPLA_ACTION_IAS_NOTIFICATIONS_ON: {
      
      sendIASNotifications = true; 
      return;
    } break;
    
    case Z2S_SUPLA_ACTION_IAS_NOTIFICATIONS_OFF: {
      
      sendIASNotifications = false; 
      return;
    } break;


    case Z2S_SUPLA_ACTION_START_GUI_MINIMAL: {

      initGUI();
      return;
    } break;

    case Z2S_SUPLA_ACTION_START_GUI_STANDARD: {

      initGUI(standard_gui_mode);
      return;
    } break;

    case Z2S_SUPLA_ACTION_DEVICE_STATUS_CHANGE: {

      //if (_restart_scheduled)
      //  return;

      int8_t sd_current_status = SuplaDevice.getCurrentStatus();
      log_i("Supla device status changed to %u", sd_current_status);

      // registered before and not any more (network or server gone); a
      // planned restart is not a lost connection
      static bool _supla_was_ready = false;

      if (sd_current_status == STATUS_REGISTERED_AND_READY) {

        _supla_was_ready = true;
      } else if (_supla_was_ready &&
                 (sd_current_status != STATUS_SOFTWARE_RESET)) {

        _supla_was_ready = false;
        handleGatewayEvent(Z2S_SUPLA_EVENT_ON_SUPLA_CONNECTION_LOST);
      }

      if ((sd_current_status == STATUS_UNKNOWN_SERVER_ADDRESS) || 
          (sd_current_status == STATUS_MISSING_CREDENTIALS)) {

            //_forced_config = true;
            _start_Zigbee = false;
          }

      if (sd_current_status == STATUS_SOFTWARE_RESET) {

        disableZ2SNotifications();

        // planned restart: keep the last T/H/GPM values (Z2S file I/O is
        // frozen below)
        Z2S_saveValuesSnapshot(Z2S_VALUES_SNAPSHOT_REASON_RESTART);
        #if defined(USE_GEMINI_PROTOCOL_HOST)
        _zigbee_sync_pending = false;
        #endif

        log_i("software reset - stopping Zigbee stack");

        Zigbee.stop();
        delay(500);

        log_i("software reset - freezing Z2S file I/O");

        _restart_scheduled = true;

#if Z2S_ENABLE_LUA
        Z2S_LuaEngine::instance().requestStop();
#endif

#if Z2S_DIAG_ENABLED
        Z2S_diagFlushForRestart();
#endif

        // not Z2S_endLittleFs(true): SuplaDevice saves its config after this
        // status change (softRestart -> prepareForShutdown); LittleFS is
        // unmounted in the esp_restart() shutdown handler after that save
        Z2S_freezeLittleFs();
        return;
      }

      if (sd_current_status == STATUS_INITIALIZED) {

        handleGatewayEvent(Z2S_SUPLA_EVENT_ON_SUPLA_INITIALIZED);

        // locked identity and going to config mode (no Wi-Fi settings): the
        // forced Z2S config restart can't be saved, so keep the radio free
        // for the AP like the forced config mode does
        if ((configSupla.guardState() != Z2S_ConfigGuard::OK) &&
            (SuplaDevice.getDeviceMode() == Supla::DEVICE_MODE_CONFIG)) {
          log_w("identity locked in config mode - Zigbee not started");
          _start_Zigbee = false;
        }

        if (_start_Zigbee && (!Zigbee.started())) {

          log_i("Starting Zigbee subsystem");

          esp_coex_wifi_i154_enable();

#if defined(USE_GEMINI_PROTOCOL_HOST)
          if (Zigbee.begin(ZIGBEE_COORDINATOR)) {
            _zigbee_sync_pending = false;
            onZigbeeSubsystemStarted();
          } else {
            log_w("C6 NCP offline - running in degraded mode (Web GUI/OTA active, retrying in background)");
            _zigbee_sync_pending     = true;
            _zigbee_sync_last_try_ms = millis();
          }
#else
          if (!Zigbee.begin(ZIGBEE_COORDINATOR)) {

            log_e("Zigbee failed to start! Rebooting...");

            disableGatewayActions();
            _restart_scheduled = true;
            SuplaDevice.scheduleSoftRestart(1000);
            return;
          }
          onZigbeeSubsystemStarted();
#endif
        }
        return;
      }

      if (sd_current_status == STATUS_REGISTERED_AND_READY) {

        handleGatewayEvent(Z2S_SUPLA_EVENT_ON_SUPLA_REGISTERED_AND_READY);
      
        refresh_time = 0;
        //_init_devices_ms = millis();
        
        #ifdef USE_TELNET_CONSOLE

        setupTelnet();
        onTelnetCmd(Z2S_onTelnetCmd); 

        #endif //USE_TELNET_CONSOLE

        // mDNS and the TCP command server start in loop() as soon as the
        // network is up (Z2S_startNetworkServices), so they also work when
        // the Supla server can't be reached

        return;
      }
      if (sd_current_status == STATUS_CONFIG_MODE) {

        // locked identity: the flag can't be saved, a restart would loop -
        // stay in the plain Supla config mode instead
        if (configSupla.guardState() != Z2S_ConfigGuard::OK) {
          log_e("Supla config mode with a locked config: %s",
                Z2S_configGuardText());
          return;
        }

        if (!_forced_config) {
          Z2S_initLittleFs(); // Ensure LittleFS is mounted before saving config!
          auto *config = Supla::Storage::ConfigInstance();
          if (config->setUInt8(
                Z2S_FORCE_CONFIG_ON_START, configModeReason(config))) {
      	  
            log_i("Supla config mode detected - "
                  "setting Z2S_FORCE_CONFIG_ON_START flag and restarting!");
            
            Supla::Storage::ConfigInstance()->commit();
            Z2S_saveValuesSnapshot(Z2S_VALUES_SNAPSHOT_REASON_OTHER);
#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN
            Z2S_LuaStorage::flush();
            Z2S_secretsFlush();
#endif
            Z2S_endLittleFs(true);
            delay(200);
            esp_restart();
          }
          return;
        }
      }
    } break;
  }

  switch (event) {


    case Supla::ON_EVENT_1:
    case Supla::ON_CLICK_1: 

      Zigbee.isNetworkOpen() ? Zigbee.openNetwork(0) : Zigbee.openNetwork(180); 
    break;


    case Supla::ON_EVENT_2:
    case Supla::ON_CLICK_5: {

      initGUI();
    } break; 


    // SuplaDevice enters config mode by itself, in its next iterate()
    case Supla::ON_CLICK_10:

      _config_by_clicks = true;
    break;


    // free gateway button clicks -> gateway events (GUI rules and Lua)
    case Supla::ON_CLICK_2:
    case Supla::ON_CLICK_3:
    case Supla::ON_CLICK_4:

      handleGatewayEvent(event);
    break;
  }
}

/*****************************************************************************/

void Z2S_onOpenNetwork(uint8_t permit_duration) {

#if defined(USE_TFT_DISPLAY)
  tftGatewayOnNetworkOpen(permit_duration);
#endif

  if (permit_duration) {
    
    log_i("Network open for %u s", permit_duration);

    Z2S_rgbLedOverride(0, 255, 0);
    GUI_onZigbeeOpenNetwork(true);
    handleGatewayEvent(Z2S_SUPLA_EVENT_ON_ZIGBEE_OPEN_NETWORK);
  } 
  else {
    
    log_i("Network closed");

    Z2S_rgbLedRelease();
    GUI_onZigbeeOpenNetwork(false);
    handleGatewayEvent(Z2S_SUPLA_EVENT_ON_ZIGBEE_CLOSE_NETWORK);
  }
}

/*****************************************************************************/

void enableZ2SNotifications() {

  //  Zigbee Gateway notifications

  log_i("enabling Zigbee Gateway notifications");

  zbGateway.onOpenNetwork(Z2S_onOpenNetwork);

  zbGateway.onTemperatureReceive(Z2S_onTemperatureReceive);
  zbGateway.onHumidityReceive(Z2S_onHumidityReceive);
  zbGateway.onPressureReceive(Z2S_onPressureReceive);
  zbGateway.onConcentrationReceive(Z2S_onConcentrationReceive);
  zbGateway.onIlluminanceReceive(Z2S_onIlluminanceReceive);
  zbGateway.onFlowReceive(Z2S_onFlowReceive);
  zbGateway.onOccupancyReceive(Z2S_onOccupancyReceive);
  zbGateway.onOnOffReceive(Z2S_onOnOffReceive);
  zbGateway.onTimeReceive(Z2S_onTimeReceive);
  zbGateway.onElectricalMeasurementReceive(Z2S_onElectricalMeasurementReceive);
  zbGateway.onBinaryInputReceive(Z2S_onBinaryInputReceive);
  zbGateway.onMultistateInputReceive(Z2S_onMultistateInputReceive);
  zbGateway.onAnalogInputReceive(Z2S_onAnalogInputReceive);
  zbGateway.onMeteringReceive(Z2S_onMeteringReceive);
  zbGateway.onBasicReceive(Z2S_onBasicReceive);
  zbGateway.onCurrentLevelReceive(Z2S_onCurrentLevelReceive);
  zbGateway.onColorControlReceive(Z2S_onColorControlReceive);
  zbGateway.onThermostatReceive(Z2S_onThermostatReceive);
  zbGateway.onThermostatUIReceive(Z2S_onThermostatUIReceive);
  zbGateway.onWindowCoveringReceive(Z2S_onWindowCoveringReceive);
  zbGateway.onDoorLockReceive(Z2S_onDoorLockReceive);
  zbGateway.onSonoffCustomClusterReceive(Z2S_onSonoffCustomClusterReceive);
  zbGateway.onFCXXCustomClusterReceive(Z2S_onFCXXCustomClusterReceive);
  zbGateway.onLumiCustomClusterReceive(Z2S_onLumiCustomClusterReceive);
  zbGateway.onIkeaCustomClusterReceive(Z2S_onIkeaCustomClusterReceive);
  zbGateway.onBatteryReceive(Z2S_onBatteryReceive);
  zbGateway.onCustomCmdReceive(Z2S_onCustomCmdReceive);
  zbGateway.onCmdCustomClusterReceive(Z2S_onCmdCustomClusterReceive);
  zbGateway.onIASzoneStatusChangeNotification(Z2S_onIASzoneStatusChangeNotification);

  zbGateway.onBoundDevice(Z2S_onBoundDevice);
  zbGateway.onBTCBoundDevice(Z2S_onBTCBoundDevice);

  zbGateway.onDeviceUpdate(Z2S_onDeviceUpdate);
  zbGateway.onDeviceAnnce(Z2S_onDeviceAnnce);
  zbGateway.onDeviceRejoin(Z2S_onDeviceRejoin);
  zbGateway.onDeviceLeave(Z2S_onDeviceLeave);
  zbGateway.onUpdateDeviceLastRssi(Z2S_onUpdateDeviceLastRssi);
}

void disableZ2SNotifications() {

//  switch off Zigbee Gateway notifications
  log_i("disabling Zigbee Gateway notifications");

  zbGateway.onTemperatureReceive(nullptr);
  zbGateway.onHumidityReceive(nullptr);
  zbGateway.onPressureReceive(nullptr);
  zbGateway.onConcentrationReceive(nullptr);
  zbGateway.onIlluminanceReceive(nullptr);
  zbGateway.onFlowReceive(nullptr);
  zbGateway.onOccupancyReceive(nullptr);
  zbGateway.onOnOffReceive(nullptr);
  zbGateway.onTimeReceive(nullptr);
  zbGateway.onElectricalMeasurementReceive(nullptr);
  zbGateway.onBinaryInputReceive(nullptr);
  zbGateway.onMultistateInputReceive(nullptr);
  zbGateway.onAnalogInputReceive(nullptr);
  zbGateway.onMeteringReceive(nullptr);
  zbGateway.onBasicReceive(nullptr);
  zbGateway.onCurrentLevelReceive(nullptr);
  zbGateway.onColorControlReceive(nullptr);
  zbGateway.onThermostatReceive(nullptr);
  zbGateway.onThermostatUIReceive(nullptr);
  zbGateway.onWindowCoveringReceive(nullptr);
  zbGateway.onDoorLockReceive(nullptr);
  zbGateway.onSonoffCustomClusterReceive(nullptr);
  zbGateway.onFCXXCustomClusterReceive(nullptr);
  zbGateway.onLumiCustomClusterReceive(nullptr);
  zbGateway.onIkeaCustomClusterReceive(nullptr);
  zbGateway.onBatteryReceive(nullptr);
  zbGateway.onCustomCmdReceive(nullptr);
  zbGateway.onCmdCustomClusterReceive(nullptr);
  zbGateway.onIASzoneStatusChangeNotification(nullptr);
  zbGateway.onBoundDevice(nullptr);
  zbGateway.onBTCBoundDevice(nullptr);
  zbGateway.onDeviceUpdate(nullptr);
  zbGateway.onDeviceAnnce(nullptr);
  zbGateway.onDeviceRejoin(nullptr);
  zbGateway.onDeviceLeave(nullptr);
  zbGateway.onUpdateDeviceLastRssi(nullptr);
}

void listDir(fs::FS &fs, const char *dirname, uint8_t levels) {

  log_i("Listing directory: %s", dirname);

  File root = fs.open(dirname);
  if (!root || !root.isDirectory()) {
    log_e("Failed to open directory: %s", dirname);
    if (root) root.close();
    return;
  }

  File file = root.openNextFile();
  while (file) {
    bool isDir = file.isDirectory();
    time_t t = file.getLastWrite();
    struct tm tmstruct = {};
    localtime_r(&t, &tmstruct);

    if (isDir) {
      
      char subPath[64];
      strncpy(subPath, file.path(), sizeof(subPath) - 1);
      subPath[sizeof(subPath) - 1] = '\0';

      log_i(
        "  DIR : %s  LAST WRITE: %d-%02d-%02d %02d:%02d:%02d",
        file.name(), tmstruct.tm_year + 1900, tmstruct.tm_mon + 1, 
        tmstruct.tm_mday, tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);

      file.close();

      if (levels > 0) {
        listDir(fs, subPath, levels - 1);
      }
    } 
    else {

      log_i(
        "  FILE: %-28s SIZE: %6u  LAST WRITE: %d-%02d-%02d %02d:%02d:%02d",
        file.name(), (unsigned)file.size(), tmstruct.tm_year + 1900, 
        tmstruct.tm_mon + 1, tmstruct.tm_mday, tmstruct.tm_hour, 
        tmstruct.tm_min, tmstruct.tm_sec);

      file.close(); 
    }

    file = root.openNextFile();
  }
  root.close(); 
}

/*****************************************************************************/

#ifndef RGB_BRIGHTNESS
  #define RGB_BRIGHTNESS 64
#endif

class Z2S_RgbStatusIo : public Supla::Io::Base {
 public:
  Z2S_RgbStatusIo() : Supla::Io::Base() {
    _mutex = xSemaphoreCreateMutexStatic(&_mutex_buf);
  }

  void customPinMode(int channelNumber, uint8_t pin, uint8_t mode) override {
    (void)channelNumber;
    (void)pin;
    (void)mode;
  }

  // Called in setup() before SuplaDevice.begin(). The pin StatusLed passes
  // to customDigitalWrite() is ignored - the configured one is used.
  void configure(int32_t pin, int8_t type) {
    lock();
    if ((type < Z2S_STATUS_LED_TYPE_RGB) || (type > Z2S_STATUS_LED_TYPE_NONE))
      type = Z2S_STATUS_LED_TYPE_RGB;
    if (pin < 0)
      type = Z2S_STATUS_LED_TYPE_NONE;
    _type = type;
    _pin  = (pin < 0) ? 0 : (uint8_t)pin;
    if ((_type == Z2S_STATUS_LED_TYPE_PLAIN_HIGH) ||
        (_type == Z2S_STATUS_LED_TYPE_PLAIN_LOW)) {
      pinMode(_pin, OUTPUT);
    }
    applySuplaStateLocked();
    unlock();
  }

  void customDigitalWrite(int channelNumber, uint8_t pin, uint8_t val) override {
    (void)channelNumber;
    (void)pin;
    lock();
    _supla_val = val;
    if (!_override_active) {
      applySuplaStateLocked();
    }
    unlock();
  }

  void setOverrideColor(uint8_t r, uint8_t g, uint8_t b) {
    lock();
    _override_active = true;
    writeRgbLocked(r, g, b);
    unlock();
  }

  void releaseOverride() {
    lock();
    _override_active = false;
    applySuplaStateLocked();
    unlock();
  }

 private:
  void lock() {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
  }

  void unlock() {
    if (_mutex) xSemaphoreGive(_mutex);
  }

  void applySuplaStateLocked() {
    if (_supla_val == HIGH) {
      writeRgbLocked(RGB_BRIGHTNESS, RGB_BRIGHTNESS, RGB_BRIGHTNESS);
    } else {
      writeRgbLocked(0, 0, 0);
    }
  }

  void writeRgbLocked(uint8_t r, uint8_t g, uint8_t b) {
    switch (_type) {
      case Z2S_STATUS_LED_TYPE_PLAIN_HIGH:
        digitalWrite(_pin, (r | g | b) ? HIGH : LOW);
        return;
      case Z2S_STATUS_LED_TYPE_PLAIN_LOW:
        digitalWrite(_pin, (r | g | b) ? LOW : HIGH);
        return;
      case Z2S_STATUS_LED_TYPE_NONE:
        return;
      default:
        break;
    }
    rgbLedWrite(_pin, r, g, b);
    // Optional: if supporting mixed v1.0 (GPIO48) & v1.1 (GPIO38) S3 boards
    // and neither pin is used by a LocalRelay/GPIO channel, replace the line
    // above on ESP32-S3 with:
    //   rgbLedWrite(48, r, g, b);
    //   rgbLedWrite(38, r, g, b);
  }

  SemaphoreHandle_t _mutex           = nullptr;
  StaticSemaphore_t _mutex_buf       = {};
  uint8_t           _pin             = RGB_BUILTIN;
  int8_t            _type            = Z2S_STATUS_LED_TYPE_RGB;
  uint8_t           _supla_val       = LOW;
  bool              _override_active = false;
};

Z2S_RgbStatusIo rgbStatusIo;
Supla::Device::StatusLed statusLed(&rgbStatusIo, RGB_BUILTIN, false);

void Z2S_rgbLedOverride(uint8_t r, uint8_t g, uint8_t b) {
  rgbStatusIo.setOverrideColor(r, g, b);
}

void Z2S_rgbLedRelease() {
  rgbStatusIo.releaseOverride();
}

bool Z2S_isStatusLedPinUsable(int32_t pin) {

  if ((pin < 0) || (pin >= SOC_GPIO_PIN_COUNT) ||
      !GPIO_IS_VALID_OUTPUT_GPIO(pin))
    return false;

  // the config button
  if ((pin == BUTTON_PIN) || (pin == CFG_BUTTON_PIN))
    return false;

  // flash and PSRAM pins (reserved at startup), console UART pins and pins
  // taken by drivers (e.g. LocalPWM). The LED's own pin is reserved by the
  // RMT driver once an RGB LED has been written, so it stays allowed.
  if ((pin != _status_led_pin) && esp_gpio_is_reserved(BIT64(pin)))
    return false;

#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (!_zigbee_ncp_disabled &&
      ((pin == _ncp_pin_tx) || (pin == _ncp_pin_rx)))
    return false;
#elif !CONFIG_IDF_TARGET_ESP32S3
  // the C6 antenna switch pins, unless set to "not a XIAO C6"
  if ((_c6_antenna != GEMINI_C6_ANT_NONE) &&
      ((pin == GEMINI_C6_RF_SWITCH_PWR_PIN) ||
       (pin == GEMINI_C6_ANT_SELECT_PIN)))
    return false;
#endif

  return true;
}

bool Z2S_isNcpLinkPinsUsable(int32_t tx_pin, int32_t rx_pin) {

  if ((tx_pin == rx_pin) ||
      (tx_pin < 0) || (tx_pin >= SOC_GPIO_PIN_COUNT) ||
      !GPIO_IS_VALID_OUTPUT_GPIO(tx_pin) ||
      (rx_pin < 0) || (rx_pin >= SOC_GPIO_PIN_COUNT) ||
      !GPIO_IS_VALID_GPIO(rx_pin))
    return false;

  const int32_t pins[2] = { tx_pin, rx_pin };

  for (int32_t pin : pins) {

    // the config button and the status LED
    if ((pin == BUTTON_PIN) || (pin == CFG_BUTTON_PIN) ||
        (pin == _status_led_pin))
      return false;

    // flash and PSRAM pins, console UART pins and pins taken by drivers.
    // The UART driver reserves the link's own pins once the link runs, so
    // the pins in use stay allowed.
    if ((pin != _ncp_pin_tx) && (pin != _ncp_pin_rx) &&
        esp_gpio_is_reserved(BIT64(pin)))
      return false;
  }

  return true;
}

/*****************************************************************************/

bool Z2S_isOneWirePinUsable(int32_t pin) {

  // 1-Wire drives the pin as open-drain output and reads it back
  if ((pin < 0) || (pin >= SOC_GPIO_PIN_COUNT) ||
      !GPIO_IS_VALID_OUTPUT_GPIO(pin))
    return false;

  // the config button and the status LED
  if ((pin == BUTTON_PIN) || (pin == CFG_BUTTON_PIN) ||
      (pin == _status_led_pin))
    return false;

  // the chip's native USB pins (logs, flashing, or the C6 link)
#if CONFIG_IDF_TARGET_ESP32S3
  if ((pin == 19) || (pin == 20))
    return false;
#elif CONFIG_IDF_TARGET_ESP32C6
  if ((pin == 12) || (pin == 13))
    return false;
#endif

  // flash and PSRAM pins, console UART pins and pins taken by drivers
  if (esp_gpio_is_reserved(BIT64(pin)))
    return false;

#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (!_zigbee_ncp_disabled &&
      ((pin == _ncp_pin_tx) || (pin == _ncp_pin_rx)))
    return false;
#elif !CONFIG_IDF_TARGET_ESP32S3
  // the C6 antenna switch pins, unless set to "not a XIAO C6"
  if ((_c6_antenna != GEMINI_C6_ANT_NONE) &&
      ((pin == GEMINI_C6_RF_SWITCH_PWR_PIN) ||
       (pin == GEMINI_C6_ANT_SELECT_PIN)))
    return false;
#endif

  return true;
}

/*****************************************************************************/

static uint32_t parse_uint(const char *s, size_t len) {

  char tmp[16];

  if (len >= sizeof(tmp))
    return 0;

  memcpy(tmp, s, len);
  tmp[len] = '\0';

  return strtoul(tmp, nullptr, 10);
}

/*****************************************************************************/

static int32_t parse_int(const char *s, size_t len) {

  char tmp[16];

  if (len >= sizeof(tmp))
    return 0;

  memcpy(tmp, s, len);
  tmp[len] = '\0';

  return strtol(tmp, nullptr, 10);
}

/*****************************************************************************/

// Checks the saved channel states directly in the EEPROM area, before
// SuplaDevice.begin(). Catches two cases IsStateStorageValid() can't see
// (it only compares sizes):
//  - TOO_SMALL: states don't fit in the EEPROM area - the end is cut off on
//    every save, so the checksum never matches and nothing is restored
//  - CHECKSUM_ERROR: stored data damaged - supla-device refuses to read it
// Layout (supla-device SimpleState, storage offset 0): 'SUPLA' tag(5),
// version(2), sections count(1), then section: type(1), size(2), crc1(2),
// crc2(2), then <size> bytes of element states.
// Returns UNKNOWN when nothing is wrong (or nothing is stored yet).

static Z2S_StateRestoreStatus Z2S_checkStateStorageData() {

  constexpr uint32_t STATE_DATA_OFFSET = 15;

  uint32_t available = EEPROM.length();
  Z2S_stateStorageAvailableBytes = available;
  Z2S_stateStorageNeededBytes = 0;

  if (available < STATE_DATA_OFFSET)
    return Z2S_StateRestoreStatus::UNKNOWN;

  const char suplaTag[] = {'S', 'U', 'P', 'L', 'A'};
  for (uint8_t i = 0; i < sizeof(suplaTag); i++)
    if (EEPROM.read(i) != (uint8_t)suplaTag[i])
      return Z2S_StateRestoreStatus::UNKNOWN;     // nothing stored yet

  if (EEPROM.read(7) == 0)                        // no sections
    return Z2S_StateRestoreStatus::UNKNOWN;

  uint16_t section_size = EEPROM.read(9) | (EEPROM.read(10) << 8);
  uint16_t crc1 = EEPROM.read(11) | (EEPROM.read(12) << 8);
  uint16_t crc2 = EEPROM.read(13) | (EEPROM.read(14) << 8);

  Z2S_stateStorageNeededBytes = STATE_DATA_OFFSET + section_size;

  if (Z2S_stateStorageNeededBytes > available) {

    log_e("Saved channel states need %lu bytes, EEPROM area has %lu",
          (unsigned long)Z2S_stateStorageNeededBytes, 
          (unsigned long)available);
    return Z2S_StateRestoreStatus::TOO_SMALL;
  }

  // supla-device skips the check when the two copies differ or crc is 0
  if ((crc1 != crc2) || (crc1 == 0))
    return Z2S_StateRestoreStatus::UNKNOWN;

  uint16_t crc = 0xFFFF;
  for (uint32_t i = 0; i < section_size; i++)
    crc = crc16_update(crc, EEPROM.read(STATE_DATA_OFFSET + i));

  if (crc != crc1) {

    log_e("Saved channel states checksum mismatch: stored 0x%04X, "
          "calculated 0x%04X", crc1, crc);
    return Z2S_StateRestoreStatus::CHECKSUM_ERROR;
  }

  return Z2S_StateRestoreStatus::UNKNOWN;
}

/*****************************************************************************/

/*****************************************************************************/
// TLS buffers in PSRAM (S3)
//
// The Arduino core builds mbedTLS with CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC, so
// every TLS connection (Supla Cloud, GitHub OTA) takes ~38 KB of internal
// RAM, mostly the two 16 KB record buffers. mbedTLS lets the application
// replace its allocator: large blocks (record buffers, certificates) go to
// PSRAM, small ones (bignum maths) stay internal for speed. The hardware AES
// driver handles buffers in PSRAM. heap_caps_free() frees from either heap,
// so blocks allocated before the switch are still freed correctly.
/*****************************************************************************/

#if defined(CONFIG_IDF_TARGET_ESP32S3) && \
    (defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM))
#include <mbedtls/platform.h>

static constexpr size_t Z2S_TLS_PSRAM_MIN_BLOCK = 4096;

static void *Z2S_tlsCalloc(size_t count, size_t size) {

  if (size && (count > SIZE_MAX / size))
    return nullptr;

  if ((count * size) >= Z2S_TLS_PSRAM_MIN_BLOCK) {
    void *block =
      heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (block)
      return block;
  }
  return heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static void Z2S_tlsUsePsram() {

  if (mbedtls_platform_set_calloc_free(Z2S_tlsCalloc, heap_caps_free) == 0)
    log_i("TLS: blocks >= %u B allocated in PSRAM",
          (unsigned)Z2S_TLS_PSRAM_MIN_BLOCK);
  else
    log_e("TLS: could not set the PSRAM allocator");
}
#else
static void Z2S_tlsUsePsram() {}
#endif

/*****************************************************************************/

void setup() {

  // SuplaDevice logs through Serial.println(). The core starts Serial by
  // itself only on USB OTG chips; on C6 (HW CDC) and UART boards it stays
  // closed and every SDK log line is dropped. Z2S log_x() lines go straight
  // to the console and do not need this. no_logs builds skip it.
#if ARDUHAL_LOG_LEVEL > ARDUHAL_LOG_LEVEL_NONE
  Serial.begin(115200);
#endif

#if Z2S_DIAG_ENABLED
  // before the first log line: a recording goes on after a restart
  Z2S_diagEarlyBegin();
#endif

  Z2S_restartInfoBegin();

  // before Wi-Fi and the first TLS connection
  Z2S_tlsUsePsram();

  esp_log_level_set("*", ESP_LOG_INFO);

  // SuplaDevice has its own log level, checked at run time (default:
  // verbose, e.g. every SRPC call). Follow the DebugLevel board option like
  // the Arduino log_x() macros: none (no_logs builds) -> off.
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_VERBOSE
  SuplaDevice.setLogLevel(LOG_VERBOSE);
#elif ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
  SuplaDevice.setLogLevel(LOG_DEBUG);
#elif ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  SuplaDevice.setLogLevel(LOG_INFO);
#elif ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_WARN
  SuplaDevice.setLogLevel(LOG_WARNING);
#elif ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_ERROR
  SuplaDevice.setLogLevel(LOG_ERR);
#else
  SuplaDevice.setLogLevel(-1);  // below LOG_EMERG (0): nothing is printed
#endif

  log_i("Z2S GATEWAY setup has just started!");

  heap_caps_print_heap_info(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);

  setupCpuMonitoring();

  saveMutex = xSemaphoreCreateMutex();

  printSizeOfClasses();

  //log_d("Total PSRAM: %d", ESP.getPsramSize());
  //log_d("Free PSRAM: %d", ESP.getFreePsram());

  pinMode(BUTTON_PIN, INPUT);

  // C6 antenna switch (GPIO3/14): set from the gateway settings once the
  // config is read - see Z2S_C6_ANTENNA below, before any radio starts

#if CONFIG_IDF_TARGET_ESP32S3
  
  esp_vfs_littlefs_conf_t lfs_conf = {
    .base_path              = "/littlefs",
    .partition_label        = "spiffs",
    .format_if_mount_failed = false,
    .read_only              = false,
    .dont_mount             = false,
    .grow_on_mount          = true
  };

  if (esp_vfs_littlefs_register(&lfs_conf) == ESP_OK) {
    
    log_i("LittleFS mounted & grown to S3 partition size successfully");
    esp_vfs_littlefs_unregister(lfs_conf.partition_label);
  }
#endif
 
  eeprom.setStateSavePeriod(5000);

  new Z2S_Clock;

  Supla::Storage::Init();

  Supla::Storage::Instance()->enableChannelNumbers();

  auto cfg = Supla::Storage::ConfigInstance();

  cfg->commit();

#if Z2S_DIAG_ENABLED
  Z2S_diagStartWriter();
#endif

  Z2S_authBegin();
  Z2S_authApplyPendingPassword();

  // First start ever: no Supla config and no gateway files yet. Port 1234
  // (unprotected commands of old gateways) then starts switched off.
  if (!configSupla.filesExisted() && !LittleFS.exists("/z2s_gateway"))
    Z2S_oldCommandsOffByDefault();

#ifndef USE_WEB_CONFIG_ON_STARTUP

  log_i("no web config on startup - using hardcoded data");
  //cfg->setGUID(GUID);
  //cfg->setAuthKey(AUTHKEY);
  //cfg->generateGuidAndAuthkey();
  cfg->setWiFiSSID(SUPLA_WIFI_SSID);
  cfg->setWiFiPassword(SUPLA_WIFI_PASS);
  cfg->setSuplaServer(SUPLA_SVR);
  cfg->setEmail(SUPLA_EMAIL);

#endif

  Z2S_GatewayPreferences.begin("Z2S_GATEWAY", false);
  toggleNotifications = new Supla::Control::VirtualRelay();
  toggleNotifications->getChannel()->setChannelNumber(110);

  toggleNotifications->setInitialCaption("Gateway sensors notifications");
  toggleNotifications->setDefaultFunction(SUPLA_CHANNELFNC_POWERSWITCH);
  toggleNotifications->setDefaultStateRestore();

  memory_gpm = new Supla::Sensor::GeneralPurposeMeasurement();
  memory_gpm->setInitialCaption("Maximum Allocatable Heap Block");
  memory_gpm->setDefaultUnitAfterValue("B");
  memory_gpm->getChannel()->setChannelNumber(127);

  cpu_gpm = new Supla::Sensor::GeneralPurposeMeasurement();
  cpu_gpm->setInitialCaption("CPU usage");
  cpu_gpm->setDefaultUnitAfterValue("%");
  cpu_gpm->getChannel()->setChannelNumber(126);

  auto AHwC = new Supla::ActionHandlerWithCallbacks();
  AHwC->setActionHandlerCallback(supla_callback_bridge);

  toggleNotifications->addAction(
    Z2S_SUPLA_ACTION_IAS_NOTIFICATIONS_ON, AHwC, Supla::ON_TURN_ON, false);
  toggleNotifications->addAction(
    Z2S_SUPLA_ACTION_IAS_NOTIFICATIONS_OFF, AHwC, Supla::ON_TURN_OFF, false);

  auto buttonCfg = new Supla::Control::Button(CFG_BUTTON_PIN, true, true);

  buttonCfg->setHoldTime(2000);
  buttonCfg->setMulticlickTime(500);

  buttonCfg->configureAsConfigButton(&SuplaDevice);

   new Supla::Device::EnterCfgModeAfterPowerCycle(10000, 3, true);

  buttonCfg->addAction(Supla::TURN_ON, AHwC, Supla::ON_CLICK_1);
  buttonCfg->addAction(Supla::TURN_ON, AHwC, Supla::ON_CLICK_5);
  buttonCfg->addAction(Supla::TURN_ON, AHwC, Supla::ON_CLICK_10);
  buttonCfg->addAction(Supla::TURN_ON, AHwC, Supla::ON_CLICK_2);
  buttonCfg->addAction(Supla::TURN_ON, AHwC, Supla::ON_CLICK_3);
  buttonCfg->addAction(Supla::TURN_ON, AHwC, Supla::ON_CLICK_4);

  SuplaDevice.addAction(
    Z2S_SUPLA_ACTION_DEVICE_STATUS_CHANGE, AHwC, 
    Supla::ON_DEVICE_STATUS_CHANGE, false);

  Z2S_initLittleFs();

#if Z2S_ENABLE_LUA
  // C6 (no PSRAM): take the Lua stack + arena now, before channels, Wi-Fi,
  // TLS and the GUI fragment the heap. No-op on S3.
  Z2S_LuaEngine::instance().reserveEarly();
#endif
  //listDir(LittleFS,"/",3);

  File verfile = LittleFS.open("/version.dat", "w");

  char ver_buffer[30];
  sprintf(ver_buffer, "SV-%s", Z2S_VERSION);

  verfile.println(ver_buffer);

  verfile.close();

  if (LittleFS.exists("/supla/Z2S_devs_table")) {

    log_i(
      "/supla/Z2S_devs_table found - moving to "
      "/z2s_gateway/channels_table_v2.z2s");

    LittleFS.mkdir("/z2s_gateway");
    LittleFS.rename(
      "/supla/Z2S_devs_table", "/z2s_gateway/channels_table_v2.z2s");
  }

  if (LittleFS.exists("/supla/Z2S_zbd_table")) {

    log_i(
      "/supla/Z2S_zbd_table found - moving to "
      "/z2s_gateway/zb_devices_table_v2.z2s");

    LittleFS.mkdir("/z2s_gateway");
    LittleFS.rename(
      "/supla/Z2S_zbd_table", "/z2s_gateway/zb_devices_table_v2.z2s");
  }

  //listDir(LittleFS,"/",3);
  
  esp_zb_ota_image_header_t esp_zb_ota_image_header;
  
  size_t ota_file_size = Z2S_getFileSize(
    "/zigbee_ota/zigbee_ota_file.ota", false, true);
  
  log_i("OTA file size %lu", ota_file_size);
  
  size_t bytes_read = Z2S_loadBufferFromFile(
    "/zigbee_ota/zigbee_ota_file.ota", 0, sizeof(esp_zb_ota_image_header_t), 
    (uint8_t *)&esp_zb_ota_image_header);

  log_i(
    "\n\rupgrade_file_id = 0x%08X, header_version = 0x%04X, header_length = %u"
    "\n\rfield_control = %u, manufacturer_id = 0x%04X, image_type = 0x%04X\n\r"
    "file_version = 0x%08X, stack_version = %u, image_size = %lu\n\r", 
    esp_zb_ota_image_header.upgrade_file_id, 
    esp_zb_ota_image_header.header_version, 
    esp_zb_ota_image_header.header_length, 
    esp_zb_ota_image_header.field_control, 
    esp_zb_ota_image_header.manufacturer_id, 
    esp_zb_ota_image_header.image_type, 
    esp_zb_ota_image_header.file_version, 
    esp_zb_ota_image_header.stack_version, 
    esp_zb_ota_image_header.image_size);

  if (Supla::Storage::ConfigInstance()->getUInt8(
    Z2S_FORCE_CONFIG_ON_START, &_force_config_on_start)) {

    log_i(
      "Z2S_FORCE_CONFIG_ON_START = %d", _force_config_on_start);

    if (_force_config_on_start)
      _forced_config = true;
  } else {

    log_i("Z2S_FORCE_CONFIG_ON_START not configured - turning off");

    _force_config_on_start = 0;
  }

  if (_forced_config) {

  }
  else {

    Z2S_initWebGUI();

#if defined(USE_GEMINI_PROTOCOL_HOST)
    {
      uint8_t boot_timer = 1;
      Supla::Storage::ConfigInstance()->getUInt8(
        Z2S_BOTR9V_BOOT_TIMER, &boot_timer);
      Supla::Control::Z2S_TRVInterface::enableBootReadyTimer(boot_timer != 0);
    }
#endif

    if (Z2S_loadZbDevicesTable()) {

      Z2S_initZbDevices(millis());

      Z2S_printZbDevicesTableSlots(false);

      if (Z2S_loadChannelsTable()) {

        Z2S_initSuplaChannels();

        // last T/H/GPM values from before a planned restart - before the
        // actions, so no ON_CHANGE listener sees them
        Z2S_loadValuesSnapshot();
      
        setGatewayEventHandler(supla_callback_bridge);
        handleGatewayEvent(Z2S_SUPLA_EVENT_ON_ZIGBEE_CLOSE_NETWORK);
        handleGatewayEvent(Z2S_SUPLA_EVENT_ON_GUI_NOT_STARTED);

        Z2S_initSuplaActions();

        Z2S_initPushoverMessages();
        irCodesStorage.loadIndexTable();

      }
    }
    else {

      _force_config_on_start = Z2S_CONFIG_REASON_DEVICE_TABLE;
      _forced_config = true;
    }
  }

  if (Supla::Storage::ConfigInstance()->getUInt8(
        Z2S_REBUILD_CHANNELS_ON_START, &_rebuild_Supla_channels_on_start)) {
                                                  
    log_i(
      "Z2S_REBUILD_CHANNELS_ON_START = %d", _rebuild_Supla_channels_on_start);

  } else {

    log_i("Z2S_REBUILD_CHANNELS_ON_START not configured - turning off");
    _rebuild_Supla_channels_on_start = 0;
  }

  if (_rebuild_Supla_channels_on_start) {

    _rebuild_Supla_channels_on_start = 0;

    if (Supla::Storage::ConfigInstance()->setUInt8(
          Z2S_REBUILD_CHANNELS_ON_START, _rebuild_Supla_channels_on_start))
      Supla::Storage::ConfigInstance()->commit();

    log_i("rebuild Supla Channels action triggered!");  

    //Z2S_rebuildSuplaChannels();
  }

  enableZ2SNotifications();

  zbGateway.setManufacturerAndModel("Supla", "Z2SGateway");
  zbGateway.allowMultipleBinding(true);

  Zigbee.addEndpoint(&zbGateway); 

  uint32_t zb_primary_channel_mask;

  if (Supla::Storage::ConfigInstance()->getUInt32(
    Z2S_ZIGBEE_PRIMARY_CHANNEL, &zb_primary_channel_mask)) {

    log_i("Zigbee primary channel mask (0x%08X) loaded successfully", 
          zb_primary_channel_mask);

    Zigbee.setPrimaryChannelMask(zb_primary_channel_mask);
  }
  //Disable pairing after boot 1.2.2-15/01/26
  Zigbee.setRebootOpenNetwork(0);


  if (Supla::Storage::ConfigInstance()->getInt8(
    Z2S_ENABLE_GUI_ON_START_V2, &_enable_gui_on_start)) {

    log_i("Z2S_ENABLE_GUI_ON_START_V2 = %i", _enable_gui_on_start);
  } 
  else {

    log_i(
      "Z2S_ENABLE_GUI_ON_START_V2 not configured - setting to minimal_gui");

    _enable_gui_on_start = 1;
    Supla::Storage::ConfigInstance()->eraseKey(Z2S_ENABLE_GUI_ON_START_V2);
    Supla::Storage::ConfigInstance()->commit();
    Supla::Storage::ConfigInstance()->setInt8(Z2S_ENABLE_GUI_ON_START_V2, 
		  _enable_gui_on_start);
		Supla::Storage::ConfigInstance()->commit();
  }

  if (Supla::Storage::ConfigInstance()->getUInt32(
    Z2S_GUI_BUILD_FLAGS_V2, &_gui_build_flags)) {

    log_i("Z2S_GUI_BUILD_FLAGS_V2 = 0x%04X", _gui_build_flags);
  }
  if (_gui_build_flags == 0) {

    Supla::Storage::ConfigInstance()->eraseKey(Z2S_GUI_BUILD_FLAGS_V2);
    Supla::Storage::ConfigInstance()->commit();

    _gui_build_flags = Z2S_getGUIBuildControlFlags(
      (gui_modes_t)_enable_gui_on_start);
    if (_gui_build_flags == 0)
      _gui_build_flags = 1;

    if (Supla::Storage::ConfigInstance()->setUInt32(Z2S_GUI_BUILD_FLAGS_V2, 
		      _gui_build_flags)) {

      Supla::Storage::ConfigInstance()->commit();

      log_i(
      "Z2S_GUI_BUILD_FLAGS_V2 not configured - updating to 0x%04X from "
      "Z2S_ENABLE_GUI_ON_START_V2 0x%u", _gui_build_flags, 
      _enable_gui_on_start);
    }
    else
      log_e("Error updating Z2S_GUI_BUILD_FLAGS_V2");
  }

  
  if (Supla::Storage::ConfigInstance()->getInt32(
    Z2S_GUI_ON_START_DELAY_V2, &_gui_start_delay)) {

    log_i("Z2S_GUI_ON_START_DELAY_V2 = %i s", _gui_start_delay);
  } else {

    log_i("Z2S_GUI_ON_START_DELAY_V2 not configured - setting to 10 s");

    _gui_start_delay = 10;
    Supla::Storage::ConfigInstance()->eraseKey(Z2S_GUI_ON_START_DELAY_V2);
    Supla::Storage::ConfigInstance()->commit();
    Supla::Storage::ConfigInstance()->setInt32(Z2S_GUI_ON_START_DELAY_V2, 
		  _gui_start_delay);
		Supla::Storage::ConfigInstance()->commit();  
  }

  if (Supla::Storage::ConfigInstance()->getInt32(
    Z2S_AUTO_CONNECTION_RESET_TIMEOUT, &_auto_connection_reset_timeout)) {

    log_i(
      "Z2S_AUTO_CONNECTION_RESET_TIMEOUT = %i s", 
      _auto_connection_reset_timeout);
  } else {

    log_i(
      "Z2S_AUTO_CONNECTION_RESET_TIMEOUT not configured - switching OFF");

    _auto_connection_reset_timeout = 0;
    Supla::Storage::ConfigInstance()->setInt32(
      Z2S_AUTO_CONNECTION_RESET_TIMEOUT, _auto_connection_reset_timeout);
		Supla::Storage::ConfigInstance()->commit();
  }

#if defined(USE_GEMINI_PROTOCOL_HOST)
  {
    int8_t ncp_mode = Z2S_ZIGBEE_NCP_MODE_C6;
    Supla::Storage::ConfigInstance()->getInt8(Z2S_ZIGBEE_NCP_MODE, &ncp_mode);

    _zigbee_ncp_disabled = (ncp_mode == Z2S_ZIGBEE_NCP_MODE_NONE);

    if (_zigbee_ncp_disabled) {
      // Zigbee.begin() is never called: no NCP UART on GPIO19/20, no
      // retries, GUI starts with the selected tabs once the network is up
      _start_Zigbee = false;
      log_i("Z2S_ZIGBEE_NCP_MODE = none - running without Zigbee");
    }

    int32_t ncp_tx = Z2S_DEFAULT_NCP_PIN_TX;
    int32_t ncp_rx = Z2S_DEFAULT_NCP_PIN_RX;

    Supla::Storage::ConfigInstance()->getInt32(Z2S_NCP_PIN_TX, &ncp_tx);
    Supla::Storage::ConfigInstance()->getInt32(Z2S_NCP_PIN_RX, &ncp_rx);

    if (!Z2S_isNcpLinkPinsUsable(ncp_tx, ncp_rx)) {

      log_w("NCP link: GPIO%ld / GPIO%ld can't be used - using GPIO%d / GPIO%d",
            (long)ncp_tx, (long)ncp_rx,
            Z2S_DEFAULT_NCP_PIN_TX, Z2S_DEFAULT_NCP_PIN_RX);
      ncp_tx = Z2S_DEFAULT_NCP_PIN_TX;
      ncp_rx = Z2S_DEFAULT_NCP_PIN_RX;
    }

    _ncp_pin_tx = ncp_tx;
    _ncp_pin_rx = ncp_rx;
    GeminiBridge::setHostPins(ncp_tx, ncp_rx);
  }
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST) || !CONFIG_IDF_TARGET_ESP32S3
  {
    int8_t c6_ant = GEMINI_C6_ANT_EXTERNAL;
    Supla::Storage::ConfigInstance()->getInt8(Z2S_C6_ANTENNA, &c6_ant);

    if ((c6_ant < GEMINI_C6_ANT_EXTERNAL) || (c6_ant > GEMINI_C6_ANT_NONE))
      c6_ant = GEMINI_C6_ANT_EXTERNAL;

    _c6_antenna = c6_ant;

#if defined(USE_GEMINI_PROTOCOL_HOST)
    int8_t  led_type    = GEMINI_C6_LED_RGB;
    int32_t led_pin     = GEMINI_C6_LED_DEFAULT_PIN;
    int8_t  led_traffic = 1;

    Supla::Storage::ConfigInstance()->getInt8(Z2S_C6_LED_TYPE, &led_type);
    Supla::Storage::ConfigInstance()->getInt32(Z2S_C6_LED_PIN, &led_pin);
    Supla::Storage::ConfigInstance()->getInt8(Z2S_C6_LED_TRAFFIC, &led_traffic);

    if ((led_type < GEMINI_C6_LED_RGB) || (led_type > GEMINI_C6_LED_NONE))
      led_type = GEMINI_C6_LED_RGB;
    if ((led_pin < 0) || (led_pin >= GEMINI_C6_GPIO_COUNT))
      led_type = GEMINI_C6_LED_NONE;

    _c6_led_type    = led_type;
    _c6_led_pin     = (led_type == GEMINI_C6_LED_NONE) ? -1 : led_pin;
    _c6_led_traffic = led_traffic ? 1 : 0;

    // kept by the bridge and sent to the C6 NCP after every link-up; the
    // C6 checks the LED GPIO itself
    G_PktNcpBoardCfg board = {
      (uint8_t)c6_ant, (uint8_t)_c6_led_type, (int8_t)_c6_led_pin,
      (uint8_t)(_c6_led_traffic ? GEMINI_C6_LED_FLAG_TRAFFIC : 0) };
    GeminiBridge::hostSetC6Board(board);
#else
    // before Wi-Fi / Zigbee start; "none" leaves GPIO3/14 untouched
    if (c6_ant != GEMINI_C6_ANT_NONE)
      geminiApplyC6Antenna((uint8_t)c6_ant);
#endif
  }
#endif

  {
    int32_t led_pin  = Z2S_DEFAULT_STATUS_LED_PIN;
    int8_t  led_type = Z2S_STATUS_LED_TYPE_RGB;

    Supla::Storage::ConfigInstance()->getInt32(Z2S_STATUS_LED_PIN, &led_pin);
    Supla::Storage::ConfigInstance()->getInt8(Z2S_STATUS_LED_TYPE, &led_type);

    if ((led_type < Z2S_STATUS_LED_TYPE_RGB) ||
        (led_type > Z2S_STATUS_LED_TYPE_NONE))
      led_type = Z2S_STATUS_LED_TYPE_RGB;

    if (led_type == Z2S_STATUS_LED_TYPE_NONE)
      led_pin = -1;

    if ((led_pin >= 0) && !Z2S_isStatusLedPinUsable(led_pin)) {

      log_w("Status LED: GPIO%ld can't be used - LED off", (long)led_pin);
      led_pin = -1;
    }

    if (led_pin < 0)
      led_type = Z2S_STATUS_LED_TYPE_NONE;

    rgbStatusIo.configure(led_pin, led_type);

    _status_led_pin  = led_pin;
    _status_led_type = led_type;

    log_i("Status LED: GPIO%ld, type %d", (long)led_pin, led_type);
  }

  // Read into a bigger buffer: older firmware saved the name unchecked, and
  // a name over 11 bytes used to fail here and silently fall back to the
  // default after every restart (e.g. after each update).
  char mdns_cfg_buf[64] = {};

  if (Supla::Storage::ConfigInstance()->getString(
        Z2S_GATEWAY_MDNS_LOCAL_NAME, mdns_cfg_buf, sizeof(mdns_cfg_buf))) {

    char mdns_name[sizeof(GatewayMDNSLocalName)];
    auto mdns_result = Z2S_normalizeMDNSName(
      mdns_cfg_buf, mdns_name, sizeof(mdns_name));

    if (mdns_result == Z2S_MDNS_NAME_INVALID) {

      log_w("Z2S_GATEWAY_MDNS_LOCAL_NAME '%s' invalid - using default %s",
            mdns_cfg_buf, GatewayMDNSLocalName);
    } else {

      snprintf(GatewayMDNSLocalName, sizeof(GatewayMDNSLocalName), "%s",
               mdns_name);
      if (mdns_result != Z2S_MDNS_NAME_OK)
        log_w("Z2S_GATEWAY_MDNS_LOCAL_NAME '%s' used as '%s'",
              mdns_cfg_buf, GatewayMDNSLocalName);
      else
        log_i("Z2S_GATEWAY_MDNS_LOCAL_NAME = %s", GatewayMDNSLocalName);
    }
  } else {

    log_i("Z2S_GATEWAY_MDNS_LOCAL_NAME not configured (or over 63 bytes) - "
          "using default %s", GatewayMDNSLocalName);
  }

  char solar_cfg_buf[40] = {};
  
  if (Supla::Storage::ConfigInstance()->getString(
        Z2S_SOLAR_LOCATION, solar_cfg_buf, sizeof(solar_cfg_buf))) {
    
    if (Z2S_Solar::parseCsv(solar_cfg_buf)) {
      log_i("Z2S_SOLAR_LOCATION = %s", solar_cfg_buf);
    }
  }

  if (Supla::Storage::ConfigInstance()->getUInt8(
        Z2S_USE_NEW_AT_MODEL, &_use_new_at_model)) {
                                                  
    log_i(
      "Z2S_USE_NEW_AT_MODEL = %d", _use_new_at_model);

  } 
  else {

    log_i("Z2S_USE_NEW_AT_MODEL not configured - turning on");
    _use_new_at_model = 1;
  }

  if (Supla::Storage::ConfigInstance()->getUInt8(
        Z2S_ENABLE_CLOUD_OTA, &_enable_cloud_ota)) {
    
    log_i("Z2S_ENABLE_CLOUD_OTA = %d", _enable_cloud_ota);
  } 
  else {
    
    log_i("Z2S_ENABLE_CLOUD_OTA not configured - turning off");
    _enable_cloud_ota = 0;
  }
  
  Supla::Storage::ConfigInstance()->getUInt8(
    PSTR("security_level"), &_z2s_security_level);
  
  Supla::Storage::ConfigInstance()->setUInt8(Z2S_FILES_STRUCTURE_VERSION, 2);
  
  auto zbcr = new ZbConflictResolver();
  SuplaDevice.setChannelConflictResolver(zbcr);
  SuplaDevice.addFlags(
    SUPLA_DEVICE_FLAG_BLOCK_ADDING_CHANNELS_AFTER_DELETION);

  auto zdc = new ZbDevicesConfigurator();

  zpm = new ZbPairingManager();

  SuplaDevice.addFlags(SUPLA_DEVICE_FLAG_CALCFG_SUBDEVICE_PAIRING);
  SuplaDevice.setSubdevicePairingHandler(zpm);

  SuplaDevice.setSuplaCACert(suplaCACert);
  SuplaDevice.setSupla3rdPartyCACert(supla3rdCACert);
  
  SuplaDevice.setName("Zigbee <=> Supla Gateway");
  SuplaDevice.setSwVersion(Z2S_VERSION);
  wifi.enableSSL(ENABLE_SSL);

  SuplaDevice.setAutomaticResetOnConnectionProblem(
    _auto_connection_reset_timeout); 
    
  //SuplaDevice.allowWorkInOfflineMode(2);
  SuplaDevice.setInitialMode(Supla::InitialMode::StartInCfgMode);

  if (_force_config_on_start) {

    const bool restart_helps = Z2S_configModeStarted(_force_config_on_start);
    _force_config_on_start = 1;  // from here on only a flag, see loop()

    log_i("starting Supla WebServer");
    _start_Zigbee = false;

    SuplaDevice.setCustomHostnamePrefix("SUPLA-ZIGBEE-GATE");

    suplaServer = new Supla::EspWebServer;
    new Supla::Html::DeviceInfo(&SuplaDevice);
    new Supla::Html::WifiParameters;
    new Supla::Html::ProtocolParameters;
    new Supla::Html::StatusLedParameters;
    new Supla::Html::ButtonUpdate(suplaServer);

    if (restart_helps)
      Z2S_configExitBegin(suplaServer->getServerPtr());

    auto selectGUIMode = new Supla::Html::SelectInputParameter(
      Z2S_ENABLE_GUI_ON_START_V2, "SELECT GUI START MODE");

    selectGUIMode->setBaseTypeBitCount(8);  

    for (int8_t modes_counter = no_gui_mode; 
			 modes_counter < gui_modes_number; modes_counter++) {

      selectGUIMode->registerValue(
        GUI_MODE_OPTIONS[modes_counter], modes_counter);
    }

    auto inputGUIDelay = new Supla::Html::CustomParameter(
      Z2S_GUI_ON_START_DELAY_V2, " GUI START DELAY (S)", 30);

#if defined(USE_GEMINI_PROTOCOL_HOST)
    auto selectNcpMode = new Supla::Html::SelectInputParameter(
      Z2S_ZIGBEE_NCP_MODE, "ZIGBEE COPROCESSOR");

    selectNcpMode->setBaseTypeBitCount(8);
    selectNcpMode->registerValue("C6 NCP", Z2S_ZIGBEE_NCP_MODE_C6);
    selectNcpMode->registerValue(
      "NONE - SUPLA DEVICE WITHOUT ZIGBEE", Z2S_ZIGBEE_NCP_MODE_NONE);

    new Supla::Html::CustomParameter(
      Z2S_NCP_PIN_TX, "C6 LINK TX GPIO (TO C6 D-)",
      Z2S_DEFAULT_NCP_PIN_TX, 0, SOC_GPIO_PIN_COUNT - 1);

    new Supla::Html::CustomParameter(
      Z2S_NCP_PIN_RX, "C6 LINK RX GPIO (FROM C6 D+)",
      Z2S_DEFAULT_NCP_PIN_RX, 0, SOC_GPIO_PIN_COUNT - 1);
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST) || !CONFIG_IDF_TARGET_ESP32S3
    auto selectC6Antenna = new Supla::Html::SelectInputParameter(
      Z2S_C6_ANTENNA, "C6 ANTENNA (XIAO C6 RF SWITCH)");

    selectC6Antenna->setBaseTypeBitCount(8);
    selectC6Antenna->registerValue("EXTERNAL (U.FL)", GEMINI_C6_ANT_EXTERNAL);
    selectC6Antenna->registerValue(
      "BUILT-IN (CERAMIC)", GEMINI_C6_ANT_BUILTIN);
    selectC6Antenna->registerValue(
      "NOT A XIAO C6 (GPIO3/14 FREE)", GEMINI_C6_ANT_NONE);
#endif

    auto selectLedType = new Supla::Html::SelectInputParameter(
      Z2S_STATUS_LED_TYPE, "STATUS LED TYPE");

    selectLedType->setBaseTypeBitCount(8);
    selectLedType->registerValue("RGB (WS2812)", Z2S_STATUS_LED_TYPE_RGB);
    selectLedType->registerValue(
      "PLAIN, ON = HIGH", Z2S_STATUS_LED_TYPE_PLAIN_HIGH);
    selectLedType->registerValue(
      "PLAIN, ON = LOW", Z2S_STATUS_LED_TYPE_PLAIN_LOW);
    selectLedType->registerValue("NONE", Z2S_STATUS_LED_TYPE_NONE);

    new Supla::Html::CustomParameter(
      Z2S_STATUS_LED_PIN, "STATUS LED GPIO (-1 = NONE)",
      Z2S_DEFAULT_STATUS_LED_PIN, -1, SOC_GPIO_PIN_COUNT - 1);

    new Supla::Html::CustomTextParameter(
      Z2S_NEW_PASSWORD_KEY, "NEW GATEWAY PASSWORD, 6-32 CHARACTERS (or clear)",
      Z2S_Auth::PASSWORD_MAX + 1);

  }


  // GitHub updater for Cloud check/update and the Web GUI gateway update
  SuplaDevice.setSwUpdateFactory(Z2S_createSwUpdate);

  if (isHardwareCapableOfOta() && _enable_cloud_ota) {
    
    SuplaDevice.setAutomaticFirmwareUpdateSupported(true);
  }

  // Saved channel states: optional reset, then find out whether begin()
  // will restore them. begin() itself skips the restore without any log
  // when IsStateStorageValid() fails - this makes it visible.
  {
    uint8_t reset_state_storage = 0;
    Supla::Storage::ConfigInstance()->getUInt8(
      Z2S_RESET_STATE_STORAGE, &reset_state_storage);

    if (reset_state_storage) {

      Supla::Storage::ConfigInstance()->eraseKey(Z2S_RESET_STATE_STORAGE);
      Supla::Storage::ConfigInstance()->commit();

      log_w("State storage reset requested - clearing saved channel states");
      // same sequence supla-device uses for its own state migration
      Supla::Storage::Instance()->deleteAll();
      Supla::Storage::Init();
      Supla::Storage::WriteStateStorage();

      Z2S_stateRestoreStatus = Z2S_StateRestoreStatus::RESET;
    }
    else if (_forced_config) {

      Z2S_stateRestoreStatus = Z2S_StateRestoreStatus::CONFIG_MODE;
    }
    else {
      // size and checksum first - IsStateStorageValid() only compares sizes
      Z2S_stateRestoreStatus = Z2S_checkStateStorageData();

      // dry run of a state write, compared with what is stored
      if (Z2S_stateRestoreStatus == Z2S_StateRestoreStatus::UNKNOWN)
        Z2S_stateRestoreStatus = Supla::Storage::IsStateStorageValid() ?
          Z2S_StateRestoreStatus::RESTORED :
          Z2S_StateRestoreStatus::NOT_RESTORED;
    }
    log_i("Saved channel states: %s", Z2S_stateRestoreStatusText());
  }

  Z2S_suplaBegin();

  if (configSupla.guardState() != Z2S_ConfigGuard::OK) {
    // RAM-only placeholder identity + invalid e-mail: no registration
    SuplaDevice.addLastStateLog("Z2S: identity locked - telnet CONFIG-INFO");
    log_e("%s", Z2S_configGuardText());
  }

  if (cfg && cfg->getAutoUpdatePolicy() !=
          Supla::AutoUpdatePolicy::Disabled) {
    cfg->setAutoUpdatePolicy(Supla::AutoUpdatePolicy::Disabled);
    cfg->commit();
  }

  if (!_forced_config) {
    // signed messages between gateways: remote relays, T/H, Lua
    Z2S_remoteLinkBegin({
      getRemoteRelayState, setRemoteRelay,
      [](uint8_t dst, uint32_t ip, uint8_t src, bool humidity, int32_t value) {
        return Z2S_Core::updateRemoteThermometer(
          dst, ip, src, humidity ? RTH_VALUE_TYPE_HUMIDITY :
          RTH_VALUE_TYPE_TEMPERATURE, value);
      }
    });
  }

#if Z2S_ENABLE_LUA
  // "Lua scripting" switch (Gateway tab): off = no task, stack, queue or tab
  if (!_forced_config && Z2S_LuaEngine::instance().isEnabled()) {
    Z2S_LuaBridge::instance().begin([](const Z2S_LuaEvent &ev) {
      Z2S_LuaEngine::instance().enqueueEvent(ev);
    });
    Z2S_luaLinkBegin();   // before the script can call z2s.send()
    Z2S_LuaEngine::instance().begin();
  }
#endif

#if defined(USE_TFT_DISPLAY)
  // config mode: only the screen with the access point and the page address
  tftGatewaySetup(_forced_config);
#endif

  
  refresh_time = millis();

  /*zbg_device_params_t test_joined_device = {};

  test_joined_device.model_id = Z2S_DEVICE_DESC_IAS_ZONE_SENSOR;
  esp_zb_ieee_addr_t ieee_addr_test = {0x00,0x15,0x8D,0x00,0x02,0x5F,0x1E,0xC5};

  const char *manuf = "eWeLink"; //"AwoX"; //"Paulmann Licht GmbH";
  const char *model = "DS01"; //"TLSR82xx"; //"CCT-I";
  test_joined_device.zb_device_id = Z2S_addZbDeviceTableSlot(
    ieee_addr_test, 33600, manuf, model, 1, 
    Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM, 0);

    test_joined_device.endpoint = 1;
    test_joined_device.model_id = Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM;
    
    Z2S_buildSuplaChannels(&test_joined_device, 1);*/

    /*test_joined_device.endpoint = 38;
    test_joined_device.model_id = Z2S_DEVICE_DESC_TEMPERATURE_SENSOR;
    
    Z2S_addZ2SDevice(&test_joined_device);*/

#if !CONFIG_IDF_TARGET_ESP32S3
  disableCore0WDT();
  if (Zigbee.getZigbeeTaskHandle() != NULL) {
    esp_task_wdt_delete(Zigbee.getZigbeeTaskHandle());
  }
#endif
  disableLoopWDT();

}

zbg_device_params_t *gateway_device;
zbg_device_params_t *joined_device;

bool once_test = true;

// GUI callbacks, saves and Lua bindings run in loopTask: 8192 left only
// ~1.6 KB free on S3 gateways (Dec 2026), so give it 10 KB.
#ifndef Z2S_LOOP_TASK_STACK_SIZE
#define Z2S_LOOP_TASK_STACK_SIZE 10240
#endif

size_t getArduinoLoopTaskStackSize(void) {

  return Z2S_LOOP_TASK_STACK_SIZE;
}

void loop() {

  uint8_t  write_mask     = 0x00;
  uint16_t write_mask_16  = 0x0000;

  Z2S_deleteEndedTasks();

  if (_force_config_on_start == 1) {
    
    _force_config_on_start = 0;
    
    if (Supla::Storage::ConfigInstance()->setUInt8(
      Z2S_FORCE_CONFIG_ON_START, _force_config_on_start))
      Supla::Storage::ConfigInstance()->commit();

    _forced_config = true;
    SuplaDevice.enterConfigMode();
  }

  
  #if defined(USE_GEMINI_PROTOCOL_HOST)
  if (_zigbee_sync_pending) {
    if (Zigbee.started()) {
      _zigbee_sync_pending = false;
      log_i("C6 NCP online! Completing Zigbee subsystem initialization...");
      onZigbeeSubsystemStarted();
      if (Z2S_isGUIStarted()) {
        Z2S_updateWebGUI();
      }
    } else if (millis() - _zigbee_sync_last_try_ms >= 3000) {
      _zigbee_sync_last_try_ms = millis();
      Zigbee.retryHostBegin();
    }
  }
#endif

  bool gui_can_start = Zigbee.started();

#if defined(USE_GEMINI_PROTOCOL_HOST)
  bool degraded_gui_recovery = _zigbee_sync_pending && Supla::Network::IsReady();
  gui_can_start = gui_can_start || degraded_gui_recovery;

  // no coprocessor: the selected tabs start as soon as the network is up
  if (_zigbee_ncp_disabled)
    gui_can_start = Supla::Network::IsReady();
#endif

  if (_initial_gui_check && (!Z2S_isGUIStarted()) &&
      gui_can_start &&
      (SuplaDevice.uptime.getUptime() > _gui_start_delay)) {

    if ((_enable_gui_on_start != no_gui_mode) || _gui_build_flags) {
      _initial_gui_check = false;

      Z2S_buildWebGUI((gui_modes_t)_enable_gui_on_start, _gui_build_flags);
      Z2S_startWebGUI();
      Z2S_startUpdateServer();
      onTuyaCustomClusterReceive(GUI_onTuyaCustomClusterReceive);
    }
#if defined(USE_GEMINI_PROTOCOL_HOST)
    else if (degraded_gui_recovery) {
      _initial_gui_check = false;
      log_w("C6 NCP offline - forcing minimal Web GUI / Update Server for recovery");

      Z2S_buildWebGUI(minimal_gui_mode);
      Z2S_startWebGUI();
      Z2S_startUpdateServer();
      onTuyaCustomClusterReceive(GUI_onTuyaCustomClusterReceive);
    }
#endif
  }
 
  SuplaDevice.iterate();
  if (Z2S_configExitDue()) {
    log_i("config mode not used - restarting");
    SuplaDevice.scheduleSoftRestart(0);
  }
  Z2S_suplanLoop();

  if (_pairing_reconnect_pending &&
      (millis() - _pairing_reconnect_at_ms >= Z2S_PAIRING_RECONNECT_DELAY_MS)) {
    _pairing_reconnect_pending = false;
    log_i("Reconnecting to Supla server to register new channels");
    Supla::Network::DisconnectProtocols();
  }

#if Z2S_ENABLE_LUA
  Z2S_LuaBridge::instance().drainCommands();
#endif
  Z2S_linkLoop();
  Z2S_remoteLinkLoop();
#if Z2S_ENABLE_LUA
  Z2S_luaLinkLoop();
#endif

#if defined(USE_TFT_DISPLAY)
  tftGatewayLoop();
#endif
  
  vTaskDelay(pdMS_TO_TICKS(10));

  if (Zigbee.started() && (z2s_millis() - _z2s_iterate_ms > 5000))
    _z2s_iterate_ms = Z2S_iterateSuplaChannels(_z2s_iterate_ms);

#ifdef USE_TELNET_CONSOLE

  // telnet normally starts at registration; a gateway that can't register
  // (locked identity -> BAD_CREDENTIALS, server down, wrong e-mail...) needs
  // it for CONFIG-INFO / CONFIG-RESTORE-IDENTITY, so start it as soon as the
  // network is up: at once when locked, otherwise after 60 s of uptime
  static uint32_t _telnet_fallback_ms = 0;
  if (!is_Telnet_server && Z2S_telnetEnabled() &&
      Supla::Network::IsReady() &&
      ((configSupla.guardState() != Z2S_ConfigGuard::OK) ||
       (SuplaDevice.uptime.getUptime() > 60)) &&
      (millis() - _telnet_fallback_ms > 5000)) {
    _telnet_fallback_ms = millis();
    log_i("Starting telnet console (switched on, or Supla not registered)");
    setupTelnet();
    onTelnetCmd(Z2S_onTelnetCmd);
  }

  if (is_Telnet_server) {
    if (Z2S_telnetEnabled())
      telnet.loop();
    else
      stopTelnet();   // "Telnet console" switched off (Gateway tab)
  }

#endif //USE_TELNET_CONSOLE

#if Z2S_DIAG_ENABLED
  if (Z2S_diagLoop() && Z2S_isGUIStarted())
    Z2S_updateDiagGUI();
#endif


  Z2S_startNetworkServices();

  // port 1234, "Accept old TCP commands" (Gateway tab)
  if (_network_services_started &&
      ((bool)TestServer != Z2S_oldCommandsAllowed())) {
    if (Z2S_oldCommandsAllowed())
      TestServer.begin();
    else
      TestServer.end();
  }

  if (TestServer)
    client2 = TestServer.available();

  if (client2.connected()) {
     
    size_t request_length = client2.readBytesUntil(
      '\n', remote_cmd_request, sizeof(remote_cmd_request) - 1);

    remote_cmd_request[request_length] = '\0';

    char *cmd = strstr(remote_cmd_request, Z2S_TCP_CMD);

    if (cmd == nullptr) {

      client2.stop();
    }
    else {

      IPAddress ip = client2.remoteIP();

      client2.print("OK\n");
      client2.stop();

      const char *p = cmd + strlen(Z2S_TCP_CMD);

      uint8_t cmd_id  = parse_uint(p + 0, 2);
      uint8_t cmd_dst_channel = parse_uint(p + 2, 3);  
    
      switch (cmd_id) {


        case Z2S_TCP_CMD_SET_REMOTE_RELAY_OFF:
        case Z2S_TCP_CMD_SET_REMOTE_RELAY_ON: { //Relay On/Off

          log_i(
            "\n\rZ2S TCP ON/OFF command received id = %u\n\rfor channel = %u",
            cmd_id, cmd_dst_channel);

          setRemoteRelay(cmd_dst_channel, cmd_id);
          Z2S_remoteRelayChanged(cmd_dst_channel);
        } break;


        case Z2S_TCP_CMD_UPDATE_TEMPERATURE:
        case Z2S_TCP_CMD_UPDATE_HUMIDITY:
        case Z2S_TCP_CMD_UPDATE_PRESSURE: {

          uint32_t src_channel = parse_uint(p + 5, 3);
          int32_t cmd_thermometer_value = parse_int (p + 8, 8);

          auto value_type = cmd_id - Z2S_TCP_CMD_UPDATE_TEMPERATURE + 1;

          log_i(
            "Z2S TCP sensor command id=%u src=%u dst=%u value=%ld", cmd_id,
            src_channel, cmd_dst_channel, cmd_thermometer_value);

          Z2S_Core::updateRemoteThermometer(
            cmd_dst_channel, ip, src_channel, value_type, 
            cmd_thermometer_value);
        } break;
      }   
    }
  }

  if (Z2S_isGUIStarted())
    Z2S_loopWebGUI();

  // GitHub update jobs: LED, "update all" chaining, restart after NCP update
  Z2S_loopOta();

  // Every 60 s. The Zigbee time cluster and the Tuya / Salus clock sync
  // need Zigbee; the GUI status panel and the gateway's own channels are
  // refreshed always (also on an S3 running without the C6 NCP).
  if (millis() - _time_cluster_last_refresh_ms > TIME_CLUSTER_REFRESH_MS) {

    if (Zigbee.started()) {

      uint32_t new_utc_time = time(NULL) - 946684800;
      uint32_t new_local_time = time(NULL) - 946684800;
      uint8_t time_status = 0x02;
        
      log_i(
        "New UTC time %lu, new local time %lu", new_utc_time, new_local_time);
    
      //log_i("now attempting to check heap integrity #1");
      //heap_caps_check_integrity_all(true);

      esp_zb_lock_acquire(portMAX_DELAY);

      esp_zb_zcl_set_attribute_val(
        1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_TIME_TIME_ID, &new_utc_time, false);

      esp_zb_zcl_set_attribute_val(
        1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_TIME_TIME_STATUS_ID, &time_status, false);

      esp_zb_zcl_set_attribute_val(
        1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_TIME_LOCAL_TIME_ID, &new_local_time, false);
    
      uint32_t utc_time_attribute = (*(uint32_t *)esp_zb_zcl_get_attribute(
        1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_TIME_TIME_ID)->data_p);

      uint32_t local_time_attribute = (*(uint32_t *)esp_zb_zcl_get_attribute(
        1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_TIME_LOCAL_TIME_ID)->data_p);

      uint8_t time_status_attribute = (*(uint8_t *)esp_zb_zcl_get_attribute(
        1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, 
        ESP_ZB_ZCL_ATTR_TIME_TIME_STATUS_ID)->data_p);

      esp_zb_lock_release();

      log_i(
        "\n\rLocal Time Cluster Time status attribute %u"
        "\n\rUTC time attribute %lu\n\rlocal time attribute %lu", 
        time_status_attribute, utc_time_attribute, local_time_attribute);

      for (Z2S_Device *device : Z2S_Devices) {

        if (device && (device->checkDeviceUserDataFlags(
              ZBD_USER_DATA_FLAG_TUYA_FORCE_TIME_SYNC))) {

          esp_zb_lock_acquire(portMAX_DELAY);

          processTuyaCustomCluster(
            1, device->getDeviceShortAddress(), 1, TUYA_MCU_SYNC_TIME, 0, 
            nullptr);

          esp_zb_lock_release();
        }
      }

      static uint32_t s_salus_clock_sync_ms = 0;
      if ((time(nullptr) > (time_t)SALUS_IT600_SECONDS_1970_TO_2000) &&
          ((s_salus_clock_sync_ms == 0) ||
           ((millis() - s_salus_clock_sync_ms) > (6UL * 3600UL * 1000UL)))) {

        s_salus_clock_sync_ms = millis();

        for (Z2S_Device *device : Z2S_Devices) {
          if (device &&
              ((device->getDeviceDescId() == Z2S_DEVICE_DESC_SALUS_SQ610NH) ||
               (device->getDeviceDescId() == Z2S_DEVICE_DESC_SALUS_SQ610RFNH))) {

            sendSalusIt600SyncResponse(
              device->getDeviceShortAddress(), SALUS_IT600_THERMOSTAT_ENDPOINT);
          }
        }
      }
    }

    if (Z2S_isGUIStarted())
      Z2S_updateWebGUI();

    if (memory_gpm)
      memory_gpm->setValue(ESP.getMaxAllocHeap());
    if (cpu_gpm)
      cpu_gpm->setValue(GatewayTaskInfo.getCpuUsage());

    _time_cluster_last_refresh_ms = millis();

    
  }

  if (millis() - refresh_time > REFRESH_PERIOD) {

    for (Z2S_Device *device : Z2S_Devices) {
      if (device && 
          (device->getDeviceDescId() == 
            Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR)) {

        zbg_device_params_t dev_params = {};

        dev_params.endpoint = 1;
        dev_params.short_addr = device->getDeviceShortAddress();

        sendTuyaRequestCmdValue32(
          &zbGateway, &dev_params, TUYA_SMART_POOL_SENSOR_BACKLIGHT_DP, 1, 
          true);

        delay(2000); //== vTaskDelay

        sendTuyaRequestCmdValue32(
          &zbGateway, &dev_params, TUYA_SMART_POOL_SENSOR_BACKLIGHT_DP, 0, 
          true);
      }
    }
    refresh_time = millis();
  }
  
  if (zbGateway.isNewDeviceJoined()) {

    while ((joined_device = zbGateway.popJoinedDevice()) != nullptr) {

      Z2S_rgbLedOverride(0, 0, 255);

      if (zpm->getState() == 2)
        zpm->notifySrpcAboutParingEnd(
          SUPLA_CALCFG_PAIRINGRESULT_ONGOING, nullptr);

      zbGateway.clearQueryBasicClusterData();

      bool _basic_cluster_query_success = false;

      for (uint8_t query_idx = 0; query_idx < 5; query_idx++) {

        _basic_cluster_query_success =
          zbGateway.zbQueryDeviceBasicCluster(joined_device);
        if (_basic_cluster_query_success)
          break;
      }

      if (!_basic_cluster_query_success) {

        log_e(
          "Error while pairing - can't read manufacturer id (5x). "
          "Try to pair device once again!");

        if (Zigbee.isNetworkOpen())
          Z2S_rgbLedOverride(0, 255, 0);
        else
          Z2S_rgbLedRelease();

        free(joined_device);
        joined_device = nullptr;
        zbGateway.clearQueryBasicClusterData();
        continue;
      }

      query_basic_cluster_data_t basic_data = *zbGateway.getQueryBasicClusterData();

      log_i("sizeof(Z2S_DEVICES_LIST) = %u", sizeof(Z2S_DEVICES_LIST));

      bool device_recognized = false;
      bool restart_required  = true;

      int32_t devices_list_idx = Z2S_findDeviceListIdxByManufacturerAndModel(
        basic_data.zcl_manufacturer_name,
        basic_data.zcl_model_name);

      if (devices_list_idx >= 0) {
        const auto &z2s_device_list = Z2S_DEVICES_LIST[devices_list_idx];

        log_i(
          "LIST matched %s::%s, entry # %ld, endpoints # %u",
          z2s_device_list.manufacturer_name, z2s_device_list.model_name,
          devices_list_idx, z2s_device_list.z2s_device_endpoints_count);

        uint8_t first_endpoint_id = 1;
        bool first_valid_ep_found = false;
        joined_device->zb_device_id = 0xFF;

        for (uint8_t endpoint_counter = 0;
             endpoint_counter < z2s_device_list.z2s_device_endpoints_count;
             endpoint_counter++) {

          z2s_resolved_endpoint_t resolved_ep = {};
          if (!Z2S_resolveDeviceEndpointByIndex(
                devices_list_idx, endpoint_counter, resolved_ep)) {
            continue;
          }

          if (resolved_ep.desc_id == Z2S_DEVICE_DESC_NULL) {
            continue;
          }

          if (!first_valid_ep_found) {
            first_endpoint_id = resolved_ep.endpoint_id;
            first_valid_ep_found = true;
          }

          log_i(
            "Processing endpoint #%u: ep_id=0x%02X, desc_id=0x%04lX",
            endpoint_counter, resolved_ep.endpoint_id, resolved_ep.desc_id);

          const z2s_device_desc_t *z2s_device_desc =
            Z2S_getDeviceDescById(resolved_ep.desc_id);

          if (z2s_device_desc != nullptr) {
            log_i(
              "DESC matched 0x%x, %d, 0x%x, 0x%x, 0x%x, 0x%x, 0x%x, "
              "endpoint 0x%x",
              z2s_device_desc->z2s_device_desc_id,
              z2s_device_desc->z2s_device_clusters_count,
              z2s_device_desc->z2s_device_clusters[0],
              z2s_device_desc->z2s_device_clusters[1],
              z2s_device_desc->z2s_device_clusters[2],
              z2s_device_desc->z2s_device_clusters[3],
              z2s_device_desc->z2s_device_clusters[4],
              resolved_ep.endpoint_id);

            device_recognized = true;

            joined_device->endpoint = resolved_ep.endpoint_id;
            joined_device->model_id = z2s_device_desc->z2s_device_desc_id;

            Z2S_initDeviceEndpointBeforeBind(
              joined_device, z2s_device_list, *z2s_device_desc,
              endpoint_counter);

            Z2S_bindDeviceEndpointClusters(joined_device, z2s_device_desc);

            if (joined_device->zb_device_id == 0xFF) {
              restart_required = false;

              Z2S_Device *z2s_device = Z2S_addZbDeviceTableSlot(
                joined_device->ieee_addr, joined_device->short_addr,
                basic_data.zcl_manufacturer_name,
                basic_data.zcl_model_name,
                z2s_device_list.z2s_device_endpoints_count,
                z2s_device_list.z2s_device_desc_id,
                basic_data.zcl_power_source_id);

              if (z2s_device) {
                joined_device->zb_device_id = z2s_device->getDeviceIndex();
              } else {
                log_e(
                  "Failed to allocate Z2S_Device slot - aborting "
                  "channel creation!");

                joined_device->zb_device_id = 0xFF;
                device_recognized = false;
                break;
              }
            }

            if (joined_device->zb_device_id != 0xFF) {
              Z2S_buildSuplaChannels(joined_device, endpoint_counter);
            }
          }

          Z2S_configureEndpointStandardReporting(joined_device, resolved_ep);
        } // endpoint_counter loop

        if (device_recognized && joined_device->zb_device_id != 0xFF) {
          Z2S_configureDeviceSpecificReporting(
            joined_device, z2s_device_list.z2s_device_desc_id,
            first_endpoint_id);

          if (zpm->getState() == 2) {
            char found_device_name[128];
            snprintf(
              found_device_name, sizeof(found_device_name), "%s::%s",
              basic_data.zcl_manufacturer_name,
              basic_data.zcl_model_name);

            zpm->notifySrpcAboutParingEnd(
              SUPLA_CALCFG_PAIRINGRESULT_SUCCESS, found_device_name);
          }

          if (restart_required) {
            if (joined_device != nullptr) {
              free(joined_device);
              joined_device = nullptr;
            }
            zbGateway.clearQueryBasicClusterData();
            SuplaDevice.scheduleSoftRestart(10000);
            break;
          } else {
            if (Zigbee.isNetworkOpen())
              Z2S_rgbLedOverride(0, 255, 0);
            else
              Z2S_rgbLedRelease();

            zbGateway.clearQueryBasicClusterData();

            if (joined_device != nullptr) {
              free(joined_device);
              joined_device = nullptr;
            }

            if (Z2S_isGUIStarted()) {
              sortZbDevicesAndChannelsSelectors();
            }

            // reconnect later, so the queued pairing result reaches Cloud
            _pairing_reconnect_pending = true;
            _pairing_reconnect_at_ms   = millis();
          }
        }
      }

      if (!device_recognized) {

        log_w(
          "Unknown model %s::%s, no binding is possible",
          basic_data.zcl_manufacturer_name,
          basic_data.zcl_model_name);

        Z2S_printZbDevicesTableSlots();

        int16_t incomplete_idx = -1;
        {
          Z2S_DevicesLock lock;
          Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(
            joined_device->ieee_addr);
          if (z2s_device) {
            incomplete_idx = z2s_device->getDeviceIndex();
          }
        }

        if (incomplete_idx >= 0) {

          log_i("Removing incomplete ZigBee device#%u", (unsigned)incomplete_idx);

          Z2S_removeZbDevice((uint8_t)incomplete_idx);

          Z2S_printZbDevicesTableSlots();
        } else if (Zigbee.started()) {
          zbGateway.sendDeviceLeaveRequest(
            joined_device->ieee_addr, joined_device->short_addr, false, false);
        }

        Z2S_rgbLedOverride(255, 0, 0);  // Red
        delay(1000);
        if (Zigbee.isNetworkOpen())
          Z2S_rgbLedOverride(0, 255, 0);
        else
          Z2S_rgbLedRelease();

        GUI_onLastBindingFailure(true);

        if (zpm->getState() == 2) {

          char unknown_device_name[128];

          snprintf(
            unknown_device_name, sizeof(unknown_device_name), "%s::%s",
            basic_data.zcl_manufacturer_name,
            basic_data.zcl_model_name);

          zpm->notifySrpcAboutParingEnd(
            SUPLA_CALCFG_PAIRINGRESULT_DEVICE_NOT_SUPPORTED,
            unknown_device_name);
        }
        zbGateway.clearQueryBasicClusterData();

        if (joined_device != nullptr) {
          free(joined_device);
          joined_device = nullptr;
        }
      }
    }

    zbGateway.clearNewDeviceJoinedIfEmpty();
  }//if (zbGateway.isNewDeviceJoined())
}
