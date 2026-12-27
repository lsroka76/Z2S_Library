#ifndef Z2S_DEVICES_TABLE_H_
#define Z2S_DEVICES_TABLE_H_

#include <Preferences.h>

#include <ZigbeeGateway.h>
#include "z2s_devices_database.h"
#include "priv_auth_data.h"

#ifdef USE_TELNET_CONSOLE

#include "z2s_telnet_server.h"

#endif  //USE_TELNET_CONSOLE

#include <supla/tools.h>
#include <Z2S_custom_actions_events.h>
//#include <supla/events.h>
#include <supla/element.h>
#include <supla/protocol/supla_srpc.h>
#include <supla/device/register_device.h>
#include <supla/device/channel_conflict_resolver.h>
#include <supla/device/subdevice_pairing_handler.h>
#include <supla/mutex.h>
#include <supla/auto_lock.h>
#include <SuplaDevice.h>

#include <supla/storage/config.h>
#include <supla/storage/storage.h>

#include <Z2S_StorageManager.h>
#include <Z2S_common.h>
#include <Z2S_configure.h>

#include "z2s_web_gui.h"

#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_suplan_remote.h>

#define Z2S_ACTIONS_MAX_NUMBER                                  0x100 //256
#define Z2S_PUSHOVER_MESSAGES_MAX_NUMBER                        0x100 //256

#define MAX_ZB_DEVICE_SUPLA_CHANNELS                            0x10 //16

#define ACTION_NAME_MAX_SIZE                                    33
#define ACTION_DESCRIPTION_MAX_SIZE                             128

#define PUSHOVER_MESSAGE_NAME_MAX_SIZE                          33
#define PUSHOVER_MESSAGE_TEXT_MAX_SIZE                          1024
#define PUSHOVER_MESSAGE_LEGACY_FILE_SIZE                       552

#define ALL_SUPLA_CHANNEL_TYPES                                 -1
#define ALL_ENDPOINTS                                           -1

#define ADD_Z2S_DEVICE_STATUS_OK                                0x00  //device added 100%
#define ADD_Z2S_DEVICE_STATUS_DUN                               0x01  //device unknown
#define ADD_Z2S_DEVICE_STATUS_DT_FULL                           0x02  //device table full = device not added
#define ADD_Z2S_DEVICE_STATUS_DT_FWA                            0x03  //device table full while adding = device added partialy
#define ADD_Z2S_DEVICE_STATUS_DAP                               0x04  //device already present

#define ZBD_BATTERY_PERCENTAGE_MSG                              0x01
#define ZBD_BATTERY_VOLTAGE_MSG                                 0x02
#define ZBD_BATTERY_LEVEL_MSG                                   0x03
#define ZBD_BATTERY_STATE_MSG                                   0x04
#define ZBD_LOW_BATTERY_MSG                                     0x05
#define ZBD_BATTERY_RESTORE_MSG                                 0x06

/*****************************************************************************/

typedef void (*_actionhandler_callback)(int event, int action);

/*****************************************************************************/

typedef struct z2s_channel_action_s {
  uint16_t action_id;
  bool is_enabled;
  uint8_t src_Supla_channel;
  uint8_t dst_Supla_channel;
  Supla::Event src_Supla_event;
  Supla::Action dst_Supla_action;
  char action_name[ACTION_NAME_MAX_SIZE];
  char action_description[ACTION_DESCRIPTION_MAX_SIZE];
  bool is_condition;
  uint16_t subaction_id;
  uint32_t reserved32;
  double min_value;
  double max_value;
} z2s_channel_action_t;

/*****************************************************************************/

typedef struct z2s_pushover_message_s {
  uint32_t pushover_message_flags;
  uint16_t pushover_message_subaction_id; 
  char pushover_message_name[PUSHOVER_MESSAGE_NAME_MAX_SIZE];
  char pushover_message_text[PUSHOVER_MESSAGE_TEXT_MAX_SIZE];
} z2s_pushover_message_t;

/*****************************************************************************/

typedef struct sonoff_smart_valve_cycle_data_s {
  uint8_t id;
  uint8_t cycle_number;
  uint8_t cycles_count;
  uint32_t cycle_data;
  uint32_t cycle_pause;
} ESP_ZB_PACKED_STRUCT sonoff_smart_valve_cycle_data_t;

/*****************************************************************************/

