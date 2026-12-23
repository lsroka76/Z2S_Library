/*****************************************************************************/

#include <cstring>
#include <strings.h>
#include <Arduino.h>
#include <Preferences.h>
#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/element.h>

#include "Z2S_common.h"
#include "Z2S_sdk_features.h"
#include "z2s_little_fs.h"
#include "z2s_devices_database.h"

#include <Z2S_control/Z2S_remote_relay.h>
#include <Z2S_sensor/Z2S_remote_thermometer.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/hvac_base_ee.h>
#include <Z2S_control/Z2S_trv_interface.h>
#include <Z2S_sensor/Z2S_virtual_therm_hygro_meter.h>
#include <Z2S_sensor/Z2S_virtual_thermometer.h>
#include <Z2S_remote_link.h>


/*****************************************************************************/

extern Preferences Z2S_GatewayPreferences;

/*****************************************************************************/

NetworkClient RemoteThermometer;
IPAddress ip_address;

/*****************************************************************************/

#if defined(USE_GEMINI_PROTOCOL_HOST)
RTC_NOINIT_ATTR Z2S_RtcDeviceTable z2s_rtc_dev_table;
#endif

void Z2S_clearRtcDeviceSlot(int16_t device_index) {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (device_index >= 0 && device_index < Z2S_DEVICES_MAX_NUMBER) {
    memset(&z2s_rtc_dev_table.slots[device_index], 0, sizeof(Z2S_RtcDeviceState));
    z2s_rtc_dev_table.slots[device_index].battery_percentage = 0xFF;
  }
#else
  (void)device_index;
#endif
}

bool Z2S_syncRtcDeviceTable(uint32_t c6_boot_id) {
  
  Z2S_DevicesLock lock;

#if defined(USE_GEMINI_PROTOCOL_HOST)
  constexpr uint32_t RTC_MAGIC = 0x5A325352UL; // "Z2SR"

  if (z2s_rtc_dev_table.magic == RTC_MAGIC &&
      c6_boot_id != 0 &&
      z2s_rtc_dev_table.c6_boot_id == c6_boot_id) {
    // C6 did NOT reset across S3 reboot -> restore cached state into loaded Z2S_Devices
    log_i(
      "C6 boot_id (0x%08lX) unchanged -> restoring device last_seen_ms & RSSI"
      " from RTC RAM", (unsigned long)c6_boot_id);

    for (Z2S_Device *device : Z2S_Devices) {
      int16_t idx = device ? device->getDeviceIndex() : -1;
      if (idx >= 0 && idx < Z2S_DEVICES_MAX_NUMBER) {
        const auto &slot = z2s_rtc_dev_table.slots[idx];
        if (slot.short_addr == device->getDeviceShortAddress() &&
            slot.c6_last_seen_ms > 0) {

          device->setLastSeenMs(slot.c6_last_seen_ms, false);
          device->setRssi(slot.rssi, false);
          device->setBatteryPercentage(slot.battery_percentage, false);
        }
      }
    }
    return false; // NCP did not reset
  }

  // C6 reset (or cold boot) -> clear RTC table and zero out all Z2S_Devices
  log_i(
    "C6 reset or cold boot detected (new boot_id=0x%08lX) -> resetting "
    "last_seen_ms to 0", (unsigned long)c6_boot_id);

  memset(&z2s_rtc_dev_table, 0, sizeof(z2s_rtc_dev_table));
  for (uint16_t i = 0; i < Z2S_DEVICES_MAX_NUMBER; i++) {
    z2s_rtc_dev_table.slots[i].battery_percentage = 0xFF;
  }
  z2s_rtc_dev_table.magic      = RTC_MAGIC;
  z2s_rtc_dev_table.c6_boot_id = c6_boot_id;

  for (Z2S_Device *device : Z2S_Devices) {
    if (device) {
      device->setLastSeenMs(0, false);
      device->setRssi(0, false);
      device->setBatteryPercentage(0xFF, false);
    }
  }
  return true; // NCP reset
#else
  (void)c6_boot_id;
  for (Z2S_Device *device : Z2S_Devices) {
    if (device) {
      device->setLastSeenMs(0, false);
      device->setRssi(0, false);
      device->setBatteryPercentage(0xFF, false);
    }
  }
  return true;
#endif
}

/*****************************************************************************/

StaticSemaphore_t Z2S_DevicesLock::_mutex_buf = {};
SemaphoreHandle_t Z2S_DevicesLock::_mutex     = nullptr;

SemaphoreHandle_t Z2S_DevicesLock::getMutex() {
  // Function-local static: one thread-safe initialisation (C++11), and the
  // FreeRTOS create call is not made inside a critical section any more.
  static SemaphoreHandle_t mtx = []() {
    _mutex = xSemaphoreCreateRecursiveMutexStatic(&_mutex_buf);
    return _mutex;
  }();
  return mtx;
}

bool Z2S_DevicesLock::lock(TickType_t timeout_ticks) {
  SemaphoreHandle_t mtx = getMutex();
  return (mtx != nullptr) &&
         (xSemaphoreTakeRecursive(mtx, timeout_ticks) == pdTRUE);
}

void Z2S_DevicesLock::unlock() {
  SemaphoreHandle_t mtx = getMutex();
  if (mtx != nullptr) {
    xSemaphoreGiveRecursive(mtx);
  }
}

/*****************************************************************************/

size_t mbstrnlen(const char *mb_str, size_t max_bytes) {

	// Returns the byte length of the longest prefix of whole UTF-8 characters
	// that fits in max_bytes. Stops (never hangs, never reads past '\0') at a
	// stray continuation byte (0x80-0xBF), an invalid lead byte or a character
	// cut short by an earlier byte-based truncation.
	if (mb_str == nullptr)
		return 0;

	size_t i = 0;

	while (mb_str[i] != '\0') {

		uint8_t c = (uint8_t)mb_str[i];
		size_t n = (c < 0x80) ? 1 :
		           ((c >= 0xC0) && (c <= 0xDF)) ? 2 :
		           ((c >= 0xE0) && (c <= 0xEF)) ? 3 :
		           ((c >= 0xF0) && (c <= 0xF7)) ? 4 : 0;

		if (n == 0)
			break;

		for (size_t k = 1; k < n; k++)	// '\0' fails this test too
			if ((((uint8_t)mb_str[i + k]) & 0xC0) != 0x80)
				return i;

		if (i + n > max_bytes)
			break;

		i += n;
	}
	return i;
}

/*****************************************************************************/

