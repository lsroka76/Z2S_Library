#ifndef SRC_Z2S_COMMON_H_
#define SRC_Z2S_COMMON_H_
#include "Z2S_log.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Z2S_StorageManager.h"

/*****************************************************************************/

#if defined(CONFIG_IDF_TARGET_ESP32S3) && (defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM))
  #include "esp_heap_caps.h"
  #define Z2S_CLASS_PSRAM_NEW_DELETE()                                        \
    static void *operator new(size_t size) {                                  \
      void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);  \
      return p ? p : malloc(size);                                            \
    }                                                                         \
    static void *operator new[](size_t size) {                                \
      return operator new(size);                                              \
    }                                                                         \
    static void operator delete(void *p) noexcept {                           \
      free(p);                                                                \
    }                                                                         \
    static void operator delete[](void *p) noexcept {                         \
      free(p);                                                                \
    }                                                                         \
    static void operator delete(void *p, size_t) noexcept {                   \
      free(p);                                                                \
    }                                                                         \
    static void operator delete[](void *p, size_t) noexcept {                 \
      free(p);                                                                \
    }
#else
  #define Z2S_CLASS_PSRAM_NEW_DELETE()
#endif

/*****************************************************************************/

#define SUPLA_CHANNELTYPE_LOCALCHANNEL                          0x0000

/*****************************************************************************/

#define USER_DATA_FLAG_SED_TIMEOUT                        (1 << 0)  // 0x00001
#define USER_DATA_FLAG_MSG_DISABLED                       (1 << 1)  // 0x00002

#define USER_DATA_FLAG_CORRECTIONS_DISABLED               (1 << 2)  // 0x00004
#define USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE               (1 << 3)  // 0x00008
#define USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG                (1 << 4)  // 0x00010
#define USER_DATA_FLAG_DISABLE_NOTIFICATIONS              (1 << 5)  // 0x00020
#define USER_DATA_FLAG_SET_SORWNS_ON_START                (1 << 6)  // 0x00040
#define USER_DATA_FLAG_HAS_EXTENDED_DATA                  (1 << 7)  // 0x00080
#define USER_DATA_FLAG_TRV_FIXED_CORRECTION               (1 << 8)  // 0x00100
#define USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL        (1 << 9)  // 0x00200
#define USER_DATA_FLAG_TRV_COOPERATIVE_CHILDLOCK          (1 << 10) // 0x00400
#define USER_DATA_FLAG_ENABLE_RESEND_TEMPERATURE          (1 << 11) // 0x00800
#define USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS           (1 << 12) // 0x01000
#define USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0         (1 << 13) // 0x02000
#define USER_DATA_FLAG_SKIP_SUBDEVICE_REGISTRATION        (1 << 14) // 0x04000
#define USER_DATA_FLAG_EXTENDED_DATA_COUNTER              (1 << 15) // 0x08000
#define USER_DATA_FLAG_IGNORE_CHANNEL_BATTERY_LEVEL       (1 << 16) // 0x10000
#define USER_DATA_FLAG_EM_SW_REVERSE_ENERGY               (1 << 17) // 0x20000
#define USER_DATA_FLAG_CGPM_CONTROLLER_DISABLED           (1 << 18) // 0x40000
#define CGPM_MANUAL_TAG                                   0x4D4C

/*****************************************************************************/

#define ZBD_USER_DATA_FLAG_VERSION_2_0                          (1 << 0)
#define ZBD_USER_DATA_FLAG_BINDING_REQUIRED                     (1 << 1)
#define ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED                 (1 << 2)
#define ZBD_USER_DATA_FLAG_RESERVED_3                           (1 << 3)
#define ZBD_USER_DATA_FLAG_RESERVED_4                           (1 << 4)
#define ZBD_USER_DATA_FLAG_SUBDEVICE_REGISTERED                 (1 << 5)
#define ZBD_USER_DATA_FLAG_DISABLE_BATTERY_MSG                  (1 << 6)
#define ZBD_USER_DATA_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG       (1 << 7)
#define ZBD_USER_DATA_FLAG_DISABLE_BATTERY_VOLTAGE_MSG          (1 << 8)

#define ZBD_USER_DATA_FLAG_TUYA_USE_SEND_DATA                   (1 << 13)
#define ZBD_USER_DATA_FLAG_TUYA_FORCE_TIME_SYNC                 (1 << 14)
#define ZBD_USER_DATA_FLAG_TUYA_MCU_VERSION_REQUEST             (1 << 15)
#define ZBD_USER_DATA_FLAG_TUYA_QUERY_AFTER_REJOIN              (1 << 16)
#define ZBD_USER_DATA_FLAG_IAS_ZONE_STATUS_QUERY_AFTER_REJOIN   (1 << 17)
#define ZBD_USER_DATA_FLAG_ON_OFF_STATE_QUERY_AFTER_REJOIN      (1 << 18)
#define ZBD_USER_DATA_FLAG_REBIND_AFTER_REJOIN                  (1 << 19)
#define ZBD_USER_DATA_FLAG_CONFIGURE_AFTER_REJOIN               (1 << 20)

/*****************************************************************************/

#define LOCAL_CHANNEL_TYPE_ACTION_HANDLER                       0x01
#define LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY                        0x02
#define LOCAL_CHANNEL_TYPE_VIRTUAL_BINARY                       0x03
#define LOCAL_CHANNEL_TYPE_VIRTUAL_GPM                          0x04
#define LOCAL_CHANNEL_TYPE_HTTP_BINARY                          0x05

#define LOCAL_CHANNEL_TYPE_REMOTE_RELAY                         0x10
#define LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER                   0x11
// channel of another SUPLA device, by its Cloud ID (Z2S_suplan_remote.h)
#define LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE                        0x12

#define LOCAL_CHANNEL_TYPE_VIRTUAL_BUTTON                       0x20

#define LOCAL_CHANNEL_TYPE_VIRTUAL_HVAC                         0x30

#define LOCAL_CHANNEL_TYPE_SWITCHBOT                            0x40

#define LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER            0x50
#define LOCAL_CHANNEL_TYPE_CALC_THERMOMETER                     0x51
#define LOCAL_CHANNEL_TYPE_CALC_GPM                             0x52

#define LOCAL_CHANNEL_TYPE_GPIO_RELAY                           0x60
#define LOCAL_CHANNEL_TYPE_GPIO_HVAC                            0x61
#define LOCAL_CHANNEL_TYPE_GPIO_DS18B20                         0x65
#define LOCAL_CHANNEL_TYPE_GPIO_SHT3X                           0x66
#define LOCAL_CHANNEL_TYPE_GPIO_BH1750                          0x67
#define LOCAL_CHANNEL_TYPE_GPIO_SHT4X                           0x68
#define LOCAL_CHANNEL_TYPE_GPIO_BINARY                          0x69
#define LOCAL_CHANNEL_TYPE_GPIO_HCSR04                          0x6A
#define LOCAL_CHANNEL_TYPE_GPIO_ADC                             0x6B
#define LOCAL_CHANNEL_TYPE_GPIO_PWM                             0x6C
#define LOCAL_CHANNEL_TYPE_GPIO_MAX44009                        0x6D

// multi-channel I2C sensors: one Supla subdevice (local group) per sensor,
// sub_id 0 = reading channel (T/H or thermometer), sub_id 1.. = GPM channels
#define LOCAL_CHANNEL_TYPE_I2C_BME280                           0x70
#define LOCAL_CHANNEL_TYPE_I2C_BMP280                           0x71
#define LOCAL_CHANNEL_TYPE_I2C_BME680                           0x72
#define LOCAL_CHANNEL_TYPE_I2C_SCD4X                            0x73
#define LOCAL_CHANNEL_TYPE_I2C_GROUP_GPM                        0x74
// AHT10/AHT20/AHT21/AHT25 alone: one T/H channel, no local group
#define LOCAL_CHANNEL_TYPE_I2C_AHTX0                            0x75
// AHT20 + BMP280 board: T/H (AHT20) + pressure GPM (BMP280), a local group
#define LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280                     0x76

#define LOCAL_GROUP_ID_FIRST                                    0xF0
#define LOCAL_GROUP_ID_LAST                                     0xFF
#define LOCAL_GROUP_IDS_NUMBER                                  16

#define LOCAL_I2C_GROUP_SID_MAIN                                0x00
#define LOCAL_I2C_GROUP_SID_PRESSURE                            0x01
#define LOCAL_I2C_GROUP_SID_CO2                                 0x01
#define LOCAL_I2C_GROUP_SID_GAS                                 0x02


#define LOCAL_CHANNEL_TYPE_GATEWAY_EVENTS                       0x80

#define REMOTE_ADDRESS_TYPE_LOCAL                               0x00
#define REMOTE_ADDRESS_TYPE_IP4                                 0x01
#define REMOTE_ADDRESS_TYPE_MDNS                                0x02

/*****************************************************************************/

#define REMOTE_ADDRESS_TYPE_LOCAL                               0x00
#define REMOTE_ADDRESS_TYPE_IP4                                 0x01
#define REMOTE_ADDRESS_TYPE_MDNS                                0x02

#define RTH_VALUE_TYPE_NONE                                     0x00
#define RTH_VALUE_TYPE_TEMPERATURE                              0x01
#define RTH_VALUE_TYPE_HUMIDITY                                 0x02
#define RTH_VALUE_TYPE_PRESSURE                                 0x03

/*****************************************************************************/

inline const char *no_extended_data_counter_key = 
  "no edc key";

inline const char *invalid_extended_data_counter_key = 
  "invalid edc key";

/*****************************************************************************/

extern portMUX_TYPE Z2S_globalMutex;


/*****************************************************************************/

size_t mbstrnlen(const char *mb_str, size_t max_bytes);

/*****************************************************************************/

// Gateway local mDNS name. The limit is in BYTES, not characters: other
// gateways keep this name in their remote relays and remote thermometers
// (temperature forwarding), so it must stay at 11 bytes. Polish letters take
// 2 bytes each in UTF-8.
#define Z2S_MDNS_NAME_MAX_BYTES 11

typedef enum z2s_mdns_name_result_e : uint8_t {
  Z2S_MDNS_NAME_OK        = 0, // taken as typed
  Z2S_MDNS_NAME_TRIMMED   = 1, // spaces / trailing dots / ".local" removed
  Z2S_MDNS_NAME_SHORTENED = 2, // cut to Z2S_MDNS_NAME_MAX_BYTES (never
                               // inside a multi-byte character)
  Z2S_MDNS_NAME_INVALID   = 3  // empty, forbidden character or bad UTF-8
} z2s_mdns_name_result_t;