typedef struct sonoff_duo_irrigation_status_data_s {

  uint8_t data_type; //0x20 U8
  uint16_t data_size; //0x0F (start, standby), 0x15 (running, end)
  uint8_t schedule_status; //0x00 start, 0x01 end, 0x02 running, 0x03 standby
  uint8_t schedule_index;
  uint8_t schedule_type; //0x00 automatic, 0x01 manual
  uint8_t schedule_mode; //0x00 duration, 0x01 volume, 0x02 duration/interval
  uint32_t expected_start_time;
  uint32_t expected_end_time;
union {
  struct __attribute__((packed)) {
    uint8_t volume_unit;
    uint16_t expected_volume;
  };
  struct __attribute__((packed)) {
    uint32_t actual_end_time;
    uint8_t volume_unit_2;
    uint16_t expected_volume_2;
    uint16_t actual_volume;
  };
};
} __attribute__((packed)) sonoff_duo_irrigation_status_data_t;

/*****************************************************************************/

inline constexpr const char Z2S_CHANNELS_TABLE_ID_V2[] PROGMEM = 
  "channels_table_v2.z2s";
inline constexpr const char Z2S_CHANNELS_TABLE_BACKUP_ID_V2[] PROGMEM = 
  "channels_table_v2.bak";

inline constexpr const char Z2S_ZB_DEVICES_TABLE[] PROGMEM = "Z2S_zbd_table";
inline constexpr const char Z2S_ZB_DEVICES_TABLE_ID_V2[] PROGMEM = 
  "zb_devices_table_v2.z2s";
inline constexpr const char Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V2[] PROGMEM = 
  "zb_devices_table_v2.bak";

inline constexpr const char Z2S_ZB_DEVICES_TABLE_ID_V3[] PROGMEM = 
  "zb_devices_table_v3.z2s";
inline constexpr const char Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V3[] PROGMEM = 
  "zb_devices_table_v3.bak";

extern uint8_t z2s_actions_index_table[Z2S_ACTIONS_MAX_NUMBER / 8];  

inline constexpr const char Z2S_CHANNELS_ACTIONS_INDEX_TABLE_V2[] PROGMEM = 
  "actions_index_table.z2s";

inline constexpr const char Z2S_CHANNELS_ACTIONS_PREFIX_V2[] PROGMEM = 
  "action_%04d.z2s";

//8 bit-indexed table
extern uint8_t z2s_pushover_messages_index_table[
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER / 8];

inline constexpr const char Z2S_PUSHOVER_MESSAGES_INDEX_TABLE_V2[] PROGMEM = 
  "pushover_messages_index_table.z2s";
inline constexpr const char Z2S_PUSHOVER_MESSAGES_PREFIX_V2[] PROGMEM = 
  "pushover_message_%04d.z2s";

inline constexpr const char Z2S_FILES_STRUCTURE_VERSION[] PROGMEM = "Z2S_files_ver";

extern bool sendIASNotifications;

extern char GatewayMDNSLocalName[12];

extern Preferences Z2S_GatewayPreferences;

inline constexpr const char Z2S_ZIGBEE_PRIMARY_CHANNEL[] PROGMEM = 
  "Z2S_primary_ch";

inline constexpr const char Z2S_ENABLE_GUI_ON_START_V2[] PROGMEM = 
  "Z2S_gui_mode";
inline constexpr const char Z2S_GUI_BUILD_FLAGS_V2[] PROGMEM = 
  "Z2S_gui_flags";
inline constexpr const char Z2S_GUI_ON_START_DELAY_V2[] PROGMEM = 
  "Z2S_gui_delay2";
inline constexpr const char Z2S_FORCE_CONFIG_ON_START[] PROGMEM = 
  "Z2S_force_cfg";
inline constexpr const char Z2S_REBUILD_CHANNELS_ON_START[] PROGMEM = 
  "Z2S_rebuild";
inline constexpr const char Z2S_USE_NEW_AT_MODEL[] PROGMEM = 
  "Z2S_new_at";
inline constexpr const char Z2S_GATEWAY_MDNS_LOCAL_NAME[] PROGMEM = 
  "Z2S_mdns_name";
inline constexpr const char Z2S_AUTO_CONNECTION_RESET_TIMEOUT[] PROGMEM = 
  "Z2S_acrt";
inline constexpr const char Z2S_ENABLE_CLOUD_OTA[] PROGMEM =
  "z2s_cloud_ota";