z2s_mdns_name_result_t Z2S_normalizeMDNSName(
  const char *in, char *out, size_t out_size) {

  if ((out == nullptr) || (out_size == 0))
    return Z2S_MDNS_NAME_INVALID;
  out[0] = '\0';
  if (in == nullptr)
    return Z2S_MDNS_NAME_INVALID;

  bool trimmed = false;

  while ((*in == ' ') || (*in == '\t')) {
    in++;
    trimmed = true;
  }

  size_t len = strlen(in);

  while ((len > 0) &&
         ((in[len - 1] == ' ') || (in[len - 1] == '\t') ||
          (in[len - 1] == '.'))) {
    len--;
    trimmed = true;
  }
  // "name.local" -> "name"
  if ((len > 6) && (strncasecmp(in + len - 6, ".local", 6) == 0)) {
    len -= 6;
    trimmed = true;
    while ((len > 0) && (in[len - 1] == '.'))
      len--;
  }
  if (len == 0)
    return Z2S_MDNS_NAME_INVALID;

  // Check the whole name: ASCII without separators / URL characters, or
  // well-formed UTF-8 (so mbstrnlen() never meets a stray continuation byte).
  for (size_t i = 0; i < len; ) {

    uint8_t c = (uint8_t)in[i];

    if (c < 0x80) {
      if ((c < 0x20) || (c == 0x7F) || strchr(" ./\\:?#@%\"'<>&", c))
        return Z2S_MDNS_NAME_INVALID;
      i++;
      continue;
    }

    size_t n = ((c >= 0xC2) && (c <= 0xDF)) ? 2 :
               ((c >= 0xE0) && (c <= 0xEF)) ? 3 :
               ((c >= 0xF0) && (c <= 0xF4)) ? 4 : 0;

    if ((n == 0) || (i + n > len))
      return Z2S_MDNS_NAME_INVALID;
    for (size_t k = 1; k < n; k++)
      if ((((uint8_t)in[i + k]) & 0xC0) != 0x80)
        return Z2S_MDNS_NAME_INVALID;
    i += n;
  }

  // mbstrnlen() needs a terminated string; the cut is at most 11 bytes, so
  // 32 bytes of input are plenty.
  char tmp[33];
  size_t copy_len = (len < sizeof(tmp) - 1) ? len : sizeof(tmp) - 1;
  memcpy(tmp, in, copy_len);
  tmp[copy_len] = '\0';

  size_t max_bytes = Z2S_MDNS_NAME_MAX_BYTES;
  if (max_bytes > out_size - 1)
    max_bytes = out_size - 1;

  size_t cut = mbstrnlen(tmp, max_bytes);
  if (cut == 0)
    return Z2S_MDNS_NAME_INVALID;

  memcpy(out, tmp, cut);
  out[cut] = '\0';

  if (cut < len)
    return Z2S_MDNS_NAME_SHORTENED;
  return trimmed ? Z2S_MDNS_NAME_TRIMMED : Z2S_MDNS_NAME_OK;
}

/*****************************************************************************/

bool hasTuyaCustomCluster(uint32_t model_id) {
  
  switch (model_id) {
  
    
    case Z2S_DEVICE_DESC_TUYA_QUERY:
    case Z2S_DEVICE_DESC_TUYA_ILLUZONE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_SZLM04U_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_1:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_2:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_228WZH:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS2SA1:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS1SAEPLUS:
    case Z2S_DEVICE_DESC_MOES_SMOKE_DETECTOR_ZSSHMSSD01:
    case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR: 
    case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR_1:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_2:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_3:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_5:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG104PLV:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_MWPS3Z:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T:
    case Z2S_DEVICE_DESC_TUYA_CO_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_CO2_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR_2:
    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_1X3:
    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_2X3:
    case Z2S_DEVICE_DESC_TUYA_3PHASES_ELECTRICITY_METER:
    case Z2S_DEVICE_DESC_TUYA_1PHASE_ELECTRICITY_METER:
    case Z2S_DEVICE_DESC_TUYA_1PHASE_V1_ELECTRICITY_METER:
    case Z2S_DEVICE_DESC_TUYA_3PHASES_V1_ELECTRICITY_METER:
    case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP:
    case Z2S_DEVICE_DESC_TUYA_DIMMER_DOUBLE_SWITCH:
    case Z2S_DEVICE_DESC_TS0601_TRV_SASWELL:
    case Z2S_DEVICE_DESC_TS0601_TRV_ME167:
    case Z2S_DEVICE_DESC_TS0601_TRV_ME168:
    case Z2S_DEVICE_DESC_TS0601_TRV_BECA:
    case Z2S_DEVICE_DESC_TS0601_TRV_MOES:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV601:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV603:
    case Z2S_DEVICE_DESC_TS0601_TRV_GTZ10:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z:
    case Z2S_DEVICE_DESC_TS0601_TRV_TV02:
    case Z2S_DEVICE_DESC_TS0601_TRV_SITERWELL:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV16:
    case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198:
    case Z2S_DEVICE_DESC_TS0601_HY08WE:
    case Z2S_DEVICE_DESC_TS0601_XGFENG:
    case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100:
    case Z2S_DEVICE_DESC_TS0601_MOES_BHT002:
    case Z2S_DEVICE_DESC_TS0601_MOES_ZHTSR:
    case Z2S_DEVICE_DESC_TS0601_BOTR9V:
    case Z2S_DEVICE_DESC_TS0601_EONE_BATB:
    case Z2S_DEVICE_DESC_TS0601_EONE_BATW:
    case Z2S_DEVICE_DESC_TS0601_EONE_230W:
    case Z2S_DEVICE_DESC_TS0601_EONE_E40:
    case Z2S_DEVICE_DESC_TUYA_ON_OFF_VALVE_BATTERY:
    case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR_2:
    case Z2S_DEVICE_DESC_MOES_ALARM:
    case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR:
    case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR_L3:
    case Z2S_DEVICE_DESC_MOES_COVER:
    case Z2S_DEVICE_DESC_CURRYSMARTER_COVER:
    case Z2S_DEVICE_DESC_ZEMISMART_SHADES_DRIVE_MOTOR:
    case Z2S_DEVICE_DESC_TUYA_MB60L_SMART_BLINDS_MOTOR:
    case Z2S_DEVICE_DESC_TUYA_AIR_QUALITY_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_AIR_HOUSEKEEPER:
    case Z2S_DEVICE_DESC_GIEX_SMART_VALVE:
    case Z2S_DEVICE_DESC_TUYA_DUAL_WATER_VALVE:
    case Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_LCD_3_RELAYS:
    case Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS:
    case Z2S_DEVICE_DESC_TUYA_FLOOR_HEATING_BOX_6_ZONES:
    case Z2S_DEVICE_DESC_TUYA_8_RELAYS_DP_CONTROLLER:
    case Z2S_DEVICE_DESC_TUYA_6_RELAYS_DP_CONTROLLER: 
    case Z2S_DEVICE_DESC_TUYA_4_RELAYS_DP_CONTROLLER:
    case Z2S_DEVICE_DESC_TUYA_5_RELAYS_CONTROLLER:
    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_TEMP_PROBE:
    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE:
    case Z2S_DEVICE_DESC_TUYA_RGBWCT_LED_EF00:
    case Z2S_DEVICE_DESC_TUYA_DP_RELAY:
    case Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR:
    case Z2S_DEVICE_DESC_TUYA_HEAT_METER:
    case Z2S_DEVICE_DESC_TS0601_TRV_GTVZB:
    case Z2S_DEVICE_DESC_DP_IR_REMOTE_CONTROL:
    case Z2S_DEVICE_DESC_TUYA_RF_CLONER_8_SLOTS:
      return true;
    default:
      return false;
  }  
}

/*****************************************************************************/
/*****************************************************************************/

bool Z2S_Core::fillZ2SChannelStruct(z2s_device_params_t& z2s_channel) {

  memcpy(&z2s_channel, &_z2s_channel, sizeof(z2s_device_params_t));
  return true;
}