// Cleans a user-typed mDNS name into out (out_size >= 12 for the full
// limit). On Z2S_MDNS_NAME_INVALID out is empty.
z2s_mdns_name_result_t Z2S_normalizeMDNSName(
  const char *in, char *out, size_t out_size);

/*****************************************************************************/

namespace Supla {
namespace Control {
class Z2S_RemoteRelay;
class SwitchBotRelay;
class Z2S_TRVInterface;
class HvacBaseEE;
}
}


/*****************************************************************************/

#if defined(CONFIG_IDF_TARGET_ESP32S3)
  #include "GeminiProtocol.h"
#endif

static inline uint32_t z2s_millis() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  return GeminiBridge::getC6Millis();
#else
  return millis();
#endif
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
struct __attribute__((packed)) Z2S_RtcDeviceState {
  uint32_t c6_last_seen_ms;    // 0 = unseen since C6 boot
  uint16_t short_addr;         
  int8_t   rssi;
  uint8_t  battery_percentage; // 0xFF = unknown
};

struct Z2S_RtcDeviceTable {
  uint32_t           magic;
  uint32_t           c6_boot_id;
  Z2S_RtcDeviceState slots[Z2S_DEVICES_MAX_NUMBER];
};

extern Z2S_RtcDeviceTable z2s_rtc_dev_table;
#endif

void Z2S_rgbLedOverride(uint8_t r, uint8_t g, uint8_t b);
void Z2S_rgbLedRelease();

bool Z2S_syncRtcDeviceTable(uint32_t c6_boot_id);
void Z2S_clearRtcDeviceSlot(int16_t device_index);

/*****************************************************************************/

class Z2S_DevicesLock {
 public:
  explicit Z2S_DevicesLock(TickType_t timeout_ticks = portMAX_DELAY)
    : _locked(lock(timeout_ticks)) {}

  ~Z2S_DevicesLock() {
    if (_locked) {
      unlock();
    }
  }

  Z2S_DevicesLock(const Z2S_DevicesLock &) = delete;
  Z2S_DevicesLock &operator=(const Z2S_DevicesLock &) = delete;

  bool isLocked() const { return _locked; }

  static bool lock(TickType_t timeout_ticks = portMAX_DELAY);
  static void unlock();

 private:
  static SemaphoreHandle_t getMutex();

  static StaticSemaphore_t _mutex_buf;
  static SemaphoreHandle_t _mutex;

  bool _locked;
};

/*****************************************************************************/

class Z2S_Device;

inline std::vector<Z2S_Device *> Z2S_Devices;

/*****************************************************************************/

class Z2S_Device {

  public:

    Z2S_CLASS_PSRAM_NEW_DELETE()

    Z2S_Device() {

      Z2S_Devices.push_back(this);
    }

    ~Z2S_Device() {

      auto device_it = std::find(Z2S_Devices.begin(), Z2S_Devices.end(), this);
      
      if (device_it != Z2S_Devices.end())
        Z2S_Devices.erase(device_it);
    }

    int16_t getDeviceIndex() const {

      return _device_index;
    }

    void setDeviceIndex(int16_t index) {
    
      _device_index = index;
    }

    void setZ2SDevice(
      int16_t device_index, z2s_zb_device_params_t *z2s_device) {

      _device_index = device_index;
      memcpy(&_z2s_device, z2s_device, sizeof(z2s_zb_device_params_t));

#if defined(USE_GEMINI_PROTOCOL_HOST)
      if (_device_index >= 0 && _device_index < Z2S_DEVICES_MAX_NUMBER &&
          z2s_rtc_dev_table.magic == 0x5A325352UL &&
          z2s_rtc_dev_table.c6_boot_id != 0) {

        const auto &slot = z2s_rtc_dev_table.slots[_device_index];
        if (slot.short_addr == _z2s_device.short_addr && slot.c6_last_seen_ms > 0) {
          
          _z2s_device.last_seen_ms       = slot.c6_last_seen_ms;
          _z2s_device.rssi               = slot.rssi;
          _z2s_device.battery_percentage = slot.battery_percentage;
          return;
        }
      }
#endif
      _z2s_device.last_seen_ms       = 0;
      _z2s_device.rssi               = 0;
      _z2s_device.battery_percentage = 0xFF;
    }

    bool saveDeviceData() {

      if (_device_index >= 0)
        return devicesStorage.save(_device_index, _z2s_device);
      else
        return false;
    }

    bool updateDeviceUidIdx(
      const char *manufacturer_name = nullptr, 
      const char *model_name = nullptr);

    void syncDeviceDescFlags(uint32_t devices_desc_slot);
    void syncDeviceDescFlags();

    const char* getManufacturerName();
    bool hasManufacturerName(const char *manufacturer_name);
    const char* getModelName();
    bool isModelName(const char *zb_device_name);

    static Z2S_Device *getZ2SDeviceByDeviceIndex(int16_t device_index);
    static Z2S_Device *getZ2SDeviceByIeeeAddress(esp_zb_ieee_addr_t ieee_addr);
    static Z2S_Device *getZ2SDeviceByShortAddress(uint16_t short_addr);
    static bool hasZbDevice(uint32_t desc_id);

    bool checkDeviceUserDataFlags(uint32_t flags_to_check) const {

      return ((_z2s_device.user_data_flags & flags_to_check) == flags_to_check);
    }

    bool setDeviceUserDataFlags(uint32_t flags_to_set, bool save = true) {

      _z2s_device.user_data_flags |= flags_to_set;
        
      if (save)
        return saveDeviceData();
      else
        return true;
    }