// uint8, missing = on: 0 = don't keep the heating state / valve opening of
// Zigbee thermostats over a planned restart (telnet TRV-RESTORE OFF)
inline constexpr const char Z2S_TRV_RESTORE[] PROGMEM =
  "Z2S_trv_rest";

// Set by RESET-STATE-STORAGE: clear the saved channel states at next boot
inline constexpr const char Z2S_RESET_STATE_STORAGE[] PROGMEM =
  "Z2S_rst_state";

// S3 host only (uint8, missing = on): 0 = after a restart of the S3 alone,
// keep commands to a BOTR9V blocked until it reports its Sunday schedule or
// rejoins (telnet BOTR9V-BOOT-TIMER OFF)
inline constexpr const char Z2S_BOTR9V_BOOT_TIMER[] PROGMEM =
  "Z2S_botr9v_t";

// S3 host only (int8): 0 = C6 NCP connected (default), 1 = no Zigbee
// coprocessor - the gateway runs as a Supla device without Zigbee and never
// opens the NCP UART (GPIO19/20, the USB pins on many S3 boards).
// Read at boot, takes effect after a restart.
inline constexpr const char Z2S_ZIGBEE_NCP_MODE[] PROGMEM =
  "Z2S_ncp_mode";

#define Z2S_ZIGBEE_NCP_MODE_C6        0
#define Z2S_ZIGBEE_NCP_MODE_NONE      1

// S3 host only (int32): S3 GPIOs of the UART link to the C6 NCP. Missing =
// GPIO19 / GPIO20, the S3's USB pins (USB is then off while the link runs).
// The C6 side is fixed by its NCP build - the usual one uses its USB pins:
// S3 TX -> C6 D- (GPIO12), C6 D+ (GPIO13) -> S3 RX; a tx16_rx17 build uses
// GPIO16 (TX) / GPIO17 (RX). Read at boot, takes effect after a restart.
inline constexpr const char Z2S_NCP_PIN_TX[] PROGMEM =
  "Z2S_ncp_tx";
inline constexpr const char Z2S_NCP_PIN_RX[] PROGMEM =
  "Z2S_ncp_rx";

#define Z2S_DEFAULT_NCP_PIN_TX        19
#define Z2S_DEFAULT_NCP_PIN_RX        20

// C6 antenna (int8, GEMINI_C6_ANT_*), the XIAO C6 RF switch on GPIO3/14:
// standalone C6 - applied at boot and when saved; S3 host - sent to the C6
// NCP after every link-up and when saved. Missing = external (U.FL).
inline constexpr const char Z2S_C6_ANTENNA[] PROGMEM =
  "Z2S_c6_ant";

// S3 host only - the C6 NCP's status LED, sent to the C6 with the antenna
// (G_CMD_NCP_SET_BOARD): type as int8 (GEMINI_C6_LED_*, missing = RGB), C6
// GPIO as int32 (missing = 8), traffic flash as int8 (missing = 1 = on).
inline constexpr const char Z2S_C6_LED_TYPE[] PROGMEM =
  "Z2S_c6led_type";
inline constexpr const char Z2S_C6_LED_PIN[] PROGMEM =
  "Z2S_c6led_pin";
inline constexpr const char Z2S_C6_LED_TRAFFIC[] PROGMEM =
  "Z2S_c6led_trf";

// Status LED (read at boot): GPIO as int32, -1 = no LED, missing = board
// default; type as int8 (Z2S_STATUS_LED_TYPE_*), missing = RGB.
inline constexpr const char Z2S_STATUS_LED_PIN[] PROGMEM =
  "Z2S_led_pin";
inline constexpr const char Z2S_STATUS_LED_TYPE[] PROGMEM =
  "Z2S_led_type";

#define Z2S_STATUS_LED_TYPE_RGB         0  // addressable (WS2812), rgbLedWrite
#define Z2S_STATUS_LED_TYPE_PLAIN_HIGH  1  // plain LED, on = HIGH
#define Z2S_STATUS_LED_TYPE_PLAIN_LOW   2  // plain LED, on = LOW (XIAO S3)
#define Z2S_STATUS_LED_TYPE_NONE        3

#ifdef PIN_RGB_LED
  #define Z2S_DEFAULT_STATUS_LED_PIN    PIN_RGB_LED
#else
  #define Z2S_DEFAULT_STATUS_LED_PIN    (-1)
#endif