/*****************************************************************************/

// Value restored from the planned-restart snapshot (z2s_values_snapshot.cpp)

#if Z2S_SDK_HAS_SUPLAN
// SupLAN lease of each restored channel before it was shortened. Only
// restored channels are listed, so this stays empty most of the time.
struct Z2S_RestoredLease {
  const Z2S_Core *core;
  uint32_t        prev_s;
};
static std::vector<Z2S_RestoredLease> s_restored_leases;
#endif

void Z2S_Core::setValueRestored(uint32_t remaining_s) {

  _runtime_flags |= Z2S_CORE_RUNTIME_FLAG_VALUE_RESTORED;

#if Z2S_SDK_HAS_SUPLAN
  Supla::Channel *channel = _z2s_element ? _z2s_element->getChannel() : nullptr;
  if (!channel)
    return;

  uint32_t prev_s = channel->getSupLanValidityTimeSec();
  // a lease of 0 means "never expires" - never send 0 here
  uint32_t cap_s = (prev_s == 0) ? remaining_s : 
                   ((remaining_s < prev_s) ? remaining_s : prev_s);
  uint32_t lease_s = (cap_s < 1) ? 1 : cap_s;

  bool listed = false;
  for (auto &entry : s_restored_leases)
    if (entry.core == this) {
      listed = true;
      break;
    }
  if (!listed)
    s_restored_leases.push_back({this, prev_s});

  channel->setSupLanValidityTimeSec(lease_s);
#else
  (void)remaining_s;
#endif
}

void Z2S_Core::clearValueRestoredSlow() {

  _runtime_flags &= ~Z2S_CORE_RUNTIME_FLAG_VALUE_RESTORED;

#if Z2S_SDK_HAS_SUPLAN
  for (auto it = s_restored_leases.begin(); it != s_restored_leases.end();
       ++it) {
    if (it->core == this) {
      Supla::Channel *channel = 
        _z2s_element ? _z2s_element->getChannel() : nullptr;
      if (channel)
        channel->setSupLanValidityTimeSec(it->prev_s);
      s_restored_leases.erase(it);
      break;
    }
  }
#endif
}

/*****************************************************************************/

Z2S_Core *Z2S_Core::getZ2SCoreByChannelIndex(int16_t channel_index) {

  if (channel_index < 0)
    return nullptr;

  auto core_it = Z2S_Cores.begin();

  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_channel_index == channel_index)
      return z2s_core;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

Supla::Element *Z2S_Core::getSuplaElementByChannelNumberAndType(
    uint8_t channel_number, int32_t Supla_channel_type){

  Supla::Element *element = Supla::Element::getElementByChannelNumber(
    channel_number);

  if (element && element->getChannel() &&
      (element->getChannel()->getChannelType() == Supla_channel_type))
    return element;
  else
    return nullptr;
}

/*****************************************************************************/

Z2S_Core *Z2S_Core::getZ2SCoreByChannelNumber(uint8_t channel_number) {

  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Supla_channel == channel_number)
      return z2s_core;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

Z2S_Core *Z2S_Core::getZ2SCoreByZbDeviceId(uint8_t Zb_device_id) {

  auto core_it = Z2S_Cores.begin();

  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Zb_device_id == Zb_device_id)
      return z2s_core;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

Z2S_Core *Z2S_Core::getZ2SCoreByZbDeviceIdAndChannelType(
  uint8_t Zb_device_id, int32_t Supla_channel_type) {

  auto core_it = Z2S_Cores.begin();

  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if ((z2s_core->_z2s_channel.Zb_device_id == Zb_device_id) &&
        (z2s_core->_z2s_channel.Supla_channel_type == Supla_channel_type))
      return z2s_core;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/


Supla::Element *Z2S_Core::getZ2SElementByChannelIndex(int16_t channel_index) {

  if (channel_index < 0)
    return nullptr;

  auto core_it = Z2S_Cores.begin();
  
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_channel_index == channel_index)
      return z2s_core->_z2s_element;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

Supla::Element *Z2S_Core::getZ2SElementByChannelNumber(
  uint8_t channel_number) {

  if (channel_number == GATEWAY_EVENTS_CHANNEL_NUMBER) 
    return &GatewayEventsInstance;

  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Supla_channel == channel_number)
      return z2s_core->_z2s_element;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

Supla::Element *Z2S_Core::getSuplaElementByChannelNumber(
  uint8_t channel_number) {

  if (channel_number == GATEWAY_EVENTS_CHANNEL_NUMBER) 
    return &GatewayEventsInstance;

  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Supla_channel == channel_number) {

      if (z2s_core->_z2s_channel.Supla_channel_type == SUPLA_CHANNELTYPE_HVAC)
        return z2s_core->getHvacPtr(); 
      else  
      return z2s_core->_z2s_element;
    }

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

Supla::Element *Z2S_Core::getZ2SElementByZbDeviceId(uint8_t Zb_device_id) {

  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Zb_device_id == Zb_device_id)
      return z2s_core->_z2s_element;

    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

uint8_t Z2S_Core::updateZ2SChannelsByZbDeviceId(
  uint8_t Zb_device_id, uint8_t rssi_percentage, uint8_t battery_level) {

  uint8_t channels_number = 0;
  uint32_t now_c6_ms = z2s_millis();

  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Zb_device_id == Zb_device_id) {     

      Supla::Channel *channel = z2s_core->_z2s_element->getChannel();

      if (channel) {
        uint32_t timeout_ms = z2s_core->getTimeoutMs();
        uint32_t seen_ms    = z2s_core->_z2s_device
                              ? z2s_core->_z2s_device->getLastSeenMs() : 0;

        // Only mark online if within channel timeout (or if no timeout is set)
        if (seen_ms != 0 &&
            (timeout_ms == 0 || (uint32_t)(now_c6_ms - seen_ms) < timeout_ms)) {
          channel->setStateOnline();
        }

        channel->setBridgeSignalStrength(rssi_percentage);
        if ((battery_level < 0xFF) &&
            ((z2s_core->_z2s_channel.user_data_flags &
              USER_DATA_FLAG_IGNORE_CHANNEL_BATTERY_LEVEL) == 0)) {
          channel->setBatteryLevel(battery_level);
        }
      }
      channels_number++;
    }
    core_it++;
  }
  return channels_number;
}

/*****************************************************************************/

uint8_t Z2S_Core::countZ2SChannelsByZbDeviceId(uint8_t Zb_device_id) {

  uint8_t channels_number = 0;

  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    if ((*core_it)->_z2s_channel.Zb_device_id == Zb_device_id) {
      
      channels_number++;
    }
    core_it++;
  }
  return channels_number;
}

/*****************************************************************************/

int16_t Z2S_Core::getZ2SChannelIndexByChannelNumber(uint8_t channel_number) {

  if (channel_number == GATEWAY_EVENTS_CHANNEL_NUMBER)
    return GATEWAY_EVENTS_CHANNEL_INDEX;

  auto core_it = Z2S_Cores.begin();
  
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Supla_channel == channel_number)
      return z2s_core->_channel_index;

    core_it++;
  }
  return -1;
}

/*****************************************************************************/