    bool clearDeviceUserDataFlags(uint32_t flags_to_clear, bool save = true) {

      _z2s_device.user_data_flags &= ~flags_to_clear;
      
      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getRecordId() const {

      return _z2s_device.record_id;
    }

    bool setRecordId(uint32_t record_id, bool save = true) {

      _z2s_device.record_id = record_id;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getDeviceUid() const {

      return _z2s_device.device_uid;
    }

    bool setDeviceUid(uint32_t device_uid, bool save = true) {

      _z2s_device.device_uid = device_uid;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getDevicesListIdx() const {

      return _z2s_device.devices_list_idx;
    }

    bool setDevicesListIdx(uint32_t idx, bool save = true) {

      _z2s_device.devices_list_idx = idx;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getDeviceDescId() const {

      return _z2s_device.desc_id;
    }

    bool setDeviceDescId(uint32_t desc_id, bool save = true) {

      _z2s_device.desc_id = desc_id;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getDeviceGuiId() const {

      return _z2s_device.device_gui_id;
    }

    bool setDeviceGuiId(uint32_t gui_id, bool save = true) {

      _z2s_device.device_gui_id = gui_id;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    char *getDeviceLocalName() {

      return _z2s_device.device_local_name;
    }

    bool setDeviceLocalName(const char *name, bool save = true) {

      size_t device_local_name_size_w = mbstrnlen(
        name, DEVICE_LOCAL_NAME_MAX_SIZE - 1);

      strncpy(_z2s_device.device_local_name, name, device_local_name_size_w);

      _z2s_device.device_local_name[device_local_name_size_w] = '\0';

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t *getDeviceIeeeAddress() {

      return _z2s_device.ieee_addr;
    }

    bool setDeviceIeeeAddress(esp_zb_ieee_addr_t addr, bool save = true) {

      memcpy(_z2s_device.ieee_addr, addr, sizeof(esp_zb_ieee_addr_t));

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint16_t getDeviceShortAddress() const {

      return _z2s_device.short_addr;
    }

    bool setDeviceShortAddress(uint16_t short_addr, bool save = true) {

      if (_z2s_device.short_addr != short_addr) {
        
        _z2s_device.short_addr = short_addr;
#if defined(USE_GEMINI_PROTOCOL_HOST)
        if (_device_index >= 0 && _device_index < Z2S_DEVICES_MAX_NUMBER) {
          z2s_rtc_dev_table.slots[_device_index].short_addr = short_addr;
        }
#endif
      }

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getEndpointsCount() const {

      return _z2s_device.endpoints_count;
    }

    bool setEndpointsCount(uint8_t count, bool save = true) {

      _z2s_device.endpoints_count = count;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getPowerSource() const {

      return _z2s_device.power_source;
    }

    bool setPowerSource(uint8_t power_source, bool save = true) {

      _z2s_device.power_source = power_source;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    int8_t getRssi() const {

      return _z2s_device.rssi;
    }

    bool setRssi(int8_t rssi, bool save = true) {

      _z2s_device.rssi = rssi;

#if defined(USE_GEMINI_PROTOCOL_HOST)
      if (_device_index >= 0 && _device_index < Z2S_DEVICES_MAX_NUMBER) {
        
        auto &slot      = z2s_rtc_dev_table.slots[_device_index];
        slot.rssi       = rssi;
        slot.short_addr = _z2s_device.short_addr;
      }
#endif

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getBatteryPercentage() const {

      return _z2s_device.battery_percentage;
    }

    bool setBatteryPercentage(uint8_t percentage, bool save = true) {

      _z2s_device.battery_percentage = percentage;

    #if defined(USE_GEMINI_PROTOCOL_HOST)
      if (_device_index >= 0 && _device_index < Z2S_DEVICES_MAX_NUMBER) {
        auto &slot              = z2s_rtc_dev_table.slots[_device_index];
        slot.battery_percentage = percentage;
        slot.short_addr         = _z2s_device.short_addr;
      }
    #endif

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getBatteryVoltageMin() const {

      return _z2s_device.battery_voltage_min;
    }

    bool setBatteryVoltageMin(uint8_t min_v, bool save = true) {

      _z2s_device.battery_voltage_min = min_v;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getBatteryVoltageMax() const {

      return _z2s_device.battery_voltage_max;
    }

    bool setBatteryVoltageMax(uint8_t max_v, bool save = true) {

      _z2s_device.battery_voltage_max = max_v;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getLastSeenMs() const {

      return _z2s_device.last_seen_ms;
    }

    bool setLastSeenMs(uint32_t ms, bool save = true) {

      _z2s_device.last_seen_ms = ms;

#if defined(USE_GEMINI_PROTOCOL_HOST)
      if (_device_index >= 0 && _device_index < Z2S_DEVICES_MAX_NUMBER) {
        auto &slot           = z2s_rtc_dev_table.slots[_device_index];
        slot.c6_last_seen_ms = ms;
        slot.short_addr      = _z2s_device.short_addr;
      }
#endif

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getKeepAliveMs() const {

      return _z2s_device.keep_alive_ms;
    }

    bool setKeepAliveMs(uint32_t ms, bool save = true) {

      _z2s_device.keep_alive_ms = ms;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getTimeoutMs() const {

      return _z2s_device.timeout_ms;
    }

    bool setTimeoutMs(uint32_t ms, bool save = true) {

      _z2s_device.timeout_ms = ms;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getUserDataFlags() const {

      return _z2s_device.user_data_flags;
    }

    bool setUserDataFlags(uint32_t flags, bool save = true) {

      _z2s_device.user_data_flags = flags;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getUserData1() const {

      return _z2s_device.user_data_1;
    }

    bool setUserData1(uint32_t data, bool save = true) {

      _z2s_device.user_data_1 = data;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getUserData2() const {

      return _z2s_device.user_data_2;
    }

    bool setUserData2(uint32_t data, bool save = true) {

      _z2s_device.user_data_2 = data;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint64_t getUserData3() const {

      return _z2s_device.user_data_3;
    }

    bool setUserData3(uint64_t data, bool save = true) {

      _z2s_device.user_data_3 = data;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint64_t getUserData4() const {

      return _z2s_device.user_data_4;
    }

    bool setUserData4(uint64_t data, bool save = true) {

      _z2s_device.user_data_4 = data;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getSmartValveDataValue() const {

      return _z2s_device.smart_valve_data.value;
    }

    bool setSmartValveDataValue(uint32_t value, bool save = true) {

      _z2s_device.smart_valve_data.value = value;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getSmartValveDataProgram() const {

      return _z2s_device.smart_valve_data.program;
    }

    bool setSmartValveDataProgram(uint32_t program, bool save = true) {

      _z2s_device.smart_valve_data.program = program;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getSmartValveDataPauseTime() const {

      return _z2s_device.smart_valve_data.pause_time;
    }

    bool setSmartValveDataPauseTime(uint32_t time, bool save = true) {

      _z2s_device.smart_valve_data.pause_time = time;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint32_t getSmartValveDataCycles() const {

      return _z2s_device.smart_valve_data.cycles;
    }

    bool setSmartValveDataCycles(uint32_t cycles, bool save = true) {

      _z2s_device.smart_valve_data.cycles = cycles;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint16_t getSmartDualValveDataTotalDuration() const {

      return _z2s_device.smart_dual_valve_data.total_duration;
    }

    bool setSmartDualValveDataTotalDuration(
      uint16_t duration, bool save = true) {

      _z2s_device.smart_dual_valve_data.total_duration = duration;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint16_t getSmartDualValveDataIrrigationDuration() const {

      return _z2s_device.smart_dual_valve_data.irrigation_duration;
    }

    bool setSmartDualValveDataIrrigationDuration(
      uint16_t duration, bool save = true) {

      _z2s_device.smart_dual_valve_data.irrigation_duration = duration;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint16_t getSmartDualValveDataPauseDuration() const {

      return _z2s_device.smart_dual_valve_data.pause_duration;
    }

    bool setSmartDualValveDataPauseDuration(
      uint16_t duration, bool save = true) {

      _z2s_device.smart_dual_valve_data.pause_duration = duration;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint16_t getSmartDualValveDataIrrigationVolume() const {

      return _z2s_device.smart_dual_valve_data.irrgation_volume;
    }

    bool setSmartDualValveDataIrrigationVolume(
      uint16_t volume, bool save = true) {

      _z2s_device.smart_dual_valve_data.irrgation_volume = volume;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint16_t getSmartDualValveDataFailSafeDuration() const {

      return _z2s_device.smart_dual_valve_data.fail_safe_duration;
    }

    bool setSmartDualValveDataFailSafeDuration(
      uint16_t duration, bool save = true) {

      _z2s_device.smart_dual_valve_data.fail_safe_duration = duration;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getSmartDualValveDataChannelId() const {

      return _z2s_device.smart_dual_valve_data.channel_id;
    }

    bool setSmartDualValveDataChannelId(uint8_t channel_id, bool save = true) {

      _z2s_device.smart_dual_valve_data.channel_id = channel_id;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getSmartDualValveDataProgramId() const {

      return _z2s_device.smart_dual_valve_data.program_id;
    }

    bool setSmartDualValveDataProgramId(uint8_t program_id, bool save = true) {

      _z2s_device.smart_dual_valve_data.program_id = program_id;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

    uint8_t getSmartDualValveDataUnitId() const {

      return _z2s_device.smart_dual_valve_data.unit_id;
    }

    bool setSmartDualValveDataUnitId(uint8_t unit_id, bool save = true) {

      _z2s_device.smart_dual_valve_data.unit_id = unit_id;

      if (save)
        return saveDeviceData();
      else
        return true;
    }

     uint32_t getSmartRemoteDataLastNonOnActionMs() const {

      return _z2s_device.smart_remote_data.last_non_on_action_ms;
    }

    void setSmartRemoteDataLastNonOnActionMs(uint32_t last_non_on_action_ms) {

      _z2s_device.smart_remote_data.last_non_on_action_ms = 
        last_non_on_action_ms;
    }

    bool isAdvancedDevice();
    bool hasTuyaCustomCluster();
    bool isIrRemote();

  protected:

  z2s_zb_device_params_t _z2s_device {};
  int16_t _device_index = -1;

};


/*****************************************************************************/
/*****************************************************************************/

class Z2S_Core;

inline std::vector<Z2S_Core*> Z2S_Cores;

#define Z2S_CORE_RUNTIME_FLAG_VALUE_RESTORED    0x01

/*****************************************************************************/

class Z2S_Core {

public:

  Z2S_CLASS_PSRAM_NEW_DELETE()

  Z2S_Core(Supla::Element* z2s_element) {

    Z2S_Cores.push_back(this);
    _z2s_element = z2s_element;
  };

  ~Z2S_Core() {

    auto core_it = std::find(Z2S_Cores.begin(), Z2S_Cores.end(), this);
      
      if (core_it != Z2S_Cores.end())
        Z2S_Cores.erase(core_it);
  };

  void listCores() {

    auto core_it = Z2S_Cores.begin();
    while (core_it != Z2S_Cores.end()) {

      log_i(
        "Core ptr 0x%08X, Element ptr 0x%08X, name %s, \n\r"
        "short address 0x%04X, channel #%u, sub id %d\n\r", 
        (*core_it), (*core_it)->_z2s_element,  
        (*core_it)->_z2s_channel.Supla_channel_name, 
        (*core_it)->getChannelShortAddress(), 
        (*core_it)->_z2s_element->getChannelNumber(), 
        (*core_it)->getChannelSubId());
      core_it++;
    }
  }

  Z2S_Core* getZ2SCorePtr() {
    
    return this; 
  }

  Supla::Element* getZ2SElementPtr() {

    return _z2s_element;
  }

/*****************************************************************************/
// Runtime-only flags (_runtime_flags). They sit in padding of Z2S_Core and
// are never written to the element record (user_data_flags is persisted).

  bool isValueRestored() const {

    return (_runtime_flags & Z2S_CORE_RUNTIME_FLAG_VALUE_RESTORED) != 0;
  }

  // Marks the value as restored from the planned-restart snapshot and
  // shortens the SupLAN lease to remaining_s (SDK >= 26.12).
  void setValueRestored(uint32_t remaining_s);

  // First real value after a restore: clears the flag and puts the SupLAN
  // lease back. Cheap no-op when the value was not restored.
  void clearValueRestored() {

    if (_runtime_flags & Z2S_CORE_RUNTIME_FLAG_VALUE_RESTORED)
      clearValueRestoredSlow();
  }

private:
  void clearValueRestoredSlow();
public:

  void setZ2SChannel(
    int16_t channel_index, z2s_device_params_t *z2s_channel) {

    _channel_index = channel_index;
    memcpy(&_z2s_channel, z2s_channel, sizeof(z2s_device_params_t));

    setZbDeviceId(_z2s_channel.Zb_device_id);
    
    setZ2SChannelUID(
      _z2s_channel.short_addr, _z2s_channel.endpoint, 
      _z2s_channel.sub_id);
  }

  z2s_device_params_t *getZ2SChannel() {

    return &_z2s_channel;
  };

  uint8_t getZbDeviceId() {
    
    return _z2s_channel.Zb_device_id;
  }

  bool setZbDeviceId(uint8_t Zb_device_id) { 
    
    _z2s_channel.Zb_device_id = Zb_device_id;
    if (Zb_device_id < Z2S_DEVICES_MAX_NUMBER)
      _z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(Zb_device_id);
    return true;
  }

  void setZ2SChannelUID(
    uint16_t short_addr, uint8_t endpoint, int8_t sub_id) {
  
    _short_addr = short_addr;
    _endpoint = endpoint;
    _sub_id = sub_id;
  
    log_i("_z2s_channel_uid 0x%08X", _z2s_channel_uid);
  }

  uint32_t getZ2SChannelUID() {

    return _z2s_channel_uid;
  }

  bool setChannelShortAddress(uint16_t short_addr)  {

    _short_addr = short_addr;
    
    _z2s_channel.short_addr = short_addr;
    return true;
  };
  
  bool updateShortAddress(uint16_t short_addr)  {

    return setChannelShortAddress(short_addr);
  };

  uint8_t *getChannelIeeeAddress() {


    return _z2s_channel.ieee_addr;
  }

  bool setChannelIeeeAddress(uint8_t *ieee_addr) {

        memcpy(_z2s_channel.ieee_addr, ieee_addr, sizeof(esp_zb_ieee_addr_t)); 
    return true;
  }

/*****************************************************************************/

  void test_func() { 
  
    log_i("sent from core!"); 
  };
  
/*****************************************************************************/

  uint32_t getChannelUserData1() {

    return _z2s_channel.user_data_1;
    
  }

  uint32_t getChannelUserData2() {

    return _z2s_channel.user_data_2;
    
  }

  uint32_t getChannelUserData3() {

    return _z2s_channel.user_data_3;
    
  }

  uint32_t getChannelUserData4() {

    return _z2s_channel.user_data_4;
    
  }

  void setChannelUserData1(uint32_t user_data_1) {

    _z2s_channel.user_data_1 = user_data_1;
    saveChannelData();
  }

  void setChannelUserData2(uint32_t user_data_2, bool save = true) {

    _z2s_channel.user_data_2 = user_data_2;
    if (save)
      saveChannelData();
  }

  void setChannelUserData3(uint32_t user_data_3) {

    _z2s_channel.user_data_3 = user_data_3;
    saveChannelData();
  }

  void setChannelUserData4(uint32_t user_data_4) {

    _z2s_channel.user_data_4 = user_data_4;
    saveChannelData();
  }

  uint32_t getChannelUserDataFlags() {

    return _z2s_channel.user_data_flags;
    
  }

  bool checkChannelUserDataFlags(uint32_t flags_to_check) {

    return ((_z2s_channel.user_data_flags & flags_to_check) == flags_to_check);
    
  }

  bool setChannelUserDataFlags(uint32_t flags_to_set, bool save = true) {

    _z2s_channel.user_data_flags |= flags_to_set;
      
    if (save)
      return saveChannelData();
    else
      return true;
  }

  bool clearChannelUserDataFlags(uint32_t flags_to_clear, bool save = true) {

    _z2s_channel.user_data_flags &= ~flags_to_clear;
    
    if (save)
      return saveChannelData();
    else
      return true;
  }

/*****************************************************************************/

  double getChannelInitialGPMValue() {

    return _z2s_channel.initial_gpm_value;
    
  }

  void setChannelInitialGPMValue(double initial_gpm_value) {

    _z2s_channel.initial_gpm_value = initial_gpm_value;
  }

  /*****************************************************************************/

  bool isActionTriggerV2() {
    
    return checkChannelUserDataFlags(
      USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0);
  }

/*****************************************************************************/

  bool isRemoteRelay() {

    return (_z2s_channel.local_channel_type == 
      LOCAL_CHANNEL_TYPE_REMOTE_RELAY);
  }

/*****************************************************************************/

  bool isRemoteThermometer() {

    return (_z2s_channel.local_channel_type == 
      LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER);
  }

/*****************************************************************************/

  bool isLocalDS18B20() {

    return (_z2s_channel.local_channel_type ==
      LOCAL_CHANNEL_TYPE_GPIO_DS18B20);
  }

/*****************************************************************************/

  bool isSwitchBot() {

    return (_z2s_channel.local_channel_type == 
      LOCAL_CHANNEL_TYPE_SWITCHBOT);
  }

  /*****************************************************************************/

  bool isIrRemote() {
      
      return (_z2s_device != nullptr) && _z2s_device->isIrRemote();
  }

  /*****************************************************************************/

  bool isVirtualThermHygroMeter() {

    return (_z2s_channel.local_channel_type == 
      LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER);
  }

  bool isHvacChannel() {

    return (_z2s_channel.Supla_channel_type == SUPLA_CHANNELTYPE_HVAC);
  }

/*****************************************************************************/

  Supla::Control::HvacBaseEE *getHvacPtr(); 

/*****************************************************************************/

  Supla::Control::Z2S_RemoteRelay *getRemoteRelayPtr();

/*****************************************************************************/

  uint32_t getLogicValue() {

    return _z2s_channel.local_action_handler_data.logic_value;
  }

  void setLogicValue(uint32_t logic_value) {

    _z2s_channel.local_action_handler_data.logic_value = logic_value;
  }

  uint8_t getLastLogicResult() {

    return _z2s_channel.local_action_handler_data.last_logic_result;
  }

  void setLastLogicResult(uint8_t last_logic_result) {

    _z2s_channel.local_action_handler_data.last_logic_result = 
      last_logic_result;
  }

  uint32_t getLogicMask() {

    return _z2s_channel.local_action_handler_data.logic_mask;
  }

  void setLogicMask(uint32_t logic_mask) {

    _z2s_channel.local_action_handler_data.logic_mask = logic_mask;
  }

  bool hasLogicPinsChanged() {

    return _z2s_channel.local_action_handler_data.logic_pins_changed;
  }

  void setLogicPinsChanged(bool logic_pins_changed) {

    _z2s_channel.local_action_handler_data.logic_pins_changed = 
      logic_pins_changed;
  }

  uint8_t getLogicOperator() {

    return _z2s_channel.local_action_handler_data.logic_operator;
  }

  void setLogicOperator(uint8_t logic_operator, bool save = true) {

    _z2s_channel.local_action_handler_data.logic_operator = logic_operator;
    if (save)
      saveChannelData();
  }

  uint8_t getLogicPinsNumber() {

    return _z2s_channel.local_action_handler_data.logic_pins_number;
  }

  void setLogicPinsNumber(uint8_t logic_pins_number, bool save = true) {

    _z2s_channel.local_action_handler_data.logic_pins_number = 
      logic_pins_number;
    if (save)
      saveChannelData();
  }

/*****************************************************************************/

  uint32_t getButtonLastSeenMs() {

    return _z2s_channel.virtual_button_data.button_last_seen_ms;
  }

  void setButtonLastSeenMs(uint32_t button_last_seen_ms) {

    _z2s_channel.virtual_button_data.button_last_seen_ms = 
        button_last_seen_ms;
  }

  uint32_t getButtonFlags() {

    return _z2s_channel.virtual_button_data.button_flags;
  }

  void setButtonFlags(uint32_t button_flags) {

    _z2s_channel.virtual_button_data.button_flags = button_flags;
    saveChannelData();
  }

  int32_t getButtonLastValue() {

    return _z2s_channel.virtual_button_data.button_last_value;
  }

  void setButtonLastValue(int32_t button_last_value) {

    _z2s_channel.virtual_button_data.button_last_value = button_last_value;
  }

  uint32_t getDebounceMs() {
  
    return _z2s_channel.debounce_ms;
  }

  void setDebounceMs(uint32_t debounce_ms) {
  
    _z2s_channel.debounce_ms = debounce_ms;
    saveChannelData();
  }


  uint32_t getActionTriggerHoldMs() {
  
    return _z2s_channel.action_trigger_hold_ms;
  }

  void setActionTriggerHoldMs(uint32_t action_trigger_hold_ms) {
  
    _z2s_channel.action_trigger_hold_ms = action_trigger_hold_ms;
    saveChannelData();
  }

/*****************************************************************************/

  int32_t getLocalRelayGpioPin() {

    return _z2s_channel.local_relay_data.gpio_pin;
  }

  void setLocalRelayGpioPin(int32_t gpio_pin, bool save = false) {

    _z2s_channel.local_relay_data.gpio_pin = gpio_pin;
    if (save)
      saveChannelData();
  }

  bool getLocalRelayHighIsOn() {

    return _z2s_channel.local_relay_data.high_is_on;
  }

  void setLocalRelayHighIsOn(bool high_is_on, bool save = false) {

  _z2s_channel.local_relay_data.high_is_on = high_is_on;
  if (save)
    saveChannelData();
  }

/*****************************************************************************/

  int32_t getLocalBinaryGpioPin() {

    return _z2s_channel.local_binary_data.gpio_pin;
  }

  void setLocalBinaryGpioPin(int32_t gpio_pin, bool save = false) {

    _z2s_channel.local_binary_data.gpio_pin = gpio_pin;
    if (save)
      saveChannelData();
  }

  bool getLocalBinaryInvertLogic() {

    return _z2s_channel.local_binary_data.invert_logic;
  }

  void setLocalBinaryInvertLogic(bool invert_logic, bool save = false) {

  _z2s_channel.local_binary_data.invert_logic = invert_logic;
  if (save)
    saveChannelData();
  }

  bool getLocalBinaryPullUp() {

    return _z2s_channel.local_binary_data.pull_up;
  }

  void setLocalBinaryPullUp(bool pull_up, bool save = false) {

  _z2s_channel.local_binary_data.pull_up = pull_up;
  if (save)
    saveChannelData();
  }

/*****************************************************************************/

  int32_t getLocalHvacGpioPin() {

    return _z2s_channel.local_hvac_data.gpio_pin;
  }

  void setLocalHvacGpioPin(int32_t gpio_pin, bool save = false) {

    _z2s_channel.local_hvac_data.gpio_pin = gpio_pin;
    if (save)
      saveChannelData();
  }

  bool getLocalHvacHighIsOn() {

    return _z2s_channel.local_hvac_data.high_is_on;
  }

  void setLocalHvacHighIsOn(bool high_is_on, bool save = false) {

  _z2s_channel.local_hvac_data.high_is_on = high_is_on;
  if (save)
    saveChannelData();
  }

/*****************************************************************************/

  int8_t getLocalHCSR04TrigPin() {

    return _z2s_channel.local_hcsr04_data.trig_pin;
  }

  void setLocalHCSR04TrigPin(int8_t trig_pin, bool save = false) {

    _z2s_channel.local_hcsr04_data.trig_pin = trig_pin;
    if (save)
      saveChannelData();
  }

  int8_t getLocalHCSR04EchoPin() {

    return _z2s_channel.local_hcsr04_data.echo_pin;
  }

  void setLocalHCSR04EchoPin(int8_t echo_pin, bool save = false) {

    _z2s_channel.local_hcsr04_data.echo_pin = echo_pin;
    if (save)
      saveChannelData();
  }

  int16_t getLocalHCSR04MinIn() {

    return _z2s_channel.local_hcsr04_data.min_in;
  }

  void setLocalHCSR04MinIn(int16_t min_in, bool save = false) {

    _z2s_channel.local_hcsr04_data.min_in = min_in;
    if (save)
      saveChannelData();
  }

  int16_t getLocalHCSR04MinOut() {

    return _z2s_channel.local_hcsr04_data.min_out;
  }

  void setLocalHCSR04MinOut(int16_t min_out, bool save = false) {

    _z2s_channel.local_hcsr04_data.min_out = min_out;
    if (save)
      saveChannelData();
  }

  int16_t getLocalHCSR04MaxIn() {

    return _z2s_channel.local_hcsr04_data.max_in;
  }

  void setLocalHCSR04MaxIn(int16_t max_in, bool save = false) {

    _z2s_channel.local_hcsr04_data.max_in = max_in;
    if (save)
      saveChannelData();
  }

  int16_t getLocalHCSR04MaxOut() {

    return _z2s_channel.local_hcsr04_data.max_out;
  }

  void setLocalHCSR04MaxOut(int16_t max_out, bool save = false) {

    _z2s_channel.local_hcsr04_data.max_out = max_out;
    if (save)
      saveChannelData();
  }

/*****************************************************************************/

  uint8_t getLocalDS18B20GpioPin() {

    return _z2s_channel.local_ds18b20_data.gpio_pin;
  }

  void setLocalDS18B20GpioPin(uint8_t gpio_pin, bool save = false) {

    _z2s_channel.local_ds18b20_data.gpio_pin = gpio_pin;
    if (save)
      saveChannelData();
  }


  uint8_t *getLocalDS18B20Address() {

    if (_z2s_channel.local_ds18b20_data.sensor_address[0] == 0x00)
      return nullptr;
    else
      return _z2s_channel.local_ds18b20_data.sensor_address;
  }

  void setLocalDS18B20Address(uint8_t *sensor_address, bool save = false) {

    memcpy(_z2s_channel.local_ds18b20_data.sensor_address, sensor_address, 8);
    if (save)
      saveChannelData();
  }

/*****************************************************************************/

  uint8_t getLocalSHT3xSdaPin() { 
    
    return _z2s_channel.local_sht3x_data.sda_pin; 
  }

  void setLocalSHT3xSdaPin(uint8_t pin, bool save = false) { 
    
    _z2s_channel.local_sht3x_data.sda_pin = pin; 

    if (save) 
      saveChannelData();
    _z2s_channel.local_sht3x_data.wire_pins_changed = true;
  }
  
  uint8_t getLocalSHT3xSclPin() { 
    return _z2s_channel.local_sht3x_data.scl_pin; 
  }
  
  void setLocalSHT3xSclPin(uint8_t pin, bool save = false) { 
    
    _z2s_channel.local_sht3x_data.scl_pin = pin; 
    if (save) 
      saveChannelData(); 
    _z2s_channel.local_sht3x_data.wire_pins_changed = true;
  }

  bool hasWirePinsChanged() { 
    return _z2s_channel.local_sht3x_data.wire_pins_changed; 
  }
  
  int8_t getLocalSHT3xAddress() { 
    
    return _z2s_channel.local_sht3x_data.sht3x_address; 
  }

  void setLocalSHT3xAddress(int8_t addr, bool save = false) { 
    
    _z2s_channel.local_sht3x_data.sht3x_address = addr; 
    if (save) 
      saveChannelData(); 
  }

  bool updateLocalSHT3xParams();

/*****************************************************************************/

  uint8_t getLocalSHT4xSdaPin() {

    return _z2s_channel.local_sht4x_data.sda_pin;
  }

  void setLocalSHT4xSdaPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_sht4x_data.sda_pin = pin;
    if (save)
      saveChannelData();
    _z2s_channel.local_sht4x_data.wire_pins_changed = true;
  }

  uint8_t getLocalSHT4xSclPin() {

    return _z2s_channel.local_sht4x_data.scl_pin;
  }

  void setLocalSHT4xSclPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_sht4x_data.scl_pin = pin;
    if (save)
      saveChannelData();
    _z2s_channel.local_sht4x_data.wire_pins_changed = true;
  }

  int8_t getLocalSHT4xAddress() {

    return _z2s_channel.local_sht4x_data.sht4x_address;
  }

  void setLocalSHT4xAddress(int8_t addr, bool save = false) {

    _z2s_channel.local_sht4x_data.sht4x_address = addr;
    if (save)
      saveChannelData();
  }

  bool updateLocalSHT4xParams();

/*****************************************************************************/

  uint8_t getLocalBH1750SdaPin() {

    return _z2s_channel.local_bh1750_data.sda_pin;
  }

  void setLocalBH1750SdaPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_bh1750_data.sda_pin = pin;
    if (save)
      saveChannelData();
    _z2s_channel.local_bh1750_data.wire_pins_changed = true;
  }

  uint8_t getLocalBH1750SclPin() {

    return _z2s_channel.local_bh1750_data.scl_pin;
  }

  void setLocalBH1750SclPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_bh1750_data.scl_pin = pin;
    if (save)
      saveChannelData();
    _z2s_channel.local_bh1750_data.wire_pins_changed = true;
  }

  int8_t getLocalBH1750Address() {

    return _z2s_channel.local_bh1750_data.bh1750_address;
  }

  void setLocalBH1750Address(int8_t addr, bool save = false) {

    _z2s_channel.local_bh1750_data.bh1750_address = addr;
    if (save)
      saveChannelData();
  }

  bool updateLocalBH1750Params();

/*****************************************************************************/

  uint8_t getLocalMAX44009SdaPin() {

    return _z2s_channel.local_max44009_data.sda_pin;
  }

  void setLocalMAX44009SdaPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_max44009_data.sda_pin = pin;
    if (save)
      saveChannelData();
    _z2s_channel.local_max44009_data.wire_pins_changed = true;
  }

  uint8_t getLocalMAX44009SclPin() {

    return _z2s_channel.local_max44009_data.scl_pin;
  }

  void setLocalMAX44009SclPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_max44009_data.scl_pin = pin;
    if (save)
      saveChannelData();
    _z2s_channel.local_max44009_data.wire_pins_changed = true;
  }

  int8_t getLocalMAX44009Address() {

    return _z2s_channel.local_max44009_data.max44009_address;
  }

  void setLocalMAX44009Address(int8_t addr, bool save = false) {

    _z2s_channel.local_max44009_data.max44009_address = addr;
    if (save)
      saveChannelData();
  }

  bool updateLocalMAX44009Params();

/*****************************************************************************/
// local sensor group (multi-channel I2C sensors)

  // 0 = channel is not part of a local group, otherwise the Supla subdevice
  // id of the group (LOCAL_GROUP_ID_FIRST..LOCAL_GROUP_ID_LAST)
  uint8_t getLocalGroupId() {

    uint8_t group_id = _z2s_channel.local_group_id;
    return (group_id >= LOCAL_GROUP_ID_FIRST) ? group_id : 0;
  }

  void setLocalGroupId(uint8_t group_id, bool save = false) {

    _z2s_channel.local_group_id = 
      (group_id >= LOCAL_GROUP_ID_FIRST) ? group_id : 0;
    if (save)
      saveChannelData();
  }

  bool isLocalI2CGroupType() {

    switch (_z2s_channel.local_channel_type) {
      case LOCAL_CHANNEL_TYPE_I2C_BME280:
      case LOCAL_CHANNEL_TYPE_I2C_BMP280:
      case LOCAL_CHANNEL_TYPE_I2C_BME680:
      case LOCAL_CHANNEL_TYPE_I2C_SCD4X:
      case LOCAL_CHANNEL_TYPE_I2C_AHTX0:
      case LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280:
        return true;
      default:
        return false;
    }
  }

  uint8_t getLocalI2CGroupSdaPin() {

    return _z2s_channel.local_i2c_group_data.sda_pin;
  }

  void setLocalI2CGroupSdaPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_i2c_group_data.sda_pin = pin;
    _z2s_channel.local_i2c_group_data.wire_pins_changed = true;
    if (save)
      saveChannelData();
  }

  uint8_t getLocalI2CGroupSclPin() {

    return _z2s_channel.local_i2c_group_data.scl_pin;
  }

  void setLocalI2CGroupSclPin(uint8_t pin, bool save = false) {

    _z2s_channel.local_i2c_group_data.scl_pin = pin;
    _z2s_channel.local_i2c_group_data.wire_pins_changed = true;
    if (save)
      saveChannelData();
  }

  int8_t getLocalI2CGroupAddress() {

    return _z2s_channel.local_i2c_group_data.i2c_address;
  }

  void setLocalI2CGroupAddress(int8_t addr, bool save = false) {

    _z2s_channel.local_i2c_group_data.i2c_address = addr;
    if (save)
      saveChannelData();
  }

  int16_t getLocalI2CGroupAltitude() {

    return _z2s_channel.local_i2c_group_data.altitude_m;
  }

  void setLocalI2CGroupAltitude(int16_t altitude_m, bool save = false) {

    _z2s_channel.local_i2c_group_data.altitude_m = altitude_m;
    if (save)
      saveChannelData();
  }

  uint8_t getLocalI2CGroupSensorType() {

    return _z2s_channel.local_i2c_group_data.sensor_type;
  }

  void setLocalI2CGroupSensorType(uint8_t sensor_type, bool save = false) {

    _z2s_channel.local_i2c_group_data.sensor_type = sensor_type;
    if (save)
      saveChannelData();
  }

  // re-initializes the sensor of a reading channel (sub_id 0) after its
  // pins, address or altitude changed
  bool updateLocalI2CGroupParams();

  // reading channel (sub_id 0) of a local group, nullptr if not present
  static Z2S_Core *getLocalGroupMainCore(uint8_t group_id);

  // lowest local group id not used by any channel, 0 if all are taken
  static uint8_t findFreeLocalGroupId();

/*****************************************************************************/

  uint8_t getLocalAdcPin() { 
    
    return _z2s_channel.local_adc_data.adc_pin; 
  }
  
  void setLocalAdcPin(uint8_t pin, bool save = false) { 
    
    _z2s_channel.local_adc_data.adc_pin = pin; 
    if (save) 
      saveChannelData(); 
  }

  uint8_t getLocalAdcAttenuation() { 
    return _z2s_channel.local_adc_data.adc_attenuation; 
  }

  void setLocalAdcAttenuation(uint8_t atten, bool save = false) { 
    
    _z2s_channel.local_adc_data.adc_attenuation = atten; 
    if (save) 
      saveChannelData(); 
  }
  
  bool updateLocalAdcParams();

/*****************************************************************************/

  int8_t getLocalPwmGpioPin() {

    return _z2s_channel.local_pwm_data.gpio_pin;
  }

  void setLocalPwmGpioPin(int8_t pin, bool save = false) {

    _z2s_channel.local_pwm_data.gpio_pin = pin;
    if (save)
      saveChannelData();
  }

  uint32_t getLocalPwmFreqHz() {

    return _z2s_channel.local_pwm_data.freq_hz;
  }

  void setLocalPwmFreqHz(uint32_t freq_hz, bool save = false) {

    _z2s_channel.local_pwm_data.freq_hz = freq_hz;
    if (save)
      saveChannelData();
  }

  uint8_t getLocalPwmMinDuty() {

    return _z2s_channel.local_pwm_data.min_duty;
  }

  void setLocalPwmMinDuty(uint8_t min_duty, bool save = false) {

    _z2s_channel.local_pwm_data.min_duty = (min_duty > 100) ? 100 : min_duty;
    if (save)
      saveChannelData();
  }

  uint8_t getLocalPwmMaxDuty() {

    return _z2s_channel.local_pwm_data.max_duty;
  }

  void setLocalPwmMaxDuty(uint8_t max_duty, bool save = false) {

    _z2s_channel.local_pwm_data.max_duty = (max_duty > 100) ? 100 : max_duty;
    if (save)
      saveChannelData();
  }

  uint8_t getLocalPwmResolutionBits() {

    return _z2s_channel.local_pwm_data.resolution_bits;
  }

  void setLocalPwmResolutionBits(uint8_t resolution_bits, bool save = false) {

    if (resolution_bits < 8) resolution_bits = 8;
    if (resolution_bits > 12) resolution_bits = 12;
    _z2s_channel.local_pwm_data.resolution_bits = resolution_bits;
    if (save)
      saveChannelData();
  }

  bool getLocalPwmInvertLogic() {

    return _z2s_channel.local_pwm_data.invert_logic;
  }

  void setLocalPwmInvertLogic(bool invert_logic, bool save = false) {

    _z2s_channel.local_pwm_data.invert_logic = invert_logic;
    if (save)
      saveChannelData();
  }

  bool updateLocalPwmParams();

/*****************************************************************************/

  float getCalculatedGpmParam1() {

    return _z2s_channel.calculated_gpm_data.param_1;
  }

  void setCalculatedGpmParam1(float param_1, bool save = false) {

    _z2s_channel.calculated_gpm_data.param_1 = param_1;
    if (save)
      saveChannelData();
  }

  float getCalculatedGpmParam2() {

    return _z2s_channel.calculated_gpm_data.param_2;
  }

  void setCalculatedGpmParam2(float param_2, bool save = false) {

    _z2s_channel.calculated_gpm_data.param_2 = param_2;
    if (save)
      saveChannelData();
  }

  float getCalculatedGpmParam3() {

    return _z2s_channel.calculated_gpm_data.param_3;
  }

  void setCalculatedGpmParam3(float param_3, bool save = false) {

    _z2s_channel.calculated_gpm_data.param_3 = param_3;
    if (save)
      saveChannelData();
  }

  float getCalculatedGpmParam4() {

    return _z2s_channel.calculated_gpm_data.param_4;
  }

  void setCalculatedGpmParam4(float param_4, bool save = false) {

    _z2s_channel.calculated_gpm_data.param_4 = param_4;
    if (save)
      saveChannelData();
  }

  int8_t getCalculatedGpmFailsafeDuty() {

    return _z2s_channel.calculated_gpm_failsafe_duty;
  }

  void setCalculatedGpmFailsafeDuty(int8_t failsafe_duty, bool save = false) {

    if (failsafe_duty < -1) failsafe_duty = -1;
    if (failsafe_duty > 100) failsafe_duty = 100;
    _z2s_channel.calculated_gpm_failsafe_duty = failsafe_duty;
    if (save)
      saveChannelData();
  }

  // MANUAL (CalculatedGPM::setManual) and after how many minutes it ends by
  // itself, 0 = never. The tag tells it from whatever older firmware left there.
  bool isCalculatedGpmManual() {

    return (_z2s_channel.calculated_gpm_reserved_32 >> 16) == CGPM_MANUAL_TAG;
  }

  uint16_t getCalculatedGpmManualMinutes() {

    return isCalculatedGpmManual()
      ? (uint16_t)(_z2s_channel.calculated_gpm_reserved_32 & 0xFFFF) : 0;
  }

  void setCalculatedGpmManual(bool manual, uint16_t minutes = 0) {  // doesn't save

    _z2s_channel.calculated_gpm_reserved_32 =
      manual ? (((uint32_t)CGPM_MANUAL_TAG << 16) | minutes) : 0;
  }

  bool updateCalculatedGpmParams();

/*****************************************************************************/

  uint32_t getLocalVirtualRelayTOnMs() {

    return _z2s_channel.local_virtual_relay_data.t_on_ms;
  }

  void setLocalVirtualRelayTOnMs(uint32_t t_on_ms, bool save = false) {

    _z2s_channel.local_virtual_relay_data.t_on_ms = t_on_ms;
    if (save)
      saveChannelData();
  }

  uint32_t getLocalVirtualRelayTOffMs() {

    return _z2s_channel.local_virtual_relay_data.t_off_ms;
  }

  void setLocalVirtualRelayTOffMs(uint32_t t_off_ms, bool save = false) {

    _z2s_channel.local_virtual_relay_data.t_off_ms = t_off_ms;
    if (save)
      saveChannelData();
  }

  uint32_t getLocalVirtualRelayCycleLimit() {

    return _z2s_channel.local_virtual_relay_data.cycle_limit;
  }

  void setLocalVirtualRelayCycleLimit(
    uint32_t cycle_limit, bool save = false) {

    _z2s_channel.local_virtual_relay_data.cycle_limit = cycle_limit;
    if (save)
      saveChannelData();
  }

  bool updateLocalVirtualRelayParams();

/*****************************************************************************/

  uint32_t getSupLanRemoteCloudId() {

    return _z2s_channel.suplan_remote_data.cloud_id;
  }

  void setSupLanRemoteCloudId(uint32_t cloud_id, bool save = false) {

    _z2s_channel.suplan_remote_data.cloud_id = cloud_id;
    if (save)
      saveChannelData();
  }

  // -1 = the value isn't forwarded
  int16_t getSupLanRemoteForwardChannel() {

    return _z2s_channel.suplan_remote_data.forward_enabled ?
      _z2s_channel.suplan_remote_data.forward_channel : -1;
  }

  // anything but a Supla channel number turns forwarding off
  void setSupLanRemoteForwardChannel(
    int32_t forward_channel, bool save = false) {

    const bool enabled = (forward_channel >= 0) &&
      (forward_channel < Z2S_CHANNELS_MAX_NUMBER);

    _z2s_channel.suplan_remote_data.forward_channel = 
      enabled ? forward_channel : 0;
    _z2s_channel.suplan_remote_data.forward_enabled = enabled;
    if (save)
      saveChannelData();
  }

  bool getSupLanRemoteForwardSecondSource() {

    return _z2s_channel.suplan_remote_data.forward_second_source;
  }

  void setSupLanRemoteForwardSecondSource(
    bool second_source, bool save = false) {

    _z2s_channel.suplan_remote_data.forward_second_source = second_source;
    if (save)
      saveChannelData();
  }

/*****************************************************************************/

  uint32_t getFwdEnergyBuffer() {
  
    return _z2s_channel.fwd_energy_buffer;
  }

  void addFwdEnergyBuffer(uint32_t add_value) {
  
    _z2s_channel.fwd_energy_buffer += add_value;
  }

  void clearFwdEnergyBuffer() {
  
    _z2s_channel.fwd_energy_buffer = 0;
  }

  uint32_t getFwdEnergyTimer() {
  
    return _z2s_channel.fwd_energy_timer;
  }

  void setFwdEnergyTimer(uint32_t set_value) {
  
    _z2s_channel.fwd_energy_timer = set_value;
  }

/*****************************************************************************/

  uint32_t getRemoteIPAddress() {
  
    return _z2s_channel.remote_channel_data.remote_ip_address;
  }

  bool setRemoteIPAddress(uint32_t remote_ip_address, bool save = true);

  uint8_t getSuplaRemoteChannel() {
  
    return _z2s_channel.Supla_remote_channel;
  }

  bool setSuplaRemoteChannel(uint8_t Supla_remote_channel);

  uint8_t getSourceChannel() {
  
    return _z2s_channel.source_channel;
  }

  bool setSourceChannel(uint8_t source_channel);

  uint8_t getDestinationChannel() {

    return _z2s_channel.Supla_destination_channel;
  }

  bool setDestinationChannel(uint8_t destination_channel);

  const char* getMDNSName() {
  
    return _z2s_channel.remote_channel_data.mDNS_name;
  }

  bool setMDNSName(const char *mDNS_name);

  // Address of the remote gateway for the gateway link: its mDNS name or the
  // IP address. False if none is set.
  bool getRemoteAddress(char *address, size_t address_size);

  void resendTemperatureHumidityValue( uint8_t value_type, int32_t value);

  uint32_t getIgnoreNextMsgCounter() {

    return _z2s_channel.ignore_next_msg_counter;
  }

/*****************************************************************************/

  bool setIgnoreNextMsgCounter(uint32_t counter) {

    _z2s_channel.ignore_next_msg_counter = counter;
    return true;
  }

  bool decIgnoreNextMsgCounter() {

    _z2s_channel.ignore_next_msg_counter--;
    return true;
  }

/*****************************************************************************/

uint16_t getRollerShutterPostCmdPingDelayS() {

    return _z2s_channel.roller_shutter_data.post_cmd_ping_delay_s;
  }

  uint32_t getRollerShutterPostCmdPingDelayMs() {

    return static_cast<uint32_t>(
      _z2s_channel.roller_shutter_data.post_cmd_ping_delay_s) * 1000UL;
  }

  bool setRollerShutterPostCmdPingDelayS(
    uint16_t delay_s, bool save = true) {

    _z2s_channel.roller_shutter_data.post_cmd_ping_delay_s = delay_s;
    if (save)
      return saveChannelData();
    else
      return true;
  }

/*****************************************************************************/

  bool getTuyaRFClonerSlotSaved() {

    return _z2s_channel.tuya_rf_cloner_data.slot_saved;
  }

  bool setTuyaRFClonerSlotSaved(bool slot_saved, bool save = true) {

    _z2s_channel.tuya_rf_cloner_data.slot_saved = slot_saved;
    if (save)
      return saveChannelData();
    else
      return true;
  }

/*****************************************************************************/

  uint8_t getSmartValveProgram() {

    return _z2s_channel.smart_valve_data.program;
  }

  bool setSmartValveProgram(uint8_t program) {

    _z2s_channel.smart_valve_data.program = program;
    return saveChannelData();
  }

  uint8_t getSmartValveCycles() {

    return _z2s_channel.smart_valve_data.cycles;
  }

  bool setSmartValveCycles(uint8_t cycles) {

    _z2s_channel.smart_valve_data.cycles = cycles;
    return saveChannelData();
  }

  uint32_t getSmartValveValue() {

    return _z2s_channel.smart_valve_data.value;
  }

  bool setSmartValveValue(uint32_t value) {


    _z2s_channel.smart_valve_data.value = value;
    return saveChannelData();
  }

  uint32_t getSmartValvePauseTime() {

    return _z2s_channel.smart_valve_data.pause_time;
  }

  bool setSmartValvePauseTime(uint32_t pause_time) {

    _z2s_channel.smart_valve_data.pause_time = pause_time;
    return saveChannelData();
  }

  uint8_t getSmartDualValveProgramId() {

  return _z2s_channel.smart_dual_valve_data.program_id;
  }

  bool setSmartDualValveProgramId(uint8_t program_id) {

    _z2s_channel.smart_dual_valve_data.program_id = program_id;
    return saveChannelData();
  }

  uint8_t getSmartDualValveUnitId() {

  return _z2s_channel.smart_dual_valve_data.unit_id;
  }

  bool setSmartDualValveUnitId(uint8_t unit_id) {

    _z2s_channel.smart_dual_valve_data.unit_id = unit_id;
    return saveChannelData();
  }

  uint16_t getSmartDualValveTotalDurationTime() {

    return _z2s_channel.smart_dual_valve_data.total_duration;
  }

  bool setSmartDualValveTotalDurationTime(uint16_t total_duration) {

    _z2s_channel.smart_dual_valve_data.total_duration = total_duration;
    return saveChannelData();
  }

  uint32_t getSmartDualValveIrrigationDurationTime() {

    return _z2s_channel.smart_dual_valve_data.irrigation_duration;
  }

  bool setSmartDualValveIrrigationDurationTime(
    uint16_t irrigation_duration) {

    _z2s_channel.smart_dual_valve_data.irrigation_duration = 
      irrigation_duration;
    return saveChannelData();
  }

  uint32_t getSmartDualValveIrrigationPauseTime() {

    return _z2s_channel.smart_dual_valve_data.pause_duration;
  }

  bool setSmartDualValveIrrigationPauseTime(uint16_t pause_duration) {

    _z2s_channel.smart_dual_valve_data.pause_duration = pause_duration;
    return saveChannelData();
  }

  uint32_t getSmartDualValveFailSafeTime() {

    return _z2s_channel.smart_dual_valve_data.fail_safe_duration;
  }

  bool setSmartDualValveFailSafeTime(uint16_t fail_safe_duration) {

    _z2s_channel.smart_dual_valve_data.fail_safe_duration = 
      fail_safe_duration;
    return saveChannelData();
  }

  uint32_t getSmartDualValveIrrigationVolume() {

    return _z2s_channel.smart_dual_valve_data.irrgation_volume;
  }

  bool setSmartDualValveIrrigationVolume(uint16_t irrgation_volume) {

    _z2s_channel.smart_dual_valve_data.irrgation_volume = irrgation_volume;
    return saveChannelData();
  }

/*****************************************************************************/

  uint8_t getZ2SChannelNumber() {
    
    return _z2s_channel.Supla_channel;
  }

  bool setZ2SChannelNumber(uint8_t Supla_channel) {
    
    _z2s_channel.Supla_channel = Supla_channel;
    return true;
  }

  uint8_t getZ2SSecondaryChannelNumber() {
    
    return _z2s_channel.Supla_secondary_channel;
  }

  bool setZ2SSecondaryChannelNumber(uint8_t Supla_secondary_channel) {
    
    _z2s_channel.Supla_secondary_channel = Supla_secondary_channel;
    return true;
  }

/*****************************************************************************/

  uint16_t getZ2SChannelGUIControlId() {
    
    return _z2s_channel.gui_control_id;
  }

  bool setZ2SChannelGUIControlId(uint16_t gui_control_id) {
    
    _z2s_channel.gui_control_id = gui_control_id;
    return true;
  }

/*****************************************************************************/

  bool fillZ2SChannelStruct(z2s_device_params_t& z2s_channel);

/*****************************************************************************/

  static Z2S_Core *getZ2SCoreByChannelIndex(int16_t channel_index);
  static Z2S_Core *getZ2SCoreByChannelNumber(uint8_t channel_number);
  static Z2S_Core *getZ2SCoreByZbDeviceId(uint8_t Zb_device_id);
  static Z2S_Core *getZ2SCoreByZbDeviceIdAndChannelType(
    uint8_t Zb_device_id, int32_t Supla_channel_type);
  
  static Supla::Element *getZ2SElementByChannelNumber(uint8_t channel_number);
  //this one checks for TRV/Hvac edge case
  static Supla::Element *getSuplaElementByChannelNumber(uint8_t channel_number);
  static Supla::Element *getSuplaElementByChannelNumberAndType(
    uint8_t channel_number, int32_t Supla_channel_type);

  static Supla::Element *getZ2SElementByChannelIndex(int16_t channel_index);
  static Supla::Element *getZ2SElementByZbDeviceId(uint8_t Zb_device_id);

  static int16_t getZ2SChannelIndexByChannelNumber(uint8_t channel_number);
  static uint8_t getZ2SChannelNumberByChannelIndex(int16_t channel_index);

  static const char* getZ2SChannelNameByChannelNumber(uint8_t channel_number);
  static const char* getZ2SChannelNameByChannelIndex(int16_t channel_index);

  static uint8_t updateZ2SChannelsByZbDeviceId(
    uint8_t Zb_device_id, uint8_t rssi_percentage, uint8_t battery_level);

  static uint8_t countZ2SChannelsByZbDeviceId(uint8_t Zb_device_id); 

/*****************************************************************************/

  static Supla::Control::SwitchBotRelay *getSwitchBotRelayInstance(
    int16_t channel_index, uint8_t channel_number = 0xFF);

  static void updateZ2SCoresShortAddress(
    uint16_t prev_addr, uint16_t new_addr);

  // false = no channel that takes this value
  static bool updateRemoteThermometer(
    uint8_t Supla_channel, uint32_t connected_thermometer_ip_address,
    uint32_t connected_thermometer_channel, uint8_t value_type,
    int32_t connected_thermometer_value);

/*****************************************************************************/

  const char* getZ2SChannelName() {

    return _z2s_channel.Supla_channel_name;
  }

  bool setZ2SChannelName(const char *Supla_channel_name, bool save = true) {

    if (Supla_channel_name) {

      size_t Supla_channel_name_size_w = mbstrnlen(
        Supla_channel_name, SUPLA_CHANNEL_NAME_MAX_SIZE - 1);

      strncpy(
				_z2s_channel.Supla_channel_name, Supla_channel_name, 
        Supla_channel_name_size_w);

        _z2s_channel.Supla_channel_name[Supla_channel_name_size_w] = '\0';
      
      if (save)
        return saveChannelData();

      return true;
    }
    return false;    
  }

/*****************************************************************************/

  uint64_t getDataCounter() {

    return _z2s_channel.data_counter;
  }

  bool initZ2SChannelExtendedDataCounter();

  bool setChannelExtendedDataCounter(uint64_t extended_data_counter);

  const char *getChannelExtendedDataCounterKey();

  bool removeChannelExtendedDataCounter();

  uint64_t getChannelExtendedDataCounter();

/*****************************************************************************/

  uint32_t getZ2SChannelFunction() {

    return _z2s_channel.Supla_channel_func;
    
  }

  bool setZ2SChannelFunction(uint32_t Supla_channel_func) {

    _z2s_channel.Supla_channel_func = Supla_channel_func;
    return true;
  }

  int32_t getZ2SChannelType() {

    return _z2s_channel.Supla_channel_type;
    
  }

  bool setZ2SChannelType(int32_t Supla_channel_type) {

    _z2s_channel.Supla_channel_type = Supla_channel_type;
    return true;
  }

  uint8_t getZ2SLocalChannelType() {

    return _z2s_channel.local_channel_type;
  }

  bool setZ2SLocalChannelType(uint8_t local_channel_type) {

    _z2s_channel.local_channel_type = local_channel_type; 
    return true;
  }

  uint8_t getZ2SLocalChannelFunc() {

    return _z2s_channel.local_channel_func;
  }

  bool setZ2SLocalChannelFunc(uint8_t local_channel_func, bool save = true) {
    
    _z2s_channel.local_channel_func = local_channel_func; 
    if (save)
      return saveChannelData();
    else return true;
  }

/*****************************************************************************/

  uint8_t getExtendedDataType() {

    return _z2s_channel.extended_data_type;
  }

  bool setExtendedDataType(uint8_t extended_data_type) {

    _z2s_channel.extended_data_type = extended_data_type;
    return true;
  }

  bool loadChannelExtendedData(
    uint8_t extended_data_type, uint8_t *extended_data);

  bool saveChannelExtendedData(
    uint8_t extended_data_type, uint8_t *extended_data);

  bool removeChannelExtendedData(uint8_t extended_data_type);

/*****************************************************************************/

  uint16_t getChannelClusterId() {

    return _z2s_channel.cluster_id;
    
  }

  bool setChannelClusterId(uint16_t cluster_id) {

    _z2s_channel.cluster_id = cluster_id;
    return true;
  }

  uint16_t getChannelShortAddress() {

    //return _short_addr;
    return _z2s_channel.short_addr;
  }

  uint8_t getChannelEndpoint() {

    //return _endpoint;
    return _z2s_channel.endpoint;
  }

  bool setChannelEndpoint(uint8_t endpoint) {

    _endpoint = endpoint;

    _z2s_channel.endpoint = endpoint;
    return true;
  }

  int8_t getChannelSubId() {

    //return _sub_id;

    return _z2s_channel.sub_id;
  }

  bool setChannelSubId(int8_t sub_id) {

    _sub_id = sub_id;

    _z2s_channel.sub_id = sub_id;
    return true;
  }

  int16_t getZ2SChannelIndex() {

    return _channel_index;
  }

  int16_t getChannelIndex() {

    return _channel_index;
  }

  void setChannelIndex(int16_t channel_index) {

    _channel_index = channel_index;
  }

  uint32_t getChannelModelId() {

    return _z2s_channel.model_id;
  };

  bool setChannelModelId(uint32_t model_id) {

    _z2s_channel.model_id = model_id;
    return true;
  };

  uint32_t getZbDeviceModelId() {

    if (_z2s_device)
      return _z2s_device->getDeviceDescId();
    else
      return 0;
  }

  uint32_t getZbDeviceLastSeenMs() {

    if (_z2s_device) {

      uint32_t c6_seen_ms = _z2s_device->getLastSeenMs();

      if (c6_seen_ms == 0)
        return 0;
#if defined(USE_GEMINI_PROTOCOL_HOST)
      // Translate C6 timestamp into S3 millis() timeline so existing
      // (millis() - getZbDeviceLastSeenMs()) checks in all channel classes
      // yield the exact elapsed milliseconds since C6 heard the device:
      uint32_t elapsed_ms = z2s_millis() - c6_seen_ms;
      uint32_t s3_seen_ms = millis() - elapsed_ms;
      return (s3_seen_ms == 0) ? 0xFFFFFFFFUL : s3_seen_ms;
#else
      return c6_seen_ms;
#endif
    }
    return 0;
  }

  void setZbDeviceLastSeenMs(uint32_t last_seen_ms) {

    if (_z2s_device) {
      if (last_seen_ms == 0) {
        _z2s_device->setLastSeenMs(0, false);
      } else {
        uint32_t now_ms = z2s_millis();
        _z2s_device->setLastSeenMs((now_ms == 0) ? 0xFFFFFFFFUL : now_ms, false);
      }
    }
  }


  int8_t getZbDeviceLastRSSI() {

    if (_z2s_device)
      return _z2s_device->getRssi();
    else
      return 0;
  }

  uint8_t getZbDeviceLastRSSIPercentage() {

    if (_z2s_device)
      return map(_z2s_device->getRssi(), -100, -30, 0, 100);
    else
      return 0xFF;
  }

  uint8_t getZbDeviceLastBatteryLevelPercentage() {

    if (_z2s_device)
      return checkChannelUserDataFlags(
        USER_DATA_FLAG_IGNORE_CHANNEL_BATTERY_LEVEL) ? 0xFF :
        _z2s_device->getBatteryPercentage();
    else
      return 0xFF;
  }
  
  bool hasZbDevice() const { return _z2s_device != nullptr; }

  const char *getZbDeviceManufacturerName() {

    if (_z2s_device)
      return _z2s_device->getManufacturerName();
    else
      return "NO DEVICE!";
  }

  const char *getZbDeviceModelName() {

    if (_z2s_device)
      return _z2s_device->getModelName();
    else
      return "NO DEVICE!";
  }

  const char *getZbDeviceLocalName() {

    if (_z2s_device)
      return _z2s_device->getDeviceLocalName();
    else
      return "NO DEVICE!";
  }

  uint32_t getLastNonOnActionMs() {

    if (_z2s_device)
      return _z2s_device->getSmartRemoteDataLastNonOnActionMs();
    else
      return 0;
  }

  void setLastNonOnActionMs(uint32_t last_non_on_action_ms) {

    if (_z2s_device)
       _z2s_device->setSmartRemoteDataLastNonOnActionMs(last_non_on_action_ms);
  }

/*****************************************************************************/

  bool isInSeconds();

  uint32_t getKeepAliveMs() {

    return _z2s_channel.keep_alive_ms;
  }

  uint32_t getKeepAliveValue() {

    if (isInSeconds())
      return _z2s_channel.keep_alive_ms / 1000;
    else
      return _z2s_channel.keep_alive_ms;
  }

  void setKeepAliveValue(uint32_t keep_alive_value) {

    if (isInSeconds())
      _z2s_channel.keep_alive_ms = keep_alive_value * 1000;
    else
      _z2s_channel.keep_alive_ms = keep_alive_value;

    saveChannelData();
  }

  uint32_t getTimeoutMs() {

    return _z2s_channel.timeout_ms;
  }

  uint32_t getTimeoutValue() {

    if (isInSeconds())
      return _z2s_channel.timeout_ms / 1000;
    else
      return _z2s_channel.timeout_ms;
  }

  void setTimeoutValue(uint32_t timeout_value) {

    if (isInSeconds())
      _z2s_channel.timeout_ms = timeout_value * 1000;
    else
      _z2s_channel.timeout_ms = timeout_value;

    saveChannelData();
  }

  uint32_t getRefreshMs() {

    return _z2s_channel.refresh_ms;
  }

  uint32_t getRefreshValue() {

    if (isInSeconds())
      return _z2s_channel.refresh_ms / 1000;
    else
      return _z2s_channel.refresh_ms;
  }

  void setRefreshValue(uint32_t refresh_value) {

    if (isInSeconds())
      _z2s_channel.refresh_ms = refresh_value * 1000;
    else
      _z2s_channel.refresh_ms = refresh_value;

    saveChannelData();
  }

  // raw milliseconds, whatever isInSeconds() says (Tuya LED controller send
  // gap - an RGB channel otherwise counts its timings in seconds)
  void setRefreshMs(uint32_t refresh_ms) {

    _z2s_channel.refresh_ms = refresh_ms;
    saveChannelData();
  }

  uint32_t getResentMs() {

    return _z2s_channel.resent_ms;
  }

  void setResentMs(uint32_t resent_value) {

    if (isInSeconds())
      _z2s_channel.resent_ms = resent_value * 1000;
    else
      _z2s_channel.resent_ms = resent_value;

    saveChannelData();
  }

  uint32_t getPostponedTurnOnMs() {

    return _z2s_channel.postponed_turn_on_ms;
  }

  uint32_t getPostponedTurnOffMs() {

    return _z2s_channel.postponed_turn_off_ms;
  }

  uint32_t getDebounceTimeMs() {

    return _z2s_channel.debounce_ms;
  }

  uint32_t getConnectedThermometerTimeoutMs() {

    return _z2s_channel.connected_thermometer_timeout_ms;
  }

  void setConnectedThermometerTimeoutValue(
    uint32_t connected_thermometer_timeout_value) {

    setRefreshValue(connected_thermometer_timeout_value);
  }

  uint32_t getAutoSetMs() {

    return _z2s_channel.auto_set_ms;
  }

  uint32_t getAutoClearMs() {

    return _z2s_channel.auto_clear_ms;
  }

/*****************************************************************************/

  uint32_t getRGBColorMode() {
    
    return _z2s_channel.rgb_color_mode;
  }

  void setRGBColorMode(uint32_t rgb_color_mode, bool save = true) {

    _z2s_channel.rgb_color_mode = rgb_color_mode;
    if (save)
      saveChannelData();
  }

  uint8_t getCurrentSceneId() {
    
    return _z2s_channel.current_scene_id;
  }

  void setCurrentSceneId(uint8_t current_scene_id) {

    _z2s_channel.current_scene_id = current_scene_id;
    saveChannelData();
  }

  uint8_t getCurrentMusicModeId() {

    return _z2s_channel.current_music_mode_id;
  }

  void setCurrentMusicModeId(uint8_t current_music_mode_id) {

    _z2s_channel.current_music_mode_id = current_music_mode_id;
    saveChannelData();
  }

  // 1..100, 0 (not set) = 50
  uint8_t getMusicSensitivity() {

    uint8_t music_sensitivity = _z2s_channel.music_sensitivity;

    if (music_sensitivity == 0)
      return 50;

    return (music_sensitivity > 100) ? 100 : music_sensitivity;
  }

  bool setMusicSensitivity(uint8_t music_sensitivity, bool save = true) {

    _z2s_channel.music_sensitivity = 
      (music_sensitivity > 100) ? 100 : music_sensitivity;

    if (save)
      return saveChannelData();
    else
      return true;
  }

/*****************************************************************************/

  // RGB/CCT light user options (Z2S_RGBCCT_FLAG_*)

  uint8_t getRGBCCTFlags() {

    return _z2s_channel.rgbcct_flags;
  }

  bool checkRGBCCTFlags(uint8_t flags_to_check) {

    return ((_z2s_channel.rgbcct_flags & flags_to_check) == flags_to_check);
  }

  bool setRGBCCTFlags(uint8_t flags_to_set, bool save = true) {

    _z2s_channel.rgbcct_flags |= flags_to_set;

    if (save)
      return saveChannelData();
    else
      return true;
  }

  bool clearRGBCCTFlags(uint8_t flags_to_clear, bool save = true) {

    _z2s_channel.rgbcct_flags &= ~flags_to_clear;

    if (save)
      return saveChannelData();
    else
      return true;
  }

/*****************************************************************************/

  // light capabilities read from the device (colour temperature range,
  // ColorCapabilities); setters with save = false only change the record
  // in memory - call saveChannelData() once after the last one

  bool isLightDetectDataValid() {

    return _z2s_channel.light_detect_marker == Z2S_LIGHT_DETECT_MARKER;
  }

  void setLightDetectDataValid(bool save = true) {

    _z2s_channel.light_detect_marker = Z2S_LIGHT_DETECT_MARKER;
    if (save)
      saveChannelData();
  }

  uint16_t getLightCTCoolMireds() {

    return _z2s_channel.light_ct_cool_mireds;
  }

  void setLightCTCoolMireds(uint16_t light_ct_cool_mireds, bool save = true) {

    _z2s_channel.light_ct_cool_mireds = light_ct_cool_mireds;
    if (save)
      saveChannelData();
  }

  uint16_t getLightCTWarmMireds() {

    return _z2s_channel.light_ct_warm_mireds;
  }

  void setLightCTWarmMireds(uint16_t light_ct_warm_mireds, bool save = true) {

    _z2s_channel.light_ct_warm_mireds = light_ct_warm_mireds;
    if (save)
      saveChannelData();
  }

  uint16_t getLightColorCapabilities() {

    return _z2s_channel.light_color_capabilities;
  }

  void setLightColorCapabilities(
    uint16_t light_color_capabilities, bool save = true) {

    _z2s_channel.light_color_capabilities = light_color_capabilities;
    if (save)
      saveChannelData();
  }

  uint8_t getLightDetectFlags() {

    return _z2s_channel.light_detect_flags;
  }

  void setLightDetectFlags(uint8_t light_detect_flags, bool save = true) {

    _z2s_channel.light_detect_flags = light_detect_flags;
    if (save)
      saveChannelData();
  }

/*****************************************************************************/

  int32_t getHvacFixedTemperatureCorrection() {
    
    return _z2s_channel.hvac_fixed_temperature_correction;
  }

  bool setHvacFixedTemperatureCorrection(
    int32_t hvac_fixed_temperature_correction) {
    
    _z2s_channel.hvac_fixed_temperature_correction = 
      hvac_fixed_temperature_correction;
    return saveChannelData();
  }

/*****************************************************************************/

  bool updateLocalRelayParams();
  bool updateLocalBinaryParams();
  bool updateLocalHvacParams();
  bool updateLocalDs18b20Params();
  bool updateLocalHcsr04Params();

/*****************************************************************************/

  bool initChannelData() {

    memset(&_z2s_channel, 0, sizeof(z2s_device_params_t));
    _z2s_channel.valid_record = true;
    return true;
  }

  bool saveChannelData() {

    if (_channel_index >= 0)
      return elementsStorage.save(_channel_index, _z2s_channel);
    else
      return false;

  }

protected:

  Z2S_Device *_z2s_device = nullptr;
  Supla::Element *_z2s_element = nullptr;
  union {
    struct {
      uint16_t _short_addr;
      uint8_t  _endpoint;
      int8_t   _sub_id;
    };
    uint32_t _z2s_channel_uid;
  };
  int16_t _channel_index = -1;
  uint8_t _runtime_flags = 0;   // RAM only (Z2S_CORE_RUNTIME_FLAG_*), never saved
  z2s_device_params_t _z2s_channel {};
};

/*****************************************************************************/

#include "Z2S_configure.h"

#endif //SRC_Z2S_COMMON_H_