// true if the status LED may use this GPIO: a valid output that isn't
// reserved for flash/PSRAM (and not the NCP UART while it is in use)
bool Z2S_isStatusLedPinUsable(int32_t pin);

// true if the NCP link may use these GPIOs (S3 host): tx a valid output, rx a
// valid input, different, not flash/PSRAM/console/button/status LED pins
bool Z2S_isNcpLinkPinsUsable(int32_t tx_pin, int32_t rx_pin);

// true if a 1-Wire bus (local DS18B20) may use this GPIO: a valid output, not
// flash/PSRAM/console/USB/button/status LED/C6 link or antenna pins
bool Z2S_isOneWirePinUsable(int32_t pin);

// What happened to the saved channel states (Supla state storage) at boot.
// supla-device skips the restore silently when validation fails, so the
// gateway checks it itself and shows the result in the GUI and telnet.
enum class Z2S_StateRestoreStatus : uint8_t {
  UNKNOWN = 0,
  RESTORED,       // stored states match the channels - restored
  NOT_RESTORED,   // validation failed - all channels started from defaults
  RESET,          // cleared on request (RESET-STATE-STORAGE)
  CONFIG_MODE,    // config mode: channels not created, nothing checked
  CHECKSUM_ERROR, // stored data damaged - supla-device refuses to read it
  TOO_SMALL       // saved states don't fit in the EEPROM area - they are
                  // cut off on every save and never restored
};

extern Z2S_StateRestoreStatus Z2S_stateRestoreStatus;

// bytes the saved states need (header + section) and the EEPROM size;
// filled at boot, 0 if not known
extern uint32_t Z2S_stateStorageNeededBytes;
extern uint32_t Z2S_stateStorageAvailableBytes;

inline const char *Z2S_stateRestoreStatusText() {
  static char text[112];
  switch (Z2S_stateRestoreStatus) {
    case Z2S_StateRestoreStatus::RESTORED:
      snprintf(text, sizeof(text), "restored (%lu of %lu bytes used)",
               (unsigned long)Z2S_stateStorageNeededBytes,
               (unsigned long)Z2S_stateStorageAvailableBytes);
      return text;
    case Z2S_StateRestoreStatus::NOT_RESTORED:
      return "NOT restored (stored data did not match channels - defaults used)";
    case Z2S_StateRestoreStatus::RESET:
      return "reset on request - defaults used";
    case Z2S_StateRestoreStatus::CONFIG_MODE:
      return "not checked (config mode)";
    case Z2S_StateRestoreStatus::CHECKSUM_ERROR:
      return "NOT restored (checksum mismatch - stored data damaged, "
             "defaults used)";
    case Z2S_StateRestoreStatus::TOO_SMALL:
      snprintf(text, sizeof(text),
               "NOT restored (storage too small: needs %lu of %lu bytes)",
               (unsigned long)Z2S_stateStorageNeededBytes,
               (unsigned long)Z2S_stateStorageAvailableBytes);
      return text;
    default:
      return "unknown";
  }
}

/*****************************************************************************/

namespace Supla {
enum Conditions {
  ON_LESS,
  ON_LESS_EQ,
  ON_GREATER,
  ON_GREATER_EQ,
  ON_BETWEEN,
  ON_BETWEEN_EQ,
  ON_EQUAL,
  // same conditions on the channel's second value (useAlternativeValue):
  // humidity of T&H channels, RGB brightness of RGBW lights
  ON_LESS_ALT,
  ON_LESS_EQ_ALT,
  ON_GREATER_ALT,
  ON_GREATER_EQ_ALT,
  ON_BETWEEN_ALT,
  ON_BETWEEN_EQ_ALT,
  ON_EQUAL_ALT,
};

// ON_LESS_ALT -> ON_LESS etc.
inline constexpr bool isAltCondition(int condition) {
  return (condition >= ON_LESS_ALT) && (condition <= ON_EQUAL_ALT);
}

inline constexpr int baseCondition(int condition) {
  return isAltCondition(condition) ? (condition - ON_LESS_ALT) : condition;
}

static_assert((ON_LESS == 0) && (ON_LESS_ALT == ON_EQUAL + 1) &&
  (baseCondition(ON_BETWEEN_EQ_ALT) == ON_BETWEEN_EQ) &&
  (baseCondition(ON_EQUAL_ALT) == ON_EQUAL),
  "ON_xxx_ALT must follow ON_xxx in the same order");
};