uint8_t Z2S_Core::getZ2SChannelNumberByChannelIndex(int16_t channel_index) {

  if (channel_index == GATEWAY_EVENTS_CHANNEL_INDEX)
     return GATEWAY_EVENTS_CHANNEL_NUMBER;

  auto core_it = Z2S_Cores.begin();
  
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_channel_index == channel_index)
      return z2s_core->_z2s_channel.Supla_channel;

    core_it++;
  }
  return 0xFF;
}

/*****************************************************************************/

const char *Z2S_Core::getZ2SChannelNameByChannelNumber(
  uint8_t channel_number) {
    
  if (channel_number == GATEWAY_EVENTS_CHANNEL_NUMBER)
    return gateway_events_channel_name;

  auto core_it = Z2S_Cores.begin();
  
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Supla_channel == channel_number)
      return z2s_core->_z2s_channel.Supla_channel_name;

    core_it++;
  }
  return "missing channel name!";
}

/*****************************************************************************/

const char *Z2S_Core::getZ2SChannelNameByChannelIndex(int16_t channel_index) {
    
  if (channel_index == GATEWAY_EVENTS_CHANNEL_INDEX)
    return gateway_events_channel_name;

  auto core_it = Z2S_Cores.begin();
  
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_channel_index == channel_index)
      return z2s_core->_z2s_channel.Supla_channel_name;

    core_it++;
  }
  return "missing channel name!";
}

/*****************************************************************************/

Supla::Control::SwitchBotRelay *Z2S_Core::getSwitchBotRelayInstance(
  int16_t channel_index, uint8_t channel_number) {

  auto core_it = Z2S_Cores.begin();

  bool core_found = false;
  
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (channel_index < 0) {

      if ((z2s_core->_z2s_channel.Supla_channel == channel_number) &&
          ((z2s_core->_z2s_channel.local_channel_type == 
            LOCAL_CHANNEL_TYPE_SWITCHBOT)))
       return static_cast<
        Supla::Control::SwitchBotRelay *>(z2s_core->_z2s_element);    
    }
    else {

      if ((z2s_core->_channel_index == channel_index) &&
          ((z2s_core->_z2s_channel.local_channel_type == 
            LOCAL_CHANNEL_TYPE_SWITCHBOT)))
        return static_cast<
          Supla::Control::SwitchBotRelay *>(z2s_core->_z2s_element);    
    }
    core_it++;
  }
  return nullptr;
}

/*****************************************************************************/

void Z2S_Core::updateZ2SCoresShortAddress(
  uint16_t prev_addr, uint16_t new_addr){

  auto core_it = Z2S_Cores.begin();

  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.short_addr == prev_addr) {

      z2s_core->_short_addr = new_addr;
      z2s_core->_z2s_channel.short_addr = new_addr;
      z2s_core->saveChannelData();
    }

    core_it++;
  }
}

/*****************************************************************************/

Supla::Control::Z2S_RemoteRelay *Z2S_Core::getRemoteRelayPtr() {
    
  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_REMOTE_RELAY)
    return static_cast<
      Supla::Control::Z2S_RemoteRelay *>(_z2s_element);
  else
    return nullptr;
}

/*****************************************************************************/

Supla::Control::HvacBaseEE *Z2S_Core::getHvacPtr() {

  if (_z2s_channel.Supla_channel_type == SUPLA_CHANNELTYPE_HVAC) {

    Supla::Control::Z2S_TRVInterface *Supla_Z2S_TRVInterface = static_cast<
      Supla::Control::Z2S_TRVInterface *>(_z2s_element);
      
    return Supla_Z2S_TRVInterface->getTRVHvac();
  }
  return nullptr;
}

/*****************************************************************************/