enum ActionCompareResult {

  CR_NO_CHANGES,
  CR_SAVE_ONLY,
  CR_SAVE_ENABLE,
  CR_SAVE_DISABLE,
  CR_SAVE_REBUILD
};

/*****************************************************************************/

void ieee_addr_to_str(char *ieee_addr_str, esp_zb_ieee_addr_t ieee_addr);

/*****************************************************************************/

uint32_t Z2S_getChannelsTableSize();
uint8_t Z2S_findFirstFreeChannelsTableSlot(uint8_t start_slot = 0);
uint8_t Z2S_findFirstFreeLocalActionHandlerId(uint8_t start_slot = 0);
void Z2S_printChannelsTableSlots(bool toTelnet = false);
bool Z2S_loadChannelsTable();

bool Z2S_removeChannel(int16_t channel_number_slot);

/*****************************************************************************/

uint32_t Z2S_getZbDevicesTableSize();
bool Z2S_loadZbDevicesTable();
void Z2S_printZbDevicesTableSlots(bool toTelnet = false);
void Z2S_initZbDevices(uint32_t init_ms);

Z2S_Device *Z2S_addZbDeviceTableSlot(
  esp_zb_ieee_addr_t ieee_addr, uint16_t short_addr,
  const char *manufacturer_name, const char *model_name,
  uint8_t endpoints_count, uint32_t desc_id, uint8_t power_source, 
  bool join_init = false);

bool Z2S_removeZbDevice(uint8_t zb_device_slot);
bool Z2S_removeZbDeviceWithAllChannels(uint8_t zb_device_slot);
bool Z2S_removeAllZbDeviceWithAllChannels();


/*****************************************************************************/

Supla::Element* Z2S_findZ2SElement(
  uint16_t short_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id);

Z2S_Core* Z2S_findZ2SCore(
  esp_zb_ieee_addr_t ieee_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id);

Z2S_Core* Z2S_findZ2SCore(
  uint16_t short_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id);

Supla::Element *Z2S_findZ2SElementV2(
  uint16_t short_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id, uint32_t channel_flags = UINT32_MAX);

/*****************************************************************************/

void Z2S_setChannelData(
  Z2S_Core *z2s_core, zbg_device_params_t *device, uint8_t channel_index, 
  uint8_t Supla_channel, int32_t Supla_channel_type, int8_t sub_id, 
  const char *name = nullptr, uint32_t func = 0, 
  uint8_t secondary_channel = 0xFF);
  
/*****************************************************************************/

void Z2S_setLocalChannelData(
  Z2S_Core *z2s_core, uint8_t channel_index, uint8_t Supla_channel, 
  int8_t sub_id, const char *name = nullptr, uint32_t func = 0, 
  uint8_t secondary_channel = 0xFF, uint8_t local_channel_type = 0, 
  uint8_t local_channel_func = 0, uint8_t logic_operator = 0xFF, 
  bool save = true);
  
/*****************************************************************************/


bool Z2S_setChannelFlags(
  int16_t channel_number_slot, uint32_t flags_to_set, bool save_table = true);

bool Z2S_clearChannelFlags(
  int16_t channel_number_slot, uint32_t flags_to_clear, 
  bool save_table = true);

bool Z2S_checkChannelFlags(
  int16_t channel_number_slot, uint32_t flags_to_check);

/*****************************************************************************/

void Z2S_initSuplaChannels();

/*****************************************************************************/

uint32_t Z2S_iterateSuplaChannels(uint32_t last_iterate_ms);

/*****************************************************************************/

bool checkActionsIndexTablePosition(uint16_t index_position);
bool setActionsIndexTablePosition(uint16_t index_position);
bool clearActionsIndexTablePosition(uint16_t index_position);

bool Z2S_loadActionsIndexTable();
bool Z2S_saveActionsIndexTable();
uint16_t Z2S_getActionsNumber();
int16_t Z2S_getActionCounter(uint16_t action_position);
int16_t Z2S_getActionPosition(uint16_t action_counter);

int16_t Z2S_findFreeActionIndex();
int16_t Z2S_findNextActionPosition(uint16_t action_position = 0);
int16_t Z2S_findPrevActionPosition(
  uint16_t action_position = Z2S_ACTIONS_MAX_NUMBER);

bool Z2S_saveAction(
  uint16_t action_index, z2s_channel_action_t &action, 
  ActionCompareResult compare_result = CR_SAVE_ONLY);