bool Z2S_Core::setMDNSName(const char *mDNS_name) {
  
  if (mDNS_name && strncmp(mDNS_name, "mdns://", 7) == 0) {
    strncpy(_z2s_channel.remote_channel_data.mDNS_name, mDNS_name + 7, 11);
    _z2s_channel.remote_channel_data.mDNS_name[11] = '\0';
    _z2s_channel.remote_channel_data.remote_ip_address = 0;
    return saveChannelData();
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Core::setRemoteIPAddress(uint32_t remote_ip_address, bool save) {
  
  _z2s_channel.remote_channel_data.remote_ip_address = remote_ip_address;

  if (save)          
    return saveChannelData();
  else
    return true;
}

/*****************************************************************************/

bool Z2S_Core::setSuplaRemoteChannel(uint8_t Supla_remote_channel) {

  _z2s_channel.Supla_remote_channel = Supla_remote_channel;
                
  return saveChannelData();
}

/*****************************************************************************/

bool Z2S_Core::setSourceChannel(uint8_t source_channel) {

  _z2s_channel.source_channel = source_channel;
                
  return saveChannelData();
}

/*****************************************************************************/

bool Z2S_Core::setDestinationChannel(uint8_t destination_channel) {

  _z2s_channel.Supla_destination_channel = destination_channel;

  return saveChannelData();
}

/*****************************************************************************/

bool Z2S_Core::isInSeconds() {

  switch (_z2s_channel.Supla_channel_type) {


    case SUPLA_CHANNELTYPE_ACTIONTRIGGER:
      return false;


    default:
      return true;
  }
}

/*****************************************************************************/

bool Z2S_Core::initZ2SChannelExtendedDataCounter() {

  

  if (checkChannelUserDataFlags(USER_DATA_FLAG_EXTENDED_DATA_COUNTER)) {
    
    size_t extended_data_counter_str_len = strnlen(
      _z2s_channel.extended_data_counter, 8);

    if ((extended_data_counter_str_len > 0) &&
        (extended_data_counter_str_len < 8))
      return false;
  }
  sprintf(
    _z2s_channel.extended_data_counter, "EDC_%03u", _channel_index);

  return setChannelUserDataFlags(USER_DATA_FLAG_EXTENDED_DATA_COUNTER, true);
}

/*****************************************************************************/

bool Z2S_Core::setChannelExtendedDataCounter(uint64_t extended_data_counter) {

  
  if (checkChannelUserDataFlags(USER_DATA_FLAG_EXTENDED_DATA_COUNTER)) {
    
    size_t extended_data_counter_str_len = strnlen(
      _z2s_channel.extended_data_counter, 8);

    if ((extended_data_counter_str_len == 0) ||
        (extended_data_counter_str_len == 8))
      return false;

    return Z2S_GatewayPreferences.putULong64(
      _z2s_channel.extended_data_counter, extended_data_counter);
  } 
  else {

    _z2s_channel.data_counter = extended_data_counter;
    return saveChannelData();
  }
}

/*****************************************************************************/

const char *Z2S_Core::getChannelExtendedDataCounterKey() {


  if (checkChannelUserDataFlags(USER_DATA_FLAG_EXTENDED_DATA_COUNTER)) {
    
    size_t extended_data_counter_str_len = strnlen(
        _z2s_channel.extended_data_counter, 8);

    if ((extended_data_counter_str_len == 0) ||
        (extended_data_counter_str_len == 8))
      return invalid_extended_data_counter_key;

    return (const char*)_z2s_channel.extended_data_counter;
  }
  return no_extended_data_counter_key;
}

/*****************************************************************************/

bool Z2S_Core::removeChannelExtendedDataCounter() {

  if (checkChannelUserDataFlags(USER_DATA_FLAG_EXTENDED_DATA_COUNTER)) {
    
    size_t extended_data_counter_str_len = strnlen(
      _z2s_channel.extended_data_counter, 8);

    if ((extended_data_counter_str_len > 0) &&
        (extended_data_counter_str_len < 8))
      Z2S_GatewayPreferences.remove(_z2s_channel.extended_data_counter);

    return clearChannelUserDataFlags(
      USER_DATA_FLAG_EXTENDED_DATA_COUNTER, true);
  }
  return false;
}

/*****************************************************************************/

uint64_t Z2S_Core::getChannelExtendedDataCounter() {

  if (checkChannelUserDataFlags(USER_DATA_FLAG_EXTENDED_DATA_COUNTER)) {
    
    size_t extended_data_counter_str_len = strnlen(
      _z2s_channel.extended_data_counter, 8);

    if ((extended_data_counter_str_len == 0) ||
        (extended_data_counter_str_len == 8))
      return 0;
        
    return Z2S_GatewayPreferences.getULong64(
      _z2s_channel.extended_data_counter);
  }
  else
    return _z2s_channel.data_counter;
}

/*****************************************************************************/

uint16_t getChannelExtendedDataTypeSize(uint8_t extended_data_type) {

  switch (extended_data_type) {


    case CHANNEL_EXTENDED_DATA_TYPE_EM:
      return sizeof(channel_extended_data_em_t);

    
    case CHANNEL_EXTENDED_DATA_TYPE_SB:
      return sizeof(channel_extended_data_sb_t);


    case CHANNEL_EXTENDED_DATA_TYPE_HTTP_BINARY:
      return sizeof(channel_extended_data_http_binary_t);


    default: return 0;
  }
}

/*****************************************************************************/

bool Z2S_Core::loadChannelExtendedData(
    uint8_t extended_data_type, uint8_t *extended_data) {

  size_t channel_edt_size = getChannelExtendedDataTypeSize(extended_data_type);
  if (channel_edt_size == 0) {

    log_e("Unknown channel extended data type");
    return false;
  }

  if (checkChannelUserDataFlags(USER_DATA_FLAG_HAS_EXTENDED_DATA) &&
      (getExtendedDataType() == extended_data_type)) { 

    char file_name_buffer[50] = {};
  
    sprintf(
      file_name_buffer, Z2S_CHANNELS_EXTENDED_DATA_PREFIX_V2, 
      getChannelIndex(), extended_data_type);
  
    if (Z2S_loadFile(file_name_buffer, extended_data, channel_edt_size)) {

      log_i(
        "Loading Zigbee<=>Supla channel extended data from file %s: SUCCESS", 
        file_name_buffer);
    
      return true;
    } 
    else {

      log_i(
        "Loading Zigbee<=>Supla channel extended data from file %s: FAILED", 
        file_name_buffer);
      return false;
    }
  }
  
  log_e("no extended data found");
  
  return false;
}

/*****************************************************************************/

bool Z2S_Core::saveChannelExtendedData(
  uint8_t extended_data_type, uint8_t *extended_data) {

  size_t channel_edt_size = getChannelExtendedDataTypeSize(extended_data_type);

  if (channel_edt_size == 0) {

    log_e("Unknown channel extended data type");
    return false;
  }
  
  char file_name_buffer[50] = {};
  
  sprintf(
    file_name_buffer, Z2S_CHANNELS_EXTENDED_DATA_PREFIX_V2, 
    getChannelIndex(), extended_data_type);
  
if (Z2S_saveFile(file_name_buffer, extended_data, channel_edt_size)) {

    log_i(
      "Saving Zigbee<=>Supla channel extended data in file %s: SUCCESS", 
      file_name_buffer);
    
    if ((getExtendedDataType() != extended_data_type) ||
        !checkChannelUserDataFlags(USER_DATA_FLAG_HAS_EXTENDED_DATA)) {
      setExtendedDataType(extended_data_type);
      return setChannelUserDataFlags(USER_DATA_FLAG_HAS_EXTENDED_DATA, true);
    }
    return true;
  } 
  else {
    
    log_e(
      "Saving Zigbee<=>Supla channel extended data in file %s: FAILED", 
      file_name_buffer);
    
    return false;
  }
}

/*****************************************************************************/

bool Z2S_Core::removeChannelExtendedData(uint8_t extended_data_type) {


  if (checkChannelUserDataFlags(USER_DATA_FLAG_HAS_EXTENDED_DATA) &&
      (getExtendedDataType() == extended_data_type)) { 

    char file_name_buffer[50] = {};
  
    sprintf(
      file_name_buffer, Z2S_CHANNELS_EXTENDED_DATA_PREFIX_V2, 
      getChannelIndex(), extended_data_type);
  
    if (Z2S_deleteFile(file_name_buffer))
      log_i(
        "Removing Zigbee<=>Supla channel extended data file %s: SUCCESS", 
        file_name_buffer);
    else 
      log_e(
        "Removing Zigbee<=>Supla channel extended data file %s: FAILED", 
        file_name_buffer);

    setExtendedDataType(CHANNEL_EXTENDED_DATA_TYPE_NULL);
    return clearChannelUserDataFlags(USER_DATA_FLAG_HAS_EXTENDED_DATA, true);
  }
  log_e("no extended data of type %u found", extended_data_type);
  return false;
}

/*****************************************************************************/

bool Z2S_Core::updateRemoteThermometer(
  uint8_t Supla_channel, uint32_t connected_thermometer_ip_address,
  uint32_t connected_thermometer_channel, uint8_t value_type,
  int32_t connected_thermometer_value) {


  log_i(
    "Supla_channel %u, connected_thermometer_channel %u, value type %u, "
    "connected_thermometer_temperature %lu", Supla_channel, 
    connected_thermometer_channel, value_type, connected_thermometer_value);

  bool second_source = false;
  bool found = false;

  if (Supla_channel > 0x7F) {

    Supla_channel -= 0x80;
    connected_thermometer_channel += 0x80;
    second_source = true;
  }
  
  auto core_it = Z2S_Cores.begin();
    
  while (core_it != Z2S_Cores.end()) {

    auto z2s_core = *core_it;

    if (z2s_core->_z2s_channel.Supla_channel == Supla_channel) {

      if (z2s_core->isRemoteThermometer() &&
          (value_type == RTH_VALUE_TYPE_TEMPERATURE)) {

        
        auto Z2S_RemoteThermometer = static_cast<
          Supla::Sensor::Z2S_RemoteThermometer *>
          (z2s_core->getZ2SElementPtr());
        
        Z2S_RemoteThermometer->setConnectedThermometerTemperature(
          connected_thermometer_ip_address, connected_thermometer_channel,
          connected_thermometer_value);   

        return true;
      }

      if (z2s_core->isVirtualThermHygroMeter()) {

        
        auto Z2S_LocalVirtualThermHygroMeter = static_cast<
          Supla::Sensor::LocalVirtualThermHygroMeter *>
          (z2s_core->getZ2SElementPtr());
        
        switch (value_type) {


          case RTH_VALUE_TYPE_TEMPERATURE: {
  
            Z2S_LocalVirtualThermHygroMeter->setTemp(
              connected_thermometer_value / 100.0);
          } break;


          case RTH_VALUE_TYPE_HUMIDITY: {
  
            Z2S_LocalVirtualThermHygroMeter->setHumi(
              connected_thermometer_value / 100.0);
          } break;
        }    
        return true;
      }

      if (z2s_core->getZbDeviceModelId() == 
            Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT ||
          z2s_core->getZbDeviceModelId() == 
            Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT2) {

        auto Z2S_SNZB02DR2ThermHygroMeter = static_cast<
          Supla::Sensor::Z2S_SNZB02DR2ThermHygroMeter *>
          (z2s_core->getZ2SElementPtr());

        found = true;

        switch (value_type) {


          case RTH_VALUE_TYPE_TEMPERATURE: {

            if (second_source)
              Z2S_SNZB02DR2ThermHygroMeter->setSonoffExternalTemperature2(
              connected_thermometer_value);
            else
              Z2S_SNZB02DR2ThermHygroMeter->setSonoffExternalTemperature(
                connected_thermometer_value);
          } break;


          case RTH_VALUE_TYPE_HUMIDITY: {
            
            if (second_source)
              Z2S_SNZB02DR2ThermHygroMeter->setSonoffExternalHumidity2(
                connected_thermometer_value);
            else
              Z2S_SNZB02DR2ThermHygroMeter->setSonoffExternalHumidity(
                connected_thermometer_value);
          } break;
        }
      }
    }
    core_it++;
  }
  return found;
}

/*****************************************************************************/

bool Z2S_Core::getRemoteAddress(char *address, size_t address_size) {

  const char *mdns_name = getMDNSName();

  if (checkChannelUserDataFlags(USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS) &&
      mdns_name && (mdns_name[0] != '\0')) {
    snprintf(address, address_size, "%s", mdns_name);
    return true;
  }

  const IPAddress ip(getRemoteIPAddress());

  if ((uint32_t)ip == 0)
    return false;

  snprintf(address, address_size, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  return true;
}

/*****************************************************************************/

void Z2S_Core::resendTemperatureHumidityValue(
  uint8_t value_type, int32_t value) {

  if (!Supla::Network::IsReady())
    return;
  
  uint8_t remote_Supla_channel = getSuplaRemoteChannel();
    
  uint8_t remote_address_type = checkChannelUserDataFlags(
    USER_DATA_FLAG_REMOTE_ADDRESS_TYPE_MDNS) ? REMOTE_ADDRESS_TYPE_MDNS : 
    REMOTE_ADDRESS_TYPE_IP4;

  log_i(
    "Resending T/H value: type = %u, address flag = %s, channel = %u,"
    "value = %i", value_type, (remote_address_type == 
    REMOTE_ADDRESS_TYPE_MDNS) ? "MDNS" : "IP4", remote_Supla_channel, value);    

  // the gateway link repeats the value and never waits
  char address[16];

  if (Z2S_remoteLink && Z2S_remoteLink->ready() &&
      getRemoteAddress(address, sizeof(address))) {
    Z2S_remoteLink->th(
      getZ2SChannelNumber(), address, remote_Supla_channel,
      value_type == RTH_VALUE_TYPE_HUMIDITY, value);
    return;
  }
  
  if (remote_address_type == REMOTE_ADDRESS_TYPE_IP4) {
    ip_address = getRemoteIPAddress();
    if (ip_address == IPAddress(0, 0, 0, 0)) {
      uint8_t Supla_channel = getZ2SChannelNumber();
      updateRemoteThermometer(
        remote_Supla_channel, ip_address, Supla_channel, value_type, value);
      return;
    }
  } else {
    // REMOTE_ADDRESS_TYPE_MDNS: use cached IP if available, otherwise resolve
    ip_address = getRemoteIPAddress();
    if (ip_address == IPAddress(0, 0, 0, 0)) {
      ip_address = MDNS.queryHost(getMDNSName(), 500);
      if (ip_address == INADDR_NONE || ip_address == IPAddress(0, 0, 0, 0)) {
        log_e("T/H value forwarding FAILED - mDNS lookup failed");
        return;
      }
      setRemoteIPAddress(ip_address, false);
    }
  }

  bool connected = RemoteThermometer.connect(ip_address, 1234, 500);
  if (!connected && remote_address_type == REMOTE_ADDRESS_TYPE_MDNS) {
    // Re-resolve mDNS in case the remote gateway's IP changed
    ip_address = MDNS.queryHost(getMDNSName(), 500);
    if (ip_address != INADDR_NONE && ip_address != IPAddress(0, 0, 0, 0)) {
      setRemoteIPAddress(ip_address, false);
      connected = RemoteThermometer.connect(ip_address, 1234, 500);
    }
  }

  if (connected) {
    uint8_t cmd_id = (value_type == RTH_VALUE_TYPE_TEMPERATURE) ? 0x10 : 0x11;

    RemoteThermometer.printf(
      "Z2SCMD%02u%03u%03u%08ld\n", cmd_id, remote_Supla_channel,
      getZ2SChannelNumber(), value);
    
    char response[8];
    size_t len = RemoteThermometer.readBytesUntil(
      '\n', response, sizeof(response) - 1);
    response[len] = '\0';

    if (strcmp(response, "OK") == 0) {
      log_i("T/H value forwarded");
    }      
    RemoteThermometer.stop();
  } else {
    log_e("T/H value forwarding FAILED - no connection to remote thermometer");
  }
}

/*****************************************************************************/

bool Z2S_Core::updateLocalRelayParams() {
    
  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_RELAY) {

    Supla::Control::LocalRelay *Supla_LocalRelay = static_cast<
      Supla::Control::LocalRelay *>(_z2s_element);

    Supla_LocalRelay->setPin(_z2s_channel.local_relay_data.gpio_pin);
    Supla_LocalRelay->setHighIsOn(_z2s_channel.local_relay_data.high_is_on);

    return true;
  }
  else
    return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalBinaryParams() {
    
  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_BINARY) {

    Supla::Sensor::LocalBinary *Supla_LocalBinary = static_cast<
      Supla::Sensor::LocalBinary *>(_z2s_element);

    Supla_LocalBinary->setPin(_z2s_channel.local_binary_data.gpio_pin);
    Supla_LocalBinary->setInvertLogic(
      _z2s_channel.local_binary_data.invert_logic);
    Supla_LocalBinary->setPullUp(_z2s_channel.local_binary_data.pull_up);

    return true;
  }
  else
    return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalHvacParams() {
    
  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_HVAC) {

    Supla::Control::LocalHvac *Supla_LocalHvac = static_cast<
      Supla::Control::LocalHvac *>(_z2s_element);

    Supla_LocalHvac->setPin(_z2s_channel.local_hvac_data.gpio_pin);
    Supla_LocalHvac->setHighIsOn(_z2s_channel.local_hvac_data.high_is_on);

    return true;
  }
  else
    return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalHcsr04Params() {
    
  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_HCSR04) {

    Supla::Sensor::LocalHCSR04 *Supla_LocalHcsr04 = static_cast<
      Supla::Sensor::LocalHCSR04 *>(_z2s_element);

    Supla_LocalHcsr04->setTrigPin(_z2s_channel.local_hcsr04_data.trig_pin);
    Supla_LocalHcsr04->setEchoPin(_z2s_channel.local_hcsr04_data.echo_pin);
    Supla_LocalHcsr04->setMinIn(_z2s_channel.local_hcsr04_data.min_in);
    Supla_LocalHcsr04->setMinOut(_z2s_channel.local_hcsr04_data.min_out);
    Supla_LocalHcsr04->setMaxIn(_z2s_channel.local_hcsr04_data.max_in);
    Supla_LocalHcsr04->setMaxOut(_z2s_channel.local_hcsr04_data.max_out);

    return true;
  }
  else
    return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalDs18b20Params() {
    
  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_DS18B20) {

    Supla::Sensor::LocalDS18B20 *Supla_LocalDs18b20 = static_cast<
      Supla::Sensor::LocalDS18B20 *>(_z2s_element);

    Supla_LocalDs18b20->initDS18B20(_z2s_channel.local_ds18b20_data.gpio_pin, 
      _z2s_channel.local_ds18b20_data.sensor_address);
    return true;
  }
  else
    return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalSHT3xParams() {

  if (_z2s_element) {

    auto *sht = static_cast<Supla::Sensor::LocalSHT3x *>(_z2s_element);
    sht->setAddress(getLocalSHT3xAddress());
  }
  return true;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalSHT4xParams() {

  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_SHT4X &&
      _z2s_element) {

    auto *sht4 = static_cast<Supla::Sensor::LocalSHT4x *>(_z2s_element);
    sht4->setAddress(getLocalSHT4xAddress());
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalAdcParams() {

  if (_z2s_element) {

    analogSetPinAttenuation(
      getLocalAdcPin(), (adc_attenuation_t)getLocalAdcAttenuation());
  }
  return true;
}
/*****************************************************************************/

bool Z2S_Core::updateLocalPwmParams() {

  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_PWM &&
      _z2s_element) {

    auto *pwm = static_cast<Supla::Control::LocalPWM *>(_z2s_element);
    pwm->setupPWM();
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalBH1750Params() {

  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_BH1750 &&
      _z2s_element) {

    auto *bh = static_cast<Supla::Sensor::LocalBH1750 *>(_z2s_element);
    bh->setAddress(getLocalBH1750Address());
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalMAX44009Params() {

  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_GPIO_MAX44009 &&
      _z2s_element) {

    auto *mx = static_cast<Supla::Sensor::LocalMAX44009 *>(_z2s_element);
    mx->setAddress(getLocalMAX44009Address());
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalI2CGroupParams() {

  if (!_z2s_element)
    return false;

  switch (_z2s_channel.local_channel_type) {

    case LOCAL_CHANNEL_TYPE_I2C_BME280:
    case LOCAL_CHANNEL_TYPE_I2C_BME680:
    case LOCAL_CHANNEL_TYPE_I2C_SCD4X:
    case LOCAL_CHANNEL_TYPE_I2C_AHTX0:
    case LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280:
      static_cast<Supla::Sensor::LocalI2CGroupTH *>(
        _z2s_element)->reinitSensor();
      return true;

    case LOCAL_CHANNEL_TYPE_I2C_BMP280:
      static_cast<Supla::Sensor::LocalI2CGroupThermometer *>(
        _z2s_element)->reinitSensor();
      return true;

    default:
      return false;
  }
}

/*****************************************************************************/

Z2S_Core *Z2S_Core::getLocalGroupMainCore(uint8_t group_id) {

  if (group_id < LOCAL_GROUP_ID_FIRST)
    return nullptr;

  for (Z2S_Core *core : Z2S_Cores) {

    if (core && (core->getLocalGroupId() == group_id) &&
        (core->getChannelSubId() == LOCAL_I2C_GROUP_SID_MAIN) &&
        core->isLocalI2CGroupType())
      return core;
  }
  return nullptr;
}

/*****************************************************************************/

uint8_t Z2S_Core::findFreeLocalGroupId() {

  uint16_t used_mask = 0;

  for (Z2S_Core *core : Z2S_Cores) {

    uint8_t group_id = core ? core->getLocalGroupId() : 0;
    if (group_id)
      used_mask |= (1 << (group_id - LOCAL_GROUP_ID_FIRST));
  }

  for (uint8_t i = 0; i < LOCAL_GROUP_IDS_NUMBER; i++) {

    if (!(used_mask & (1 << i)))
      return LOCAL_GROUP_ID_FIRST + i;
  }
  return 0;
}

/*****************************************************************************/

bool Z2S_Core::updateCalculatedGpmParams() {

  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_CALC_GPM &&
      _z2s_element) {

    auto *cgpm = static_cast<Supla::Sensor::CalculatedGPM *>(_z2s_element);
    cgpm->onParamsUpdated(true);
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Core::updateLocalVirtualRelayParams() {

  if (_z2s_channel.local_channel_type == LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY &&
      _z2s_element) {

    auto *vrelay =
      static_cast<Supla::Control::LocalVirtualRelay *>(_z2s_element);
    vrelay->configureRelayFunction();
    return true;
  }
  return false;
}

/*****************************************************************************/

/*****************************************************************************/

/*                          Z2S_Device                                       */

/*****************************************************************************/

Z2S_Device *Z2S_Device::getZ2SDeviceByDeviceIndex(int16_t device_index) {

  if (device_index < 0)
    return nullptr;

  for (Z2S_Device *device : Z2S_Devices) {

    if (device->getDeviceIndex() == device_index)
      return device;
  }
  return nullptr;
}

/*****************************************************************************/

Z2S_Device *Z2S_Device::getZ2SDeviceByShortAddress(uint16_t short_addr) {

  for (Z2S_Device *device : Z2S_Devices) {

    if (device->getDeviceShortAddress() == short_addr)
      return device;
  }
  return nullptr;
}

/*****************************************************************************/

Z2S_Device *Z2S_Device::getZ2SDeviceByIeeeAddress(
  esp_zb_ieee_addr_t ieee_addr) {

  for (Z2S_Device* device : Z2S_Devices) {
    
    if (std::memcmp(device->getDeviceIeeeAddress(), ieee_addr, 
          sizeof(esp_zb_ieee_addr_t)) == 0) {
            
      return device;
    }
  }
  return nullptr;
}

/*****************************************************************************/

bool Z2S_Device::hasZbDevice(uint32_t desc_id) {

  for (Z2S_Device *device : Z2S_Devices) {

    if ((device->getRecordId() > 0) && 
        (device->getDeviceDescId() == desc_id)) {
      
      return true;
    }
  }
  return false;
}

/*****************************************************************************/

void Z2S_Device::syncDeviceDescFlags(uint32_t devices_desc_slot) {

  if (devices_desc_slot >= Z2S_DEVICES_DESC_COUNT)
    return;

  uint32_t desc_flags =
    Z2S_DEVICES_DESC[devices_desc_slot].z2s_device_config_flags;

  uint32_t user_flags = getUserDataFlags();

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_TUYA_REJOIN_QUERY)
    user_flags |= ZBD_USER_DATA_FLAG_TUYA_QUERY_AFTER_REJOIN;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_TUYA_MCU_VERSION)
    user_flags |= ZBD_USER_DATA_FLAG_TUYA_MCU_VERSION_REQUEST;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_TUYA_FORCE_TIME_SYNC)
    user_flags |= ZBD_USER_DATA_FLAG_TUYA_FORCE_TIME_SYNC;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_TUYA_USE_SEND_DATA)
    user_flags |= ZBD_USER_DATA_FLAG_TUYA_USE_SEND_DATA;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_IAS_ZONE_REJOIN_QUERY)
    user_flags |= ZBD_USER_DATA_FLAG_IAS_ZONE_STATUS_QUERY_AFTER_REJOIN;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_ON_OFF_REJOIN_QUERY)
    user_flags |= ZBD_USER_DATA_FLAG_ON_OFF_STATE_QUERY_AFTER_REJOIN;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_REBIND_AFTER_REJOIN)
    user_flags |= ZBD_USER_DATA_FLAG_REBIND_AFTER_REJOIN;

  if (desc_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_CONFIGURE_AFTER_REJOIN)
    user_flags |= ZBD_USER_DATA_FLAG_CONFIGURE_AFTER_REJOIN;

  setUserDataFlags(user_flags, false);
}

/*****************************************************************************/

void Z2S_Device::syncDeviceDescFlags() {

  uint32_t user_flags = getUserDataFlags();

  user_flags &= ~(
    ZBD_USER_DATA_FLAG_TUYA_QUERY_AFTER_REJOIN |
    ZBD_USER_DATA_FLAG_TUYA_MCU_VERSION_REQUEST |
    ZBD_USER_DATA_FLAG_TUYA_FORCE_TIME_SYNC |
    ZBD_USER_DATA_FLAG_TUYA_USE_SEND_DATA |
    ZBD_USER_DATA_FLAG_IAS_ZONE_STATUS_QUERY_AFTER_REJOIN |
    ZBD_USER_DATA_FLAG_ON_OFF_STATE_QUERY_AFTER_REJOIN |
    ZBD_USER_DATA_FLAG_REBIND_AFTER_REJOIN |
    ZBD_USER_DATA_FLAG_CONFIGURE_AFTER_REJOIN
  );
  setUserDataFlags(user_flags, false);

  int32_t desc_idx = Z2S_findDeviceDescIdxById(getDeviceDescId());
  if (desc_idx >= 0) {
    syncDeviceDescFlags(static_cast<uint32_t>(desc_idx));
  }

  uint32_t list_idx = getDevicesListIdx();
  if (list_idx < Z2S_DEVICES_LIST_COUNT) {
    uint8_t ep_count = Z2S_DEVICES_LIST[list_idx].z2s_device_endpoints_count;
    for (uint8_t ep_i = 0; ep_i < ep_count; ++ep_i) {
      z2s_resolved_endpoint_t ep = {};
      if (Z2S_resolveDeviceEndpointByIndex(list_idx, ep_i, ep) &&
          ep.desc_id != Z2S_DEVICE_DESC_NULL) {
        int32_t ep_desc_idx = Z2S_findDeviceDescIdxById(ep.desc_id);
        if (ep_desc_idx >= 0) {
          syncDeviceDescFlags(static_cast<uint32_t>(ep_desc_idx));
        }
      }
    }
  }
}

/*****************************************************************************/

bool Z2S_Device::updateDeviceUidIdx(
  const char *manufacturer_name, const char *model_name) {

  int32_t list_idx = -1;

  if ((manufacturer_name == nullptr) || (model_name == nullptr)) {
    list_idx = Z2S_findDeviceListIdxByUid(getDeviceUid());
  } else {
    list_idx = Z2S_findDeviceListIdxByManufacturerAndModel(
      manufacturer_name, model_name);
    if (list_idx >= 0) {
      setDeviceUid(Z2S_DEVICES_LIST[list_idx].z2s_device_uid, false);
    }
  }

  if (list_idx < 0) {
    setDevicesListIdx(0, false);
    return false;
  }

  setDevicesListIdx(static_cast<uint32_t>(list_idx), false);
  syncDeviceDescFlags();

  log_i(
    "Manufacturer name: %s, model name: %s, device uid = %lu, "
    "devices list index = %lu",
    manufacturer_name ? manufacturer_name : getManufacturerName(),
    model_name ? model_name : getModelName(),
    getDeviceUid(), getDevicesListIdx());

  return true;
}

/*****************************************************************************/

const char* Z2S_Device::getManufacturerName() {

  switch (getRecordId()) {

    case 1: 
    case 2:
      return "Critical error - report to @vajera!";

    case 3: {
      uint32_t idx = getDevicesListIdx();
      return (idx < Z2S_DEVICES_LIST_COUNT)
               ? Z2S_DEVICES_LIST[idx].manufacturer_name
               : "Unknown";
    }
  }
  return "Invalid device id!";
}

/*****************************************************************************/

bool Z2S_Device::hasManufacturerName(const char *manufacturer_name) {

  if (!manufacturer_name)
    return false;

  switch (getRecordId()) {

    case 1: 
    case 2:
      return false;

    case 3: {
      uint32_t idx = getDevicesListIdx();
      return (idx < Z2S_DEVICES_LIST_COUNT) &&
             (strcmp(Z2S_DEVICES_LIST[idx].manufacturer_name,
                     manufacturer_name) == 0);
    }
  }
  return false;
}

/*****************************************************************************/

const char* Z2S_Device::getModelName() {

  switch (getRecordId()) {

    case 1: 
    case 2:
      return "Critical error - report to @vajera!";

    case 3: {
      uint32_t idx = getDevicesListIdx();
      return (idx < Z2S_DEVICES_LIST_COUNT)
               ? Z2S_DEVICES_LIST[idx].model_name
               : "Unknown";
    }
  }
  return "Invalid device id!";
}

/*****************************************************************************/

bool Z2S_Device::isModelName(const char *zb_device_name) {

  if (!zb_device_name)
    return false;

  switch (getRecordId()) {

    case 1: 
    case 2:
      return false;

    case 3: {
      uint32_t idx = getDevicesListIdx();
      return (idx < Z2S_DEVICES_LIST_COUNT) &&
             (strcmp(zb_device_name,
                     Z2S_DEVICES_LIST[idx].model_name) == 0);
    }
  }
  return false;
}

/*****************************************************************************/

bool Z2S_Device::isAdvancedDevice() {
      
  switch (getDeviceDescId()) {


    case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE:
    case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE:
    case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR:
    case Z2S_DEVICE_DESC_MOES_ALARM:

      return true;


    default:
      return false;
  }
}

/*****************************************************************************/

bool Z2S_Device::hasTuyaCustomCluster() {
  
  return ::hasTuyaCustomCluster(getDeviceDescId());  
}

/*****************************************************************************/

bool Z2S_Device::isIrRemote() {

  switch (getDeviceDescId()) {

    case Z2S_DEVICE_DESC_IR_REMOTE_CONTROL:
    case Z2S_DEVICE_DESC_DP_IR_REMOTE_CONTROL:
    case Z2S_DEVICE_DESC_MOES_IR_REMOTE_CONTROL:

      return true;


    default:

      return false;
  }
}

/*****************************************************************************/
/*****************************************************************************/
/*****************************************************************************/
/*****************************************************************************/
/*****************************************************************************/
/*****************************************************************************/