ActionCompareResult Z2S_compareAction(
  z2s_channel_action_t &src_action, z2s_channel_action_t &dst_action);

bool Z2S_loadAction(uint16_t action_index, z2s_channel_action_t &action);

bool Z2S_removeAction(
  uint16_t action_index, z2s_channel_action_t &action, 
  bool delete_action = true);
void Z2S_removeChannelActions(uint8_t channel_id, bool all_channels = false);

bool Z2S_removeActions();

void Z2S_initSuplaActions();

/*****************************************************************************/

bool checkPushoverMessagesIndexTablePosition(uint16_t index_position);
bool setPushoverMessagesIndexTablePosition(uint16_t index_position);
bool clearPushoverMessagesIndexTablePosition(uint16_t index_position);

bool Z2S_loadPushoverMessageIndexTable();
bool Z2S_savePushoverMessagesIndexTable();
uint16_t Z2S_getPushoverMessagesNumber();
int16_t Z2S_getPushoverMessageCounter(uint16_t message_position);
int16_t Z2S_getPushoverMessagePosition(uint16_t message_counter);

int16_t Z2S_findFreePushoverMessageIndex();
int16_t Z2S_findNextPushoverMessagePosition(uint16_t message_position = 0);
int16_t Z2S_findPrevPushoverMessagePosition(
  uint16_t message_position = Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);

bool Z2S_savePushoverMessage(
  uint16_t message_index, z2s_pushover_message_t &message);
bool Z2S_loadPushoverMessage(
  uint16_t message_index, z2s_pushover_message_t &message);
bool Z2S_removePushoverMessage(uint16_t message_index);


void Z2S_initPushoverMessages();

/*****************************************************************************/

void Z2S_onTemperatureReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onHumidityReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onPressureReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onConcentrationReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onIlluminanceReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onFlowReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onOccupancyReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onOnOffReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onTimeReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onElectricalMeasurementReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onBinaryInputReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onMultistateInputReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute, bool reporting);

void Z2S_onAnalogInputReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute, bool reporting);

void Z2S_onMeteringReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onBasicReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onCurrentLevelReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onColorControlReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onThermostatReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onThermostatUIReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onWindowCoveringReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onBatteryReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onIASzoneStatusChangeNotification(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_ias_zone_status_change_notification_message_t *message, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onDoorLockReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onSonoffCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onFCXXCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onLumiCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

void Z2S_onIkeaCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute);

bool Z2S_onCustomCmdReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint16_t group_id, uint8_t buffer_size, 
  uint8_t *buffer);

void Z2S_onCmdCustomClusterReceive(
  uint8_t tsn, esp_zb_ieee_addr_t ieee_addr, uint16_t short_addr, 
  uint16_t endpoint, uint16_t cluster, uint8_t command_id, 
  uint16_t payload_size, uint8_t *payload);

void Z2S_onIASzoneStatusChangeNotification(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  int iaszone_status);

bool Z2S_onBTCBoundDevice(
  zbg_device_params_t *device, uint8_t count, uint8_t position);

void Z2S_onBoundDevice(zbg_device_params_t *device, bool last_cluster);

void Z2S_onDeviceUpdate(
  uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr, uint8_t status);
uint8_t Z2S_onDeviceAnnce(uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr);
void Z2S_onDeviceRejoin(uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr);
void Z2S_onDeviceLeave(
  uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr, uint8_t rejoin);

void Z2S_onUpdateDeviceLastRssi(uint16_t short_addr, int8_t rssi);

uint8_t Z2S_addZ2SDevice(
  zbg_device_params_t *device, int8_t sub_id = -1, const char *name = nullptr,
  uint32_t func = 0, const char *unit = nullptr);

void Z2S_buildSuplaChannels(
  zbg_device_params_t *joined_device, uint8_t endpoint_counter);

void updateTimeout(
  uint8_t channel_number_slot, uint8_t timeout, uint8_t selector = 0,
  uint32_t timings_secs = 0);

void setRemoteRelay(uint8_t Supla_channel, bool state);

// false = no such remote relay channel
bool getRemoteRelayState(uint8_t Supla_channel, bool *state);

void setRemoteThermometerFunction(
  uint8_t Supla_channel, uint32_t connected_thermometers_function);

void updateHvacFixedCalibrationTemperature(
  uint8_t channel_number_slot, int32_t hvac_fixed_calibration_temperature,
  bool set_trv_interface = true);

void updateDeviceTemperature(
  uint8_t channel_number_slot, int32_t temperature);

void updateSuplaBatteryLevel(
  uint16_t short_addr, uint8_t msg_id, uint32_t msg_value,
  bool restore = false);

Supla::LocalAction *getLocalActionPtr(uint8_t Supla_channel_number);

#if Z2S_SDK_HAS_SUPLAN
// Channel of another SUPLA device; nullptr for any other channel
Supla::Z2S_SupLanRemote *getSupLanRemotePtr(uint8_t Supla_channel_number);
#endif

Supla::ElementWithChannelActions *getElementWithChannelActionsPtr(
  uint8_t Supla_channel_number);

Supla::ActionHandler *getActionHandlerPtr(uint8_t Supla_channel_number);

uint32_t getSuplaChannelType(uint8_t Supla_channel_number);

Supla::ActionHandlerClient *getActionClientPtr(
  uint8_t src_channel_id, uint16_t Supla_action, uint8_t dst_channel_id, 
  uint16_t Supla_event, bool condition, bool expected_enabled,
  uint16_t action_index);

bool Z2S_add_action(
  const char *action_name, uint8_t src_channel_id, uint16_t Supla_action,
  uint8_t dst_channel_id, uint16_t Supla_event,bool condition,
  double threshold_1 = 0, double threshold_2 = 0, 
  uint16_t action_index = 0xFFFF);

bool hasTuyaCustomCluster(uint32_t model_id);

void log_i_telnet2(char *log_line, bool toTelnet = false);

void onTuyaCustomClusterReceive(
  void (*callback)(uint8_t command_id,uint16_t payload_size, 
  uint8_t *payload_data));

void handleGatewayEvent(int event);
void setGatewayEventHandler(_actionhandler_callback actionhandler_callback);
void disableGatewayActions();

void printSizeOfClasses();
void printTaskInfo(bool toTelnet = false);

// subdevice details of the next local sensor group not marked in sent_mask
// (bit = group id - LOCAL_GROUP_ID_FIRST); false when all were sent
bool Z2S_getNextLocalGroupSubdeviceDetails(
  uint16_t &sent_mask, TDS_SubdeviceDetails &details);

class ZbDevicesConfigurator : public Supla::Element {

public:
  void onRegistered(Supla::Protocol::SuplaSrpc *srpc) {
  
    this->srpc = srpc;
    // delay sending subdevice details to server by 1 s
    lastSendTime = millis();

    for (Z2S_Device *device : Z2S_Devices) {
        
      device->clearDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_SUBDEVICE_REGISTERED, false);
    }
    local_groups_sent_mask = 0;
  }

  bool iterateConnected() {
  
    bool dataSend = false;
    
    if (srpc == nullptr ||  millis() - lastSendTime < 12000) {
      return !dataSend;
    }
    lastSendTime = millis() - 11500;

    for (Z2S_Device *device : Z2S_Devices) {


      if (device->checkDeviceUserDataFlags(
            ZBD_USER_DATA_FLAG_SUBDEVICE_REGISTERED))
        continue;

      TDS_SubdeviceDetails subdeviceDetails = {};
    
      subdeviceDetails.SubDeviceId = device->getDeviceIndex() + 1;
    
      snprintf(
        subdeviceDetails.Name, SUPLA_DEVICE_NAME_MAXSIZE - 1, "%s (%s::%s)",
        device->getDeviceLocalName(), device->getManufacturerName(), 
        device->getModelName());

      strncpy(subdeviceDetails.SoftVer, "", SUPLA_SOFTVER_MAXSIZE);

      snprintf(
        subdeviceDetails.ProductCode, SUPLA_SUBDEVICE_PRODUCT_CODE_MAXSIZE, 
        "");

      char ieee_addr_str[24];
      ieee_addr_to_str(ieee_addr_str, device->getDeviceIeeeAddress());
        
      strncpy(
        subdeviceDetails.SerialNumber, ieee_addr_str, 
        SUPLA_SUBDEVICE_SERIAL_NUMBER_MAXSIZE);

      srpc->sendSubdeviceDetails(&subdeviceDetails);
        
      device->setDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_SUBDEVICE_REGISTERED, false);
          
      dataSend = true;
      break;
    }

    if (!dataSend) {

      TDS_SubdeviceDetails subdeviceDetails = {};

      if (Z2S_getNextLocalGroupSubdeviceDetails(
            local_groups_sent_mask, subdeviceDetails)) {
        
        srpc->sendSubdeviceDetails(&subdeviceDetails);
        dataSend = true;
      }
    }
  
    return !dataSend;
  }

private:

  Supla::Protocol::SuplaSrpc *srpc = nullptr;

  uint16_t local_groups_sent_mask = 0;

  uint32_t lastSendTime = 0;
};

class ZbConflictResolver : public Supla::Device::ChannelConflictResolver {

public:

  bool onChannelConflictReport(
    uint8_t *channelReport,uint8_t channelReportSize, 
    bool hasConflictInvalidType, bool hasConflictChannelMissingOnServer,
    bool hasConflictChannelMissingOnDevice);
};
  

class ZbPairingManager : public Supla::Device::SubdevicePairingHandler {

 public:

  bool startPairing(
    Supla::Protocol::SuplaSrpc *srpc, 
    TCalCfg_SubdevicePairingResult *result) override {
    
    if (result != nullptr) {
      
      result->MaximumDurationSec = 180; //pairingTimeoutSec;
      
      if (_state == 2) { //Zigbee.isNetworkOpen()

        log_i("Pairing already in progress");

        if (linkStartTimeMs != 0) {
          
          result->ElapsedTimeSec = (millis() - linkStartTimeMs) / 1000;
        }
        result->PairingResult = SUPLA_CALCFG_PAIRINGRESULT_ONGOING;
        return false;
      }

      if (_state != 1) {
        
        log_i("Pairing not started, device is not ready");
        
        result->PairingResult = 
          SUPLA_CALCFG_PAIRINGRESULT_NOT_STARTED_NOT_READY;
        return false;
      }

      result->PairingResult = SUPLA_CALCFG_PAIRINGRESULT_PROCEDURE_STARTED;
    }
 
    if (_state != 1) {

      log_i("Pairing not started, device is not ready");
      
      return false;
    }

    setState(2);
    linkStartTimeMs = millis();
    
    if (Zigbee.isNetworkOpen()) {
      
      Zigbee.openNetwork(0);
      Zigbee.openNetwork(180);
    } else
      Zigbee.openNetwork(180);
    
    this->_srpc = srpc;
    return true;
    }

  void notifySrpcAboutParingEnd(int pairingResult, const char *deviceName) {
    
    if (_srpc) {
      
      TCalCfg_SubdevicePairingResult result = {};
      if (linkStartTimeMs != 0) {
        result.ElapsedTimeSec = (millis() - linkStartTimeMs) / 1000;
      }
      int len = 0;
      if (deviceName &&
          pairingResult != SUPLA_CALCFG_PAIRINGRESULT_NO_NEW_DEVICE_FOUND) {
        len = strnlen(deviceName, sizeof(result.Name) - 1);
        strncpy(result.Name, deviceName, len);
        len++;  // NameSize should have a terminating null byte inclueded
      }

      result.MaximumDurationSec = pairingTimeoutSec;
      result.NameSize = len;
      result.PairingResult = pairingResult;

      log_i("updating Cloud pairing status - %u", pairingResult);

      _srpc->sendPendingCalCfgResult(-1, SUPLA_CALCFG_RESULT_TRUE,
          SUPLA_CALCFG_CMD_START_SUBDEVICE_PAIRING, sizeof(result), &result);
      if ((pairingResult != SUPLA_CALCFG_PAIRINGRESULT_PROCEDURE_STARTED) &&
          (pairingResult != SUPLA_CALCFG_PAIRINGRESULT_ONGOING)) {
        _srpc->clearPendingCalCfgResult(-1,
          SUPLA_CALCFG_CMD_START_SUBDEVICE_PAIRING);
        linkStartTimeMs = 0;
        _state = 1;
      }
    }
  }

  void setState(uint8_t state) {

    _state = state;
  }

  int getState() {

    return _state;
  }

  void setSrpc(Supla::Protocol::SuplaSrpc *srpc) {

    _srpc = srpc;
  }
  private:

  uint8_t _state = 1;
  Supla::Protocol::SuplaSrpc *_srpc = nullptr;

  uint32_t linkStartTimeMs = 0;
  uint32_t pairingTimeoutSec = 180;

};

#endif
