#include <SuplaDevice.h>

#include <supla/storage/config.h>
#include <supla/storage/storage.h>

#include <supla/control/virtual_relay.h>
#include <supla/sensor/virtual_thermometer.h>

#include <supla/condition.h>
#include <Z2S_sdk_features.h>

#include <Z2S_control/Z2S_virtual_relay.h>
#include <Z2S_control/Z2S_virtual_relay_scene_switch.h>
#include <Z2S_control/dimmer_input_interface.h>
#include <Z2S_control/Z2S_remote_relay.h>
#include <Z2S_sensor/Z2S_remote_thermometer.h>

#include "z2s_devices_table.h"
#include "z2s_device_iaszone.h"
#include "z2s_device_virtual_relay.h"
#include "z2s_device_electricity_meter.h"
#include "z2s_device_hvac.h"
#include "z2s_device_dimmer.h"
#include "z2s_device_rgb.h"
#include "z2s_device_rgbcct.h"
#include "z2s_device_temphumidity.h"
#include "z2s_device_pressure.h"
#include "z2s_device_tuya_custom_cluster.h"
#include "z2s_device_salus_custom_cluster.h"
#include "z2s_device_general_purpose_measurement.h"
#include "z2s_device_general_purpose_meter.h"
#include "z2s_device_action_trigger.h"
#include "z2s_device_virtual_valve.h"
#include "z2s_little_fs.h"
#include "z2s_device_local_action_handler.h"
#include "z2s_web_gui.h"

/*****************************************************************************/

portMUX_TYPE Z2S_globalMutex = portMUX_INITIALIZER_UNLOCKED;

extern uint8_t _rebuild_Supla_channels_on_start;

uint8_t z2s_actions_index_table[Z2S_ACTIONS_MAX_NUMBER / 8] = {};

uint8_t z2s_pushover_messages_index_table[
  Z2S_PUSHOVER_MESSAGES_MAX_NUMBER / 8] = {};

char GatewayMDNSLocalName[12] = "Z2S_gateway";

Preferences Z2S_GatewayPreferences;

bool force_leave_global_flag = false;

static uint32_t Styrbar_timer = 0;
static bool     Styrbar_ignore_button_1 = false;

static int8_t cmd_dir = -1;

void (*_on_Tuya_custom_cluster_receive)
  (uint8_t command_id, uint16_t payload_size, uint8_t *payload_data) = nullptr;

/*****************************************************************************/

template <typename T>
T readAttr(const esp_zb_zcl_attribute_t *attribute, size_t offset = 0) {
  T val{};
  if (!attribute || !attribute->data.value) {
    return val;
  }
  const uint8_t *raw_ptr = static_cast<const uint8_t *>(
    attribute->data.value) + offset;
  memcpy(&val, raw_ptr, sizeof(T));
  return val;
}

/*****************************************************************************/

class Z2S_Condition;

// true only while Z2S_initSuplaActions() loads the saved actions at boot:
// conditions are primed from restored values only there, never when the
// user adds or edits an action later
static bool s_boot_actions_loading = false;

/*****************************************************************************/

void no_channel_found_error_func(char *ieee_addr_str) {

  log_e("No channel found for address %s", ieee_addr_str);
}

/*****************************************************************************/

void no_channel_found_error_func(uint16_t short_addr) {

  log_e("No channel found for address 0x%04X", short_addr);
}

/*****************************************************************************/

void ieee_addr_to_str(char *ieee_addr_str, esp_zb_ieee_addr_t ieee_addr) {

  sprintf_P(
    ieee_addr_str, PSTR("%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X"), 
    ieee_addr[7], ieee_addr[6], ieee_addr[5], ieee_addr[4], ieee_addr[3], 
    ieee_addr[2], ieee_addr[1], ieee_addr[0]);
}

/*****************************************************************************/

void devices_table_full_error_func() {
  log_e("Channels table full");
}

/*****************************************************************************/

uint32_t Z2S_getChannelsTableSize() {
  
  if (Z2S_initLittleFs()) {

    uint32_t _z2s_channels_table_size = Z2S_getFileSize(
      Z2S_CHANNELS_TABLE_ID_V2, false);

    if (_z2s_channels_table_size == 0)
      _z2s_channels_table_size = Z2S_getFileSize(
      Z2S_CHANNELS_TABLE_BACKUP_ID_V2, false);

    Z2S_endLittleFs();
    return _z2s_channels_table_size;
  }
  return 0;
}

/*****************************************************************************/

uint8_t Z2S_findFirstFreeChannelsTableSlot(uint8_t start_slot) {

  int16_t free_channel_index = elementsStorage.findFreeIndex(
    Z2S_CHANNELS_MAX_NUMBER);

  if (free_channel_index < 0)
    return 0xFF;

  return static_cast<uint8_t>(free_channel_index);
}

/*****************************************************************************/

uint8_t Z2S_findFirstFreeLocalActionHandlerId(uint8_t start_slot) {
  
  for (uint16_t candidate = Z2S_CHANNELS_MAX_NUMBER + start_slot;
       candidate < 0xFE; candidate++) {

    if (Z2S_Core::getZ2SCoreByChannelNumber(candidate) == nullptr) {
      
      return static_cast <uint8_t>(candidate);
    }
  }
  return 0xFF;
}

/*****************************************************************************/

void Z2S_printChannelsTableSlots(bool toTelnet) {
  
  
  const static char *log_line = "This function is no longer supported!";

  log_i_telnet2((char *)log_line, toTelnet);
}

/*****************************************************************************/

Supla::Element* Z2S_findZ2SElement(
  uint16_t short_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id) {

  log_i (
    "short address 0x%04X, endpoint 0x%02X, cluster 0x%04X, channel type "
    "0x%04X, sub id %02d", short_addr, endpoint, cluster, channel_type, 
    sub_id);
    
  auto core_it = Z2S_Cores.begin();
  while (core_it != Z2S_Cores.end()) {

    Z2S_Core *z2s_core = *core_it;
    core_it++;

    if ((z2s_core->getChannelShortAddress() == short_addr) &&
        ((endpoint < 0) || (z2s_core->getChannelEndpoint() == endpoint)) &&
        ((channel_type < 0) || 
          (z2s_core->getZ2SChannelType() == channel_type)) &&
        ((sub_id < 0) || (z2s_core->getChannelSubId() == sub_id) ||
         (z2s_core->getChannelUserDataFlags() &
          USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0))) {

      if (z2s_core->getChannelUserDataFlags() &
          USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0) {

        virtual_button_data_t virtual_button_data = {};

        if (getVirtualButtonNumber(
              virtual_button_data, z2s_core->getChannelEndpoint(),
              z2s_core->getChannelClusterId(), z2s_core->getChannelModelId(),
              sub_id) && (z2s_core->getChannelSubId() == 
            virtual_button_data.button_id + 0x40)) {

          return z2s_core->getZ2SElementPtr();
        }
        continue;
      }
      return z2s_core->getZ2SElementPtr();
    }
  }
  log_e("Supla element not found!");
  return nullptr;
}

/*****************************************************************************/

Z2S_Core *Z2S_findZ2SCore(
  esp_zb_ieee_addr_t ieee_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id) {

  log_i ("sub id %d", sub_id);
    
  auto core_it = Z2S_Cores.begin();
  while (core_it != Z2S_Cores.end()) {

    Z2S_Core *z2s_core = *core_it;
    core_it++;

    if ((memcmp(
          z2s_core->getChannelIeeeAddress(), ieee_addr, 
          sizeof(esp_zb_ieee_addr_t)) == 0) &&
        ((endpoint < 0) || (z2s_core->getChannelEndpoint() == endpoint)) &&
        ((channel_type < 0) || 
          (z2s_core->getZ2SChannelType() == channel_type)) &&
        ((sub_id < 0) || (z2s_core->getChannelSubId() == sub_id) ||
         (z2s_core->getChannelUserDataFlags() &
          USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0))) {

      if (sub_id < 0)
        return z2s_core;

      if (z2s_core->checkChannelUserDataFlags(
            USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0)) {

        virtual_button_data_t virtual_button_data = {};

        if (getVirtualButtonNumber(
              virtual_button_data, z2s_core->getChannelEndpoint(),
              z2s_core->getChannelClusterId(), z2s_core->getChannelModelId(),
              sub_id)) {
          if ((z2s_core->getChannelSubId() == virtual_button_data.button_id +
               0x40) && (z2s_core->getButtonFlags() & 
               virtual_button_data.button_action_trigger_flag)) {
            return z2s_core;
          }
          else
            continue;
        }
        else
          continue;
      }
      return z2s_core;
    }
  }
  //log_e("Z2S Core not found (0x%04X/0x%02X)",short_addr, endpoint);
  return nullptr;
}

/*****************************************************************************/

Z2S_Core *Z2S_findZ2SCore(
  uint16_t short_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id) {

  log_i ("sub id %d", sub_id);
    
  auto core_it = Z2S_Cores.begin();
  while (core_it != Z2S_Cores.end()) {

    Z2S_Core *z2s_core = *core_it;
    core_it++;

    if ((z2s_core->getChannelShortAddress() == short_addr) &&
        ((endpoint < 0) || (z2s_core->getChannelEndpoint() == endpoint)) &&
        ((channel_type < 0) || 
          (z2s_core->getZ2SChannelType() == channel_type)) &&
        ((sub_id < 0) || (z2s_core->getChannelSubId() == sub_id) ||
         (z2s_core->getChannelUserDataFlags() &
          USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0))) {

      if (z2s_core->checkChannelUserDataFlags(
            USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0)) {

        virtual_button_data_t virtual_button_data = {};

        if (getVirtualButtonNumber(
              virtual_button_data, z2s_core->getChannelEndpoint(),
              z2s_core->getChannelClusterId(), z2s_core->getChannelModelId(),
              sub_id))
          if (z2s_core->getChannelSubId() == 
              virtual_button_data.button_id + 0x40)
            return z2s_core;
          else
            continue;
        else
          continue;
      }
      return z2s_core;
    }
  }
  log_e("Z2S Core not found (0x%04X/0x%02X)", short_addr, endpoint);
  return nullptr;
}

/*****************************************************************************/

Supla::Element *Z2S_findZ2SElementV2(
  uint16_t short_addr, int16_t endpoint, uint16_t cluster, 
  int32_t channel_type, int8_t sub_id, uint32_t channel_flags) {

  log_i (
    "short address 0x%04X, endpoint 0x%02X, cluster 0x%04X, channel type "
    "0x%04X, sub id %02d", short_addr, endpoint, cluster, channel_type, 
    sub_id);
    
  auto core_it = Z2S_Cores.begin();
  while (core_it != Z2S_Cores.end()) {

    Z2S_Core *z2s_core = *core_it;
    core_it++;

    if ((z2s_core->getChannelShortAddress() == short_addr) &&
        ((endpoint < 0) || (z2s_core->getChannelEndpoint() == endpoint)) &&
        ((channel_type < 0) || 
          (z2s_core->getZ2SChannelType() == channel_type)) &&
        ((sub_id < 0) || (z2s_core->getChannelSubId() == sub_id)) &&
         (z2s_core->getChannelUserDataFlags() & channel_flags)) {

      return z2s_core->getZ2SElementPtr();
    }
  }
  log_e("Supla element not found!");
  return nullptr;
}

/*****************************************************************************/

void Z2S_setChannelData(
  Z2S_Core *z2s_core, zbg_device_params_t *device, uint8_t channel_index, 
  uint8_t Supla_channel, int32_t Supla_channel_type, int8_t sub_id, 
  const char *name, uint32_t func, uint8_t secondary_channel) {

    z2s_core->setChannelIndex(channel_index);
    z2s_core->initChannelData();
    z2s_core->setChannelIeeeAddress(device->ieee_addr);
    z2s_core->setChannelShortAddress(device->short_addr);
    z2s_core->setChannelEndpoint(device->endpoint);
    z2s_core->setChannelClusterId(device->cluster_id);
    z2s_core->setChannelModelId(device->model_id);
    z2s_core->setZ2SChannelNumber(Supla_channel);
    z2s_core->setZ2SChannelType(Supla_channel_type);
    z2s_core->setZ2SLocalChannelType(0);
    z2s_core->setZ2SSecondaryChannelNumber(secondary_channel);
    z2s_core->setZ2SChannelFunction(func);
    z2s_core->setZ2SChannelName(name, false);
    z2s_core->setChannelSubId(sub_id);
    z2s_core->setExtendedDataType(CHANNEL_EXTENDED_DATA_TYPE_NULL);
    z2s_core->setZbDeviceId(device->zb_device_id);

    z2s_core->saveChannelData();
}

/*****************************************************************************/

void Z2S_setLocalChannelData(
  Z2S_Core *z2s_core, uint8_t channel_index, uint8_t Supla_channel, 
  int8_t sub_id, const char *name, uint32_t func, uint8_t secondary_channel,
  uint8_t local_channel_type, uint8_t local_channel_func, 
  uint8_t logic_operator, bool save) {
    
  z2s_core->setChannelIndex(channel_index);
  z2s_core->initChannelData();
  z2s_core->setChannelModelId(Z2S_DEVICE_DESC_LOCAL_ACTION_HANDLER);
  z2s_core->setZ2SChannelNumber(Supla_channel);
  z2s_core->setZ2SChannelType(SUPLA_CHANNELTYPE_LOCALCHANNEL);
  z2s_core->setZ2SLocalChannelType(local_channel_type);
  z2s_core->setZ2SLocalChannelFunc(local_channel_func, false);
  if (local_channel_type == LOCAL_CHANNEL_TYPE_ACTION_HANDLER)
    z2s_core->setLogicOperator(logic_operator, false);
  z2s_core->setZ2SSecondaryChannelNumber(secondary_channel);
  z2s_core->setZ2SChannelFunction(func);
  z2s_core->setZ2SChannelName(name, false);
  z2s_core->setChannelSubId(sub_id);
  z2s_core->setExtendedDataType(CHANNEL_EXTENDED_DATA_TYPE_NULL);
  z2s_core->setZbDeviceId(0xFF);

  if (save)
    z2s_core->saveChannelData();
}
/*****************************************************************************/

bool Z2S_removeChannel(int16_t channel_number_slot) {

  if (channel_number_slot == GATEWAY_EVENTS_CHANNEL_INDEX)
    return false;

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_number_slot);

  if (z2s_core) {

    z2s_core->removeChannelExtendedData(z2s_core->getExtendedDataType());
    
    Z2S_removeChannelActions(z2s_core->getZ2SChannelNumber(), false); 
    
    z2s_core->removeChannelExtendedDataCounter();

    elementsStorage.remove(channel_number_slot);

    // erase the channel's Supla config keys (function, change flags,
    // correction, AT/binary config...) - a channel that later reuses this
    // number must not inherit them
    if (z2s_core->isHvacChannel())
      z2s_core->getHvacPtr()->purgeConfig();
    z2s_core->getZ2SElementPtr()->purgeConfig();
    if (Supla::Storage::ConfigInstance())
      Supla::Storage::ConfigInstance()->saveWithDelay(1000);

    Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());

    if (z2s_core->isHvacChannel())
      delete z2s_core->getHvacPtr();

    delete z2s_core->getZ2SElementPtr();
  
    if (!Supla::Storage::IsStateStorageValid()) {
              
      Supla::Storage::WriteStateStorage();
    }
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_setChannelFlags(
  int16_t channel_number_slot, uint32_t flags_to_set,bool save_table) {

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_number_slot);

  if (z2s_core) {
    log_i("CORE present!");
  }
  else
    return false;

  return z2s_core->setChannelUserDataFlags(flags_to_set, save_table);
}

/*****************************************************************************/

bool Z2S_clearChannelFlags(
  int16_t channel_number_slot, uint32_t flags_to_clear, bool save_table) {

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_number_slot);

  if (z2s_core) {
    log_i("CORE present!");
  }
  else
    return false;

  return z2s_core->clearChannelUserDataFlags(flags_to_clear, save_table);
}

/*****************************************************************************/

bool Z2S_checkChannelFlags(
  int16_t channel_number_slot, uint32_t flags_to_check) {

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_number_slot);

  return z2s_core->checkChannelUserDataFlags(flags_to_check);
}

/*****************************************************************************/

uint8_t updateChannelDesc(
  uint16_t channel_index, z2s_device_params_t &z2s_channel_params) {

  uint8_t update_result = 0;
  Z2S_Device *device = nullptr;

  if (z2s_channel_params.valid_record &&
      (z2s_channel_params.local_channel_type == 0)) {

    device = Z2S_Device::getZ2SDeviceByIeeeAddress(
      z2s_channel_params.ieee_addr);

    if (device == nullptr) {
      log_e(
        "missing ZigBee device for channel index %u - removing orphaned "
        "channel", channel_index);
      elementsStorage.remove(channel_index);
      return 4;
    }

    uint8_t new_Zb_device_id = device->getDeviceIndex();

    if (z2s_channel_params.Zb_device_id != new_Zb_device_id) {
      z2s_channel_params.Zb_device_id = new_Zb_device_id;
      update_result |= 1;
    }

    if (device->getDeviceUid() == 0) {
      log_e(
        "Unknown ZigBee device couldn't be restored - removing device #%u"
        " and element #%u", new_Zb_device_id, channel_index);

      Z2S_removeZbDevice(new_Zb_device_id);
      elementsStorage.remove(channel_index);
      return 4;
    }

    uint32_t devices_list_idx = device->getDevicesListIdx();
    const auto &z2s_device_list = Z2S_DEVICES_LIST[devices_list_idx];
    uint32_t device_desc_id = z2s_device_list.z2s_device_desc_id;

    if (device->getDeviceDescId() != device_desc_id) {
      log_i(
        "Zb device model id mismatch, changing from 0x%04X to 0x%04X",
        device->getDeviceDescId(), device_desc_id);

      device->setDeviceDescId(device_desc_id, false);
      device->syncDeviceDescFlags();
      update_result |= 2;
    }

    z2s_resolved_endpoint_t resolved_ep = {};
    if (Z2S_resolveDeviceEndpointById(
          devices_list_idx, z2s_channel_params.endpoint, resolved_ep)) {

      if (z2s_channel_params.model_id != resolved_ep.desc_id) {
        log_i(
          "Channel model id mismatch, changing from %lu to %lu",
          z2s_channel_params.model_id, resolved_ep.desc_id);

        z2s_channel_params.model_id = resolved_ep.desc_id;
        update_result |= 1;
      }
    }
  }

  if (update_result & 1) {
    elementsStorage.save(channel_index, z2s_channel_params);
  }

  if (update_result & 2) {
    device->saveDeviceData();
  }

  return update_result;
}

/*****************************************************************************/

static uint8_t gateway_events_legacy_channel = 0;

bool Z2S_loadChannelsTable() {

  
  uint32_t z2s_channels_table_size =  Z2S_getChannelsTableSize(); 

  log_i("Z2S_getChannelsTableSize 0x%04X", z2s_channels_table_size);

  if (z2s_channels_table_size == 0) {

    log_i(
      "No legacy channels table found - loading elements index table!");

      uint8_t z2s_elements_index_table[Z2S_ELEMENTS_MAX_NUMBER / 8] = {};

    if (Z2S_getFileSize(Z2S_ELEMENTS_INDEX_TABLE_V2, false) &&
        Z2S_loadIndexTable(z2s_elements_index_table, 
        sizeof(z2s_elements_index_table), Z2S_ELEMENTS_INDEX_TABLE_V2, 
        false)) {

      log_i(
        "Elements index table version 2.0 found and loaded - converting "
        "elements!");

      z2s_device_params_t z2s_channel_params = {};

      bool save_success = true;

      for (uint16_t element_index = 0; 
           element_index < Z2S_ELEMENTS_MAX_NUMBER; element_index++) {

        if (checkIndexTablePosition(
              z2s_elements_index_table, element_index, 
              Z2S_ELEMENTS_MAX_NUMBER) &&
            Z2S_loadObject(element_index, Z2S_ELEMENTS_PREFIX_V2, 
              (uint8_t*)&z2s_channel_params, sizeof(z2s_device_params_t))) {

          log_i("legacy element (%u) loaded", element_index);
          
          bool element_save_success = elementsStorage.save(
            element_index, z2s_channel_params);
          
          if (element_save_success)
            Z2S_removeObject(element_index, Z2S_ELEMENTS_PREFIX_V2);

          save_success = save_success && element_save_success;
        }
      }
      if (save_success && Z2S_deleteFile(Z2S_ELEMENTS_INDEX_TABLE_V2))
        log_i(
          "Elements index table version 2.0 converted and deleted!");
    }
      
    if (!elementsStorage.loadIndexTable())
    {
      log_e(
        "Unrecoverable error encountered while loading/creating elements "
        "index table! Entering config mode!");
      return false;
    }
    return true; 
  } 

  if (z2s_channels_table_size != 0x3C00) { //1.5-164-02/09/26

    log_e(
      "Unsupported table size detected (0x%04X) ! Entering config mode!",
      z2s_channels_table_size);
    return false;
  }  

  size_t file_offset = 0;
  z2s_device_params_t z2s_channel_params;
      
  uint8_t lah_counter = Z2S_CHANNELS_MAX_NUMBER;
  uint8_t ch_counter = 0;

  for (uint8_t channels_index = 0; 
       channels_index < Z2S_CHANNELS_MAX_NUMBER; channels_index++) {

        //Z2S_removeChannel(channels_index, z2s_device_params);

    if (Z2S_loadBufferFromFile("/z2s_gateway/channels_table_v2.z2s", 
          file_offset, sizeof(z2s_device_params_t), 
          (uint8_t*)&z2s_channel_params)) {
          
      if (z2s_channel_params.valid_record) {

        if (z2s_channel_params.Supla_channel_type != 
              SUPLA_CHANNELTYPE_ACTIONTRIGGER) {

          z2s_channel_params.keep_alive_ms *= 1000;
          z2s_channel_params.timeout_ms *= 1000;
          z2s_channel_params.refresh_ms *= 1000;
        }

        switch (z2s_channel_params.local_channel_type) {


          case LOCAL_CHANNEL_TYPE_ACTION_HANDLER: {

            elementsStorage.save(lah_counter, z2s_channel_params);
            //setElementsIndexTablePosition(lah_counter);
            lah_counter++;
          } break;


          case LOCAL_CHANNEL_TYPE_GATEWAY_EVENTS: {
            
            gateway_events_legacy_channel = z2s_channel_params.Supla_channel;
            
          } break;


          default: {
            
            elementsStorage.save(channels_index, z2s_channel_params);
            //setElementsIndexTablePosition(channels_index);
            ch_counter++;
          }
        }
      }    
      file_offset += sizeof(z2s_device_params_t);
    }
  }
  if (Z2S_deleteFile(Z2S_CHANNELS_TABLE_ID_V2) &&
      Z2S_deleteFile(Z2S_CHANNELS_TABLE_BACKUP_ID_V2)) {

    log_i(
      "Legacy channels tables deleted! The king is dead, long live the king!");
    
  }
  else {

    log_e(
      "Error removing legacy channels tables!");

    return false;
  }
  return true;
}

/*****************************************************************************/

bool Z2S_saveChannelsTable() {

  log_i("Shouldn't be called!");
  return false;
}

/*****************************************************************************/
                          /* ZB_DEVICE_FUNCTIONS */
/*****************************************************************************/

bool Z2S_removeZbDevice(uint8_t device_index) {

  esp_zb_ieee_addr_t ieee_addr = {};
  uint16_t short_addr          = 0;
  bool found                   = false;
  bool removed                 = false;

  {
    Z2S_DevicesLock lock;

    Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(device_index);

    if (device != nullptr && device->getRecordId() > 0) {
      memcpy(
        ieee_addr, device->getDeviceIeeeAddress(), sizeof(esp_zb_ieee_addr_t));
      short_addr = device->getDeviceShortAddress();
      found      = true;

      delete device;
      Z2S_clearRtcDeviceSlot(device_index);

      removed = devicesStorage.remove(device_index);
      if (!removed) {
        log_e(
          "devicesStorage.remove(%u) failed - forcing index clear!", 
          device_index);
        devicesStorage.clearPosition(device_index);
        removed = devicesStorage.saveIndexTable();
      }
    }
  }

  if (!found) {
    
    log_e("Invalid device index!");
    return false;
  }

  if (Zigbee.started()) {
    zbGateway.sendDeviceLeaveRequest(ieee_addr, short_addr, false, false);
  }

  return removed;
}

/*****************************************************************************/

bool Z2S_removeZbDeviceWithAllChannels(uint8_t zb_device_slot) {

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(zb_device_slot);

  if (device != nullptr && device->getRecordId() > 0) {

    auto z2s_core = Z2S_Core::getZ2SCoreByZbDeviceId(zb_device_slot);

    while (z2s_core) {

      if (memcmp(z2s_core->getChannelIeeeAddress(), 
            device->getDeviceIeeeAddress(), 
            sizeof(esp_zb_ieee_addr_t)) == 0) {

        
        Z2S_removeChannel(z2s_core->getZ2SChannelIndex());
      }
      
      z2s_core = Z2S_Core::getZ2SCoreByZbDeviceId(zb_device_slot);
    }
    
    Z2S_removeZbDevice(zb_device_slot);
    return true;
  } 
  else {

    log_e("Invalid ZigBee device id (%d)!", zb_device_slot);
    return false;
  }
} 

/*****************************************************************************/

bool Z2S_removeAllZbDeviceWithAllChannels() {

  bool zb_devices_removed = false;
  
  std::vector<Z2S_Device*> devices_copy = Z2S_Devices;

  for (Z2S_Device *device : devices_copy) {
    if (device->getRecordId() > 0) {

      Z2S_removeZbDeviceWithAllChannels(device->getDeviceIndex());
      
      zb_devices_removed = true;
    }
  }

  return zb_devices_removed;
}

/*****************************************************************************/

void Z2S_initZbDevices(uint32_t init_ms) {

  log_i("Z2S_initZbDevices");

  Z2S_DevicesLock lock;

  Z2S_Devices.reserve(Z2S_DEVICES_MAX_NUMBER);

  z2s_zb_device_params_t z2s_device_params = {};

  for (uint16_t devices_counter = 0;
       devices_counter < Z2S_DEVICES_MAX_NUMBER; devices_counter++) {

    if (devicesStorage.checkPosition(devices_counter)) {

      if (!devicesStorage.load(devices_counter, z2s_device_params)) {

        log_e(
          "device datafile not found - clearing index position at %u",
          devices_counter);
        devicesStorage.clearPosition(devices_counter);
        devicesStorage.saveIndexTable();
        continue;
      }

      if (z2s_device_params.record_id < 3) {

        log_e(
          "unexpected record id (%u) - clearing index position at %u",
          z2s_device_params.record_id, devices_counter);
        devicesStorage.clearPosition(devices_counter);
        devicesStorage.saveIndexTable();
        continue;
      }

      if (z2s_device_params.user_data_flags &
          ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED) {

        log_e(
          "join artefact found - clearing index position at %u",
          devices_counter);

        devicesStorage.clearPosition(devices_counter);
        devicesStorage.saveIndexTable();
        continue;
      }

      Z2S_Device *existing = Z2S_Device::getZ2SDeviceByIeeeAddress(
        z2s_device_params.ieee_addr);

      if (existing != nullptr) {
        bool existing_stale = existing->checkDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_BINDING_REQUIRED);
        bool current_stale = (z2s_device_params.user_data_flags &
          ZBD_USER_DATA_FLAG_BINDING_REQUIRED) != 0;

        if (existing_stale && !current_stale) {
          
          int16_t stale_idx = existing->getDeviceIndex();
          
          log_w(
            "Duplicate IEEE detected: removing stale slot %d, keeping slot %u",
            stale_idx, devices_counter);

          delete existing;
          Z2S_clearRtcDeviceSlot(stale_idx);
          if (!devicesStorage.remove(stale_idx)) {
            devicesStorage.clearPosition(stale_idx);
            devicesStorage.saveIndexTable();
          }
        } 
        else {
          
          log_w(
            "Duplicate IEEE detected: keeping slot %d, removing duplicate slot"
            " %u", existing->getDeviceIndex(), devices_counter);

          Z2S_clearRtcDeviceSlot(devices_counter);
          if (!devicesStorage.remove(devices_counter)) {
            devicesStorage.clearPosition(devices_counter);
            devicesStorage.saveIndexTable();
          }
          continue;
        }
      }

      Z2S_Device *z2s_device = new Z2S_Device();
      z2s_device->setZ2SDevice(devices_counter, &z2s_device_params);

      if (!z2s_device->updateDeviceUidIdx(nullptr, nullptr)) {

        log_e("Critical error - couldn't get devices list idx!");

        continue;
      }
    }
  }
}

/*****************************************************************************/

Z2S_Device *Z2S_addZbDeviceTableSlot(
  esp_zb_ieee_addr_t ieee_addr, uint16_t short_addr,
  const char *manufacturer_name, const char *model_name,
  uint8_t endpoints_count, uint32_t desc_id, uint8_t power_source,
  bool join_init) {

  Z2S_DevicesLock lock;

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByIeeeAddress(ieee_addr);

  if (!device) {

    log_i("New ZigBee device - adding to the ZigBee devices table!");

    int16_t free_slot = devicesStorage.findFreeIndex();

    if (free_slot < 0 || free_slot >= 0xFF) {

      log_e("ZigBee devices table is full - can't add new one!");

      return nullptr;
    } else {

      uint8_t zb_device_slot = (uint8_t)free_slot;

      device = new Z2S_Device();
      device->setDeviceIndex(zb_device_slot);

      device->setRecordId(3, false);
      device->setDeviceIeeeAddress(ieee_addr, false);

      if (join_init) {

        device->setDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED, false);
      } else {

        if (!device->updateDeviceUidIdx(manufacturer_name, model_name)) {

          log_e(
            "Unsupported device (Mfr: %s, Model: %s) - rejecting!",
            manufacturer_name ? manufacturer_name : "none",
            model_name ? model_name : "none");

          delete device;
          Z2S_clearRtcDeviceSlot(zb_device_slot);
          if (!devicesStorage.remove(zb_device_slot)) {
            devicesStorage.clearPosition(zb_device_slot);
            devicesStorage.saveIndexTable();
          }
          return nullptr;
        }
      }

      device->setDeviceUserDataFlags(ZBD_USER_DATA_FLAG_VERSION_2_0, false);

      char device_name[36];
      snprintf(
        device_name, sizeof(device_name), "Device #%02u", zb_device_slot);

      device->setDeviceLocalName(device_name, false);
      device->setDeviceShortAddress(short_addr, false);
      device->setEndpointsCount(endpoints_count, false);
      device->setDeviceDescId(desc_id, false);
      device->setPowerSource(power_source, false);
      device->setBatteryPercentage(0xFF, false);
      if (!join_init) {
        device->clearDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_BINDING_REQUIRED, false);
      }

      if (!device->saveDeviceData()) {

        log_e("Failed to save new ZigBee device slot %u!", zb_device_slot);

        delete device;
        return nullptr;
      }

      return device;
    }
  } else {

    log_i("ZB device already in ZB devices table");

    if (device->checkDeviceUserDataFlags(ZBD_USER_DATA_FLAG_VERSION_2_0)) {

      if (device->checkDeviceUserDataFlags(
            ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED)) {

        if (!device->updateDeviceUidIdx(manufacturer_name, model_name)) {

          log_e("Interviewed device is unsupported - deleting slot!");

          int16_t idx = device->getDeviceIndex();
          delete device;
          Z2S_clearRtcDeviceSlot(idx);
          if (!devicesStorage.remove(idx)) {
            devicesStorage.clearPosition(idx);
            devicesStorage.saveIndexTable();
          }
          return nullptr;
        }

        device->clearDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED, false);
      } else {

        if (!device->updateDeviceUidIdx(nullptr, nullptr)) {

          log_e("Critical error - couldn't get device uid!");

          int16_t idx = device->getDeviceIndex();
          delete device;
          Z2S_clearRtcDeviceSlot(idx);
          if (!devicesStorage.remove(idx)) {
            devicesStorage.clearPosition(idx);
            devicesStorage.saveIndexTable();
          }
          return nullptr;
        }
      }

      device->setEndpointsCount(endpoints_count, false);
      device->setDeviceDescId(desc_id, false);
      device->setPowerSource(power_source, false);
      device->clearDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_BINDING_REQUIRED, false);

      if (device->saveDeviceData())
        log_i("ZigBee device updated!");

    } else {

      log_e("Critical error - since 0.9.31 we shouldn't land here");
      return nullptr;
    }

    if (device->getDeviceShortAddress() != short_addr) {

      uint16_t prev_short_addr = device->getDeviceShortAddress();

      if (device->setDeviceShortAddress(short_addr, true))
        log_i(
          "ZigBee device short adress updated: 0x%04X => 0x%04X",
          prev_short_addr, short_addr);
    }
    return device;
  }
}

/*****************************************************************************/

void Z2S_printZbDevicesTableSlots(bool toTelnet) {
  
  for (Z2S_Device *device : Z2S_Devices) {

    char log_line[512]; 

    const uint8_t* ieee = device->getDeviceIeeeAddress();

    snprintf_P(
      log_line, sizeof(log_line), 
      "ENTRY\t\t\t%d\n\rRECORD ID\t\t%lu\n\rMANUFACTURER NAME\t%s\n\rMODEL "
      "NAME\t\t%s\n\rIEEE ADDRESS\t\t%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X"
      "\n\rSHORT ADDRESS\t\t0x%X\n\rENDPOINTS COUNT\t\t0x%X\n\rPOWER "
      "SOURCE\t\t0x%X\n\rMODEL\t\t\t%lu\n\rLAST RSSI\t\t%d\n\rLAST SEEN "
      "(MS)\t\t%lu\n\rKEEP ALIVE (MS)\t\t%lu\n\rTIMEOUT (MS)\t\t%lu\n\r"
      "BATTERY (%)\t\t%u\n\rUSER FLAGS\t\t0x%08X\n\rUSER DATA\t\t0x%08X\n\r",
      device->getDeviceIndex(), 
      device->getRecordId(),
      device->getManufacturerName(), 
      device->getModelName(),
      ieee[7], ieee[6], ieee[5], ieee[4], 
      ieee[3], ieee[2], ieee[1], ieee[0],
      device->getDeviceShortAddress(),
      device->getEndpointsCount(),
      device->getPowerSource(),
      device->getDeviceDescId(),
      device->getRssi(),
      device->getLastSeenMs(),
      device->getKeepAliveMs(),
      device->getTimeoutMs(),
      device->getBatteryPercentage(),
      device->getUserDataFlags(),
      device->getUserData1());  
      
    log_i_telnet2(log_line, toTelnet);
  }
}

/*****************************************************************************/

bool Z2S_loadZbDevicesTable() {

  uint32_t z2s_zb_devices_table_size = Z2S_getZbDevicesTableSize(); 

  log_i(
    "\n\rZ2S_getZbDevicesTableSize 0x%04X\n\r"
    "sizeof(z2s_zb_device_params_t) %d\n\r", 
    z2s_zb_devices_table_size, sizeof(z2s_zb_device_params_t));

  // NO LEGACY TABLE FOUND - standard startup using the new StorageManager
  if (z2s_zb_devices_table_size == 0) {

    log_i("No legacy ZigBee devices table found - loading index table!");
      
    if (!devicesStorage.loadIndexTable()) {
      log_e(
        "Unrecoverable error encountered while loading/creating ZigBee "
        "devices index table! Entering config mode!");
      return false;
    }
    return true; 
  } 

  if (z2s_zb_devices_table_size != 0x0F00 && 
      z2s_zb_devices_table_size != 0x0F10) { 

    log_e(
      "Unsupported legacy table size detected (0x%04X) ! Entering config "
      "mode!", z2s_zb_devices_table_size);
    return false;
  }  

  z2s_zb_device_params_t legacy_table[Z2S_ZB_DEVICES_MAX_NUMBER] = {};
  bool load_result = false;

  if (z2s_zb_devices_table_size == 0x0F10) { //V3
    
    load_result = Z2S_loadFileWithCRC(Z2S_ZB_DEVICES_TABLE_ID_V3, 
      (uint8_t *)legacy_table, sizeof(legacy_table));
        
    if (!load_result) {
      load_result = Z2S_loadFileWithCRC(Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V3, 
        (uint8_t *)legacy_table, sizeof(legacy_table));
    }
  }
  else if (z2s_zb_devices_table_size == 0x0F00) {

    load_result = Z2S_loadFile(Z2S_ZB_DEVICES_TABLE_ID_V2, 
      (uint8_t *)legacy_table, sizeof(legacy_table));
        
    if (!load_result) {
      load_result = Z2S_loadFile(Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V2, 
        (uint8_t *)legacy_table, sizeof(legacy_table));
    }
  }

  if (load_result) {

    log_i(
      "Legacy ZigBee devices table loaded - converting to new object "
      "storage!");

    bool save_success = true;

    for (uint16_t device_index = 0; 
         device_index < Z2S_ZB_DEVICES_MAX_NUMBER; device_index++) {

      if (legacy_table[device_index].record_id > 0) {
        
        log_i("Migrating legacy ZigBee device slot %u", device_index);
      
        bool device_save_success = devicesStorage.save(
          device_index, legacy_table[device_index]);
        
        save_success = save_success && device_save_success;
      }
    }

    if (save_success) {
      if (z2s_zb_devices_table_size == 0x0F10) {

        Z2S_deleteFile(Z2S_ZB_DEVICES_TABLE_ID_V3);
        Z2S_deleteFile(Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V3);
      } 
      else {
        
        Z2S_deleteFile(Z2S_ZB_DEVICES_TABLE_ID_V2);
        Z2S_deleteFile(Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V2);
      }

      log_i(
        "Legacy Zigbee devices tables successfully converted and deleted!");

      return true;
    }
    else {

      log_i("Zigbee devices tables load and conversion failed during save!");

      return false;
    }
  }
  else {
    log_i("Zigbee devices tables load failed!");
    return false;
  }
}

/*****************************************************************************/

uint32_t Z2S_getZbDevicesTableSize() {
  
  if (Z2S_initLittleFs()) {

    uint32_t _z2s_zb_devices_table_size = Z2S_getFileSize(
      Z2S_ZB_DEVICES_TABLE_ID_V3, false);

    if (_z2s_zb_devices_table_size == 0)
      _z2s_zb_devices_table_size = Z2S_getFileSize(
        Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V3, false);

    if (_z2s_zb_devices_table_size == 0) {
      _z2s_zb_devices_table_size = Z2S_getFileSize(
        Z2S_ZB_DEVICES_TABLE_ID_V2, false);

      if (_z2s_zb_devices_table_size == 0)
        _z2s_zb_devices_table_size = Z2S_getFileSize(
          Z2S_ZB_DEVICES_TABLE_BACKUP_ID_V2, false);
    }

    Z2S_endLittleFs();
    return _z2s_zb_devices_table_size;
  }
  return 0;
}
  
/*****************************************************************************/

void Z2S_initSuplaChannels() {

  log_i("initSuplaChannels starting");

  Z2S_Cores.reserve(128); //?

  z2s_device_params_t z2s_channel_params = {};

  for (uint16_t channels_counter = 0; 
       channels_counter < Z2S_ELEMENTS_MAX_NUMBER; channels_counter++) {

    if (elementsStorage.checkPosition(channels_counter)) {

      if (!elementsStorage.load(channels_counter, z2s_channel_params)) {

        log_e(
          "channel data file not found - clearing index position!");
        
        elementsStorage.clearPosition(channels_counter);
        elementsStorage.saveIndexTable();
        continue;
      }

      if (updateChannelDesc(channels_counter, z2s_channel_params) & 4)
        continue;
      
      bool channel_created = true;
      
      switch (z2s_channel_params.Supla_channel_type) {


        case SUPLA_CHANNELTYPE_THERMOMETER:

          initZ2SDeviceTempHumidity(
            channels_counter, &z2s_channel_params, false); 
        break;


        case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR:
          
          initZ2SDeviceTempHumidity(
            channels_counter, &z2s_channel_params, true); 
           break;


        case SUPLA_CHANNELTYPE_PRESSURESENSOR:

          initZ2SDevicePressure(channels_counter, &z2s_channel_params); 
          break;


        case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:

          initZ2SDeviceGeneralPurposeMeasurement(
            channels_counter, &z2s_channel_params); 
        break; 


        case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER:

          initZ2SDeviceGeneralPurposeMeter(
            channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_BINARYSENSOR: 

          initZ2SDeviceIASzone(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_RELAY:

          initZ2SDeviceVirtualRelay(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_ACTIONTRIGGER: 
          
          initZ2SDeviceActionTrigger(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_ELECTRICITY_METER: 
          
          initZ2SDeviceElectricityMeter(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_HVAC: 

          initZ2SDeviceHvacExt(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_DIMMER: 

          initZ2SDeviceDimmer(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER: 

          initZ2SDeviceRGB(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_DIMMERANDRGBLED: 

          initZ2SDeviceRGBCCT(channels_counter, &z2s_channel_params); 
        break;


        case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE: 
        
          initZ2SDeviceVirtualValve(channels_counter, &z2s_channel_params);
        break;


        case SUPLA_CHANNELTYPE_LOCALCHANNEL:

          initZ2SDeviceLocalActionHandler(
            channels_counter, &z2s_channel_params);
        break;
        
        
        default: {
          
          log_i(
            "Can't create channel for %d channel type", 
            z2s_channel_params.Supla_channel_type); 
            channel_created = false;
        } break; 
      }

      if (channel_created) {

        if (z2s_channel_params.Supla_channel < Z2S_CHANNELS_MAX_NUMBER) {

          auto element = Supla::Element::getElementByChannelNumber(
            z2s_channel_params.Supla_channel);

          if (element) {

            uint8_t subdevice_id = 0;

            Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(
              z2s_channel_params.ieee_addr);
        
            if (z2s_device && z2s_device->getDeviceIndex() < 0xFF) 
              subdevice_id = z2s_device->getDeviceIndex() + 1;
            else if ((z2s_channel_params.Supla_channel_type == 
                        SUPLA_CHANNELTYPE_LOCALCHANNEL) &&
                     (z2s_channel_params.local_group_id >= 
                        LOCAL_GROUP_ID_FIRST))
              subdevice_id = z2s_channel_params.local_group_id;
            
            log_i(
              "Registering Supla channel #%u to subdevice #%u", 
              z2s_channel_params.Supla_channel, subdevice_id);      

            element->getChannel()->setSubDeviceId(subdevice_id);
          
            element->getChannel()->setFlag(
              SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);
          }
        }
      }
    }
  }
  
  SuplaDevice.addAction(
    0x6000, GatewayEventsInstance, Supla::ON_DEVICE_STATUS_CHANGE, false);

  if (!Z2S_Cores.empty()) 
    Z2S_Cores.front()->listCores();
}

/*****************************************************************************/

uint32_t Z2S_iterateSuplaChannels(uint32_t last_iterate_ms) {

  Z2S_DevicesLock lock;

  uint32_t millis_ms = z2s_millis();

  for (Z2S_Device *device : Z2S_Devices) {

    uint32_t seen_ms = device->getLastSeenMs();
    if ((device->getRecordId() > 0) && (seen_ms != 0) &&
        ((last_iterate_ms == 0) ||
         ((uint32_t)(millis_ms - seen_ms) <=
          (uint32_t)(millis_ms - last_iterate_ms)))) {

      int8_t raw_rssi         = device->getRssi();
      uint8_t rssi_percentage = 0xFF;
      if (raw_rssi < 0) {
        int8_t clamped = (raw_rssi < -100) ? 
          -100 : ((raw_rssi > -30) ? -30 : raw_rssi);
        rssi_percentage = (uint8_t)map(clamped, -100, -30, 0, 100);
      }

      uint8_t battery_level = device->getBatteryPercentage();

      Z2S_Core::updateZ2SChannelsByZbDeviceId(
        device->getDeviceIndex(), rssi_percentage, battery_level);
    }
  }

  return millis_ms;
}
/*****************************************************************************/

bool checkActionsIndexTablePosition(uint16_t index_position) {

  return checkIndexTablePosition(
    z2s_actions_index_table, index_position, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/

bool setActionsIndexTablePosition(uint16_t index_position) {

  return setIndexTablePosition(
    z2s_actions_index_table, index_position, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/

bool clearActionsIndexTablePosition(uint16_t index_position) {

  return clearIndexTablePosition(
    z2s_actions_index_table, index_position, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/

bool Z2S_loadActionsIndexTable() {

  return Z2S_loadIndexTable(
    z2s_actions_index_table, sizeof(z2s_actions_index_table), 
    Z2S_CHANNELS_ACTIONS_INDEX_TABLE_V2);
}

/*****************************************************************************/

bool Z2S_saveActionsIndexTable() {

  return Z2S_saveIndexTable(
    z2s_actions_index_table, sizeof(z2s_actions_index_table), 
    Z2S_CHANNELS_ACTIONS_INDEX_TABLE_V2);
}

/*****************************************************************************/

uint16_t Z2S_getActionsNumber() {

  return Z2S_getIndexTableEntriesNumber(
    z2s_actions_index_table, Z2S_ACTIONS_MAX_NUMBER);
}

/****************************************************************************/

int16_t  Z2S_getActionCounter(uint16_t action_position) {

  return Z2S_getIndexTablePositionCounter(
    z2s_actions_index_table, action_position, Z2S_ACTIONS_MAX_NUMBER);
}

/****************************************************************************/

int16_t Z2S_getActionPosition(uint16_t action_counter) {

  return Z2S_getIndexTableCounterPosition(
    z2s_actions_index_table, action_counter, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/  

int16_t  Z2S_findFreeActionIndex() {

  return Z2S_findFreeEntryIndex(
    z2s_actions_index_table, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/

int16_t  Z2S_findNextActionPosition(uint16_t action_position) {

  return Z2S_findNextIndexPosition(
    z2s_actions_index_table, action_position, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/

int16_t  Z2S_findPrevActionPosition(uint16_t action_position) {

return Z2S_findPrevIndexPosition(
    z2s_actions_index_table, action_position, Z2S_ACTIONS_MAX_NUMBER);
}

/*****************************************************************************/

ActionCompareResult Z2S_compareAction(
  z2s_channel_action_t &src_action, z2s_channel_action_t &dst_action) {

    if ((src_action.src_Supla_channel != dst_action.src_Supla_channel) ||
        (src_action.dst_Supla_channel != dst_action.dst_Supla_channel) ||
        (src_action.is_condition != dst_action.is_condition) ||
        (src_action.src_Supla_event != dst_action.src_Supla_event) ||
        (src_action.dst_Supla_action != dst_action.dst_Supla_action) ||
        (src_action.subaction_id != dst_action.subaction_id) ||
        (src_action.min_value != dst_action.min_value) ||
        (src_action.max_value != dst_action.max_value))
      return CR_SAVE_REBUILD;

    if (src_action.is_enabled != dst_action.is_enabled)
      return dst_action.is_enabled ? CR_SAVE_ENABLE : CR_SAVE_DISABLE;
    
    if ((strncmp(
          src_action.action_name, dst_action.action_name, 
          sizeof(src_action.action_name)) != 0) ||
        (strncmp(
          src_action.action_description, dst_action.action_description, 
          sizeof(src_action.action_description)) != 0))
      return CR_SAVE_ONLY;

    return CR_NO_CHANGES;
}
/*****************************************************************************/

bool Z2S_saveAction(
  uint16_t action_index, z2s_channel_action_t &action, 
  ActionCompareResult compare_result) {

  
  if (action_index >= Z2S_ACTIONS_MAX_NUMBER)
    return false;

  log_i(
    "event 0x%04X, action 0x%04X", action.src_Supla_event, 
    action.dst_Supla_action);

  if (Z2S_saveObject(action_index, Z2S_CHANNELS_ACTIONS_PREFIX_V2, 
        (uint8_t*) &action, sizeof(z2s_channel_action_t))) {
    
    setActionsIndexTablePosition(action_index);
    Z2S_saveActionsIndexTable(); 
 
    if (compare_result > CR_SAVE_ONLY) {

      Supla::Action dst_Supla_action = convertZ2SActionToSuplaAction(
        action.dst_Supla_action);

      Supla::Event src_Supla_event = action.src_Supla_event;

      if (!action.is_condition)
        src_Supla_event = convertZ2SEventToSuplaEvent(src_Supla_event);
      
      if (compare_result == CR_SAVE_REBUILD)
        Z2S_add_action(
          action.action_name, action.src_Supla_channel, dst_Supla_action + 
          action.subaction_id, action.dst_Supla_channel, src_Supla_event, 
          action.is_condition, action.min_value, action.max_value,
          action_index);

      log_i("action.src_Supla_channel %u", action.src_Supla_channel);
      log_i("action.dst_Supla_channel %u", action.dst_Supla_channel);

      bool expected_enabled = (compare_result == CR_SAVE_REBUILD) ? 
        true : !action.is_enabled;

      auto ac_ptr = getActionClientPtr(
        action.src_Supla_channel, dst_Supla_action + action.subaction_id,
        action.dst_Supla_channel, src_Supla_event, action.is_condition, 
        expected_enabled, action_index);

      if (ac_ptr) {
        
        if (action.is_enabled)
          ac_ptr->enable();
        else
          ac_ptr->disable();
      }

      log_i(
        "%u, %u, %u, %u, %u", action.src_Supla_channel, 
        dst_Supla_action + action.subaction_id, action.dst_Supla_channel,
        action.src_Supla_event, action.is_condition);
    }
    return true;    
  }
  return false;
}

/*****************************************************************************/

bool Z2S_loadAction(uint16_t action_index, z2s_channel_action_t &action) {

  if (action_index >= Z2S_ACTIONS_MAX_NUMBER)
    return false;

  return Z2S_loadObject(action_index, Z2S_CHANNELS_ACTIONS_PREFIX_V2, 
    (uint8_t*) &action, sizeof(z2s_channel_action_t));
}

/*****************************************************************************/

bool Z2S_removeAction(
  uint16_t action_index, z2s_channel_action_t &action, bool delete_action) {

  if (action_index >= Z2S_ACTIONS_MAX_NUMBER)
    return false;
  
  if (delete_action) {

    Supla::Action dst_Supla_action = convertZ2SActionToSuplaAction(
      action.dst_Supla_action);

    Supla::Event src_Supla_event = action.src_Supla_event;

    if (!action.is_condition)
      src_Supla_event = convertZ2SEventToSuplaEvent(src_Supla_event);

    auto ac_ptr = getActionClientPtr(
      action.src_Supla_channel, dst_Supla_action + action.subaction_id,
      action.dst_Supla_channel, src_Supla_event, action.is_condition,
    action.is_enabled, action_index);
    
    if (ac_ptr) {

      delete ac_ptr;
      log_i("Supla action deleted");  
    }
  }

  if (Z2S_removeObject(action_index, Z2S_CHANNELS_ACTIONS_PREFIX_V2)) {
  
    clearActionsIndexTablePosition(action_index);
    Z2S_saveActionsIndexTable();
    return true;
  }
  return false;
}

/*****************************************************************************/

bool Z2S_removeActions() {

  for (uint16_t index = 0; index < Z2S_ACTIONS_MAX_NUMBER; index++) {
    if (checkActionsIndexTablePosition(index)) {

      if (Z2S_removeObject(index, Z2S_CHANNELS_ACTIONS_PREFIX_V2)) {
  
        clearActionsIndexTablePosition(index);
      }
    }
  }
  Z2S_saveActionsIndexTable();
  return true;
}

/*****************************************************************************/

void Z2S_removeChannelActions(uint8_t channel_id, bool all_channels) {

  if (channel_id >= Z2S_ELEMENTS_MAX_NUMBER)
    return;

  z2s_channel_action_t new_action = {};

  for (uint16_t index = 0; index < Z2S_ACTIONS_MAX_NUMBER; index++)
    if (checkActionsIndexTablePosition(index)) {

      if (all_channels) {

        Z2S_loadAction(index, new_action);
        Z2S_removeAction(index, new_action);
        continue;
      }

      Z2S_loadAction(index, new_action);      
      if (( new_action.src_Supla_channel == channel_id) || 
          ( new_action.dst_Supla_channel == channel_id))
        Z2S_removeAction(index, new_action);
    }  
}

/*****************************************************************************/

void Z2S_initSuplaActions() {

  struct BootActionsScope {
    BootActionsScope()  { s_boot_actions_loading = true; }
    ~BootActionsScope() { s_boot_actions_loading = false; }
  } boot_actions_scope;

  if (!Z2S_loadActionsIndexTable()) {
    
    log_e("No actions index table available!");
    return;
  }

  log_i("actions number: %u", Z2S_getActionsNumber());

  z2s_channel_action_t new_action = {};

  for (uint16_t index = 0; index < Z2S_ACTIONS_MAX_NUMBER; index++) {
    
    if (checkActionsIndexTablePosition(index)) {

      Z2S_loadAction(index, new_action);

      if (new_action.dst_Supla_action < Z2S_SUPLA_ACTION_FIRST_ACTION) {

        log_i("legacy Supla action detected - CONVERTING");
      
        Supla::Action converted_action = (Supla::Action)
          convertSuplaActionToZ2SAction(new_action.dst_Supla_action);

        if (converted_action) {

          new_action.dst_Supla_action = converted_action;

          if (Z2S_saveAction(index, new_action))
            log_i("Supla action conversion successful");
          else 
            log_e("Supla action conversion failed");
        }
        else {
          log_e(
            "Supla action conversion is not possible for action %u", 
            new_action.dst_Supla_action);
        }
      }

      if ((!new_action.is_condition) && (new_action.src_Supla_event < 
            Z2S_SUPLA_EVENT_FIRST_EVENT)) {

        log_i("legacy Supla event detected - CONVERTING");
      
        Supla::Event converted_event = (Supla::Event)
          convertSuplaEventToZ2SEvent(new_action.src_Supla_event);

        if (converted_event) {

          new_action.src_Supla_event = converted_event;

          if (Z2S_saveAction(index, new_action))
            log_i("Supla event conversion successful");
          else 
            log_e("Supla event conversion failed");
        }
        else {
          log_e(
            "Supla event conversion is not possible for event %u", 
            new_action.src_Supla_event);
        }
      }

      if (gateway_events_legacy_channel) {

        log_i("converting GATEWAY EVENTS legacy channel!");

        bool save_action = false;

        if (new_action.src_Supla_channel == gateway_events_legacy_channel) {

          new_action.src_Supla_channel = GATEWAY_EVENTS_CHANNEL_NUMBER;
          save_action = true;
        }

        if (new_action.dst_Supla_channel == gateway_events_legacy_channel) {

          new_action.dst_Supla_channel = GATEWAY_EVENTS_CHANNEL_NUMBER;
          save_action = true;
        }

        if (save_action)
          if (Z2S_saveAction(index, new_action))
            log_i("Supla event conversion successful");
          else 
            log_e("Supla event conversion failed");
      }

      log_i("action = %u", new_action.dst_Supla_action);
      log_i("event = %u", new_action.src_Supla_event);

      new_action.dst_Supla_action = convertZ2SActionToSuplaAction(
        new_action.dst_Supla_action);

      if (!new_action.is_condition)
        new_action.src_Supla_event = convertZ2SEventToSuplaEvent(
          new_action.src_Supla_event);

      if (Z2S_add_action(
            new_action.action_name, new_action.src_Supla_channel,
            new_action.dst_Supla_action + new_action.subaction_id, 
            new_action.dst_Supla_channel, new_action.src_Supla_event, 
            new_action.is_condition, new_action.min_value, 
            new_action.max_value, index)) {

        auto ac_ptr = getActionClientPtr(
          new_action.src_Supla_channel,
          new_action.dst_Supla_action + new_action.subaction_id,
          new_action.dst_Supla_channel, new_action.src_Supla_event,
          new_action.is_condition, true, index);

        if (ac_ptr) {
        
          if (new_action.is_enabled)
            ac_ptr->enable();
          else
            ac_ptr->disable();

          log_i("enabled %u", ac_ptr->isEnabled());
        }
      
        log_i(
          "Action name: %s, enabled: %s, src_Supla_channel %u, "
          "dst_Supla_action %u, dst_Supla_channel %u, src_Supla_event %u, " 
          "is_condition %u, min_value %f, max_value %f", 
          new_action.action_name, new_action.is_enabled ? "YES" : "NO", 
          new_action.src_Supla_channel, 
          new_action.dst_Supla_action + new_action.subaction_id, 
          new_action.dst_Supla_channel, new_action.src_Supla_event, 
          new_action.is_condition, new_action.min_value, 
          new_action.max_value); 
      }
      else {

          log_e("Failed to add action - removing action file!");
          Z2S_removeAction(index, new_action, false);
      }   
    }
  }
}
  
/*****************************************************************************/

bool checkPushoverMessagesIndexTablePosition(uint16_t index_position){
  
  return checkIndexTablePosition(
    z2s_pushover_messages_index_table, index_position, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

bool setPushoverMessagesIndexTablePosition(uint16_t index_position){

  return setIndexTablePosition(
    z2s_pushover_messages_index_table, index_position, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

bool clearPushoverMessagesIndexTablePosition(uint16_t index_position) {

  return clearIndexTablePosition(
    z2s_pushover_messages_index_table, index_position, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

bool Z2S_loadPushoverMessageIndexTable() {

  return Z2S_loadIndexTable(
    z2s_pushover_messages_index_table, 
    sizeof(z2s_pushover_messages_index_table), 
    Z2S_PUSHOVER_MESSAGES_INDEX_TABLE_V2);
}

/*****************************************************************************/

bool Z2S_savePushoverMessagesIndexTable() {

  return Z2S_saveIndexTable(
    z2s_pushover_messages_index_table, 
    sizeof(z2s_pushover_messages_index_table), 
    Z2S_PUSHOVER_MESSAGES_INDEX_TABLE_V2);
}

/*****************************************************************************/

uint16_t Z2S_getPushoverMessagesNumber() {

  return Z2S_getIndexTableEntriesNumber(
    z2s_pushover_messages_index_table, Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

int16_t Z2S_getPushoverMessageCounter(uint16_t message_position) {

  return Z2S_getIndexTablePositionCounter(
    z2s_pushover_messages_index_table, message_position, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

int16_t Z2S_getPushoverMessagePosition(uint16_t message_counter) {

  return Z2S_getIndexTableCounterPosition(
    z2s_pushover_messages_index_table, message_counter, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

int16_t Z2S_findFreePushoverMessageIndex() {

  return Z2S_findFreeEntryIndex(
    z2s_pushover_messages_index_table, Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

int16_t Z2S_findNextPushoverMessagePosition(uint16_t message_position) {

  return Z2S_findNextIndexPosition(
    z2s_pushover_messages_index_table, message_position, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

int16_t Z2S_findPrevPushoverMessagePosition(uint16_t message_position) {

return Z2S_findPrevIndexPosition(
    z2s_pushover_messages_index_table, message_position, 
    Z2S_PUSHOVER_MESSAGES_MAX_NUMBER);
}

/*****************************************************************************/

bool Z2S_savePushoverMessage(
  uint16_t message_index, z2s_pushover_message_t &message) {

  
  if (message_index >= Z2S_PUSHOVER_MESSAGES_MAX_NUMBER)
    return false;

  if (Z2S_saveObject(message_index, Z2S_PUSHOVER_MESSAGES_PREFIX_V2, 
        (uint8_t*) &message, sizeof(z2s_pushover_message_t))) {
    
    setPushoverMessagesIndexTablePosition(message_index);
    Z2S_savePushoverMessagesIndexTable();  
    return true;    
  }
  return false;
}

/*****************************************************************************/

bool Z2S_loadPushoverMessage(
  uint16_t message_index, z2s_pushover_message_t &message) {

  if (message_index >= Z2S_PUSHOVER_MESSAGES_MAX_NUMBER)
    return false;

  if (Z2S_loadObject(message_index, Z2S_PUSHOVER_MESSAGES_PREFIX_V2, 
        (uint8_t*) &message, sizeof(z2s_pushover_message_t))) 
    return true;
  else {   
    
    if (Z2S_loadObject(message_index, Z2S_PUSHOVER_MESSAGES_PREFIX_V2, 
        (uint8_t*) &message, PUSHOVER_MESSAGE_LEGACY_FILE_SIZE))
      return true;
    else
      return false;
  }
}

/*****************************************************************************/

bool Z2S_removePushoverMessage(uint16_t message_index) {

  if (message_index >= Z2S_PUSHOVER_MESSAGES_MAX_NUMBER)
    return false;
  
  if (Z2S_removeObject(message_index, Z2S_PUSHOVER_MESSAGES_PREFIX_V2)) {
  
    clearPushoverMessagesIndexTablePosition(message_index);
    Z2S_savePushoverMessagesIndexTable();
    return true;
  }
  return false;
}

/*****************************************************************************/

void Z2S_initPushoverMessages() {

  Z2S_loadPushoverMessageIndexTable();
  log_i(
    "Pushover messages index table loaded, messages count = %u", 
    Z2S_getPushoverMessagesNumber());
}

/*****************************************************************************/

void Z2S_onTemperatureReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  switch (attribute->id) {
    
    //ESP_ZB_ZCL_ATTR_TYPE_S16
    case ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID: {

      float temperature = readAttr<int16_t>(attribute);
      temperature /= 100;

      log_i(
        "0x%04X, endpoint 0x%x, temperature %f", short_addr, endpoint, 
        temperature);

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, NO_CUSTOM_CMD_SID);
  

      if (!z2s_core)
        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_THERMOMETER,
          NO_CUSTOM_CMD_SID);

      if (!z2s_core) 
        no_channel_found_error_func(short_addr);
      else {

        if (z2s_core->getChannelModelId() == 
            Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE) {
          //skip 
          return;
        }

        msgZ2SDeviceTempHumidityTemp(
          z2s_core->getZ2SElementPtr(), temperature);
      }
    } break;
  }
}

/*****************************************************************************/

void Z2S_onHumidityReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  switch (attribute->id) {

    //ESP_ZB_ZCL_ATTR_TYPE_U16
    case ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID: {

      float humidity = readAttr<uint16_t>(attribute);

      humidity /= 100;

      log_i(
        "0x%04X, endpoint 0x%x, humidity %f", short_addr, endpoint, humidity);

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR,
        NO_CUSTOM_CMD_SID);
  
      if (!element)
        no_channel_found_error_func(short_addr);
      else
        msgZ2SDeviceTempHumidityHumi(element, humidity);
    } break;
  }
}

/*****************************************************************************/

void Z2S_onPressureReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (!attribute || !attribute->data.value) {
    return;
  }

  switch (attribute->id) {

    case ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID:
    case 0x0004: {

      float pressure = 0.0f;

      if (attribute->id == 0x0004) {
        pressure = static_cast<float>(readAttr<int32_t>(attribute));
      } else {
        int16_t raw = readAttr<int16_t>(attribute);

        if (raw == INT16_MIN || raw <= 500 || raw >= 2000) {
          log_w(
            "0x%04X, endpoint 0x%x, ignoring invalid pressure raw=%d (0x%04X)",
            short_addr, endpoint, raw, static_cast<uint16_t>(raw));
          return;
        }
        pressure = static_cast<float>(raw);
      }

      log_i(
        "0x%04X, endpoint 0x%x, pressure %f", short_addr, endpoint, pressure);

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_PRESSURESENSOR,
        NO_CUSTOM_CMD_SID);

      if (element) {
        msgZ2SDevicePressure(element, pressure);
        return;
      }

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster,
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);

      if (!z2s_core) {
        no_channel_found_error_func(short_addr);
        return;
      }

      int8_t sub_id = NO_CUSTOM_CMD_SID;

      switch (z2s_core->getChannelModelId()) {
        case Z2S_DEVICE_DESC_SHELLY_WS90_WEATHER_STATION:
          sub_id = SHELLY_WS90_WEATHER_STATION_PRESSURE_SID;
          break;

        case Z2S_DEVICE_DESC_SONOFF_TEMPHUMIPRESSURE_SENSOR:
          if (attribute->id == ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID)
            return; // only use 0x0004 attribute
          sub_id = SONOFF_THP_SENSOR_PRESSURE_SID;
          break;
      }

      if (z2s_core->getChannelSubId() != sub_id)
        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster,
          SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, sub_id);

      if (z2s_core) {
        msgZ2SDeviceGeneralPurposeMeasurement(
          z2s_core->getZ2SElementPtr(),
          ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, pressure);
      } else {
        no_channel_found_error_func(short_addr);
      }
    } break;
  }
}

/*****************************************************************************/

void Z2S_onConcentrationReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (attribute->id != ESP_ZB_ZCL_ATTR_PM2_5_MEASUREMENT_MEASURED_VALUE_ID) {

    log_e("unknown attribute 0x%04X", attribute->id);
    return;
  }

  float measured_value = readAttr<float>(attribute);

  log_i(
    "0x%04X, endpoint 0x%02X, cluster 0x%04X, concentration %f", short_addr, 
    endpoint, cluster, measured_value);

  switch (cluster) {


    case ESP_ZB_ZCL_CLUSTER_ID_PM2_5_MEASUREMENT: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        IKEA_AIR_QUALITY_SENSOR_PM25_SID);
  
      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element, 
          ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PM25,
          measured_value);
      else
        no_channel_found_error_func(short_addr);
        
    } break;


    case ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT: {

    } break;


    case ZIBI_CUSTOM_CLUSTER_ID_CARBON_MONOXIDE_MEASUREMENT: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);
  
      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM,
        measured_value);
      else
        no_channel_found_error_func(short_addr);
    } break;
  }
}

/*****************************************************************************/

void Z2S_onIlluminanceReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (((cluster == ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT) && 
      (attribute->id != 
      ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MEASURED_VALUE_ID)) ||
      ((cluster == TUYA_PRIVATE_CLUSTER_2) && (attribute->id != 0xE001))) {

    log_e("unknown attribute 0x%04X", attribute->id);
    return;
  }
  
  uint16_t illuminance = readAttr<uint16_t>(attribute);

  log_i(
    "0x%04X, endpoint 0x%x, illuminance %u", short_addr, endpoint, 
    illuminance);

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);

  if (!z2s_core) {                         
    
    no_channel_found_error_func(short_addr);  
    return;
  }

  int8_t sub_id = NO_CUSTOM_CMD_SID;

  switch (z2s_core->getChannelModelId()) {


    case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR:

      sub_id = SONOFF_PRESENCE_SENSOR_ILLUMINANCE_SID;
    break;


    case Z2S_DEVICE_DESC_SHELLY_WS90_WEATHER_STATION:

      sub_id = SHELLY_WS90_WEATHER_STATION_ILLUMINANCE_SID;
    break;


    case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR: {

      sub_id = Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_IL_SID;
      illuminance /= 10;  
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1: 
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
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY: {

      sub_id = TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID;
      illuminance /= 10;  
    } break;
  }
  if (z2s_core->getChannelSubId() != sub_id)
    z2s_core = Z2S_findZ2SCore(
      short_addr, endpoint, cluster, 
      SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, sub_id);

  if (z2s_core) {
    
    msgZ2SDeviceGeneralPurposeMeasurement(
      z2s_core->getZ2SElementPtr(), 
      ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_ILLUMINANCE, 
      illuminance); 
  } else
    no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

void Z2S_onFlowReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (attribute->id != ESP_ZB_ZCL_ATTR_FLOW_MEASUREMENT_VALUE_ID) {

    log_e("unknown attribute 0x%04X", attribute->id);
    return;
  }

  uint16_t flow = readAttr<uint16_t>(attribute);
  
  log_i("0x%04X, endpoint 0x%x, flow %u", short_addr, endpoint, flow);

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    SONOFF_SMART_VALVE_FLOW_SID);

  if (element) {                         
    msgZ2SDeviceGeneralPurposeMeasurement(
      element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, flow); 
  }
  else
    no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

void Z2S_onOccupancyReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (attribute->id != ESP_ZB_ZCL_ATTR_OCCUPANCY_SENSING_OCCUPANCY_ID) {

    log_e("unknown attribute 0x%04X", attribute->id);
    return;
  }
  
  uint8_t occupancy = readAttr<uint8_t>(attribute);

  log_i(
    "0x%04X, endpoint 0x%x, occupancy 0x%x", short_addr, endpoint, occupancy);

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {                         
    
    no_channel_found_error_func(short_addr);  
    return;
  }

  int8_t sub_id = NO_CUSTOM_CMD_SID;

  switch (z2s_core->getChannelModelId()) {


    case Z2S_DEVICE_DESC_DEVELCO_IAS_ZONE_ILLUM_TEMP_SENSOR:

      sub_id = DEVELCO_PIRTL_SENSOR_OCCUPANCY_SID;
    break;


    case Z2S_DEVICE_DESC_SONOFF_PIR_SENSOR:
    case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR_1:

      sub_id = SONOFF_PIR_SENSOR_OCCUPANCY_SID;
    break;


    case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR:

      sub_id = SONOFF_PRESENCE_SENSOR_OCCUPANCY_SID;
    break;


    case Z2S_DEVICE_DESC_SONOFF_TP_WGZBA:

      sub_id = SONOFF_TP_WGZBA_OCCUPANCY_SID;
    break;
  }

  if (z2s_core->getChannelSubId() != sub_id)
    z2s_core = Z2S_findZ2SCore(
      short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, sub_id);
  
  if (z2s_core)
    msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), (occupancy > 0));
  else
    no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

void Z2S_onColorControlReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  log_i(
    "0x%04X, endpoint 0x%02X, attribute id 0x%04X, attribute type 0x%02X", 
    short_addr, endpoint, attribute->id, attribute->data.type);

  // every light channel of the device decides itself what it needs
  // (unified light class, all channel layouts)

  RGBCCTMessage light_msg;
  uint32_t value;

  switch (attribute->id) {

    //ESP_ZB_ZCL_ATTR_TYPE_U8
    case ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID:

      light_msg = RGBCCTMessage::HUE_MSG;
      value = readAttr<uint8_t>(attribute);
    break;


    //ESP_ZB_ZCL_ATTR_TYPE_U8
    case ESP_ZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID:

      light_msg = RGBCCTMessage::SATURATION_MSG;
      value = readAttr<uint8_t>(attribute);
    break;


    //CurrentX - U16 (x * 65536)
    case 0x0003:

      light_msg = RGBCCTMessage::CURRENT_X_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    //CurrentY - U16 (y * 65536)
    case 0x0004:

      light_msg = RGBCCTMessage::CURRENT_Y_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    //ESP_ZB_ZCL_ATTR_TYPE_U16 - mireds
    case ESP_ZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMPERATURE_ID:  

      light_msg = RGBCCTMessage::COLOR_TEMPERATURE_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    //Tuya colour temperature 0..1000
    case 0xE000:

      light_msg = RGBCCTMessage::CCT_1000_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    //ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM
    case ESP_ZB_ZCL_ATTR_COLOR_CONTROL_COLOR_MODE_ID:

      light_msg = RGBCCTMessage::COLOR_MODE_MSG;
      value = readAttr<uint8_t>(attribute);
    break;


    //ColorCapabilities - bitmap16 (bit 0 HS, bit 3 XY, bit 4 CT)
    case 0x400A:

      light_msg = RGBCCTMessage::COLOR_CAPABILITIES_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    //ColorTempPhysicalMinMireds - U16 (coolest)
    case 0x400B:

      light_msg = RGBCCTMessage::CT_PHYSICAL_MIN_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    //ColorTempPhysicalMaxMireds - U16 (warmest)
    case 0x400C:

      light_msg = RGBCCTMessage::CT_PHYSICAL_MAX_MSG;
      value = readAttr<uint16_t>(attribute);
    break;


    default:
    return;
  }

  if (msgZ2SDeviceLight(short_addr, endpoint, light_msg, value) == 0)
    log_e("Missing light channel for 0x%04X", short_addr);
}

/*****************************************************************************/

void Z2S_onThermostatReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  log_i(
    "0x%04X, endpoint 0x%02X, attribute id 0x%04X, attribute type 0x%02X", 
    short_addr, endpoint, attribute->id, attribute->data.type);

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
    NO_CUSTOM_CMD_SID);

  if (!element_1) {

    //room thermometer of the thermostat - TP-WGZBA has a second thermometer
    //(NTC probe, own sub id), so skip channels with that sub id
    for (Z2S_Core *z2s_core : Z2S_Cores) {

      if ((z2s_core->getChannelShortAddress() == short_addr) &&
          (z2s_core->getChannelEndpoint() == endpoint) &&
          (z2s_core->getZ2SChannelType() == SUPLA_CHANNELTYPE_THERMOMETER) &&
          !((z2s_core->getChannelModelId() == 
             Z2S_DEVICE_DESC_SONOFF_TP_WGZBA) &&
            (z2s_core->getChannelSubId() == 
             SONOFF_TP_WGZBA_NTC_TEMPERATURE_SID))) {

        element_1 = z2s_core->getZ2SElementPtr();
        break;
      }
    }
  }

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HVAC, 
    NO_CUSTOM_CMD_SID);

  if (!element_2) {

    log_i("no thermostat channel found for address 0x%04X", short_addr);
    return;
  }

  switch (attribute->id) {

    //ESP_ZB_ZCL_ATTR_TYPE_S16
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID: {

      if (element_1)
        msgZ2SDeviceTempHumidityTemp(
          element_1, (float)(readAttr<int16_t>(attribute)) / 100);
      else 
        log_e("Missing thermometer channel for thermostat device!");

      msgZ2SDeviceHvac(
        element_2, TRV_LOCAL_TEMPERATURE_MSG, readAttr<int16_t>(attribute));
    } break;

    //ESP_ZB_ZCL_ATTR_TYPE_S16
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_OCCUPIED_HEATING_SETPOINT_ID: {

      msgZ2SDeviceHvac(
        element_2, TRV_HEATING_SETPOINT_MSG, readAttr<int16_t>(attribute));
    } break;

    //ESP_ZB_ZCL_ATTR_TYPE_S8
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_CALIBRATION_ID: {

      msgZ2SDeviceHvac(
        element_2, TRV_TEMPERATURE_CALIBRATION_MSG, readAttr<int8_t>(
          attribute) * 10);
    } break;

    //ESP_ZB_ZCL_ATTR_TYPE_16BITMAP
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_THERMOSTAT_RUNNING_STATE_ID: {

      uint8_t running_mode = readAttr<uint16_t>(attribute) & 1;
      
      msgZ2SDeviceHvac(element_2, TRV_RUNNING_ON_OFF_MSG, running_mode);
    } break;

    //ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM
    case BOSCH_HEATING_DEMAND_ID:
    //ESP_ZB_ZCL_ATTR_TYPE_U8
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_PI_HEATING_DEMAND_ID: {

      //uint8_t running_mode = (readAttr<uint8_t>(attribute) > 0) ? 1 : 0;
      
      msgZ2SDeviceHvac(
        element_2, TRV_RUNNING_STATE_MSG, readAttr<uint8_t>(attribute));
    } break;

    //ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID: {

      switch (readAttr<uint8_t>(attribute)) {


        case 0: 
          
          msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 0); 
        break;


        case 4: 
          
          msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 1); 
        break;
        

        case 1: 
          
          msgZ2SDeviceHvac(element_2, TRV_SCHEDULE_MODE_MSG, 2); 
        break;
      }
    } break;


    //ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM
    case BOSCH_TRV_OPERATING_MODE_ID: {

      switch (readAttr<uint8_t>(attribute)) {


        case 5: 
          
          msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 0); 
        break;


        case 1: 
          
          msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 1); 
        break;
        

        case 0: 
          
          msgZ2SDeviceHvac(element_2, TRV_SCHEDULE_MODE_MSG, 2); 
        break;
      }
    } break;

    
    case EUROTRONIC_HOST_FLAGS_ID: {

      esp_zb_int24_t host_flags_24 = readAttr<esp_zb_int24_t>(attribute);
      uint32_t mode = (host_flags_24.high * 0x10000) + host_flags_24.low;

      if (mode & 0x20)
        msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 0);
      if (mode & 0x04)
        msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 1);
      if (mode & 0x10)
        msgZ2SDeviceHvac(element_2, TRV_SCHEDULE_MODE_MSG, 2);
      if (mode & 0x80)
        msgZ2SDeviceHvac(element_2, TRV_CHILD_LOCK_MSG, 1);
      else
        msgZ2SDeviceHvac(element_2, TRV_CHILD_LOCK_MSG, 0);
    } break;
  }
}

/*****************************************************************************/

void Z2S_onThermostatUIReceive(
    uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  log_i(
    "0x%04X, endpoint 0x%02X, attribute id 0x%04X", short_addr, endpoint, 
    attribute->id);

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster,SUPLA_CHANNELTYPE_HVAC, NO_CUSTOM_CMD_SID);

  if (!element) {

    log_i("no thermostat channel found for address 0x%04X", short_addr);
    return;
  }
  
  switch (attribute->id) {

    //ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM
    case ESP_ZB_ZCL_ATTR_THERMOSTAT_UI_CONFIG_KEYPAD_LOCKOUT_ID: {

      msgZ2SDeviceHvac(
        element, TRV_CHILD_LOCK_MSG, readAttr<uint8_t>(attribute));
    }
  }
}

/******************************************************************************/

void Z2S_onDoorLockReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  
  log_i(
    "short address 0x%04X, endpoint 0x%x, attribute id 0x%x, size %u", short_addr, 
    endpoint, attribute->id, attribute->data.size);

  switch (attribute->id) {


    case LUMI_DOOR_LOCK_CLUSTER_VIBRATION_ACTION_ID: {

      uint16_t value = readAttr<uint16_t>(attribute);

      if (value == 1) {

        Supla::Element* element = Z2S_findZ2SElement(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
          LUMI_VIBRATION_SENSOR_VIBRATION_SID);
        
        if (element)
          msgZ2SDeviceIASzone(element, 1);
      }

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_VIBRATION_SENSOR_ACTION_SID);
      
      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, value);
    } break;


    case LUMI_DOOR_LOCK_CLUSTER_VIBRATION_STRENGTH_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_VIBRATION_SENSOR_STRENGTH_SID);
      
      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
          readAttr<uint16_t>(attribute));
    } break;
    

    case LUMI_DOOR_LOCK_CLUSTER_ANGLE_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_VIBRATION_SENSOR_ANGLE_SID);
      
      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
          readAttr<uint32_t>(attribute));
    } break;


    case LUMI_DOOR_LOCK_CLUSTER_X_Y_Z_ID: {

      Supla::Element* element_x = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_VIBRATION_SENSOR_X_AXIS_SID);

      Supla::Element* element_y = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_VIBRATION_SENSOR_Y_AXIS_SID);

      Supla::Element* element_z = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_VIBRATION_SENSOR_Z_AXIS_SID);
      
      if (element_x)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element_x, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
          readAttr<uint8_t>(attribute));

      if (element_y)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element_y, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
          readAttr<uint16_t>(attribute, 2));

      if (element_z)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element_z, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
          readAttr<uint16_t>(attribute, 4));
    } break;


    default: break;
  }
}

/******************************************************************************/

void Z2S_onWindowCoveringReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, NO_CUSTOM_CMD_SID);

  if (!element) {

    log_i("no roller shutter channel found for address 0x%04X", short_addr);
    return;
  }
  
  switch (attribute->id) {


    case ESP_ZB_ZCL_ATTR_WINDOW_COVERING_CURRENT_POSITION_LIFT_PERCENTAGE_ID: {

      uint8_t value = readAttr<uint8_t>(attribute);

      log_i(
        "0x%04X, endpoint 0x%x, attribute id 0x%x, value %u", short_addr, 
        endpoint, attribute->id, value);

      msgZ2SDeviceRollerShutter(
        element, RS_CURRENT_POSITION_LIFT_PERCENTAGE_MSG, value); 
    } break;


    case 0xF000: {

      uint16_t value = readAttr<uint16_t>(attribute);

      log_i(
        "0x%04X, endpoint 0x%x, attribute id 0x%x, value %u", short_addr, 
        endpoint, attribute->id, value);

      msgZ2SDeviceRollerShutter(element, RS_MOVING_DIRECTION_MSG, value); 
    } break;
  }
}

/******************************************************************************/

void Z2S_onFCXXCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  log_i(
    "short address 0x%04X, endpoint 0x%x, cluster id 0x%04X, attribute id "
    "0x%x, size %u", short_addr, endpoint, cluster, attribute->id, 
    attribute->data.size);

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

  if (!z2s_core) {                         
    
    no_channel_found_error_func(short_addr);  
    return;
  }

  switch (z2s_core->getChannelModelId()) {


    case Z2S_DEVICE_DESC_SHELLY_WS90_WEATHER_STATION: {

      int8_t sub_id = NO_CUSTOM_CMD_SID;
      bool status;
      double value;
      
      switch (cluster) {


        case SHELLY_CUSTOM_CLUSTER_ID_WS90_WIND: {

          switch (attribute->id) {


            case SHELLY_WS90_WIND_WIND_SPEED_ID:

              sub_id = SHELLY_WS90_WEATHER_STATION_WIND_SPEED_SID; 
              value = readAttr<uint16_t>(attribute);
            break;


            case SHELLY_WS90_WIND_WIND_DIRECTION_ID:

              sub_id = SHELLY_WS90_WEATHER_STATION_WIND_DIRECTION_SID;
              value = readAttr<uint16_t>(attribute);
            break;


            case SHELLY_WS90_WIND_GUST_SPEED_ID:

              sub_id = SHELLY_WS90_WEATHER_STATION_GUST_SPEED_SID;
              value = readAttr<uint16_t>(attribute);
            break;
          }
        } break;


        case SHELLY_CUSTOM_CLUSTER_ID_WS90_UV: {

          switch (attribute->id) {


            case SHELLY_WS90_UV_UV_INDEX_ID:

              sub_id = SHELLY_WS90_WEATHER_STATION_UV_INDEX_SID;
              value = readAttr<uint8_t>(attribute);
            break;
          }
        } break;


        case SHELLY_CUSTOM_CLUSTER_ID_WS90_RAIN: {
        
          switch (attribute->id) {


            case SHELLY_WS90_RAIN_RAIN_STATUS_ID:

              sub_id = SHELLY_WS90_WEATHER_STATION_RAIN_STATUS_SID;
              status = readAttr<bool>(attribute);
            break;

            case SHELLY_WS90_RAIN_PRECIPITATION_ID:

              sub_id = SHELLY_WS90_WEATHER_STATION_RAIN_PRECIPITATION_SID;
              uint32_t value_32 = 0;
              memcpy(&value_32, attribute->data.value, 3);
              value = value_32; //*(esp_zb_uint24_t *)attribute->data.value;
            break;
          }
        } break;
      }
      if (sub_id == SHELLY_WS90_WEATHER_STATION_RAIN_STATUS_SID) {

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
          SHELLY_WS90_WEATHER_STATION_RAIN_STATUS_SID);

        if (!z2s_core) {
            
            no_channel_found_error_func(short_addr);
            return;
        }

        msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), !status);
      }
      else {

        if (z2s_core->getChannelSubId() != sub_id)
          z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, cluster,
            SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, sub_id); 

        if (z2s_core) {
            
          msgZ2SDeviceGeneralPurposeMeasurement(
          z2s_core->getZ2SElementPtr(), 
          ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, value / 10);
        }
        no_channel_found_error_func(short_addr);
        return;  
      }
    } break;

    case Z2S_DEVICE_DESC_DEVELCO_AIR_QUALITY_SENSOR: {

      switch (attribute->id) {


        case DEVELCO_CUSTOM_CLUSTER_MEASURED_VALUE_ID: {

          if (z2s_core->getChannelSubId() != 
              DEVELCO_AIR_QUALITY_SENSOR_VOC_SID)
            z2s_core = Z2S_findZ2SCore(
              short_addr, endpoint, cluster,
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
              DEVELCO_AIR_QUALITY_SENSOR_VOC_SID);

          if (!z2s_core) {
            
            no_channel_found_error_func(short_addr);
            return;
          }

          msgZ2SDeviceGeneralPurposeMeasurement(
            z2s_core->getZ2SElementPtr(), 
            ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
            readAttr<uint16_t>(attribute));
        } break;


        case DEVELCO_CUSTOM_CLUSTER_RESOLUTION_ID: {

          log_i("resolution = %u", readAttr<uint16_t>(attribute));
        } break;
      }
    } break;


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS1SAEPLUS: {

      switch (attribute->id) {


        case HEIMAN_CUSTOM_CLUSTER_SMOKE_CONCENTRATION_LEVEL_ID: {

          if (z2s_core->getChannelSubId() != 
              HEIMAN_SMOKE_DETECTOR_SMOKE_CONCENTRATION_SID)
            z2s_core = Z2S_findZ2SCore(
              short_addr, endpoint, cluster,
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
              HEIMAN_SMOKE_DETECTOR_SMOKE_CONCENTRATION_SID);

          if (!z2s_core) {
            
            no_channel_found_error_func(short_addr);
            return;
          }

          msgZ2SDeviceGeneralPurposeMeasurement(
            z2s_core->getZ2SElementPtr(), 
            ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
            readAttr<uint8_t>(attribute));
        } break;


        case HEIMAN_CUSTOM_CLUSTER_SMOKE_CHAMBER_CONT_LEVEL_ID: {

          if (z2s_core->getChannelSubId() != 
              HEIMAN_SMOKE_DETECTOR_CHAMBER_CONTAMINATION_SID)
            z2s_core = Z2S_findZ2SCore(
              short_addr, endpoint, cluster,
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
              HEIMAN_SMOKE_DETECTOR_CHAMBER_CONTAMINATION_SID);

          if (!z2s_core) {
            
            no_channel_found_error_func(short_addr);
            return;
          }

          msgZ2SDeviceGeneralPurposeMeasurement(
            z2s_core->getZ2SElementPtr(), 
            ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
            readAttr<uint8_t>(attribute));
        } break;
      }
    } break;
  }
}

/******************************************************************************/

uint8_t getZigbeeTypeSize(uint8_t zigbee_type) {

  switch (zigbee_type) {

    case ESP_ZB_ZCL_ATTR_TYPE_NULL:
      return 0;

    case ESP_ZB_ZCL_ATTR_TYPE_8BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_BOOL:
    case ESP_ZB_ZCL_ATTR_TYPE_U8:
    case ESP_ZB_ZCL_ATTR_TYPE_S8:
    case ESP_ZB_ZCL_ATTR_TYPE_8BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM:
      return 1;
    
    case ESP_ZB_ZCL_ATTR_TYPE_16BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_16BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U16:
    case ESP_ZB_ZCL_ATTR_TYPE_S16:
    case ESP_ZB_ZCL_ATTR_TYPE_16BIT_ENUM:
    case ESP_ZB_ZCL_ATTR_TYPE_SEMI:
      return 2;
    
    case ESP_ZB_ZCL_ATTR_TYPE_24BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_24BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U24:
    case ESP_ZB_ZCL_ATTR_TYPE_S24:
      return 3;

    case ESP_ZB_ZCL_ATTR_TYPE_32BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_32BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U32:
    case ESP_ZB_ZCL_ATTR_TYPE_S32:
    case ESP_ZB_ZCL_ATTR_TYPE_SINGLE:
      return 4;

    case ESP_ZB_ZCL_ATTR_TYPE_40BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_40BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U40:
    case ESP_ZB_ZCL_ATTR_TYPE_S40:
      return 5;

    case ESP_ZB_ZCL_ATTR_TYPE_48BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_48BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U48:
    case ESP_ZB_ZCL_ATTR_TYPE_S48:
      return 6;

    case ESP_ZB_ZCL_ATTR_TYPE_56BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_56BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U56:
    case ESP_ZB_ZCL_ATTR_TYPE_S56:
      return 7;

    case ESP_ZB_ZCL_ATTR_TYPE_64BIT:
    case ESP_ZB_ZCL_ATTR_TYPE_64BITMAP:
    case ESP_ZB_ZCL_ATTR_TYPE_U64:
    case ESP_ZB_ZCL_ATTR_TYPE_S64:
    case ESP_ZB_ZCL_ATTR_TYPE_DOUBLE: 
      return 8;
  }
  return 0xFF;
}

/******************************************************************************/

// 32 bytes per line, as hex: "F7 attribute[0..31]: 3D 64 10 ..."
// (one line per byte kept the Zigbee task busy for 6 ms each)
static void logAttributeBytes(
  const char *name, const esp_zb_zcl_attribute_t *attribute) {

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  constexpr size_t kPerLine = 32;

  const uint8_t *data = static_cast<const uint8_t *>(attribute->data.value);
  size_t size         = data ? attribute->data.size : 0;

  for (size_t start = 0; start < size; start += kPerLine) {

    size_t count = min(size - start, kPerLine);
    char hex[3 * kPerLine + 1] = {};

    for (size_t i = 0; i < count; i++)
      snprintf(hex + 3 * i, sizeof(hex) - 3 * i, " %02X", data[start + i]);

    log_i("%s attribute[%u..%u]:%s", name, (unsigned)start,
          (unsigned)(start + count - 1), hex);
  }
#endif
}

/******************************************************************************/

uint8_t scanLumiPayload(
  uint8_t lumi_attribute_id, uint8_t lumi_attribute_type, 
  const esp_zb_zcl_attribute_t* attribute) {

  uint8_t _position = 1;
  uint8_t _lumi_attribute_id;   
  uint8_t _lumi_attribute_type;

  while (_position < attribute->data.size) {

    _lumi_attribute_id = *((uint8_t*)attribute->data.value + _position);
    _position++;
    _lumi_attribute_type  = *((uint8_t*)attribute->data.value + _position);
    _position++;

    if ((_lumi_attribute_id == lumi_attribute_id) &&
        (_lumi_attribute_type == lumi_attribute_type))
      
      return _position;
    else {
      
      uint8_t type_size = getZigbeeTypeSize(_lumi_attribute_type);
      if (type_size == 0xFF) return 0; 
      _position += type_size;
    }
  } 
  return 0;
}

/******************************************************************************/

void Z2S_onLumiCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {


  log_i(
    "short address 0x%04X, endpoint 0x%02X, attribute id 0x%04X, size %u", 
    short_addr, endpoint, attribute->id, attribute->data.size);

  switch (attribute->id) {

    case 0xF7: {

      logAttributeBytes("F7", attribute);

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, ALL_ENDPOINTS, LUMI_CUSTOM_CLUSTER, 
        ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

      if (!z2s_core) {
    
        log_e("no channel found for address 0x%04X", short_addr);
        return;
      }

      uint32_t model_id = z2s_core->getChannelModelId();

      uint8_t lumi_battery_position = scanLumiPayload(
        LUMI_ATTRIBUTE_BATTERY_ID, ESP_ZB_ZCL_ATTR_TYPE_U16,
        attribute);

      if (lumi_battery_position > 0) {

        uint16_t lumi_battery = readAttr<uint16_t>(attribute, 
          lumi_battery_position) / 100;

        updateSuplaBatteryLevel(
          short_addr, ZBD_BATTERY_VOLTAGE_MSG, lumi_battery);
      }

      if (model_id == Z2S_DEVICE_DESC_LUMI_TRV) {
        return;
      }

/*-----------Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER-----------*/
/*----------Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER_1----------*/

      if ((model_id == Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER) ||
          (model_id == Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER_1)) {

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
          NO_CUSTOM_CMD_SID);
        
        if (z2s_core) {

          uint8_t lumi_rsd_battery_position = scanLumiPayload(
            LUMI_ATTRIBUTE_RSD_BATTERY_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 
            attribute);

          if (lumi_rsd_battery_position > 0) {

            uint8_t lumi_rsd_battery = readAttr<uint8_t>(attribute, 
              lumi_rsd_battery_position);

            if (model_id == Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER_1)
              lumi_rsd_battery *= 2;
            
            updateSuplaBatteryLevel(
              short_addr, ZBD_BATTERY_PERCENTAGE_MSG, lumi_rsd_battery);
          }
          return;
        }
        return;
      }

/*----------Z2S_DEVICE_DESC_LUMI_SMOKE_DETECTOR----------*/

      if (model_id == Z2S_DEVICE_DESC_LUMI_SMOKE_DETECTOR) {

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
          LUMI_SMOKE_DETECTOR_SMOKE_SID);
        
        if (z2s_core) {

          uint8_t lumi_smoke_position = scanLumiPayload(
            LUMI_ATTRIBUTE_SMOKE_ID, ESP_ZB_ZCL_ATTR_TYPE_U16, attribute);

          if (lumi_smoke_position > 0) {

            uint16_t lumi_smoke = readAttr<uint16_t>(attribute, 
              lumi_smoke_position);
              
            msgZ2SDeviceIASzone(
              z2s_core->getZ2SElementPtr(), (lumi_smoke == 1));
          }
        }
        
        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, 
          SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
          LUMI_SMOKE_DETECTOR_SMOKE_DENSITY_SID);
        
        if (z2s_core) {

          uint8_t lumi_smoke_density_position = scanLumiPayload(
            LUMI_ATTRIBUTE_SMOKE_DENSITY_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 
            attribute);

          if (lumi_smoke_density_position > 0) {

            uint8_t lumi_smoke_density = readAttr<uint8_t>(attribute, 
              lumi_smoke_density_position);

            msgZ2SDeviceGeneralPurposeMeasurement(
              z2s_core->getZ2SElementPtr(),
              ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
              lumi_smoke_density);
          }
        }

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
          LUMI_SMOKE_DETECTOR_SELFTEST_STATE_SID);
        
        if (z2s_core) {

          uint8_t lumi_selftest_state_position = scanLumiPayload(
            LUMI_ATTRIBUTE_TEST_STATE_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, attribute);

          if (lumi_selftest_state_position > 0) {

            uint8_t lumi_selftest_state = readAttr<uint8_t>(attribute, 
              lumi_selftest_state_position);

            msgZ2SDeviceIASzone(
              z2s_core->getZ2SElementPtr(), (lumi_selftest_state == 1)); 
          }
        }

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
          LUMI_SMOKE_DETECTOR_BUZZER_MANUAL_MUTE_SID);
        
        if (z2s_core) {

          uint8_t lumi_buzzer_manual_mute_position = scanLumiPayload(
            LUMI_ATTRIBUTE_BUZZER_MANUAL_MUTE_ID, ESP_ZB_ZCL_ATTR_TYPE_U8,
            attribute);

          if (lumi_buzzer_manual_mute_position > 0) {

            uint8_t lumi_buzzer_manual_mute = readAttr<uint8_t>(attribute, 
              lumi_buzzer_manual_mute_position);
              
            msgZ2SDeviceIASzone(
              z2s_core->getZ2SElementPtr(), (lumi_buzzer_manual_mute == 1)); 
          }
        }

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
          LUMI_SMOKE_DETECTOR_HEARTBEAT_INDICATOR_SID);
        
        if (z2s_core) {

          uint8_t lumi_heartbeat_indicator_position = scanLumiPayload(
            LUMI_ATTRIBUTE_HEARTBEAT_INDICATOR_ID, ESP_ZB_ZCL_ATTR_TYPE_U8,
            attribute);

          if (lumi_heartbeat_indicator_position > 0) {

            uint8_t lumi_heartbeat_indicator = readAttr<uint8_t>(attribute, 
              lumi_heartbeat_indicator_position);
              
            msgZ2SDeviceVirtualRelay(
              z2s_core->getZ2SElementPtr(), (lumi_heartbeat_indicator == 1)); 
          }
        }

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
          LUMI_SMOKE_DETECTOR_LINKAGE_ALARM_SID);
        
        if (z2s_core) {

          uint8_t lumi_linkage_alarm_position = scanLumiPayload(
            LUMI_ATTRIBUTE_LINKAGE_ALARM_ID, ESP_ZB_ZCL_ATTR_TYPE_U8,
            attribute);

          if (lumi_linkage_alarm_position > 0) {

            uint8_t lumi_linkage_alarm = readAttr<uint8_t>(attribute, 
              lumi_linkage_alarm_position);

            msgZ2SDeviceVirtualRelay(
              z2s_core->getZ2SElementPtr(), (lumi_linkage_alarm == 1)); 
          }
        }
        return;
      }

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR,
        NO_CUSTOM_CMD_SID);  

      if (!z2s_core) {
    
        log_e("no binary channel found for address 0x%04X", short_addr);
      
      } 
      else {

        uint8_t lumi_contact_position = scanLumiPayload(
          LUMI_ATTRIBUTE_CONTACT_ID, ESP_ZB_ZCL_ATTR_TYPE_BOOL, attribute);

        if (lumi_contact_position > 0) {

          bool lumi_contact = readAttr<bool>(attribute, 
            lumi_contact_position);

          msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), lumi_contact);
        }
      }

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ELECTRICITY_METER,
        NO_CUSTOM_CMD_SID);  

      if (!z2s_core) {
    
        log_e("no EM channel found for address 0x%04X", short_addr);
      
      } 
      else {

        uint8_t lumi_em_position = scanLumiPayload(
          LUMI_ATTRIBUTE_ENERGY_ID, ESP_ZB_ZCL_ATTR_TYPE_SINGLE, attribute);

        if (lumi_em_position > 0) {

          float lumi_energy = readAttr<float>(attribute, lumi_em_position);
           
          log_i("LUMI_ATTRIBUTE_ENERGY_ID %4.2f", lumi_energy);

          msgZ2SDeviceElectricityMeter(
            z2s_core->getZ2SElementPtr(), Z2S_EM_ACT_FWD_ENERGY_A_SEL, 
            lumi_energy * 1000); 
        }
        lumi_em_position = scanLumiPayload(
          LUMI_ATTRIBUTE_VOLTAGE_ID, ESP_ZB_ZCL_ATTR_TYPE_SINGLE, attribute);

        if (lumi_em_position > 0) {

          float lumi_voltage = readAttr<float>(attribute, lumi_em_position);

          msgZ2SDeviceElectricityMeter(
            z2s_core->getZ2SElementPtr(), Z2S_EM_VOLTAGE_A_SEL, 
            lumi_voltage * 10); 
        }
        lumi_em_position = scanLumiPayload(
          LUMI_ATTRIBUTE_CURRENT_ID, ESP_ZB_ZCL_ATTR_TYPE_SINGLE, attribute);

        if (lumi_em_position > 0) {

          float lumi_current = readAttr<float>(attribute, lumi_em_position);

          msgZ2SDeviceElectricityMeter(
            z2s_core->getZ2SElementPtr(), Z2S_EM_CURRENT_A_SEL, 
            lumi_current * 100); 
        }
        lumi_em_position = scanLumiPayload(
          LUMI_ATTRIBUTE_POWER_ID, ESP_ZB_ZCL_ATTR_TYPE_SINGLE, attribute);

        if (lumi_em_position > 0) {

          float lumi_power = readAttr<float>(attribute, lumi_em_position);
          
          if (z2s_core->getChannelModelId() == 
              Z2S_DEVICE_DESC_LUMI_RELAY_ELECTRICITY_METER)
            lumi_power *= 1000;
          else lumi_power *= 10;

          msgZ2SDeviceElectricityMeter(
            z2s_core->getZ2SElementPtr(), Z2S_EM_ACTIVE_POWER_A_SEL, 
            lumi_power); 
        }
      }

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
        LUMI_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID);

      if (!z2s_core) {
    
        log_e("no T/H channel found for address 0x%04X", short_addr);
      } 
      else {

        uint8_t lumi_temperature_position = scanLumiPayload(
          LUMI_ATTRIBUTE_TEMPERATURE_ID, ESP_ZB_ZCL_ATTR_TYPE_S16, attribute);

        if (lumi_temperature_position > 0) {

          float lumi_temperature = readAttr<int16_t>(attribute, 
            lumi_temperature_position) / 100.0f;
      
          msgZ2SDeviceTempHumidityTemp(
            z2s_core->getZ2SElementPtr(), lumi_temperature);
        }
        uint8_t lumi_humidity_position = scanLumiPayload(
          LUMI_ATTRIBUTE_HUMIDITY_ID, ESP_ZB_ZCL_ATTR_TYPE_U16, attribute);

        if (lumi_humidity_position > 0) {

          float lumi_humidity = readAttr<uint16_t>(attribute, 
            lumi_humidity_position) / 100.0f;
            
          msgZ2SDeviceTempHumidityHumi(
            z2s_core->getZ2SElementPtr(), lumi_humidity);
        }
      }

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_AIR_QUALITY_SENSOR_AIR_QUALITY_SID);    

      if (!z2s_core) {
    
        log_e("no GPM channel found for address 0x%04X", short_addr);
      } 
      else {       

        uint8_t lumi_air_quality_position = scanLumiPayload(
          LUMI_ATTRIBUTE_AIR_QUALITY_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, attribute);

        if (lumi_air_quality_position > 0) {

          msgZ2SDeviceGeneralPurposeMeasurement(
            z2s_core->getZ2SElementPtr(), 
            ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            readAttr<uint8_t>(attribute, lumi_air_quality_position));
        }
      }
      
      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_AIR_QUALITY_SENSOR_VOC_SID);    

      if (!z2s_core) {
    
        log_e("no GPM channel found for address 0x%04X", short_addr);
      } 
      else {       

        uint8_t lumi_voc_position = scanLumiPayload(
          LUMI_ATTRIBUTE_VOC_ID, ESP_ZB_ZCL_ATTR_TYPE_U16, attribute);

        if (lumi_voc_position > 0) {

          msgZ2SDeviceGeneralPurposeMeasurement(
            z2s_core->getZ2SElementPtr(), 
            ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            readAttr<uint16_t>(attribute, lumi_voc_position));
        }
      }
    } break;

    
    case LUMI_ATTRIBUTE_TRAVERSE_TIME_ID: 

      zbGateway.sendAttributeRead(
        short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, 0x0055);
    break;


    case 0x409: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, ALL_ENDPOINTS, LUMI_CUSTOM_CLUSTER, 
        ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

      if (!element) {
    
        log_e("no channel found for address 0x%04X", short_addr);
        return;
      }

      bool is_charging = (readAttr<uint8_t>(attribute) == 1);

      log_i("is_charging %u", is_charging);

        element->getChannel()->setBatteryPowered(!is_charging);
    } break;


    case LUMI_CUSTOM_CLUSTER_ILLUMINANCE_ID: {

      //???
    } break;


    case LUMI_CUSTOM_CLUSTER_DISPLAY_UNIT_ID: {

      log_i("display unit = %u", readAttr<uint8_t>(attribute));
    } break;


    case LUMI_CUSTOM_CLUSTER_AIR_QUALITY_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        LUMI_AIR_QUALITY_SENSOR_AIR_QUALITY_SID);    

      if (!element) {
    
        log_e("no GPM channel found for address 0x%04X", short_addr);
        return;
      }       
      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
        readAttr<uint8_t>(attribute));

      log_i("air quality = %u", readAttr<uint8_t>(attribute));
    } break;


    case LUMI_CUSTOM_CLUSTER_TRV_SYSTEM_MODE_ID:
    case LUMI_CUSTOM_CLUSTER_TRV_PRESET_ID:
    case LUMI_CUSTOM_CLUSTER_TRV_CHILD_LOCK_ID:
    case LUMI_CUSTOM_CLUSTER_TRV_BATTERY_ID:
    case LUMI_CUSTOM_CLUSTER_TRV_SCHEDULE_MODE_ID:
    case LUMI_CUSTOM_CLUSTER_TRV_SENSOR_TYPE_ID:
    case LUMI_CUSTOM_CLUSTER_W500_PRESET_ID:
    case LUMI_CUSTOM_CLUSTER_W500_HYSTERESIS_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HVAC,
        NO_CUSTOM_CMD_SID);

      if (!element) {

        log_e("no Hvac channel found for address 0x%04X", short_addr);
        return;
      }
      uint8_t lumi_mode = readAttr<uint8_t>(attribute);

      switch (attribute->id) {


        case LUMI_CUSTOM_CLUSTER_TRV_SYSTEM_MODE_ID: {

          msgZ2SDeviceHvac(
            element, TRV_SYSTEM_MODE_MSG, lumi_mode == 0 ? 0 : 1);
        } break;


        case LUMI_CUSTOM_CLUSTER_TRV_PRESET_ID: {

          // 0 = manual, 1 = auto, 2 = away
          msgZ2SDeviceHvac(
            element, TRV_SCHEDULE_MODE_MSG, lumi_mode == 0 ? 0 : 2);
        } break;


        case LUMI_CUSTOM_CLUSTER_TRV_CHILD_LOCK_ID: {

          msgZ2SDeviceHvac(
            element, TRV_CHILD_LOCK_MSG, lumi_mode == 0 ? 0 : 1);
        } break;


        case LUMI_CUSTOM_CLUSTER_TRV_BATTERY_ID: {

          log_i("lumi trv battery %u", lumi_mode);

          updateSuplaBatteryLevel(
            short_addr, ZBD_BATTERY_LEVEL_MSG, lumi_mode);
        } break;


        case LUMI_CUSTOM_CLUSTER_TRV_SCHEDULE_MODE_ID: {

          msgZ2SDeviceHvac(element, TRV_SCHEDULE_MODE_MSG,
            lumi_mode == 0 ? 0 : 2);
        } break;


        case LUMI_CUSTOM_CLUSTER_W500_PRESET_ID: {

          msgZ2SDeviceHvac(element, TRV_SCHEDULE_MODE_MSG,
            lumi_mode == 8 ? 0 : 2);
        } break;


        case LUMI_CUSTOM_CLUSTER_W500_HYSTERESIS_ID: {

          uint32_t temperature_hysteresis = lumi_mode * 10;
          msgZ2SDeviceHvac(element, TRV_TEMPERATURE_HYSTERESIS_MSG,
            temperature_hysteresis);
        } break;


        case LUMI_CUSTOM_CLUSTER_TRV_SENSOR_TYPE_ID: {

          log_i("lumi trv sensor type %u", lumi_mode);

          msgZ2SDeviceHvac(
            element, TRV_SENSOR_TYPE_MSG, lumi_mode);
        } break;
      }
    } break;
  }
}

/*****************************************************************************/

void Z2S_onIkeaCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  
  log_i(
    "0x%04X, endpoint 0x%x, attribute id 0x%x, size %u", short_addr, endpoint,
    attribute->id, attribute->data.size);

  switch (attribute->id) {


    case IKEA_CUSTOM_CLUSTER_VOC_MEASUREMENT_ID: {
    
      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        IKEA_AIR_QUALITY_SENSOR_VOC_SID);
  
      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_VOC,
          readAttr<float>(attribute));
      else
        no_channel_found_error_func(short_addr);
    } break;
  }
}

/*****************************************************************************/

void Z2S_onBasicReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  
  log_i(
    "short address 0x%04X endpoint 0x%x, attribute id 0x%x, size %u", 
    short_addr, endpoint,attribute->id, attribute->data.size);

  switch (attribute->id) {


    case LUMI_BASIC_PREVENT_RESET_ID: {

      // Aqara E1 switches (lumi.switch.b1nc01/b1lc04/b2lc04...) periodically
      // report genBasic 0xFFF0 = AA 10 05 41 87 ... and reset themselves if
      // the hub never answers. Reply like Z2M lumiPreventReset does.
      if (!attribute->data.value || (attribute->data.size < 5))
        break;

      static const uint8_t lumi_reset_probe[5] = {0xAA, 0x10, 0x05, 0x41, 0x87};
      const uint8_t *data = (const uint8_t *)attribute->data.value;
      uint16_t size = attribute->data.size;
      // octet string may still carry its ZCL length prefix
      if ((size > 5) && (data[0] == size - 1)) { data++; size--; }

      if ((size >= 5) && (memcmp(data, lumi_reset_probe, 5) == 0)) {

        uint8_t lumi_reset_reply[10] = {
          9, 0xAA, 0x10, 0x05, 0x41, 0x47, 0x01, 0x01, 0x10, 0x01 };

        log_i("LUMI prevent reset reply to 0x%04X", short_addr);
        zbGateway.sendAttributeWrite(
          short_addr, 1, ESP_ZB_ZCL_CLUSTER_ID_BASIC,
          LUMI_BASIC_PREVENT_RESET_ID, ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING,
          sizeof(lumi_reset_reply), lumi_reset_reply, false, 1,
          LUMI_MANUFACTURER_CODE);
      }
    } break;


    case LUMI_ATTRIBUTE_CURTAIN_MOTOR_STATE_ID: {

      uint8_t motor_state = readAttr<uint8_t>(attribute);

      if (motor_state == 0)

        zbGateway.sendAttributeRead(
          short_addr, 1, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, 0x0055);
    } break;


    case 0xFF01: {

      logAttributeBytes("FF01", attribute);

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, ALL_ENDPOINTS, ESP_ZB_ZCL_CLUSTER_ID_BASIC, 
        ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

      if (!element) {
    
        log_e("no channel found for address 0x%04X", short_addr);
        return;
      }

      uint8_t lumi_battery_position = scanLumiPayload(
        LUMI_ATTRIBUTE_BATTERY_ID, ESP_ZB_ZCL_ATTR_TYPE_U16, attribute);

      if (lumi_battery_position > 0) {

        uint16_t lumi_battery = readAttr<uint16_t>(attribute, 
          lumi_battery_position) / 100;

        updateSuplaBatteryLevel(
          short_addr, ZBD_BATTERY_VOLTAGE_MSG, lumi_battery);
      }

      element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR,
        NO_CUSTOM_CMD_SID);  

      if (!element) {
    
        log_e("no binary channel found for address 0x%04X", short_addr);
      } 
      else {

        uint8_t lumi_contact_position = scanLumiPayload(
          LUMI_ATTRIBUTE_CONTACT_ID, ESP_ZB_ZCL_ATTR_TYPE_BOOL, attribute);

        if (lumi_contact_position > 0) {

          bool lumi_contact = readAttr<bool>(attribute, 
            lumi_contact_position);

          msgZ2SDeviceIASzone(element, lumi_contact);
        }
      }

      element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR,
        NO_CUSTOM_CMD_SID);  

      if (!element) {
    
        log_e("no T/H channel found for address 0x%04X", short_addr);
        
      }
      else {

        uint8_t lumi_temperature_position = scanLumiPayload(
          LUMI_ATTRIBUTE_TEMPERATURE_ID, ESP_ZB_ZCL_ATTR_TYPE_S16, attribute);

        if (lumi_temperature_position > 0) {

          float lumi_temperature = readAttr<int16_t>(attribute, 
            lumi_temperature_position) / 100.0f;

          msgZ2SDeviceTempHumidityTemp(element, lumi_temperature);
        }

        uint8_t lumi_humidity_position = scanLumiPayload(
          LUMI_ATTRIBUTE_HUMIDITY_ID, ESP_ZB_ZCL_ATTR_TYPE_U16, attribute);

        if (lumi_humidity_position > 0) {

          float lumi_humidity = readAttr<uint16_t>(attribute, 
            lumi_humidity_position) / 100.0f;
          
          msgZ2SDeviceTempHumidityHumi(element, lumi_humidity);
        }
      }

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_PRESSURESENSOR, NO_CUSTOM_CMD_SID);   

      if (!z2s_core) {
    
        log_e("no pressure channel found for address 0x%04X", short_addr);
        
      }
      else {       

        if (z2s_core->getZbDeviceModelId() ==
            Z2S_DEVICE_DESC_LUMI_TEMPHUMIPRESSURE_SENSOR_2) {
          
          //onPressureReceive gets more accurate results
        }
        else {

          uint8_t lumi_pressure_position = scanLumiPayload(
            LUMI_ATTRIBUTE_PRESSURE_ID, ESP_ZB_ZCL_ATTR_TYPE_S32, attribute);

          if (lumi_pressure_position > 0) {

            float lumi_pressure = readAttr<int32_t>(attribute, 
              lumi_pressure_position) / 100.0f;
          
            msgZ2SDevicePressure(z2s_core->getZ2SElementPtr(), lumi_pressure);
          }
        }
      }
    } break;
  }
}

/*****************************************************************************/

static void Z2S_updateSonoffSirenAlarmStatus(
  uint16_t short_addr, uint16_t endpoint, uint8_t alarm_status) {

  //0 - none, 1 - manual, 2 - scene
  if (alarm_status > 2) {

    log_w("unknown SNZB-09P alarm status %u", alarm_status);
    return;
  }

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, SONOFF_CUSTOM_CLUSTER, SUPLA_CHANNELTYPE_RELAY, 
    SONOFF_SIREN_ALARM_SID);

  if ((!z2s_core) || 
      (z2s_core->getChannelModelId() != Z2S_DEVICE_DESC_SONOFF_SIREN)) {

    no_channel_found_error_func(short_addr);
    return;
  }

  msgZ2SDeviceVirtualRelay(z2s_core->getZ2SElementPtr(), alarm_status != 0);
}

/*****************************************************************************/

static void Z2S_updateSonoffSirenPowerSupplyMode(
  uint16_t short_addr, uint8_t power_supply_mode) {

  //0 - battery, 1 - external (USB-C)
  for (Z2S_Core *z2s_core : Z2S_Cores) {

    if ((z2s_core->getChannelShortAddress() == short_addr) &&
        (z2s_core->getChannelModelId() == Z2S_DEVICE_DESC_SONOFF_SIREN)) {

      Supla::Element *element = z2s_core->getZ2SElementPtr();

      if (element && element->getChannel())
        element->getChannel()->setBatteryPowered(power_supply_mode == 0);
    }
  }
}

/*****************************************************************************/

void Z2S_onSonoffCustomClusterReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  uint32_t value = 0;

  switch (attribute->data.size) {


    case 1: 
      value = readAttr<uint8_t>(attribute); 
    break;


    case 4: 
      value = readAttr<uint32_t>(attribute); 
    break;
  }

  log_i(
    "0x%04X, endpoint 0x%x, cluster 0x%x, attribute id 0x%x, size %u, "
    "value %u", short_addr, endpoint, cluster, attribute->id, 
    attribute->data.size, value);

  if (cluster == SONOFF_CUSTOM_CLUSTER_2) {

    switch (attribute->id) {


      case SONOFF_CUSTOM_CLUSTER_2_BUTTON_ID: {

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, SONOFF_CUSTOM_CLUSTER_2,
        SUPLA_CHANNELTYPE_ACTIONTRIGGER, value - 1);    

      if (z2s_core)
        msgZ2SDeviceActionTriggerV2(
          z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
          value - 1);
      else 
        no_channel_found_error_func(short_addr); 
      } break;


      default:

      break;
    };
    return;
  }

  switch (attribute->id) {

    case SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HVAC, 
        NO_CUSTOM_CMD_SID);

      if (!element) {
        no_channel_found_error_func(short_addr);
        return;
      }
      
      msgZ2SDeviceHvac(
        element, TRV_CHILD_LOCK_MSG, readAttr<uint8_t>(attribute));
    } break;

    //TRV-ZBT (fw >= 1.1.6): valve opening, 0..100 %, 0xFF = no value
    case SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_RATIO_ID: {

      if ((attribute->data.type != ESP_ZB_ZCL_ATTR_TYPE_U8) ||
          (attribute->data.size != 1) || (value > 100)) {

        log_w("0x%04X: valve opening ignored", short_addr);
        return;
      }

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_HVAC, 
        NO_CUSTOM_CMD_SID);

      if (!element) {
        no_channel_found_error_func(short_addr);
        return;
      }

      log_i("0x%04X: valve opening %u%%", short_addr, value);

      //before the message: 35 % must not be taken for "on"
      static_cast<Supla::Control::Z2S_TRVInterface *>(element)->
        setTRVPercentageReported();
      msgZ2SDeviceHvac(element, TRV_RUNNING_STATE_MSG, value);
    } break;

    //TP-WGZBA NTC probe: S16 0.01 C or fault code (z2m 
    //parseSonoffTpWgzbaNtcTemperature)
    case SONOFF_CUSTOM_CLUSTER_TP_NTC_TEMPERATURE_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_THERMOMETER, 
        SONOFF_TP_WGZBA_NTC_TEMPERATURE_SID);
      
      if (!element) {
        no_channel_found_error_func(short_addr);
        return;
      }

      uint16_t ntc_raw = readAttr<uint16_t>(attribute);
      int16_t ntc_temperature = (int16_t)ntc_raw;

      if ((ntc_raw == SONOFF_TP_NTC_INVALID_UNKNOWN) ||
          (ntc_raw == SONOFF_TP_NTC_NOT_CONNECTED) ||
          (ntc_raw == SONOFF_TP_NTC_SHORT_CIRCUIT) ||
          (ntc_raw == SONOFF_TP_NTC_ADC_INVALID) ||
          (ntc_temperature < SONOFF_TP_NTC_MINIMUM_RAW)) {

        log_w("TP-WGZBA NTC probe fault/invalid: 0x%04X", ntc_raw);
        msgZ2SDeviceTempHumidityTemp(element, TEMPERATURE_NOT_AVAILABLE);
      } else
        msgZ2SDeviceTempHumidityTemp(
          element, (float)ntc_temperature / 100);
    } break;

    case SONOFF_CUSTOM_CLUSTER_TAMPER_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
        SONOFF_CUSTOM_CLUSTER_TAMPER_SID);
      
      if (!element) {
        no_channel_found_error_func(short_addr);
        return;
      }
      msgZ2SDeviceIASzone(element, readAttr<uint8_t>(attribute));     
    } break;

    case SONOFF_CUSTOM_CLUSTER_ALARM_STATUS_ID:

      Z2S_updateSonoffSirenAlarmStatus(
        short_addr, endpoint, readAttr<uint8_t>(attribute));
    break;

    case SONOFF_CUSTOM_CLUSTER_POWER_SUPPLY_MODE_ID:

      Z2S_updateSonoffSirenPowerSupplyMode(
        short_addr, readAttr<uint8_t>(attribute));
    break;

    case SONOFF_CUSTOM_CLUSTER_ILLUMINATION_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
        SONOFF_PIR_SENSOR_ILLUMINANCE_SID);
      
      if (!element) {
        no_channel_found_error_func(short_addr);
        return;
      }
      msgZ2SDeviceIASzone(element, readAttr<uint8_t>(attribute));      
    } break;

    case SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_EVENT_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
        SUPLA_CHANNELTYPE_RELAY, NO_CUSTOM_CMD_SID);

        if (!element) {
          
          no_channel_found_error_func(short_addr);
          return;
        }

        uint16_t action_event = 0xFFFF;

        switch (value) {
          
          case 2:
            action_event = Supla::ON_CLICK_2;
          break;
          
          case 3:
            action_event = Supla::ON_HOLD;
          break;
          
          case 4:
            action_event = Supla::ON_CLICK_4;
          break;

          case 5:
            action_event = Supla::ON_CLICK_5; 
          break;
          
          default:
            log_w("Unsupported detached relay event value: %lu", value);
          return;
        } 
        log_i("action_event %u", action_event);
        msgZ2SDeviceVirtualRelayValue(
          element, VRV_ACTION_ID, action_event);
    } break;

    case SONOFF_CUSTOM_CLUSTER_AC_CURRENT_ID:
    case SONOFF_CUSTOM_CLUSTER_AC_VOLTAGE_ID:
    case SONOFF_CUSTOM_CLUSTER_AC_POWER_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ELECTRICITY_METER, 
        NO_CUSTOM_CMD_SID); 
      
      if (!element) {
        no_channel_found_error_func(short_addr);
        return;
      }
      switch (attribute->id) {


        case SONOFF_CUSTOM_CLUSTER_AC_CURRENT_ID:

          msgZ2SDeviceElectricityMeter(
            element, Z2S_EM_CURRENT_A_SEL, readAttr<int32_t>(attribute)); 
        break;


        case SONOFF_CUSTOM_CLUSTER_AC_VOLTAGE_ID:

          msgZ2SDeviceElectricityMeter(
            element, Z2S_EM_VOLTAGE_A_SEL, readAttr<int32_t>(attribute)); 
        break;


        case SONOFF_CUSTOM_CLUSTER_AC_POWER_ID:

          msgZ2SDeviceElectricityMeter(
            element, Z2S_EM_ACTIVE_POWER_A_SEL, readAttr<int32_t>(attribute)); 
        break;
      }      
    } break;


    case SONOFF_CUSTOM_CLUSTER_AC_ENERGY_TODAY_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster,
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_ELECTRICITY_METER_ENERGY_TODAY_SID);
      
      if (!element) {

        no_channel_found_error_func(short_addr);
        return;
      }

      double energy_value = (double)readAttr<uint32_t>(attribute);
      
      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        energy_value);     
    } break;


    case SONOFF_CUSTOM_CLUSTER_AC_ENERGY_MONTH_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_ELECTRICITY_METER_ENERGY_MONTH_SID);
      
      if (!element) {

        no_channel_found_error_func(short_addr);
        return;
      }

      double energy_value = (double)readAttr<uint32_t>(attribute);

      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        energy_value);      
    } break;


    case SONOFF_CUSTOM_CLUSTER_AC_ENERGY_YESTERDAY_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_ELECTRICITY_METER_ENERGY_YESTERDAY_SID);
      
      if (!element) {

        no_channel_found_error_func(short_addr);
        return;
      }

      double energy_value = (double)readAttr<uint32_t>(attribute);

      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        energy_value);      
    } break;


    case SONOFF_CUSTOM_CLUSTER_IRRIGATION_CYCLE_MODE_ID: {
        
      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_MODE_SID);
      
      if (!element) {

        no_channel_found_error_func(short_addr);
        return;
      }
      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        readAttr<uint8_t>(attribute)); 
      
      element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
        SONOFF_SMART_VALVE_ON_OFF_SID);
  
      if (element) 
        msgZ2SDeviceVirtualRelay(element, readAttr<bool>(attribute));
    } break;


    case SONOFF_CUSTOM_CLUSTER_RT_IRRIGATION_DURATION_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_TIME_SID);

      if (element)
        msgZ2SDeviceGeneralPurposeMeasurement(
        element, 
        ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_DEC_VALUE, 
        //ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_INIT_VALUE,
        readAttr<uint32_t>(attribute));
    } break;


    case SONOFF_CUSTOM_CLUSTER_RT_IRRIGATION_VOLUME_ID: {

      Supla::Element* element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_VOLUME_SID);

      msgZ2SDeviceGeneralPurposeMeasurement(
        element, 
        ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_DEC_VALUE, 
        readAttr<uint32_t>(attribute));
    } break;
    
    
    case SONOFF_CUSTOM_CLUSTER_TIME_IRRIGATION_CYCLE_ID:
    case SONOFF_CUSTOM_CLUSTER_VOLUME_IRRIGATION_CYCLE_ID:  {

      if ((attribute->data.type != ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING) || 
          (attribute->data.size != 11)) {

        log_e(
          "Smart valve irrigation cycle data invalid or empty: short address "
          "0x%04X, type 0x%02X, size 0x%04X",short_addr, attribute->data.type, 
          attribute->data.size);
        return;
      }
           
      Supla::Element* element_1 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_CYCLE_NUMBER_SID);

      Supla::Element* element_2 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_CYCLES_COUNT_SID);

      Supla::Element* element_3 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_TIME_SID);

      Supla::Element* element_4 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_PAUSE_SID);

      Supla::Element* element_5 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster,
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_VALVE_VOLUME_SID);
      
      if (!(element_1 && element_2 && element_3 && element_4 && element_5)) {

        log_e(
          "No smart valve irrigation cycle channels found for address 0x%04X",
          short_addr);
        return;
      }

      sonoff_smart_valve_cycle_data_t sonoff_smart_valve_cycle_data;

      memcpy(
        &sonoff_smart_valve_cycle_data, attribute->data.value, sizeof(
          sonoff_smart_valve_cycle_data_t));
      
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        sonoff_smart_valve_cycle_data.cycle_number); 

      msgZ2SDeviceGeneralPurposeMeasurement(
        element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        sonoff_smart_valve_cycle_data.cycles_count); 

      if (attribute->id == SONOFF_CUSTOM_CLUSTER_TIME_IRRIGATION_CYCLE_ID)
        msgZ2SDeviceGeneralPurposeMeasurement(
        element_3, 
        ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_INIT_VALUE, 
        __builtin_bswap32(sonoff_smart_valve_cycle_data.cycle_data));

      if (attribute->id == SONOFF_CUSTOM_CLUSTER_VOLUME_IRRIGATION_CYCLE_ID)
        msgZ2SDeviceGeneralPurposeMeasurement(
          element_5, 
          ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_INIT_VALUE, 
          __builtin_bswap32(sonoff_smart_valve_cycle_data.cycle_data));
      
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        __builtin_bswap32(sonoff_smart_valve_cycle_data.cycle_pause));
    } break;


    case SONOFF_CUSTOM_CLUSTER_IRRIGATION_SCHEDULE_STATUS_ID: {

      sonoff_duo_irrigation_status_data_t *status_data = 
        (sonoff_duo_irrigation_status_data_t *)(attribute->data.value);
      
      if (status_data) {

        Supla::Element* element_1 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_DUAL_VALVE_TIME_SID);

        Supla::Element* element_2 = Z2S_findZ2SElement(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SONOFF_SMART_DUAL_VALVE_VOLUME_SID);

        //if (status_data->schedule_status == 0x02)
          log_i(
            "Irrigation Status Report received:\n\r"
            "Status %u<>Type %u<>Mode %u\n\r",
            //" %u\n\rExpected Duration %lu\n\r", 
            status_data->schedule_status,
            status_data->schedule_type, status_data->schedule_mode);
            //,
            //__builtin_bswap32(status_data->expected_end_time) - 
            //__builtin_bswap32(status_data->expected_start_time));

        switch (status_data->schedule_status) {

          
          case 0x00: //start

            msgZ2SDeviceGeneralPurposeMeasurement(
              element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
              __builtin_bswap32(status_data->expected_end_time) - 
              __builtin_bswap32(status_data->expected_start_time));

            msgZ2SDeviceGeneralPurposeMeasurement(
              element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
              __builtin_bswap16(status_data->expected_volume));
          break;


          case 0x01:  //end

            msgZ2SDeviceGeneralPurposeMeasurement(
              element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 0);
            msgZ2SDeviceGeneralPurposeMeasurement(
              element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 0);
          break;


          case 0x02: //running

            msgZ2SDeviceGeneralPurposeMeasurement(
              element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
              __builtin_bswap32(status_data->expected_end_time) - 
              __builtin_bswap32(status_data->actual_end_time));

            msgZ2SDeviceGeneralPurposeMeasurement(
              element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
              __builtin_bswap16(status_data->expected_volume_2) - 
              __builtin_bswap16(status_data->actual_volume));
          break;
        }
      }      
    } break;
  }
}

/*****************************************************************************/

void Z2S_onOnOffReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (attribute->id != ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID) {

    log_e("unknown attribute 0x%04X", attribute->id);
    return;
  }
  
  bool state = readAttr<bool>(attribute);

  bool channel_found = false;

  log_i("0x%04X, endpoint 0x%x, state 0x%x", short_addr, endpoint, state);

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
    NO_CUSTOM_CMD_SID);
  
  if (element) {

    //default On/Off channel
    msgZ2SDeviceVirtualRelay(element, state); 
    channel_found = true;
  }

  // all light channels of the device (dimmer, CCT, RGB, RGBCCT layouts)
  if (msgZ2SDeviceLight(
        short_addr, endpoint, RGBCCTMessage::ON_OFF_STATE_MSG, state) > 0)
    return;

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    NO_CUSTOM_CMD_SID);


  if (z2s_core) {
    
    if (z2s_core->getChannelModelId() == Z2S_DEVICE_DESC_LUMI_MAGNET_SENSOR)
      //AQARA magnet
      msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), state); 
    else
      //anything?
      msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), state); 
    return;
  }
 
  element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_VALVE_OPENCLOSE, 
    NO_CUSTOM_CMD_SID);

  if (element) {
    msgZ2SDeviceVirtualValve(element, state);
    return;
  } 
  
   z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    NO_CUSTOM_CMD_SID);

  if (z2s_core) {
    if (state)
      msgZ2SDeviceActionTriggerV2(
        z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
        NO_CUSTOM_CMD_SID);
    return;
  }

  if (!channel_found)
    no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

void Z2S_onTimeReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster,
  const esp_zb_zcl_attribute_t *attribute) {

  if (attribute->id != ESP_ZB_ZCL_ATTR_TIME_TIME_ID) {

    log_e("unknown attribute 0x%04X", attribute->id);
    return;
  }

  uint32_t utc_time = readAttr<uint32_t>(attribute);
  
  log_i("0x%04X, endpoint 0x%x, flow %lu", short_addr, endpoint, utc_time);

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    SLACKY_DIY_REPEATER_UPTIME_SID);

  if ((z2s_core) && (z2s_core->getChannelModelId() ==
        Z2S_DEVICE_DESC_SLACKY_DIY_REPEATER)) {                         
    msgZ2SDeviceGeneralPurposeMeasurement(
      z2s_core->getZ2SElementPtr(), 
      ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, utc_time); 
  }
  else
    no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

void Z2S_onElectricalMeasurementReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {


  log_i(
    "0x%04X, endpoint 0x%x, attribute id 0x%x, size %u", short_addr, endpoint,
    attribute->id, attribute->data.size);

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ELECTRICITY_METER, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    
    log_e(
      "no electricity meter channel found for address 0x%04X", short_addr);
    return;
  }

  if (attribute->data.value == nullptr) {
      
    log_e("missing data value for address 0x%04X", short_addr);
    return;
  }

  // these report voltage/current/power in 0xFCC0 (and 0x000C), their 0x0B04
  // values (read by the EM keep-alive) are zero or scaled differently
  if ((z2s_core->getChannelModelId() ==
       Z2S_DEVICE_DESC_LUMI_SMART_WALL_OUTLET) ||
      (z2s_core->getChannelModelId() ==
       Z2S_DEVICE_DESC_LUMI_RELAY_ELECTRICITY_METER)) {

    log_i("LumiEM active - skipping EM attribute reporting");
    return;
  }

  Supla::Element* element = z2s_core->getZ2SElementPtr();

  switch (attribute->id) {


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_AC_FREQUENCY_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_FREQUENCY, readAttr<uint16_t>(attribute));
    } break;
    

    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSVOLTAGE_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_VOLTAGE_A_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSVOLTAGE_PHB_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_VOLTAGE_B_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSVOLTAGE_PHC_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_VOLTAGE_C_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSCURRENT_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_CURRENT_A_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSCURRENT_PHB_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_CURRENT_B_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_RMSCURRENT_PHC_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_CURRENT_C_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACTIVE_POWER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACTIVE_POWER_A_SEL, readAttr<int16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACTIVE_POWER_PHB_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACTIVE_POWER_B_SEL, readAttr<int16_t>(attribute));
    } break;

    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACTIVE_POWER_PHC_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACTIVE_POWER_C_SEL, readAttr<int16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_REACTIVE_POWER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_REACTIVE_POWER_A_SEL, readAttr<int16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_REACTIVE_POWER_PH_B_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_REACTIVE_POWER_B_SEL, readAttr<int16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_REACTIVE_POWER_PH_C_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_REACTIVE_POWER_C_SEL, readAttr<int16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_APPARENT_POWER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_APPARENT_POWER_A_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_APPARENT_POWER_PHB_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_APPARENT_POWER_B_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_APPARENT_POWER_PHC_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_APPARENT_POWER_C_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_POWER_FACTOR_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_POWER_FACTOR_A_SEL, readAttr<int8_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_POWER_FACTOR_PH_B_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_POWER_FACTOR_B_SEL, readAttr<int8_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_POWER_FACTOR_PH_C_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_POWER_FACTOR_C_SEL, readAttr<int8_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACVOLTAGE_MULTIPLIER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_VOLTAGE_MUL_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACVOLTAGE_DIVISOR_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_VOLTAGE_DIV_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACCURRENT_MULTIPLIER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_CURRENT_MUL_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACCURRENT_DIVISOR_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_CURRENT_DIV_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACPOWER_MULTIPLIER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_ACTIVE_POWER_MUL_SEL, 
        readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_ACPOWER_DIVISOR_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_ACTIVE_POWER_DIV_SEL, 
        readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_AC_FREQUENCY_MULTIPLIER_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_FREQUENCY_MUL_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_AC_FREQUENCY_DIVISOR_ID: {

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_AC_FREQUENCY_DIV_SEL, readAttr<uint16_t>(attribute));
    } break;


    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_ACTIVE_POWER_ID:
    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_REACTIVE_POWER_ID:
    case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_APPARENT_POWER_ID: {

      int8_t sub_id; 

      switch (attribute->id) {


        case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_ACTIVE_POWER_ID:

          sub_id = ELECTRICITY_METER_TOTAL_ACTIVE_POWER_SID;
        break;


        case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_REACTIVE_POWER_ID:

          sub_id = ELECTRICITY_METER_TOTAL_REACTIVE_POWER_SID;
        break;


        case ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_APPARENT_POWER_ID:

          sub_id = ELECTRICITY_METER_TOTAL_APPARENT_POWER_SID;
        break;
      }

      element = Z2S_findZ2SElement(
        short_addr, endpoint, cluster,
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, sub_id);
      
      if (!element) {

        no_channel_found_error_func(short_addr);
        return;
      }
      double power_value = (attribute->id == 
        ESP_ZB_ZCL_ATTR_ELECTRICAL_MEASUREMENT_TOTAL_APPARENT_POWER_ID) ?
        readAttr<uint16_t>(attribute) : readAttr<int16_t>(attribute);

      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, power_value);
    } break;
  }
}

/******************************************************************************/

void Z2S_onBinaryInputReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  log_i(
    "0x%04X, endpoint 0x%x, attribute id 0x%x, size %u", short_addr, endpoint,
    attribute->id, attribute->data.size);

    Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    
    log_e("no channel found for address 0x%04X", short_addr);
    return;
  }

  if (attribute->data.value == nullptr) {
      
    log_e("missing data value for address 0x%04X", short_addr);
    return;
  }

  switch (attribute->id) {


    case ESP_ZB_ZCL_ATTR_BINARY_INPUT_PRESENT_VALUE_ID: {


      switch (z2s_core->getChannelModelId()) {


        case Z2S_DEVICE_DESC_DIY_BATTERY_CHARGING_SENSOR:
        case Z2S_DEVICE_DESC_DIY_POWER_SOURCE_SENSOR:
        case Z2S_DEVICE_DESC_GENERIC_BINARY_ANALOG_SENSOR: {

          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
            NO_CUSTOM_CMD_SID);   

          if (!element) {
    
            log_e(
              "no binary sensor channel found for address 0x%04X", short_addr);
            return;
          }
          msgZ2SDeviceIASzone(element, readAttr<bool>(attribute));
        } break;
      }
    } break;
  }
}

/******************************************************************************/

// Aqara wall switches (LUMI_SWITCH / LUMI_DOUBLE_SWITCH) report rocker presses
// from their own endpoints: 41 left, 42 right, 51 both; value 1 single press,
// 2 double press. No channel lives there, so - like for a detached SONOFF
// relay - the press becomes an event of the relay channel:
//   left (ep 1), right (ep 2): ON_CLICK_1 single, ON_CLICK_2 double
//   both (ep 1):               ON_CLICK_3 single, ON_CLICK_4 double
// LUMI_DOUBLE_SWITCH has action triggers as well.
// Returns false if it isn't such a press.

static bool Z2S_onLumiSwitchPress(
  uint16_t short_addr, uint16_t endpoint,
  const esp_zb_zcl_attribute_t *attribute) {

  if ((endpoint != LUMI_SWITCH_LEFT_PRESS_EP) &&
      (endpoint != LUMI_SWITCH_RIGHT_PRESS_EP) &&
      (endpoint != LUMI_SWITCH_BOTH_PRESS_EP))
    return false;

  uint8_t relay_endpoint = (endpoint == LUMI_SWITCH_RIGHT_PRESS_EP) ? 2 : 1;

  // endpoint 1 tells the driver: endpoint 2 may be a plain RELAY_1
  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, 1, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, SUPLA_CHANNELTYPE_RELAY,
    NO_CUSTOM_CMD_SID);

  if (!z2s_core)
    return false;

  uint32_t model_id = z2s_core->getChannelModelId();

  if ((model_id != Z2S_DEVICE_DESC_LUMI_SWITCH) &&
      (model_id != Z2S_DEVICE_DESC_LUMI_DOUBLE_SWITCH))
    return false;

  if ((attribute->id != ESP_ZB_ZCL_ATTR_MULTI_VALUE_PRESENT_VALUE_ID) ||
      (attribute->data.value == nullptr))
    return true;

  uint16_t present_value = readAttr<uint16_t>(attribute);

  log_i(
    "LUMI switch press: endpoint %u, value %u", endpoint, present_value);

  if ((present_value != 1) && (present_value != 2))
    return true;

  bool is_double = (present_value == 2);
  uint32_t click_event = is_double ? Supla::ON_CLICK_2 : Supla::ON_CLICK_1;
  int8_t sub_id = is_double ? LUMI_DOUBLE_SWITCH_LEFT_DOUBLE_PRESSED_SID :
                              LUMI_DOUBLE_SWITCH_LEFT_PRESSED_SID;

  if (endpoint == LUMI_SWITCH_RIGHT_PRESS_EP)
    sub_id = is_double ? LUMI_DOUBLE_SWITCH_RIGHT_DOUBLE_PRESSED_SID :
                         LUMI_DOUBLE_SWITCH_RIGHT_PRESSED_SID;

  if (endpoint == LUMI_SWITCH_BOTH_PRESS_EP) {

    click_event = is_double ? Supla::ON_CLICK_4 : Supla::ON_CLICK_3;
    sub_id = is_double ? LUMI_DOUBLE_SWITCH_BOTH_DOUBLE_PRESSED_SID :
                         LUMI_DOUBLE_SWITCH_BOTH_PRESSED_SID;
  }

  Supla::Element *element = Z2S_findZ2SElement(
    short_addr, relay_endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
    SUPLA_CHANNELTYPE_RELAY, NO_CUSTOM_CMD_SID);

  if (element)
    msgZ2SDeviceVirtualRelayValue(element, VRV_ACTION_ID, click_event);
  else
    no_channel_found_error_func(short_addr);

  if (model_id == Z2S_DEVICE_DESC_LUMI_DOUBLE_SWITCH) {

    z2s_core = Z2S_findZ2SCore(
      short_addr, relay_endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
      SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

    if (z2s_core)
      msgZ2SDeviceActionTriggerV2(
        z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id);
  }
  return true;
}

/*****************************************************************************/

void Z2S_onMultistateInputReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute, bool reporting) {

  
  log_i(
    "short address 0x%04X, endpoint 0x%02X, attribute id 0x%04X, size %u", 
    short_addr, endpoint, attribute->id, attribute->data.size);

  // reports only: a read answer repeats the last press
  if (reporting && Z2S_onLumiSwitchPress(short_addr, endpoint, attribute))
    return;

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster, ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    
    log_e("no channel found for address 0x%04X", short_addr);
    return;
  }

  if (attribute->data.value == nullptr) {
      
    log_e("missing data value for address 0x%04X", short_addr);
    return;
  }

  switch (attribute->id) {

    case 0x000E: {

      log_i("ESP_ZB_ZCL_ATTR_MULTI_VALUE_STATE_TEXT_ID");
    } break;

    case ESP_ZB_ZCL_ATTR_MULTI_VALUE_PRESENT_VALUE_ID: {

      uint16_t present_value = readAttr<uint16_t>(attribute);
      log_i("present value = %d", present_value);

      uint32_t model_id = z2s_core->getChannelModelId();

      switch (model_id) {


        case Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER_1: {
      
          Supla::Element* element = Z2S_findZ2SElement(
          short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
          NO_CUSTOM_CMD_SID);
      
          if (element) {

            msgZ2SDeviceRollerShutter(
              element, RS_MOVING_DIRECTION_MSG, (present_value < 2) ? 0 : 1);
            
            if (present_value >= 2) {
        
              zbGateway.sendAttributeRead(
                short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, 
                0x55);
            }
          }
        } break;


        case Z2S_DEVICE_DESC_LUMI_REMOTE_2G_WXKG17LM: {

          if (!reporting) // a read answer repeats the last press
            break;

          int8_t sub_id = 0x7F;

          switch (present_value) {

            case 0:

              sub_id = LUMI_REMOTE_2G_WXKG17LM_HELD_SID;
            break;

            case 1:

              sub_id = LUMI_REMOTE_2G_WXKG17LM_PRESSED_SID;
            break;

            case 2:

              sub_id = LUMI_REMOTE_2G_WXKG17LM_DOUBLE_PRESSED_SID;
            break;
          }

          // both rockers: single press only
          if ((sub_id == 0x7F) ||
              ((endpoint == LUMI_REMOTE_2G_WXKG17LM_BOTH_EP) &&
               (sub_id != LUMI_REMOTE_2G_WXKG17LM_PRESSED_SID)))
            break;

          z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ACTIONTRIGGER,
            sub_id);

          if (z2s_core)
            msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(),
              sub_id);
        } break;


        case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM:
        case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_6F_WXKG11LM: {

          int8_t sub_id = 0x7F;

          if (model_id == Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM) {

            switch (present_value) {

              case 0:
              case 16:

                sub_id = LUMI_SMART_BUTTON_5F_WXKG12LM_HELD_SID;
              break;

              case 1:
              
                sub_id = LUMI_SMART_BUTTON_5F_WXKG12LM_PRESSED_SID;
              break;

              case 2:
              
                sub_id = LUMI_SMART_BUTTON_5F_WXKG12LM_DOUBLE_PRESSED_SID;
              break;

              case 0xFF:
              case 0x11:
              
                sub_id = LUMI_SMART_BUTTON_5F_WXKG12LM_RELEASED_SID;
              break;

              case 0x12:
              
                sub_id = LUMI_SMART_BUTTON_5F_WXKG12LM_SHAKED_SID;
              break;
            }
          }

          if (model_id == Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_6F_WXKG11LM) {

            switch (present_value) {

              case 0:

                sub_id = LUMI_SMART_BUTTON_6F_WXKG11LM_HELD_SID;
              break;

              case 1:
              
                sub_id = LUMI_SMART_BUTTON_6F_WXKG11LM_PRESSED_SID;
              break;

              case 2:
              
                sub_id = LUMI_SMART_BUTTON_6F_WXKG11LM_DOUBLE_PRESSED_SID;
              break;

              case 0xFF:
              
                sub_id = LUMI_SMART_BUTTON_6F_WXKG11LM_RELEASED_SID;
              break;
            }
          }

          z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
            sub_id);

          if (!z2s_core)
            log_i(
              "No LUMI smart button channel found for address 0x%04X", 
              short_addr);
          else 
            msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(),
              sub_id);   
        } break;
      };
    } break;  
  }
}

/******************************************************************************/

void Z2S_onAnalogInputReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute, bool reporting) {

  log_i(
    "0x%04X, endpoint 0x%x, attribute id 0x%x, size %u", short_addr, endpoint,
    attribute->id, attribute->data.size);

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, ALL_ENDPOINTS, cluster, ALL_SUPLA_CHANNEL_TYPES, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    
    log_e("no Supla channel found for address 0x%04X", short_addr);
    return;
  }

  if (attribute->data.value == nullptr) {
      
    log_e("missing data value for address 0x%04X", short_addr);
    return;
  }

  switch (attribute->id) {

    case ESP_ZB_ZCL_ATTR_ANALOG_INPUT_PRESENT_VALUE_ID: {


      switch (z2s_core->getChannelModelId()) {


        case Z2S_DEVICE_DESC_LUMI_DOUBLE_RELAY_ELECTRICITY_METER: {
             
          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ELECTRICITY_METER, 
            NO_CUSTOM_CMD_SID);    

          if (!element) {
    
            log_e(
              "no EM channel found for address 0x%04X", short_addr);
            return;
          }
          float ac_power = readAttr<float>(attribute);

          msgZ2SDeviceElectricityMeter(
            element, Z2S_EM_ACTIVE_POWER_A_SEL, ac_power);
        } break;


        case Z2S_DEVICE_DESC_LUMI_RELAY_ELECTRICITY_METER: {
             
          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, ALL_ENDPOINTS, cluster, 
            SUPLA_CHANNELTYPE_ELECTRICITY_METER, NO_CUSTOM_CMD_SID);    

          if (!element) {
    
            log_e(
              "no EM channel found for address 0x%04X", short_addr);
            return;
          }
          float ac_power = readAttr<float>(attribute);

          msgZ2SDeviceElectricityMeter(
            element, Z2S_EM_ACTIVE_POWER_A_SEL, ac_power * 1000);
        } break;

        
        case Z2S_DEVICE_DESC_LUMI_AIR_QUALITY_SENSOR: {

          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, endpoint, cluster, 
            SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
            LUMI_AIR_QUALITY_SENSOR_VOC_SID);    

          if (!element) {
    
            log_e("no GPM channel found for address 0x%04X", short_addr);
            return;
          }       
          msgZ2SDeviceGeneralPurposeMeasurement(
            element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            readAttr<float>(attribute));
        } break;


        case Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER_1: {

          if (reporting) {

            zbGateway.sendAttributeRead(
              short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ANALOG_OUTPUT, 
              0x55);
            return;
          }
          
          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_RELAY, 
            NO_CUSTOM_CMD_SID);    

          if (!element) {
    
            log_e(
              "no RS channel found for address 0x%04X", short_addr);
            return;
          }       
          uint16_t lift_percentage = 100 - readAttr<float>(attribute);

          msgZ2SDeviceRollerShutter(
            element, RS_CURRENT_POSITION_LIFT_PERCENTAGE_MSG, lift_percentage);
        } break;


        case Z2S_DEVICE_DESC_DIY_BATTERY_CHARGING_SENSOR:
        case Z2S_DEVICE_DESC_GENERIC_BINARY_ANALOG_SENSOR: {

          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, endpoint, cluster, 
            SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);    

          if (!element) {
    
            log_e("no GPM channel found for address 0x%04X", short_addr);
            return;
          }       
          msgZ2SDeviceGeneralPurposeMeasurement(
            element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            readAttr<float>(attribute));
        } break;


        case Z2S_DEVICE_DESC_GENERIC_ANALOG_SENSOR: {

          Supla::Element* element = Z2S_findZ2SElement(
            short_addr, endpoint, cluster, 
            SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);    

          if (!element) {
    
            log_e("no GPM channel found for address 0x%04X", short_addr);
            return;
          }       
          msgZ2SDeviceGeneralPurposeMeasurement(
            element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            readAttr<float>(attribute));
        } break;
      }

      log_i("present value = %f", readAttr<float>(attribute));
    } break;  
  }
}

/*****************************************************************************/

void Z2S_onMeteringReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  log_i(
    "0x%04X, endpoint 0x%x, attribute id 0x%x, size %u", short_addr, endpoint,
     attribute->id, attribute->data.size);

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_ELECTRICITY_METER, 
    NO_CUSTOM_CMD_SID);

  if (!element) {
    
    log_e(
      "no electricity meter channel found for address 0x%04X", short_addr);
    return;
  }

  if (attribute->data.value == nullptr) {
      
    log_e("missing data value for address 0x%04X", short_addr);
    return;
  }

  switch (attribute->id) {


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_SUMMATION_DELIVERED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_fwd_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_FWD_BALANCED_ENERGY_SEL, act_fwd_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_TIER1_SUMMATION_DELIVERED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_fwd_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_FWD_ENERGY_A_SEL, act_fwd_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_TIER2_SUMMATION_DELIVERED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_fwd_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_FWD_ENERGY_B_SEL, act_fwd_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_TIER3_SUMMATION_DELIVERED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_fwd_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_FWD_ENERGY_C_SEL, act_fwd_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_SUMMATION_RECEIVED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_rvr_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_RVR_BALANCED_ENERGY_SEL, act_rvr_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_TIER1_SUMMATION_RECEIVED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_rvr_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_RVR_ENERGY_A_SEL, act_rvr_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_TIER2_SUMMATION_RECEIVED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_rvr_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_RVR_ENERGY_B_SEL, act_rvr_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_CURRENT_TIER3_SUMMATION_RECEIVED_ID: {
      
      esp_zb_uint48_t *value = (esp_zb_uint48_t *)attribute->data.value;
      uint64_t act_rvr_energy = (((uint64_t)value->high) << 32) + value->low;
    
      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_RVR_ENERGY_C_SEL, act_rvr_energy);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_MULTIPLIER_ID: {

      esp_zb_uint24_t *value = (esp_zb_uint24_t *)attribute->data.value;
      uint32_t energy_multiplier = (((uint32_t)value->high) << 16) + 
        value->low;

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_FWD_ENERGY_MUL_SEL, energy_multiplier);
    } break;


    case ESP_ZB_ZCL_ATTR_METERING_DIVISOR_ID: {

      esp_zb_uint24_t *value = (esp_zb_uint24_t *)attribute->data.value;
      uint32_t energy_divisor = (((uint32_t)value->high) << 16) + value->low;

      msgZ2SDeviceElectricityMeter(
        element, Z2S_EM_ACT_FWD_ENERGY_DIV_SEL, energy_divisor);
    } break;
  }
}

/*****************************************************************************/

void Z2S_onCurrentLevelReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  RGBCCTMessage light_msg;
  uint32_t level;

  switch (attribute->id) {


    case ESP_ZB_ZCL_ATTR_LEVEL_CONTROL_CURRENT_LEVEL_ID:
  
      light_msg = RGBCCTMessage::LEVEL_CONTROL_MSG;
      level = readAttr<uint8_t>(attribute);
    break;


    case 0xF000: //Tuya level 0..1000
  
      light_msg = RGBCCTMessage::LEVEL_1000_MSG;
      level = readAttr<uint16_t>(attribute);
    break;


    default:
    return;
  }

  log_i(
    "0x%04X, endpoint 0x%02X, cluster 0x%04X, attribute 0x%04X, level %lu", 
    short_addr, endpoint, cluster, attribute->id, (unsigned long)level);

  if (msgZ2SDeviceLight(short_addr, endpoint, light_msg, level) == 0)
    no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

void Z2S_onBatteryReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_attribute_t *attribute) {

  uint8_t battery_remaining = readAttr<uint8_t>(attribute);
  
  log_i(
    "short adddress 0x%04X, endpoint 0x%x, cluster 0x%x, battery 0x%x", 
    short_addr, endpoint, cluster, battery_remaining);

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, -1, cluster, ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);
  
  if (!element) {

    no_channel_found_error_func(short_addr);
    return;
  }
  
  switch (attribute->id) {


    case ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID:

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_PERCENTAGE_MSG, battery_remaining, false); 
    break;


    case ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID: {

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_VOLTAGE_MSG, battery_remaining, false);

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        SLACKY_DIY_REPEATER_VOLTAGE_SID);

      if ((z2s_core) && (z2s_core->getChannelModelId() ==
        Z2S_DEVICE_DESC_SLACKY_DIY_REPEATER)) {                         
          msgZ2SDeviceGeneralPurposeMeasurement(
          z2s_core->getZ2SElementPtr(), 
          ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, battery_remaining); 
      }
    } break;
  }
}

/*****************************************************************************/

void Z2S_onIASzoneStatusChangeNotification(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster, 
  const esp_zb_zcl_ias_zone_status_change_notification_message_t *message, 
  const esp_zb_zcl_attribute_t *attribute) {

  int iaszone_status = 0;
  bool skip_generic_check = false;

  if (message)
    iaszone_status = message->zone_status;

  if (attribute)
    if (attribute->id != ESP_ZB_ZCL_ATTR_IAS_ZONE_ZONESTATUS_ID) {

      log_e("unknown attribute 0x%04X", attribute->id);
      return;
    } 
    else
      iaszone_status = readAttr<uint16_t>(attribute);

  log_i(
    "0x%04X, endpoint 0x%x, cluster 0x%x, zone status 0x%x", short_addr, 
    endpoint, cluster, iaszone_status);

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    TUYA_VIBRATION_SENSOR_CONTACT_SID);
  
  if (element) {

    log_i(
      "IASZONE - TUYA_VIBRATION_SENSOR_CONTACT_SID channel:%x, status: %x", 
      element->getChannelNumber(), iaszone_status);

    msgZ2SDeviceIASzone(element, (iaszone_status & 1));
    return;
  }
  
  element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    IAS_ZONE_ALARM_1_SID);

  if (element) {

    log_i(
      "IASZONE - IAS_ZONE_ALARM_1_SID channel:%x, status: %x", 
      element->getChannelNumber(), iaszone_status);
    
    if (iaszone_status < 0x0400)
      msgZ2SDeviceIASzone(element, (iaszone_status & 1));
    else
      msgZ2SDeviceIASzone(element, (iaszone_status & 0x0400));

    skip_generic_check = true;
  }

  element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    IAS_ZONE_ALARM_2_SID);

  if (element) {

    log_i(
      "IASZONE - IAS_ZONE_ALARM_2_SID: channel:%x, status: %x", 
      element->getChannelNumber(), iaszone_status);

    msgZ2SDeviceIASzone(element, (iaszone_status & 2));

    skip_generic_check = true;
  }

  element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    IAS_ZONE_TAMPER_SID);

  if (element) {

    log_i(
      "IASZONE - IAS_ZONE_TAMPER_SID channel:%x, status: %x", 
      element->getChannelNumber(), iaszone_status);

    msgZ2SDeviceIASzone(element, (iaszone_status & 4));

    skip_generic_check = true;
  }
  
  element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    IAS_ZONE_LOW_BATTERY_SID);

  if (element) {

    log_i(
      "IASZONE - IAS_ZONE_LOW_BATTERY_SID channel:%x, status: %x", 
      element->getChannelNumber(), iaszone_status);

    msgZ2SDeviceIASzone(element, (iaszone_status & 8));

    skip_generic_check = true;
  }

  if (skip_generic_check)
    return;
  
  element = Z2S_findZ2SElement(
    short_addr, endpoint, cluster, SUPLA_CHANNELTYPE_BINARYSENSOR, 
    NO_CUSTOM_CMD_SID);

  if (element) {

    log_i(
      "IASZONE - NO_CUSTOM_CMD_SID channel:%x, status: %x", 
      element->getChannelNumber(), iaszone_status);
    
    msgZ2SDeviceIASzone(element, (iaszone_status & 1));
    return;
  }

  no_channel_found_error_func(short_addr);
}

/*****************************************************************************/

bool compareBuffer(uint8_t *buffer, uint8_t buffer_size, char *lookup_str) {
  
  char byte_str[3];
  byte_str[2] = '\0';

  for (int i = 0; i < buffer_size; i++) {
      memcpy(byte_str, lookup_str + (i * 2), 2);
      if (strtoul(byte_str, nullptr, 16) != *((uint8_t*)(buffer + i)))
        return false;
  }
  return true;
}

/*****************************************************************************/

bool processPhilipsCommands(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint8_t buffer_size, uint8_t *buffer) {

    log_i(
      "endpoint (0x%x), command id (0x%x), buffer_size (0x%x)", 
      endpoint, command_id, buffer_size);

    if ((command_id == 0) && (buffer_size == 8)) {

      uint8_t button_id = *buffer;
      uint8_t action_id = *(buffer + 4);
      uint8_t is_valid  = *(buffer + 2);
      uint16_t duration = ((*(buffer + 7)) << 8) | (*(buffer + 6));

      log_i(
        "is_valid = %d, button_id = %d, action_id = %d, duration = %d",
        is_valid, button_id, action_id, duration);

      uint8_t sub_id = 4 * (button_id - 1);
      sub_id += action_id;

      Z2S_Core *z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
        sub_id);

      if (!z2s_core)
        log_i("No PHILIPS HUE channel found for address 0x%04X", short_addr);
      else 
        msgZ2SDeviceActionTriggerV2(
          z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(),
          sub_id);
      return true;
    }
    return false;
}

/*****************************************************************************/

bool processIkeaBilresaCommands(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint8_t buffer_size, uint8_t *buffer) {

  log_i(
    "IKEA BILRESA command: cluster(0x%x), command id(0x%x)", cluster_id, 
    command_id);
  
  uint8_t sub_id = 0x7F;

  uint8_t hold_mode = 0;

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
  
    no_channel_found_error_func(short_addr);
    return false;
  }

  // 1. Check On/Off Cluster
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) {
    
    switch(command_id) {


      case 0x01:

        sub_id = IKEA_CUSTOM_CMD_BILRESA_ON_PRESSED_SID;
      break;


      case 0x00:

        sub_id = IKEA_CUSTOM_CMD_BILRESA_OFF_PRESSED_SID;
      break;
    }
  }

  // 2. Check Level Control Cluster
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) {

    switch (command_id) {

      case 0x01: {// Move

        if (compareBuffer(buffer, buffer_size, "0053")) 
          sub_id = IKEA_CUSTOM_CMD_BILRESA_ON_HELD_SID;
        else 
        if (compareBuffer(buffer, buffer_size, "0153")) 
          sub_id = IKEA_CUSTOM_CMD_BILRESA_OFF_HELD_SID;

        hold_mode = 1;
      } break;

      case 0x07: {

        hold_mode = 2;
      } break;
    }
  }

  // 3. Check Scenes Cluster
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) {

    switch (command_id) {

      case 0x07: {

        if (compareBuffer(buffer, buffer_size, "00010D00")) 
          sub_id = IKEA_CUSTOM_CMD_BILRESA_ON_DOUBLE_PRESSED_SID;
        else 
        if (compareBuffer(buffer, buffer_size, "01010D00")) 
          sub_id = IKEA_CUSTOM_CMD_BILRESA_OFF_DOUBLE_PRESSED_SID;
      } break;
    }
  }
  
  log_i("IKEA BILRESA sub id %d, %u", sub_id, sub_id);

  if (hold_mode == 2) {

    z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    IKEA_CUSTOM_CMD_BILRESA_ON_HELD_SID);

    if (!z2s_core)
      log_i("No IKEA BILRESA channel found for address 0x%04X", short_addr);
    else 
      msgZ2SDeviceActionTriggerV2(
        z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
        IKEA_CUSTOM_CMD_BILRESA_ON_HELD_SID, hold_mode);

    z2s_core = Z2S_findZ2SCore(
      short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
      IKEA_CUSTOM_CMD_BILRESA_OFF_HELD_SID);

    if (!z2s_core)
      log_i("No IKEA BILRESA channel found for address 0x%04X", short_addr);
    else 
      msgZ2SDeviceActionTriggerV2(
        z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
        IKEA_CUSTOM_CMD_BILRESA_OFF_HELD_SID, hold_mode);

    return true;
  }
  
  if (sub_id == 0x7F) return false;

  z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    sub_id);

  if (!z2s_core)
    log_i("No IKEA BILRESA channel found for address 0x%04X", short_addr);
  else 
    msgZ2SDeviceActionTriggerV2(
      z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id, 
      hold_mode);
  return true;
}

/*****************************************************************************/

bool processIkeaBilresaWheelCommands(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint8_t buffer_size, uint8_t *buffer) {

  log_i(
    "IKEA BILRESA WHEEL command: cluster(0x%x), command id(0x%x)", cluster_id, 
    command_id);
  
  uint8_t sub_id = 0x7F;

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
  
    no_channel_found_error_func(short_addr);
    return false;
  }

  // 1. Check On/Off Cluster
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) {
    
    switch(command_id) {


      case 0x00:
      case 0x01:

        sub_id = IKEA_CUSTOM_CMD_BILRESA_WHEEL_PRESSED_SID;
      break;
    }
  }

  // 2. Check Level Control Cluster
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) {

    switch (command_id) {

      case 0x00: {// Move to level

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
          IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_RIGHT_SID);

        if (!z2s_core) {

          log_i(
            "No IKEA BILRESA WHEEL channel found for address 0x%04X", 
            short_addr);

          return false;
        }

        uint8_t button_last_value = *buffer;


        //if (millis() - z2s_core->getButtonLastSeenMs() > 1000) {
        if (z2s_core->getButtonLastValue() < 0) {

          //z2s_core->setButtonLastSeenMs(millis());
          z2s_core->setButtonLastValue(button_last_value);

          return true;
        }
        else {

          if ((button_last_value == 1) || 
              (button_last_value < z2s_core->getButtonLastValue()))
            sub_id = IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_LEFT_SID;    
          else
            sub_id = IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_RIGHT_SID;
          
          //z2s_core->setButtonLastSeenMs(millis());
          z2s_core->setButtonLastValue(button_last_value);
        }
      } break;
    }
  }

  // 3. Check Scenes Cluster
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) {

    switch (command_id) {

      case 0x07: {

        if (compareBuffer(buffer, buffer_size, "00010D00")) 
          sub_id = IKEA_CUSTOM_CMD_BILRESA_WHEEL_DOUBLE_PRESSED_SID;
        else 
        if (compareBuffer(buffer, buffer_size, "01010D00")) 
          sub_id = IKEA_CUSTOM_CMD_BILRESA_WHEEL_TRIPLE_PRESSED_SID;
      } break;
    }
  }
  
  log_i("IKEA BILRESA sub id %d, %u", sub_id, sub_id);

  if (sub_id == 0x7F) return false;

  z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    sub_id);

  if (!z2s_core)
    log_i(
      "No IKEA BILRESA WHEEL channel found for address 0x%04X", short_addr);
  else 
    msgZ2SDeviceActionTriggerV2(
      z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id);

  return true;
}

/*****************************************************************************/

bool processIkeaTradfriRemoteCommands(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id,
  uint8_t command_id, uint8_t buffer_size, uint8_t *buffer) {

  log_i(
    "IKEA TRADFRI REMOTE command: cluster(0x%x), command id(0x%x), size(%u)",
    cluster_id, command_id, buffer_size);

  uint8_t sub_id = 0x7F;
  uint8_t hold_mode = 0;

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER,
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    no_channel_found_error_func(short_addr);
    return false;
  }

  // 1. On/Off Cluster (0x0006)
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) {

    if (command_id == 0x02) { // Toggle
      sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_TOGGLE_PRESSED_SID;
    }
  }

  // 2. Level Control Cluster (0x0008)
  else if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) {

    switch (command_id) {

      case 0x04: // MoveToLevelWithOnOff -> toggle_hold (one-shot, no release)
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_TOGGLE_HELD_SID;
        hold_mode = 0;
        break;

      case 0x06: // StepWithOnOff -> brightness_up_click
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_UP_PRESSED_SID;
        break;

      case 0x05: // MoveWithOnOff -> brightness_up_hold
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_UP_HELD_SID;
        hold_mode = 1;
        break;

      case 0x07: // StopWithOnOff -> brightness_up_release
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_UP_HELD_SID;
        hold_mode = 2;
        break;

      case 0x02: // Step -> brightness_down_click
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_DOWN_PRESSED_SID;
        break;

      case 0x01: // Move -> brightness_down_hold
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_DOWN_HELD_SID;
        hold_mode = 1;
        break;

      case 0x03: // Stop -> brightness_down_release
        sub_id = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_DOWN_HELD_SID;
        hold_mode = 2;
        break;
    }
  }

  // 3. Scenes Cluster (0x0005)
  else if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) {

    switch (command_id) {

      case 0x07: { // tradfriArrowSingle (LE uint16 value in bytes 0..1)
        if (!buffer || buffer_size < 2)
          return false;

        uint16_t value = (uint16_t)buffer[0] | ((uint16_t)buffer[1] << 8);
        if (value == 2)
          return true; // Sent alongside toggle_hold, ignore

        sub_id = (value == 257)
          ? IKEA_CUSTOM_CMD_TRADFRI_REMOTE_LEFT_PRESSED_SID
          : IKEA_CUSTOM_CMD_TRADFRI_REMOTE_RIGHT_PRESSED_SID;
      } break;

      case 0x08: { // tradfriArrowHold (LE uint16 value in bytes 0..1)
        if (!buffer || buffer_size < 2)
          return false;

        uint16_t value = (uint16_t)buffer[0] | ((uint16_t)buffer[1] << 8);
        sub_id = (value == 3329)
          ? IKEA_CUSTOM_CMD_TRADFRI_REMOTE_LEFT_HELD_SID
          : IKEA_CUSTOM_CMD_TRADFRI_REMOTE_RIGHT_HELD_SID;
        hold_mode = 1;
      } break;

      case 0x09: { // tradfriArrowRelease -> stop hold on both arrow channels
        static constexpr uint8_t arrow_hold_sids[2] = {
          IKEA_CUSTOM_CMD_TRADFRI_REMOTE_LEFT_HELD_SID,
          IKEA_CUSTOM_CMD_TRADFRI_REMOTE_RIGHT_HELD_SID
        };

        for (uint8_t i = 0; i < 2; i++) {
          z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER,
            arrow_hold_sids[i]);

          if (z2s_core && z2s_core->isActionTriggerV2())
            msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), true, arrow_hold_sids[i], 2);
        }
        return true;
      } break;
    }
  }

  log_i("IKEA TRADFRI REMOTE sub id %u, hold_mode %u", sub_id, hold_mode);

  if (sub_id == 0x7F)
    return false;

  z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

  if (!z2s_core) {
    log_i(
      "No IKEA TRADFRI REMOTE channel found for address 0x%04X, sub_id %u",
      short_addr, sub_id);
  } else if ((hold_mode < 2) || z2s_core->isActionTriggerV2()) {
    msgZ2SDeviceActionTriggerV2(
      z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id,
      hold_mode);
  }

  return true;
}

/*****************************************************************************/

bool processIkeaSymfoniskCommands(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint8_t buffer_size, uint8_t *buffer) {

  log_i(
    "IKEA SYMFONISK/SOMRIG command: cluster(0x%x), command id(0x%x)", 
    cluster_id, command_id);
  
  uint8_t sub_id = 0x7F;

  bool is_IKEA_FC80_EP_2 = false;
  bool is_IKEA_FC80_EP_3 = false;
  bool is_IKEA_FC7F_C_1 = false;
  bool isSomrig = false;

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
  
    no_channel_found_error_func(short_addr);
    return false;
  }

  if ((z2s_core->getChannelModelId() == 
       Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_1) ||
      (z2s_core->getChannelModelId() == 
       Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_2))
    isSomrig = true;

  if (isSomrig) {
    if ((cluster_id == 0xFC80) && (endpoint == 1))
      is_IKEA_FC80_EP_2 = true;
  else
    if ((cluster_id == 0xFC80) && (endpoint == 2))
      is_IKEA_FC80_EP_3 = true;  
  } 
  else {
    if ((cluster_id == 0xFC80) && (endpoint == 2))
      is_IKEA_FC80_EP_2 = true;
    else
    if ((cluster_id == 0xFC80) && (endpoint == 3))
      is_IKEA_FC80_EP_3 = true;
    else
    if ((cluster_id == 0xFC7F) && (command_id == 1))
      is_IKEA_FC7F_C_1 = true;
  }

  // 1. Check On/Off Cluster
  if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && (command_id == 0x02))
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_PLAY_SID;
  // 2. Check Level Control Cluster
  else 
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) {

    switch (command_id) {

      case 0x01: {// Move

        if (compareBuffer(buffer, buffer_size, "00FF0000") || 
            compareBuffer(buffer, buffer_size, "00C30000")) {
          sub_id = IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_UP_SID;
        } 
        else 
        if (compareBuffer(buffer, buffer_size, "01FF0000") || 
            compareBuffer(buffer, buffer_size, "01C30000")) {
          sub_id = IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_DOWN_SID;
        }
        } break;
          
      case 0x02: {// Step

        if (compareBuffer(buffer, buffer_size, "000100000000")) {
          sub_id = IKEA_CUSTOM_CMD_SYMFONISK_NEXT_TRACK_SID;
        } 
        else 
        if (compareBuffer(buffer, buffer_size, "010100000000")) {
          sub_id = IKEA_CUSTOM_CMD_SYMFONISK_PREV_TRACK_SID;
        }
      } break;
          
      case 0x05: {// Step/Move

        if (compareBuffer(buffer, buffer_size, "00FF")) {
          sub_id = IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_UP_SID;
        } 
        else 
        if (compareBuffer(buffer, buffer_size, "01FF")) {
          sub_id = IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_DOWN_SID;
        }
      } break;
    }
  }
  // 3. Check Endpoint 2 (Single Dot)
  else if (is_IKEA_FC80_EP_2) {

    switch (command_id) {

      case 0x01: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_PRESSED_SID;         
      break;

      case 0x02: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_HELD_SID;            
      break;

      case 0x03: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_SHORT_RELEASED_SID;  
      break;

      case 0x04: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_LONG_RELEASED_SID;  
      break;

      case 0x06: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_DOUBLE_PRESSED_SID;  
      break;
    }
  } 
  // 4. Check Endpoint 3 (Two Dots)
  else if (is_IKEA_FC80_EP_3) {

    switch (command_id) {

      case 0x01: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_PRESSED_SID;        
      break;

      case 0x02: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_HELD_SID;           
      break;

      case 0x03: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_SHORT_RELEASED_SID; 
      break;

      case 0x04: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_LONG_RELEASED_SID;  
      break;

      case 0x06: 
        sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_DOUBLE_PRESSED_SID; 
      break;
    }
  }
  
  //Symfonsik gen 2 legacy

  if (is_IKEA_FC7F_C_1 && compareBuffer(buffer, buffer_size, "0101")) {
    endpoint = 2;
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_PRESSED_SID;
  } else
  if (is_IKEA_FC7F_C_1 && compareBuffer(buffer, buffer_size, "0102")) {
    endpoint = 2;
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_SHORT_RELEASED_SID;
  } else
  if (is_IKEA_FC7F_C_1 && compareBuffer(buffer, buffer_size, "0201")) {
    endpoint = 3;
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_PRESSED_SID;
  } else
  if (is_IKEA_FC7F_C_1 && compareBuffer(buffer, buffer_size, "0202")) {
    endpoint = 3;
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_SHORT_RELEASED_SID;
  } else
  if (is_IKEA_FC7F_C_1 && compareBuffer(buffer, buffer_size, "0103")) {
    endpoint = 2;
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOT_DOUBLE_PRESSED_SID;
  }
  if (is_IKEA_FC7F_C_1 && compareBuffer(buffer, buffer_size, "0203")) {
    endpoint = 3;
    sub_id = IKEA_CUSTOM_CMD_SYMFONISK_DOTS_DOUBLE_PRESSED_SID;
  }

  log_i("IKEA SYMFONISK/SOMRIG sub id %d, %u", sub_id, sub_id);
  
  
  if (sub_id == 0x7F) return false;

  z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

  if (!z2s_core)
    log_i(
  "No IKEA SYMFONISK/SOMRIG channel found for address 0x%04X", short_addr);
  else 
    msgZ2SDeviceActionTriggerV2(
      z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id);
  return true;
}

/*****************************************************************************/

bool processEglo99099Commands(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint16_t group_id, uint8_t buffer_size, 
  uint8_t *buffer) {

  log_i(
    "EGLO CONNECT2 REMOTE command: cluster(0x%x), command id(0x%x), "
    "group(0x%x), buf_size(%u)", cluster_id, command_id, group_id, 
    buffer_size);

  int8_t group_idx = (group_id >= 32778 && group_id <= 32780) ? 
    (group_id - 32778) : 0;

  uint8_t sub_id = 0x7F;
  uint8_t hold_mode = 0; 

  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    no_channel_found_error_func(short_addr);
    return false;
  }

  uint32_t now_ms = millis();

  // =========================================================================
  // 1. Check On/Off Cluster (0x0006)
  // =========================================================================
  if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) {
    
    switch (command_id) {
      
      
      case 0x01: { // ON (with 500ms suppression after non-ON actions)
        
        if ((now_ms - z2s_core->getLastNonOnActionMs()) < 500) {
          log_i("EGLO CONNECT2 REMOTE: suppressing spurious ON command");
          return true;
        }
        sub_id = EGLO_CUSTOM_CMD_EGLO_99099_ON_PRESSED_G1_SID + 
          group_idx;
      } break;


      case 0x00: { // OFF
        sub_id = EGLO_CUSTOM_CMD_EGLO_99099_OFF_PRESSED_G1_SID + 
          group_idx;
      } break;
    }
  }

  // =========================================================================
  // 2. Check Level Control Cluster (0x0008)
  // =========================================================================
  else if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) {
    
    switch (command_id) {
      
      
      case 0x02: // Step
      case 0x06: { // StepWithOnOff (buffer[0] = step_mode: 0x00 = Up, 0x01 = Down)
        
        if (buffer_size >= 1) {
          if (buffer[0] == 0x00) {
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_BRIGHTNESS_UP_PRESSED_G1_SID + group_idx;
          } else if (buffer[0] == 0x01) {
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_BRIGHTNESS_DOWN_PRESSED_G1_SID + group_idx;
          }
        }
      } break;


      case 0x10: { // AwoX Custom Refresh / CANDLE_MODE (ZCL cmd 0x10 = 16)
        
        // Payload: [0]=0x00/0x01, [1]=0x01 (short press) or 0x02 (long press)
        if (buffer_size >= 2) {
          z2s_core->setLastNonOnActionMs(now_ms);
          if ((buffer[0] == 0x00 || buffer[0] == 0x01) && buffer[1] == 0x01) {
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_CANDLE_MODE_PRESSED_G1_SID + (group_idx * 2);
          } else if (buffer[0] == 0x01 && buffer[1] == 0x02) {
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_CANDLE_MODE_HELD_G1_SID + (group_idx * 2);
          }
        }
      } break;
    }
  }

  // =========================================================================
  // 3. Check Scenes Cluster (0x0005)
  // =========================================================================
  else if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) {

    // Payload for Recall (0x05) and Store (0x04): [0..1] = GroupID (LE), [2] = SceneID (1 or 2)
    if (buffer_size >= 3) {
      
      uint8_t scene_id = buffer[2];
      
      switch (command_id) {
        
        
        case 0x05: { // commandRecall (Short press FAVOURITE_1 / FAVOURITE_2)
          if (scene_id == 0x01)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_FAVOURITE_1_PRESSED_G1_SID + (group_idx * 2);
          else if (scene_id == 0x02)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_FAVOURITE_2_PRESSED_G1_SID + (group_idx * 2);
        } break;


        case 0x04: { // commandStore (Long press FAVOURITE_1 / FAVOURITE_2)
          if (scene_id == 0x01)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_FAVOURITE_1_HELD_G1_SID + (group_idx * 2);
          else if (scene_id == 0x02)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_FAVOURITE_2_HELD_G1_SID + (group_idx * 2);
        } break;
      }
    }
  }

  // =========================================================================
  // 4. Check Color Control Cluster (0x0300)
  // =========================================================================
  else if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL) {
    z2s_core->setLastNonOnActionMs(now_ms); // All 0x0300 commands trigger a spurious ON after

    switch (command_id) {
      
      
      case 0x30: { // AwoX Custom Short Press Color (ZCL cmd 0x30 = 48)
        // Payload: [0] = 0x00, [1] = Hue (254/255=Red, 84/85=Green, 169/170=Blue)
        if (buffer_size >= 2 && buffer[0] == 0x00) {
          uint8_t hue = buffer[1];
          if (hue == 254 || hue == 255)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_RED_PRESSED_G1_SID + (group_idx * 2);
          else if (hue == 84 || hue == 85)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_GREEN_PRESSED_G1_SID + (group_idx * 2);
          else if (hue == 169 || hue == 170)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_BLUE_PRESSED_G1_SID + (group_idx * 2);
        }
      } break;

      
      case 0x06: { // commandMoveToHueAndSaturation (Long Press Color)
        // Payload: [0] = Hue, [1] = Saturation, [2..3] = TransitionTime
        if (buffer_size >= 1) {
          uint8_t hue = buffer[0];
          if (hue == 254 || hue == 255)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_RED_HELD_G1_SID + (group_idx * 2);
          else if (hue == 84 || hue == 85)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_GREEN_HELD_G1_SID + (group_idx * 2);
          else if (hue == 169 || hue == 170)
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_BLUE_HELD_G1_SID + (group_idx * 2);
        }
      } break;

      
      case 0x01:   // commandMoveHue (awox_refresh_colored)
      case 0x41: { // commandEnhancedMoveHue (refresh_colored_button: movemode 1 = short, 3 = long)
        // Payload: [0] = MoveMode (0x01 = Short Press COLOR_CHANGE)
        if (buffer_size >= 1 && buffer[0] == 0x01) {
          sub_id = EGLO_CUSTOM_CMD_EGLO_99099_COLOR_CHANGE_PRESSED_G1_SID + group_idx;
        }
      } break;

      
      case 0x4C: { // commandStepColorTemp
        
        if (buffer_size >= 1) {
          if (buffer[0] == 0x01) {
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_COLOR_TEMPERATURE_UP_PRESSED_G1_SID + group_idx;
          } else if (buffer[0] == 0x03) {
            sub_id = EGLO_CUSTOM_CMD_EGLO_99099_COLOR_TEMPERATURE_DOWN_PRESSED_G1_SID + group_idx;
          }
        }
      } break;

      
      case 0x0A: { // commandMoveToColorTemp (still updates LastNonOnActionMs above to block spurious ON)
        return true;
      } break;
    }
  }

  log_i("EGLO CONNECT2 REMOTE sub id %d, %u", sub_id, sub_id);

  if (sub_id == 0x7F) return false;

  z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, cluster_id, SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
    sub_id);

  if (!z2s_core)
    log_i(
      "No EGLO CONNECT2 REMOTE channel found for address 0x%04X, sub_id %u", 
      short_addr, sub_id);
  else 
    msgZ2SDeviceActionTriggerV2(
      z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id, 
      hold_mode);

  return true;
}

/*****************************************************************************/

bool Z2S_onCustomCmdReceive(
  uint16_t short_addr, uint16_t endpoint, uint16_t cluster_id, 
  uint8_t command_id, uint16_t group_id,  uint8_t buffer_size, 
  uint8_t *buffer) {
  
  log_i(
    "short address 0x%04X, endpoint 0x%02X, cluster 0x%04X, cmd id 0x%02X", 
    short_addr, endpoint, cluster_id, command_id);
  
  Z2S_Core *z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
    ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
  
    no_channel_found_error_func(short_addr);
    return false;
  }
  
  switch (z2s_core->getChannelModelId()) {
    
    
    case Z2S_DEVICE_DESC_ADEO_ENKI_REMOTE_CONTROL: {

      int8_t sub_id = 0x7F;

      switch(cluster_id) {


        case ESP_ZB_ZCL_CLUSTER_ID_ON_OFF: {
          
          //(command_id == 0xFD) ?
            //sub_id = LIVARNO_DIMMER_SWITCH_REMOTE_TURN_ON_SID :
              (command_id == ESP_ZB_ZCL_CMD_ON_OFF_ON_ID) ?
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ON_PRESSED_SID :
                sub_id = ADEO_ENKI_REMOTE_CONTROL_OFF_PRESSED_SID;
        } break;


        case ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL: {

          if (buffer)
            cmd_dir = *(uint8_t*)buffer;

          switch (command_id) {

            
            case ESP_ZB_ZCL_CMD_LEVEL_CONTROL_STEP:

              (cmd_dir == 0) ? 
                sub_id = ADEO_ENKI_REMOTE_CONTROL_UP_PRESSED_SID :
                sub_id = ADEO_ENKI_REMOTE_CONTROL_DOWN_PRESSED_SID;
            break;
          }
        } break;


        case ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL: {

          if (buffer)
            cmd_dir = *(uint8_t*)buffer;

          switch (command_id) {

            
            case ESP_ZB_ZCL_CMD_COLOR_CONTROL_STEP_COLOR_TEMPERATURE:

              (cmd_dir == 0x03) ? 
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ROUND_WUP_PRESSED_SID :
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ROUND_WDOWN_PRESSED_SID;
            break;


            case ESP_ZB_ZCL_CMD_COLOR_CONTROL_STEP_SATURATION:

              (cmd_dir == 0x01) ? 
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ROUND_CUP_PRESSED_SID :
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ROUND_CDOWN_PRESSED_SID;
            break;

            case ESP_ZB_ZCL_CMD_COLOR_CONTROL_STEP_HUE:

              (cmd_dir == 0x03) ? 
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ROUND_CLEFT_PRESSED_SID :
                sub_id = ADEO_ENKI_REMOTE_CONTROL_ROUND_CRIGHT_PRESSED_SID;
            break;
          }
        } break;


        case ADEO_CUSTOM_CLUSTER: {

          if (buffer)
            cmd_dir = *(uint8_t*)buffer;

          switch (command_id) {

            
            case 0x00:

              switch (cmd_dir) {


                  case 0x0A:

                    sub_id = ADEO_ENKI_REMOTE_CONTROL_SCENE_1_PRESSED_SID;
                  break;


                  case 0x0B:

                    sub_id = ADEO_ENKI_REMOTE_CONTROL_SCENE_2_PRESSED_SID;
                  break;


                  case 0x0C:

                    sub_id = ADEO_ENKI_REMOTE_CONTROL_SCENE_3_PRESSED_SID;
                  break;


                  case 0x0D:

                    sub_id = ADEO_ENKI_REMOTE_CONTROL_SCENE_4_PRESSED_SID;
                  break;
                }
            break;
          }
        } break;
      }  
      if (sub_id == 0x7F) return false;

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
        SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

      if (!z2s_core)
        log_i(
          "No Enki smart remote channel found for address 0x%04X", 
          short_addr);
      else 
        msgZ2SDeviceActionTriggerV2(
          z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id);

      return true;
    } break;
    
    
    case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB20:
    case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB21: {


      int8_t sub_id = 0x7F;

      switch(cluster_id) {


        case ESP_ZB_ZCL_CLUSTER_ID_ON_OFF: {
          
          //(command_id == 0xFD) ?
            //sub_id = LIVARNO_DIMMER_SWITCH_REMOTE_TURN_ON_SID :
              ((command_id == ESP_ZB_ZCL_CMD_ON_OFF_ON_ID) ||
               (command_id == 0xFD)) ?
                sub_id = LIVARNO_DIMMER_SWITCH_ON_PRESSED_SID :
                sub_id = LIVARNO_DIMMER_SWITCH_OFF_PRESSED_SID;
        } break;


        case ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL: {

          if (buffer)
            cmd_dir = *(uint8_t*)buffer;

          switch (command_id) {

            case ESP_ZB_ZCL_CMD_LEVEL_CONTROL_MOVE:

              (cmd_dir == 0) ? 
                sub_id = LIVARNO_DIMMER_SWITCH_DIM_UP_HOLD_SID :
                sub_id = LIVARNO_DIMMER_SWITCH_DIM_DOWN_HOLD_SID;
            break;

            case ESP_ZB_ZCL_CMD_LEVEL_CONTROL_STEP:

            (cmd_dir == 0) ? 
                sub_id = LIVARNO_DIMMER_SWITCH_DIM_UP_PRESSED_SID :
                sub_id = LIVARNO_DIMMER_SWITCH_DIM_DOWN_PRESSED_SID;
            break;

            case ESP_ZB_ZCL_CMD_LEVEL_CONTROL_STOP:

              (cmd_dir == 0) ? 
                sub_id = LIVARNO_DIMMER_SWITCH_DIM_UP_LONG_PRESSED_SID :
                sub_id = LIVARNO_DIMMER_SWITCH_DIM_DOWN_LONG_PRESSED_SID;
            break;
          }
        } break;
      }  
      if (sub_id == 0x7F) return false;

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
        SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

      if (!z2s_core)
        log_i(
          "No Livarno device channel found for address 0x%04X", short_addr);
      else 
        msgZ2SDeviceActionTriggerV2(
          z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), sub_id);

      return true;
    }


    case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_1: {
      
      return true;
    } break;
    
    case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON:
    case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON_2F:
    case Z2S_DEVICE_DESC_IKEA_VALLHORN_1: {
      
      log_i(
        "IKEA command: cluster(0x%x), command id(0x%x), ", cluster_id, 
        command_id);

      int8_t sub_id = 0x7F;

      if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && (command_id == 0x42))
        sub_id = -1;
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && 
                (command_id == 0x01)) {
        if ((Styrbar_ignore_button_1) && (millis() - Styrbar_timer < 1500)) 
          return true;
        else {
          sub_id = IKEA_CUSTOM_CMD_BUTTON_1_PRESSED_SID;
          Styrbar_ignore_button_1 = false;
        }
      }
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) &&
               (command_id == 0x00))
        sub_id = IKEA_CUSTOM_CMD_BUTTON_2_PRESSED_SID;
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) &&
               (command_id == 0x05))
        sub_id = IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID;
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) && 
               (command_id == 0x01) &&
               compareBuffer(buffer, buffer_size, "01530000"))
        sub_id = IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID;
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) && 
               (command_id == 0x09) && 
               compareBuffer(buffer, buffer_size, "0000")) {

        Styrbar_ignore_button_1 = true;
        Styrbar_timer = millis();
        return true; //
      }
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) && 
               (command_id == 0x08) && 
               compareBuffer(buffer, 1/*buffer_size*/, "01"))
        sub_id = IKEA_CUSTOM_CMD_BUTTON_3_HELD_SID;
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) && 
               (command_id == 0x08) && 
               compareBuffer(buffer, 1/* buffer_size*/, "00"))
        sub_id = IKEA_CUSTOM_CMD_BUTTON_4_HELD_SID;
      else if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) && 
               (command_id == 0x07)) {

        if (compareBuffer(buffer, buffer_size, "01010D00"))
          sub_id = IKEA_CUSTOM_CMD_BUTTON_3_PRESSED_SID;
        else if (compareBuffer(buffer, buffer_size, "00010D00"))
          sub_id = IKEA_CUSTOM_CMD_BUTTON_4_PRESSED_SID;
      }  else 
        if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_SCENES) && 
            (command_id == 0x09)) {

          Z2S_Core *z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
            SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
            IKEA_CUSTOM_CMD_BUTTON_3_HELD_SID);

          if (!z2s_core)
            log_i(
              "No IKEA device channel found for address 0x%04X", short_addr);
          else 
            msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
              IKEA_CUSTOM_CMD_BUTTON_3_HELD_SID, 2);

          z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
            SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
            IKEA_CUSTOM_CMD_BUTTON_4_HELD_SID);

          if (!z2s_core)
            log_i(
              "No IKEA device channel found for address 0x%04X", short_addr);
          else 
             msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
              IKEA_CUSTOM_CMD_BUTTON_4_HELD_SID, 2);

          return true;
        } else
          if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) && 
            (command_id == 0x07)) {

          Z2S_Core *z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
            SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
            IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID);

          if (!z2s_core)
            log_i(
              "No IKEA device channel found for address 0x%04X", short_addr);
          else 
            msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
              IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID, 2);

          return true;
        } else
          if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL) && 
            (command_id == 0x03)) { 

          z2s_core = Z2S_findZ2SCore(
            short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
            SUPLA_CHANNELTYPE_ACTIONTRIGGER, 
            IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID);

          if (!z2s_core)
            log_i(
              "No IKEA device channel found for address 0x%04X", short_addr);
          else 
            msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
              IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID, 2);

          return true;
      }
        
      if (sub_id == 0x7F) return false;

      z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
        SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

      if (!z2s_core)
        log_i("No IKEA device channel found for address 0x%04X", short_addr);
      else {
        
        uint8_t hold_start = ((sub_id % 2) == 1) ? 1 : 0;
        msgZ2SDeviceActionTriggerV2(
              z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
              sub_id, hold_start);
      }

      return true;
    } break;


    case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2489:

      return processIkeaBilresaCommands(
        short_addr, endpoint, cluster_id, command_id, buffer_size, buffer); 
      break;


    case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2490:

      return processIkeaBilresaWheelCommands(
        short_addr, endpoint, cluster_id, command_id, buffer_size, buffer); 
    break;


    case Z2S_DEVICE_DESC_TRADFRI_REMOTE:

      return processIkeaTradfriRemoteCommands(
        short_addr, endpoint, cluster_id, command_id, buffer_size, buffer);
    break;


    case Z2S_DEVICE_DESC_EGLO_99099:

      return processEglo99099Commands(
        short_addr, endpoint, cluster_id, command_id, group_id, buffer_size, 
        buffer); 
    break;
      

    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_1:
    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_1:  
      
      return processIkeaSymfoniskCommands(
        short_addr, endpoint, cluster_id, command_id, buffer_size, buffer); 
    break;


    case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON:  //this will never happen
      
      return processIkeaSymfoniskCommands(
        short_addr, endpoint, cluster_id, command_id, buffer_size, buffer); 
    break;


    case Z2S_DEVICE_DESC_IKEA_IAS_ZONE_SENSOR_1: {
      
      if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && (command_id == 0x00))
        msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), false);

      if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && (command_id == 0x01))
        msgZ2SDeviceIASzone(z2s_core->getZ2SElementPtr(), true);

      return true;
    } break;
    
    case Z2S_DEVICE_DESC_TUYA_SWITCH_4X3:
    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_5F:
    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_3F:
    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_2F: {
      
      log_i(
        "TUYA command: cluster(0x%x), command id(0x%x)",  cluster_id, 
        command_id);   
      //process Tuya command
      if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) &&
        ((command_id == TUYA_ON_OFF_CUSTOM_CMD_BUTTON_PRESS_ID) || 
         (command_id == TUYA_ON_OFF_CUSTOM_CMD_BUTTON_ROTATE_ID))) {

        int8_t sub_id = (command_id == 
          TUYA_ON_OFF_CUSTOM_CMD_BUTTON_ROTATE_ID) ? 
          TUYA_CUSTOM_CMD_BUTTON_ROTATE_RIGHT_SID + (*buffer) : 
          (*buffer);

        Z2S_Core *z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
          SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);
        
        if (!z2s_core)
          log_i("No Tuya device channel found for address 0x%04X", short_addr);
        else 
         msgZ2SDeviceActionTriggerV2(
            z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
            sub_id);

      return true;
    } 
  } break;

  case Z2S_DEVICE_DESC_SMART_BUTTON_2F: {

    uint8_t action_id = (buffer) ? *((uint8_t *)(buffer + 3)) : 0xFF;

    if (action_id > 1)
      return false;

    /*(action_id == 0) ?
      action_id = CUSTOM_CMD_BUTTON_PRESSED_SID :
      action_id = CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID;*/
    action_id = CUSTOM_CMD_BUTTON_PRESSED_SID;

    z2s_core = Z2S_findZ2SCore(
      short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
      SUPLA_CHANNELTYPE_ACTIONTRIGGER, action_id);

    if (!z2s_core)
      no_channel_found_error_func(short_addr);
    else 
      msgZ2SDeviceActionTriggerV2(
        z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
        action_id);
    
    return true;
  } break;
  
  
  case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_3F: {
    
    if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && 
        ((command_id >= 0) && (command_id <=2))) {

        int8_t sub_id;

        switch (command_id) {


          case 0: 
          
            sub_id = TUYA_CUSTOM_CMD_BUTTON_HELD_SID; 
          break;


          case 1: 
          
            sub_id = TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID; 
          break;


          case 2: 
          
            sub_id = TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID; 
          break;
        } 

        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
          SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id);

        if (!z2s_core)
          no_channel_found_error_func(short_addr);
        else 
          msgZ2SDeviceActionTriggerV2(
            z2s_core->getZ2SElementPtr(), z2s_core->isActionTriggerV2(), 
            sub_id);

      return true;
    } 
  } break;


  case Z2S_DEVICE_DESC_SONOFF_SIREN: {
    
    //device -> gateway alert command: {0x04, alarm status}
    if ((cluster_id == SONOFF_CUSTOM_CLUSTER) && 
        (command_id == SONOFF_CUSTOM_CLUSTER_ALERT_CMD) &&
        (buffer_size >= 2) && buffer &&
        (buffer[0] == SONOFF_CUSTOM_CLUSTER_ALERT_CMD_STATUS_REPORT)) {

      Z2S_updateSonoffSirenAlarmStatus(short_addr, endpoint, buffer[1]);
      return true;
    }
  } break;


  case Z2S_DEVICE_DESC_SONOFF_RELAY: {
    
    if ((cluster_id == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) && 
        (command_id == ESP_ZB_ZCL_CMD_ON_OFF_TOGGLE_ID)) {

        
        z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
          SUPLA_CHANNELTYPE_RELAY, NO_CUSTOM_CMD_SID);

        if (!z2s_core)
          no_channel_found_error_func(short_addr);
        else 
          msgZ2SDeviceVirtualRelayValue(
            z2s_core->getZ2SElementPtr(), VRV_ACTION_ID, Supla::ON_CLICK_1);

      return true;
    } 
  } break;


  default:

      return false; 
  }
  return false;
}

void Z2S_onCmdCustomClusterReceive(
  uint8_t tsn, esp_zb_ieee_addr_t ieee_addr, uint16_t short_addr, 
  uint16_t endpoint, uint16_t cluster, uint8_t command_id, 
  uint16_t payload_size, uint8_t *payload) {

  switch (cluster) {
    
    
    case TUYA_PRIVATE_CLUSTER_EF00: {

      processTuyaCustomCluster(
        tsn, short_addr, endpoint, command_id, payload_size, payload); 
      
      if (_on_Tuya_custom_cluster_receive) 
        _on_Tuya_custom_cluster_receive(command_id, payload_size, payload);
    } break;

    
    case ZOSUNG_IR_TRANSMIT_CUSTOM_CLUSTER:
      
      processZosungCustomCluster(
        tsn, short_addr, endpoint, command_id, payload_size, payload); 
    break;
    

    case IKEA_PRIVATE_CLUSTER:
    case IKEA_PRIVATE_CLUSTER_2: {
      
      log_i(
        "IKEA custom cluster(0x%x) on endpoint(0x%x), command(0x%x)", 
        cluster, endpoint, command_id);

      processIkeaSymfoniskCommands(
        short_addr, endpoint, cluster, command_id, payload_size, payload);
     } break;

     // 0xFC00 (shared with SALUS_IT600_CUSTOM_CLUSTER) 
     case PHILIPS_CUSTOM_CLUSTER: { 

      uint32_t dev_desc_id = 0;
      {
        Z2S_DevicesLock lock;
        Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByShortAddress(
          short_addr);
        if (z2s_device) {
          dev_desc_id = z2s_device->getDeviceDescId();
        }
      }

      bool is_salus_it600 =
        (dev_desc_id == Z2S_DEVICE_DESC_SALUS_SQ610NH) ||
        (dev_desc_id == Z2S_DEVICE_DESC_SALUS_SQ610RFNH) ||
        ((ieee_addr[7] == 0x00) && (ieee_addr[6] == 0x1E) && 
         (ieee_addr[5] == 0x5E));

      if (is_salus_it600) {
        processSalusIt600CustomCluster(
          tsn, ieee_addr, short_addr, endpoint, command_id, payload_size, 
          payload);
      } 
      else {
        log_i(
          "Philips custom cluster(0x%x) on endpoint(0x%x), command(0x%x)",
          cluster, endpoint, command_id);

        processPhilipsCommands(
          short_addr, endpoint, cluster, command_id, payload_size, payload);
      }
    } break;

    
    default: 
      
      log_i(
        "Unknown custom cluster(0x%x) command(0x%x)", cluster, command_id); 
    break;
  }
}

/*****************************************************************************/


bool Z2S_onBTCBoundDevice(
  zbg_device_params_t *device, uint8_t count, uint8_t position) {

  char ieee_addr_str[24] = {};
  ieee_addr_to_str(ieee_addr_str, device->ieee_addr);

  log_i(
    "BTC bound device %s (0x%x) on endpoint(0x%x), cluster id(0x%x)", 
    ieee_addr_str, device->short_addr, device->endpoint, device->cluster_id);

  Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(
    device->ieee_addr);

  if (z2s_device == nullptr) {

    log_i("No ZigBee device found - forcing device to leave gateway");
    
    zbGateway.sendDeviceLeaveRequest(
      device->ieee_addr, device->short_addr, false, false);
    return false;
  }
  
  if (z2s_device->checkDeviceUserDataFlags(
    ZBD_USER_DATA_FLAG_BINDING_REQUIRED)) {

    log_i("ZBD_USER_DATA_FLAG_BINDING_REQUIRED SET");
    return false;
  }
  
  if (z2s_device->getDeviceShortAddress() != device->short_addr) {

    log_i("Device has new short address - reconfiguring");
    return false;
  }
  
  return true; 
} 

/*****************************************************************************/

void Z2S_onBoundDevice(zbg_device_params_t *device, bool last_cluster) {

  //not used
} 

/*****************************************************************************/

void Z2S_onUpdateDeviceLastRssi(uint16_t short_addr, int8_t rssi) {

  log_i("short addr 0x%04X, rssi %i", short_addr, rssi);

  Z2S_DevicesLock lock;

  Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByShortAddress(short_addr);

  if (z2s_device != nullptr) {

    uint32_t millis_ms = z2s_millis();
    if (millis_ms == 0) millis_ms = 1;

    if (rssi < 0) {
      z2s_device->setRssi(rssi, false);
    }

    z2s_device->setLastSeenMs(millis_ms, false);
  }
}

/*****************************************************************************/

void Z2S_onDeviceLeave(
  uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr, uint8_t rejoin) {

  Z2S_DevicesLock lock;

  Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(ieee_addr);

  if ((rejoin == 0) && (z2s_device != nullptr)) {

    log_i(
      "Device(0x%04X) has left network - marked for binding on next join!",
      short_addr);

    z2s_device->setDeviceUserDataFlags(ZBD_USER_DATA_FLAG_BINDING_REQUIRED);
  }
}

/*****************************************************************************/

void Z2S_onDeviceUpdate(
  uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr, uint8_t status) {

  Z2S_DevicesLock lock;

  Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(ieee_addr);

  if (z2s_device == nullptr) {

    switch (status) {

      case ESP_ZB_ZDO_STANDARD_DEV_UNSECURED_JOIN: {

        log_i("Unknown ZigBee device joined network!");

        Z2S_addZbDeviceTableSlot(
          ieee_addr, short_addr, nullptr, nullptr, 0, 0, 0, true);
      } break;

      case ESP_ZB_ZDO_STANDARD_DEV_SECURED_REJOIN: {

        log_i("Unknown device performed secured rejoin update!");
      } break;

      case ESP_ZB_ZDO_STANDARD_DEV_LEFT:
      break;
    }
  } else {

    switch (status) {

      case ESP_ZB_ZDO_STANDARD_DEV_UNSECURED_JOIN:

        z2s_device->setDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_BINDING_REQUIRED);
      break;

      case ESP_ZB_ZDO_STANDARD_DEV_SECURED_REJOIN: {

        z2s_device->clearDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_BINDING_REQUIRED);
      } break;

      case ESP_ZB_ZDO_STANDARD_DEV_LEFT:
        z2s_device->setDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_BINDING_REQUIRED);
      break;
    }
  }
}

/*****************************************************************************/

uint8_t Z2S_onDeviceAnnce(uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr) {

  uint8_t result = DEVICE_ANNCE_RESULT_REJOIN;

  {
    Z2S_DevicesLock lock;

    Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(ieee_addr);

    if (z2s_device == nullptr) {

      log_i("No ZigBee device found - forcing device to leave gateway");
      result = DEVICE_ANNCE_RESULT_LEAVE;
    } else if (z2s_device->checkDeviceUserDataFlags(
                 ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED)) {

      log_i("ZBD_USER_DATA_FLAG_FULL_UPDATE_REQUIRED");
      result = DEVICE_ANNCE_RESULT_JOIN;
    } else if (z2s_device->checkDeviceUserDataFlags(
                 ZBD_USER_DATA_FLAG_BINDING_REQUIRED)) {

      log_i("ZBD_USER_DATA_FLAG_BINDING_REQUIRED SET");
      result = DEVICE_ANNCE_RESULT_JOIN;
    } else if (z2s_device->getDeviceShortAddress() != short_addr) {

      log_i("Device has new short address - reconfiguring");
      result = DEVICE_ANNCE_RESULT_JOIN;
    }
  }

  if (result == DEVICE_ANNCE_RESULT_LEAVE) {
    zbGateway.sendDeviceLeaveRequest(ieee_addr, short_addr, false, false);
  }

  return result;
}

/*****************************************************************************/

void Z2S_onDeviceRejoin(uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr) {

  Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByIeeeAddress(ieee_addr);

  if (z2s_device == nullptr) {
    return;
  }

  bool rebind_after_rejoin = z2s_device->checkDeviceUserDataFlags(
    ZBD_USER_DATA_FLAG_REBIND_AFTER_REJOIN);
  bool configure_after_rejoin = z2s_device->checkDeviceUserDataFlags(
    ZBD_USER_DATA_FLAG_CONFIGURE_AFTER_REJOIN);

  if (rebind_after_rejoin || configure_after_rejoin) {
    log_i(
      "Rejoin actions for 0x%04X: rebind=%u, configure=%u",
      short_addr, rebind_after_rejoin, configure_after_rejoin);

    Z2S_rebindAndConfigureDevice(
      z2s_device, rebind_after_rejoin, configure_after_rejoin);
  }

  zbg_device_params_t device = {};

  device.endpoint = 0x01;
  device.cluster_id = TUYA_PRIVATE_CLUSTER_EF00;
  memcpy(device.ieee_addr, ieee_addr, sizeof(esp_zb_ieee_addr_t));
  device.short_addr = short_addr;
  device.model_id = z2s_device->getDeviceDescId();

  if (z2s_device->checkDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_IAS_ZONE_STATUS_QUERY_AFTER_REJOIN) ||
      z2s_device->checkDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_ON_OFF_STATE_QUERY_AFTER_REJOIN)) {

    uint32_t list_idx = z2s_device->getDevicesListIdx();
    uint8_t ep_count = (list_idx < Z2S_DEVICES_LIST_COUNT)
                         ? Z2S_DEVICES_LIST[list_idx].z2s_device_endpoints_count
                         : 1;

    for (uint8_t ep_i = 0; ep_i < ep_count; ++ep_i) {
      z2s_resolved_endpoint_t resolved_ep = {};
      const z2s_device_desc_t *ep_desc = nullptr;

      if (list_idx < Z2S_DEVICES_LIST_COUNT &&
          Z2S_resolveDeviceEndpointByIndex(list_idx, ep_i, resolved_ep)) {
        if (resolved_ep.desc_id == Z2S_DEVICE_DESC_NULL)
          continue;
        device.endpoint = resolved_ep.endpoint_id;
        ep_desc = Z2S_getDeviceDescById(resolved_ep.desc_id);
      } else {
        device.endpoint = 0x01;
        ep_desc = Z2S_getDeviceDescById(z2s_device->getDeviceDescId());
      }

      uint32_t ep_flags = ep_desc ? ep_desc->z2s_device_config_flags : 0;

      if (z2s_device->checkDeviceUserDataFlags(
            ZBD_USER_DATA_FLAG_IAS_ZONE_STATUS_QUERY_AFTER_REJOIN) &&
          ((ep_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_IAS_ZONE_REJOIN_QUERY) ||
           Z2S_deviceDescHasCluster(ep_desc, ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE))) {

        log_i("IAS zone status query after rejoin (ep 0x%02X)", device.endpoint);
        zbGateway.sendAttributeRead(
          &device, ESP_ZB_ZCL_CLUSTER_ID_IAS_ZONE,
          ESP_ZB_ZCL_ATTR_IAS_ZONE_ZONESTATUS_ID, false);
      }

      if (z2s_device->checkDeviceUserDataFlags(
            ZBD_USER_DATA_FLAG_ON_OFF_STATE_QUERY_AFTER_REJOIN) &&
          ((ep_flags & Z2S_DEVICE_DESC_CONFIG_FLAG_ON_OFF_REJOIN_QUERY) ||
           Z2S_deviceDescHasCluster(ep_desc, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF))) {

        log_i("On/Off state query after rejoin (ep 0x%02X)", device.endpoint);
        zbGateway.sendAttributeRead(
          &device, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
          ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, false);
      }
    }
    device.endpoint = 0x01;
  }

  //BOTR9V hangs if anything is sent before it finishes sending its
  //schedule data after rejoin - it reports everything by itself anyway
  if (z2s_device->checkDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_TUYA_QUERY_AFTER_REJOIN) &&
      (device.model_id != Z2S_DEVICE_DESC_TS0601_BOTR9V)) {

    log_i("Tuya query after rejoin");
    
    device.cluster_id = TUYA_PRIVATE_CLUSTER_EF00;

    zbGateway.sendCustomClusterCmd(
      &device, TUYA_PRIVATE_CLUSTER_EF00, TUYA_QUERY_CMD, 
      ESP_ZB_ZCL_ATTR_TYPE_NULL, 0, nullptr); 
  }

  if (device.model_id == Z2S_DEVICE_DESC_TS0601_BOTR9V) {

    Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByZbDeviceIdAndChannelType(
      (uint8_t)z2s_device->getDeviceIndex(), SUPLA_CHANNELTYPE_HVAC);

    if (z2s_core) {

      auto Supla_Z2S_TRVInterface = static_cast<
        Supla::Control::Z2S_TRVInterface *>(z2s_core->getZ2SElementPtr());
      Supla_Z2S_TRVInterface->setReadyToSend(false);
      Supla_Z2S_TRVInterface->setReadyToSendDelayMs(millis());
    }
    else
      log_e("Missing Z2S_Core for Z2S_DEVICE_DESC_TS0601_BOTR9V!");
  
  }

  if (device.model_id == Z2S_DEVICE_DESC_LUMI_SMOKE_DETECTOR) {

    zbGateway.sendAttributeRead(
      &device, LUMI_CUSTOM_CLUSTER, LUMI_CUSTOM_CLUSTER_SMOKE_ALARM_ID, false, 
      ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    zbGateway.sendAttributeRead(
      &device, LUMI_CUSTOM_CLUSTER, LUMI_CUSTOM_CLUSTER_SMOKE_DENSITY_ID, 
      false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    zbGateway.sendAttributeRead(
      &device, LUMI_CUSTOM_CLUSTER, LUMI_CUSTOM_CLUSTER_HEARTBEAT_INDICATOR_ID, 
      false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    zbGateway.sendAttributeRead(
      &device, LUMI_CUSTOM_CLUSTER, LUMI_CUSTOM_CLUSTER_BUZZER_MANUAL_ALARM_ID, 
      false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    zbGateway.sendAttributeRead(
      &device, LUMI_CUSTOM_CLUSTER, LUMI_CUSTOM_CLUSTER_BUZZER_2_ID, false, 
      ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    zbGateway.sendAttributeRead(
      &device, LUMI_CUSTOM_CLUSTER, LUMI_CUSTOM_CLUSTER_LINKAGE_ALARM_ID, 
      false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE); 
  }

  if ((device.model_id == Z2S_DEVICE_DESC_SALUS_SQ610NH) ||
      (device.model_id == Z2S_DEVICE_DESC_SALUS_SQ610RFNH)) {

    sendSalusIt600SyncResponse(short_addr, SALUS_IT600_THERMOSTAT_ENDPOINT);
  }
}

/*****************************************************************************/

static uint8_t Z2S_addZ2SDeviceUnlocked(
  zbg_device_params_t *device, int8_t sub_id, const char *name, uint32_t func,
  const char *unit);

// Channels are created in the loop task while the Zigbee task (stack
// callbacks) reads the same channel list: a report from the device being
// paired could find the new channel before its setup was finished (crash in
// Z2S_setOnOff), and push_back on Z2S_Cores could move the list under a
// callback walking it. The Zigbee lock keeps stack callbacks out while one
// channel is created (recursive - also fine when called from a callback).
uint8_t Z2S_addZ2SDevice(
  zbg_device_params_t *device, int8_t sub_id, const char *name, uint32_t func,
  const char *unit) {

  bool zb_locked = Zigbee.started();

  if (zb_locked)
    esp_zb_lock_acquire(portMAX_DELAY);

  uint8_t status = Z2S_addZ2SDeviceUnlocked(device, sub_id, name, func, unit);

  if (zb_locked)
    esp_zb_lock_release();

  return status;
}

static uint8_t Z2S_addZ2SDeviceUnlocked(
  zbg_device_params_t *device, int8_t sub_id, const char *name, uint32_t func,
  const char *unit) { 

  char ieee_addr_str[24] = {};

  ieee_addr_to_str(ieee_addr_str, device->ieee_addr);
  
  Z2S_Core *z2s_core = Z2S_findZ2SCore(device->ieee_addr, device->endpoint, 
    device->cluster_id, ALL_SUPLA_CHANNEL_TYPES, sub_id);
  
  if (!z2s_core) {

    switch (device->model_id) {
      case Z2S_DEVICE_DESC_NULL:
      case Z2S_DEVICE_DESC_TUYA_REPEATER:
      case Z2S_DEVICE_DESC_REPEATER:
      case Z2S_DEVICE_DESC_SHELLY_RPC:
      case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_1:
      case Z2S_DEVICE_DESC_LUMI_CUBE_T1_PRO_2:
        return ADD_Z2S_DEVICE_STATUS_OK;
      default:
        break;
    }

    if (updateExistingZ2SDeviceActionTriggerV2(device, sub_id)) {
      
      return ADD_Z2S_DEVICE_STATUS_OK;
    }

    log_i("No channel found for address %s, adding new one!",ieee_addr_str);
    
    uint8_t first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
    
    if (first_free_slot == 0xFF) {
        
        devices_table_full_error_func();
        return ADD_Z2S_DEVICE_STATUS_DT_FULL;
    }

    log_i(
      "model id 0x%04X, first free slot %d", device->model_id, 
      first_free_slot);
    
    switch (device->model_id) {
      
      case Z2S_DEVICE_DESC_NULL: break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_REPEATER: 
      case Z2S_DEVICE_DESC_REPEATER:

      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_SLACKY_DIY_REPEATER: 

        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, sub_id, name, func, unit);
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TEMPERATURE_SENSOR:
      case Z2S_DEVICE_DESC_TEMPERATURE_SENSOR_POLL:
      case Z2S_DEVICE_DESC_TEMPERATURE_SENSOR_1:

        addZ2SDeviceTempHumidity(
          device, first_free_slot, sub_id, name, func, false); //thermometer only
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR:
      case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_1:
      case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL:
      case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT:
      case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT2:
      case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR_1:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_2:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_3:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_5:
      case Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_HUMIX10:
      case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_SENSOR:

        addZ2SDeviceTempHumidity(
          device, first_free_slot, sub_id, name, func); 
      break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_TEMPHUMIPRESSURE_SENSOR: 
      case Z2S_DEVICE_DESC_LUMI_TEMPHUMIPRESSURE_SENSOR:
      case Z2S_DEVICE_DESC_LUMI_TEMPHUMIPRESSURE_SENSOR_2: {

        addZ2SDeviceTempHumidity(
          device, first_free_slot, sub_id, name, func);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        //addZ2SDevicePressure(device, first_free_slot); 
        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "PRESSURE", 
          SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kPa"); 
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_SONOFF_TEMPHUMIPRESSURE_SENSOR: {

        addZ2SDeviceTempHumidity(
          device, first_free_slot, SONOFF_THP_SENSOR_TEMPHUMIDITY_SID, name, 
          func);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        //addZ2SDevicePressure(device, first_free_slot); 
        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, SONOFF_THP_SENSOR_PRESSURE_SID, "PRESSURE", 
          SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kPa"); 
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_PRESSURE_SENSOR: {

        addZ2SDevicePressure(device, first_free_slot);
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_TEMP_PROBE:
      case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE: {

        switch (sub_id) {


          case TUYA_TH_SENSOR_TEMP_PROBE_INTERNAL_TH_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_TH_SENSOR_TEMP_PROBE_EXTERNAL_TEMP_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func,false); 
              //thermometer only
          break;
        }
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F:
      case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2:
      case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F:
      case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F: {

        switch (sub_id) {


          case TUYA_SOIL_SENSOR_3F_WATER_WARNING_SID:
          case TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_WARNING_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func);
          break;


          case TUYA_SOIL_SENSOR_3F_TH_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func,true); 
          break;


          case TUYA_SOIL_SENSOR_3F_SOIL_MOISTURE_SID:
          case TUYA_SOIL_SENSOR_4F_ILLUMINANCE_SID:
          case TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR: 
      case Z2S_DEVICE_DESC_TUYA_IAS_ZONE_SENSOR: 
      case Z2S_DEVICE_DESC_TUYA_IAS_ZONE_1_B_SENSOR:
      case Z2S_DEVICE_DESC_LUMI_MAGNET_SENSOR: 
      case Z2S_DEVICE_DESC_IKEA_IAS_ZONE_SENSOR_2:
      case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_T_B:
      case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_B:
      case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_2_T:
      case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_SONOFF_T_B:
      case Z2S_DEVICE_DESC_DIY_POWER_SOURCE_SENSOR:

        addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_RELAY:
      case Z2S_DEVICE_DESC_RELAY_1: 
      case Z2S_DEVICE_DESC_RELAY_2:
      case Z2S_DEVICE_DESC_RELAY_BATTERY:
      case Z2S_DEVICE_DESC_LUMI_SWITCH:
      case Z2S_DEVICE_DESC_TUYA_RELAY:
      case Z2S_DEVICE_DESC_TUYA_DP_RELAY:
      case Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS:
      case Z2S_DEVICE_DESC_SONOFF_RELAY:

        addZ2SDeviceVirtualRelay(
          &zbGateway,device, first_free_slot, NO_CUSTOM_CMD_SID, 
          "POWER SWITCH", SUPLA_CHANNELFNC_POWERSWITCH); 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_LCD_3_RELAYS: {


        switch (sub_id) {


          case TUYA_LCD_PANEL_3_RELAYS_RELAY_1_SID:
          case TUYA_LCD_PANEL_3_RELAYS_RELAY_2_SID:
          case TUYA_LCD_PANEL_3_RELAYS_RELAY_3_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway, device, first_free_slot, sub_id, name, 
              SUPLA_CHANNELFNC_POWERSWITCH);
          break;


          default:

            addZ2SDeviceActionTrigger(
              device, first_free_slot, sub_id, name, 
              SUPLA_CHANNELFNC_POWERSWITCH);
          break;
        }
      } break;

/*****************************************************************************/     


      case Z2S_DEVICE_DESC_TUYA_8_RELAYS_DP_CONTROLLER:
      case Z2S_DEVICE_DESC_TUYA_6_RELAYS_DP_CONTROLLER: 
      case Z2S_DEVICE_DESC_TUYA_4_RELAYS_DP_CONTROLLER: {


        switch (sub_id) {


          case TUYA_X_RELAYS_CONTROLLER_RELAY_1_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_2_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_3_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_4_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_5_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_6_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_7_SID:
          case TUYA_X_RELAYS_CONTROLLER_RELAY_8_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway,device, first_free_slot, sub_id, name, 
              SUPLA_CHANNELFNC_POWERSWITCH);
          break;


          default:

            addZ2SDeviceActionTrigger(
              device, first_free_slot, sub_id, name, 
              SUPLA_CHANNELFNC_POWERSWITCH);
          break;
        }
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_FLOOR_HEATING_BOX_6_ZONES:

        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, sub_id, name, 
          SUPLA_CHANNELFNC_POWERSWITCH); 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_GANG_SWITCH_1:
      case Z2S_DEVICE_DESC_TUYA_GANG_SWITCH_2:
      case Z2S_DEVICE_DESC_TUYA_5_RELAYS_CONTROLLER: {

        char gang_name[30];
        sprintf(gang_name, "GANG #%d", device->endpoint);
        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, gang_name, 
          SUPLA_CHANNELFNC_LIGHTSWITCH); 
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SWITCH_4X3: {

        char button_name_function[30];

        static constexpr char *button_function[] = 
          {  "PRESSED", "DOUBLE PRESSED", "HELD" };
        
        sprintf(
          button_name_function, "BUTTON #%d %s", device->endpoint, 
          button_function[sub_id]); 

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_4X4F: {

        char button_name_function[30];

        static constexpr char *button_function[] = 
          {  "PRESSED", "DOUBLE PRESSED", "HELD", "TRIPLE PRESSED" };
        
        sprintf(
          button_name_function, "BUTTON #%d %s", device->endpoint, 
          button_function[sub_id]); 

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_SMART_BUTTON_2F: {

        char button_name_function[30];
        
        static constexpr char *button_function[] = {"PRESSED"};
        
        sprintf(button_name_function, 
                "BUTTON #%d %s", 
                device->endpoint, 
                button_function[sub_id]); 

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, name, SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     



      case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB20: 
      case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB21: {
 
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, name, SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_ADEO_ENKI_REMOTE_CONTROL:  {
 
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, name, SUPLA_CHANNELFNC_POWERSWITCH);
      } break;



/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_1X3:
      case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_2X3: {

        static const char *button_name_function[] =  {  
          "BUTTON #1 PRESSED", "BUTTON #1 DOUBLE PRESSED","BUTTON #1 HELD",
          "BUTTON #2 PRESSED", "BUTTON #2 DOUBLE PRESSED","BUTTON #2 HELD"};

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, 
          (char *)button_name_function[sub_id], SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_2F:
      case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_3F:
      case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_5F:
      case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_3F: {

        char button_name_function[30];

        static const char button_function_press[][15] = 
          {"PRESSED", "DOUBLE PRESSED","HELD"};

        static const char button_function_rotate[][15] = 
          {"ROTATED RIGHT", "ROTATED LEFT"};

        if (sub_id < TUYA_CUSTOM_CMD_BUTTON_ROTATE_RIGHT_SID)
          sprintf(
            button_name_function, "BUTTON %s", button_function_press[sub_id]);
        else
          sprintf(
            button_name_function, "BUTTON %s", 
            button_function_rotate[sub_id - TUYA_CUSTOM_CMD_BUTTON_ROTATE_RIGHT_SID]);

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON:
      case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON_2F: {

        char button_name_function[30];
        sprintf(button_name_function, IKEA_STYRBAR_BUTTONS[sub_id]);
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2489: {

        char button_name_function[30];
        sprintf(button_name_function, IKEA_BILRESA_BUTTONS[sub_id]);
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2490: {

        char button_name_function[30];
        sprintf(button_name_function, IKEA_BILRESA_WHEEL[sub_id]);
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_TRADFRI_REMOTE: {

        if (sub_id < 0 || 
            sub_id > IKEA_CUSTOM_CMD_TRADFRI_REMOTE_RIGHT_HELD_SID)
          return ADD_Z2S_DEVICE_STATUS_DUN;

        char button_name_function[30];
        strncpy_P(
          button_name_function, IKEA_TRADFRI_REMOTE_BUTTONS[sub_id],
          sizeof(button_name_function) - 1);
        button_name_function[sizeof(button_name_function) - 1] = '\0';

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function,
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_1:
      case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_1:
      case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_2:
      case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_3: {

        char button_name_function[30];
        sprintf(button_name_function, IKEA_SYMFONISK_BUTTONS[sub_id]);
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_1:
      case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_2: {

        char button_name_function[30];
        sprintf(button_name_function, IKEA_SYMFONISK_BUTTONS[sub_id]);
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/  

      case Z2S_DEVICE_DESC_EGLO_99099: {

        char button_name_function[40];
          
        strncpy_P(
          button_name_function, EGLO_99099_BUTTONS[sub_id], 
          sizeof(button_name_function));
        
        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
    } break;

/*****************************************************************************/

      //case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_1:
      case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_2: {

        char button_name_function[30];
        sprintf(
          button_name_function, PHILIPS_HUE_DIMMER_SWITCH_BUTTONS[sub_id]);

        log_i("PHILIPS button = %s", button_name_function);

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, button_name_function, 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_DOUBLE_SWITCH: {

        //char button_name_function[30];
        //sprintf(button_name_function, PHILIPS_HUE_DIMMER_SWITCH_BUTTONS[sub_id]);
        switch (sub_id) {


          case LUMI_DOUBLE_SWITCH_LEFT_PRESSED_SID:
          case LUMI_DOUBLE_SWITCH_LEFT_DOUBLE_PRESSED_SID:
          case LUMI_DOUBLE_SWITCH_RIGHT_PRESSED_SID:
          case LUMI_DOUBLE_SWITCH_RIGHT_DOUBLE_PRESSED_SID:
          case LUMI_DOUBLE_SWITCH_BOTH_PRESSED_SID:
          case LUMI_DOUBLE_SWITCH_BOTH_DOUBLE_PRESSED_SID:
            

            addZ2SDeviceActionTrigger(
              device, first_free_slot, sub_id, name, 
              SUPLA_CHANNELFNC_POWERSWITCH); 
            break;


          case LUMI_DOUBLE_SWITCH_LEFT_SWITCH_SID:
          case LUMI_DOUBLE_SWITCH_RIGHT_SWITCH_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway, device, first_free_slot,sub_id, name, 
              SUPLA_CHANNELFNC_POWERSWITCH); 
          break;
        }        
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_1F: {

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, "BUTTON", 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_2F: {

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, "BUTTON", 
          SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM:
      case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_6F_WXKG11LM:
      case Z2S_DEVICE_DESC_LUMI_REMOTE_2G_WXKG17LM: {

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, name, func);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_RELAY_ELECTRICITY_METER:
      case Z2S_DEVICE_DESC_RELAY_ELECTRICITY_METER_1:
      case Z2S_DEVICE_DESC_RELAY_ELECTRICITY_METER_2:
      case Z2S_DEVICE_DESC_TUYA_RELAY_ELECTRICITY_METER:
      case Z2S_DEVICE_DESC_TUYA_RELAY_ELECTRICITY_METER_1:
      case Z2S_DEVICE_DESC_TUYA_RELAY_ELECTRICITY_METER_2:
      case Z2S_DEVICE_DESC_TUYA_RELAY_ELECTRICITY_METER_A:
      case Z2S_DEVICE_DESC_DEVELCO_RELAY_ELECTRICITY_METER:
      case Z2S_DEVICE_DESC_BOSCH_RELAY_ELECTRICITY_METER:
      case Z2S_DEVICE_DESC_LUMI_SMART_WALL_OUTLET:
      case Z2S_DEVICE_DESC_SHELLY_RELAY_ELECTRICITY_METER:
      case Z2S_DEVICE_DESC_LUMI_DOUBLE_RELAY_ELECTRICITY_METER: 
      case Z2S_DEVICE_DESC_LUMI_RELAY_ELECTRICITY_METER: {
        
        addZ2SDeviceVirtualRelay(&zbGateway,device, first_free_slot);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();

        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        if (device->model_id == 
            Z2S_DEVICE_DESC_TUYA_RELAY_ELECTRICITY_METER_2)
              addZ2SDeviceElectricityMeter(
                &zbGateway, device, true, true, first_free_slot);
        else {
        
          if (device->model_id == 
              Z2S_DEVICE_DESC_TUYA_RELAY_ELECTRICITY_METER)
                addZ2SDeviceElectricityMeter(
                  &zbGateway, device, true, false, first_free_slot);
          else
            addZ2SDeviceElectricityMeter(
              &zbGateway, device, false, false, first_free_slot);
        }
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_TUYA_3PHASES_ELECTRICITY_METER: {

        if (sub_id == TUYA_3PHASES_ELECTRICITY_METER_SID)
          addZ2SDeviceElectricityMeter(
        &zbGateway, device, false, false, first_free_slot, sub_id, false); 
        else
          addZ2SDeviceGeneralPurposeMeasurement(
        device, first_free_slot, sub_id, name, func, unit);
      } break;

/*****************************************************************************/     

case Z2S_DEVICE_DESC_TUYA_3PHASES_V1_ELECTRICITY_METER: {

        switch (sub_id) {

          case TUYA_3PHASES_ELECTRICITY_METER_SID:

            addZ2SDeviceElectricityMeter(
              &zbGateway, device, false, false, first_free_slot, sub_id, 
              false);
          break;


          case TUYA_3PHASES_ELECTRICITY_METER_TEMPERATURE_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false);
          break;


          default:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit);
          break;
        }
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_SONOFF_RELAY_ELECTRICITY_METER: {

        switch (sub_id) {
          
          case SONOFF_ON_OFF_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway,device, first_free_slot, sub_id, name, func); 
            break;
            

          case SONOFF_ELECTRICITY_METER_SID:

            addZ2SDeviceElectricityMeter(
              &zbGateway, device, false, false, first_free_slot, sub_id, true); 
            break;


          case SONOFF_ELECTRICITY_METER_ENERGY_TODAY_SID:
          case SONOFF_ELECTRICITY_METER_ENERGY_MONTH_SID:
          case SONOFF_ELECTRICITY_METER_ENERGY_YESTERDAY_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_3PHASES_ELECTRICITY_METER: {

        switch (sub_id) {
          
          /*case SONOFF_ON_OFF_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway,device, first_free_slot, sub_id, name, func); 
            break;*/
            

          case ELECTRICITY_METER_SID:

            addZ2SDeviceElectricityMeter(
              &zbGateway, device, false, false, first_free_slot, sub_id, 
              false); 
            break;


          case ELECTRICITY_METER_TOTAL_ACTIVE_POWER_SID:
          case ELECTRICITY_METER_TOTAL_REACTIVE_POWER_SID:
          case ELECTRICITY_METER_TOTAL_APPARENT_POWER_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_TUYA_1PHASE_ELECTRICITY_METER:
      case Z2S_DEVICE_DESC_TUYA_1PHASE_V1_ELECTRICITY_METER: {

        addZ2SDeviceElectricityMeter(
          &zbGateway, device, false, false, first_free_slot, NO_CUSTOM_CMD_SID,
          true);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_HVAC:
      case Z2S_DEVICE_DESC_TUYA_HVAC_6567C:
      case Z2S_DEVICE_DESC_TUYA_HVAC_23457:
      case Z2S_DEVICE_DESC_TUYA_HVAC_LEGACY:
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
      case Z2S_DEVICE_DESC_TS0601_TRV_GTVZB:
      case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198:
      case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100:
      case Z2S_DEVICE_DESC_TS0601_HY08WE:
      case Z2S_DEVICE_DESC_TS0601_MOES_ZHTSR:
      case Z2S_DEVICE_DESC_TS0601_MOES_BHT002:
      case Z2S_DEVICE_DESC_TS0601_BOTR9V:
      case Z2S_DEVICE_DESC_SONOFF_TRVZB:
      case Z2S_DEVICE_DESC_BOSCH_BTHRA:
      case Z2S_DEVICE_DESC_EUROTRONIC_SPZB0001:
      case Z2S_DEVICE_DESC_LUMI_TRV:
      case Z2S_DEVICE_DESC_DANFOSS_ETRV0103:
      case Z2S_DEVICE_DESC_TS0601_EONE_E40:
      case Z2S_DEVICE_DESC_TS0601_XGFENG: {
      
        addZ2SDeviceTempHumidity(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "HVAC TEMP", 0, false);
        
        uint8_t trv_thermometer_slot = first_free_slot;
        Z2S_setChannelFlags(
          trv_thermometer_slot, USER_DATA_FLAG_CORRECTIONS_DISABLED);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceHvac(
          &zbGateway, device, first_free_slot, 
          Z2S_Core::getZ2SChannelNumberByChannelIndex(trv_thermometer_slot)); 
      } break;
      
/*****************************************************************************/
     
      case Z2S_DEVICE_DESC_TS0601_EONE_BATB:
      case Z2S_DEVICE_DESC_TS0601_EONE_BATW:
      case Z2S_DEVICE_DESC_TS0601_EONE_230W:
      case Z2S_DEVICE_DESC_SALUS_SQ610NH:
      case Z2S_DEVICE_DESC_SALUS_SQ610RFNH: {
      
        addZ2SDeviceTempHumidity(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "HVAC T/H", 0, true);
        
        uint8_t trv_thermometer_slot = first_free_slot;
        Z2S_setChannelFlags(
          trv_thermometer_slot, USER_DATA_FLAG_CORRECTIONS_DISABLED);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceHvac(
          &zbGateway, device, first_free_slot, 
          Z2S_Core::getZ2SChannelNumberByChannelIndex(trv_thermometer_slot)); 
      } break;
      
/*****************************************************************************/   

      case Z2S_DEVICE_DESC_SONOFF_TP_WGZBA: {
      
        addZ2SDeviceTempHumidity(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "HVAC TEMP", 0, false);
        
        uint8_t trv_thermometer_slot = first_free_slot;
        Z2S_setChannelFlags(
          trv_thermometer_slot, USER_DATA_FLAG_CORRECTIONS_DISABLED);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceHvac(
          &zbGateway, device, first_free_slot, 
          Z2S_Core::getZ2SChannelNumberByChannelIndex(trv_thermometer_slot)); 

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceTempHumidity(
          device, first_free_slot, SONOFF_TP_WGZBA_NTC_TEMPERATURE_SID, 
          "NTC PROBE", 0, false);

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceIASzone(
          device, first_free_slot, SONOFF_TP_WGZBA_OCCUPANCY_SID, "RADAR", 
          SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
      } break;
      
/*****************************************************************************/   

case Z2S_DEVICE_DESC_LUMI_W500: {
      
        addZ2SDeviceTempHumidity(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "HVAC T/H", 0, true);
        
        uint8_t trv_thermometer_slot = first_free_slot;
        Z2S_setChannelFlags(
          trv_thermometer_slot, USER_DATA_FLAG_CORRECTIONS_DISABLED);
        
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceHvac(
          &zbGateway, device, first_free_slot, 
          Z2S_Core::getZ2SChannelNumberByChannelIndex(trv_thermometer_slot)); 

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }
        addZ2SDeviceElectricityMeter(
          &zbGateway, device, false, false, first_free_slot, sub_id, true);
      } break;
      
/*****************************************************************************/

      // Lights: one SUPLA_CHANNELTYPE_DIMMERANDRGBLED channel per light; the
      // default function follows what the model can do (see light table in
      // z2s_device_rgbcct.cpp). Channels created by older versions (separate
      // switch / brightness / colour temperature / RGB) keep working.

      case Z2S_DEVICE_DESC_TUYA_LED_DIMMER_F0_E0:
      case Z2S_DEVICE_DESC_TUYA_LED_DIMMER_F0:
      case Z2S_DEVICE_DESC_DIMMER_CT_LIGHT_SOURCE:
      case Z2S_DEVICE_DESC_TUYA_DIMMER_CT_LIGHT_SOURCE:
      case Z2S_DEVICE_DESC_TUYA_RGB_BULB:
      case Z2S_DEVICE_DESC_TUYA_RGBW_BULB_MODEL_A:
      case Z2S_DEVICE_DESC_TUYA_RGBW_BULB_MODEL_B:
      case Z2S_DEVICE_DESC_TUYA_RGBW_BULB_NO_CT:
      case Z2S_DEVICE_DESC_IKEA_RGBW_BULB:
      case Z2S_DEVICE_DESC_ADEO_RGBW_BULB:
      case Z2S_DEVICE_DESC_RGBW_BULB_XY:
      case Z2S_DEVICE_DESC_PHILIPS_RGBW_BULB:
      case Z2S_DEVICE_DESC_IKEA_RGBCCT_BULB:
      case Z2S_DEVICE_DESC_RGBCCT_LIGHT_SOURCE:
      case Z2S_DEVICE_DESC_RGBCCT_LIGHT_SOURCE_XY:
      case Z2S_DEVICE_DESC_LUMI_RGBCCT_LIGHT_SOURCE:
      case Z2S_DEVICE_DESC_TUYA_RGBWCT_LED_EF00:
      case Z2S_DEVICE_DESC_TUYA_LED_DIMMER:
      case Z2S_DEVICE_DESC_LED_DIMMER:
      case Z2S_DEVICE_DESC_IKEA_WW_BULB:
      case Z2S_DEVICE_DESC_PHILIPS_WW_BULB:
      case Z2S_DEVICE_DESC_TUYA_RGB_LED_CONTROLLER_XY: {

        addZ2SDeviceRGBCCT(device, first_free_slot, "LIGHT");
      } break; 

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_DIMMER_CT_BULB:
      case Z2S_DEVICE_DESC_DIMMER_CT_BULB:
      case Z2S_DEVICE_DESC_IKEA_WS_BULB: {

        switch (sub_id) {


          case DIMMER_ON_OFF_SWITCH_SID: //older pairing scheme

            addZ2SDeviceVirtualRelay(
              &zbGateway, device, first_free_slot, sub_id, name, func);
          break;


          default:

            addZ2SDeviceRGBCCT(
              device, first_free_slot, name ? name : "LIGHT", 
              SUPLA_CHANNELFNC_DIMMER_CCT);
          break;
        }
      } break; 

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_DIMMER_DOUBLE_SWITCH:
      
        addZ2SDeviceRGBCCT(
          device, first_free_slot, 
          (sub_id == TUYA_DOUBLE_DIMMER_SWITCH_2_SID) ? "DIMMER 2" : "DIMMER 1", 
          SUPLA_CHANNELFNC_DIMMER, sub_id); 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR: {

        addZ2SDeviceIASzone(
          device, first_free_slot, -1, "SMOKE DETECT", 
          SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

        //sub_id = -1 has to kept for compatibility reason   
        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();

        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, -1, "SMOKE CONCENTRATION", 
          SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppm");
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_1:
      case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_2: {

        addZ2SDeviceIASzone(
          device, first_free_slot, -1, "SMOKE DETECT", 
          SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_ILLUMINANCE_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_ILLUMINANCE_DP_SENSOR:
      case Z2S_DEVICE_DESC_ILLUMINANCE_SENSOR:

        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, -1, "ILLUMINANCE", 
          SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx"); 
        break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_OCCUPANCY_SENSOR: {

        char temp_name[25];
        sprintf(temp_name, "OCCUPANCY (EP# 0x%02X)", device->endpoint);
        addZ2SDeviceIASzone(
          device, first_free_slot, -1, temp_name, 
          SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_228WZH:

        switch (sub_id) {

          case TUYA_SMOKE_DETECTOR_SMOKE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_SMOKE_DETECTOR_SELF_TEST_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;

      
          case TUYA_SMOKE_DETECTOR_TEMPHUMIDITY_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, true);
          break;
        } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS2SA1:
      case Z2S_DEVICE_DESC_MOES_SMOKE_DETECTOR_ZSSHMSSD01:

        switch (sub_id) {

          case TUYA_SMOKE_DETECTOR_SMOKE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_SMOKE_DETECTOR_SELF_TEST_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;

        } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS1SAEPLUS:

        switch (sub_id) {

          case HEIMAN_SMOKE_DETECTOR_SMOKE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, name, func); 
          break;


          case HEIMAN_SMOKE_DETECTOR_TEMPERATURE_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false);
          break;


          case HEIMAN_SMOKE_DETECTOR_SMOKE_CONCENTRATION_SID:
          case HEIMAN_SMOKE_DETECTOR_CHAMBER_CONTAMINATION_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;

        } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_SMOKE_DETECTOR:

        switch (sub_id) {

          case LUMI_SMOKE_DETECTOR_SMOKE_SID:
          case LUMI_SMOKE_DETECTOR_SELFTEST_STATE_SID:
          case LUMI_SMOKE_DETECTOR_BUZZER_MANUAL_ALARM_SID:
          case LUMI_SMOKE_DETECTOR_BUZZER_MANUAL_MUTE_SID:
          case LUMI_SMOKE_DETECTOR_LINKAGE_ALARM_STATE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, name, func); 
          break;


          case LUMI_SMOKE_DETECTOR_SMOKE_DENSITY_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;


          case LUMI_SMOKE_DETECTOR_SELFTEST_SID: 
          case LUMI_SMOKE_DETECTOR_BUZZER_SID:
          case LUMI_SMOKE_DETECTOR_HEARTBEAT_INDICATOR_SID:
          case LUMI_SMOKE_DETECTOR_LINKAGE_ALARM_SID:

            addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, sub_id, name, func);
          break;
        } break;
      
/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_ILLUZONE_SENSOR: {
        
        addZ2SDeviceIASzone(
          device, first_free_slot, -1, "LS ZONE", 
          SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();

        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, -1, "ILLUMINANCE.", 
          SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_VALLHORN_1: 

        addZ2SDeviceActionTrigger(
          device, first_free_slot, -1, "OCCUPANCY EXEC", 
          SUPLA_CHANNELFNC_STAIRCASETIMER); 
      break;


      case Z2S_DEVICE_DESC_IKEA_VALLHORN_2:  

        addZ2SDeviceIASzone(
          device, first_free_slot, -1, "OCCUPANCY_DETECTED", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR); 
      break;


      case Z2S_DEVICE_DESC_IKEA_VALLHORN_3: 

        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, sub_id, "ILLUMINANCE",
          SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx"); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1: {
        
        switch (sub_id) {

          case TUYA_PRESENCE_SENSOR_PRESENCE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, "PRESENCE", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR); 
          break;


          case TUYA_PRESENCE_SENSOR_MOTION_STATE_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id,"MOTION STATE", 
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "[0..5]"); 
          break;

      
          case TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "ILLUMINANCE",
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx"); 
          break;
        }
      } break;

/******************************************************************************/     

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
      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T: {
        
        switch (sub_id) {

          case TUYA_PRESENCE_SENSOR_PRESENCE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, "PRESENCE", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR); 
          break;


          case TUYA_PRESENCE_SENSOR_MOTION_STATE_SID: 
          case TUYA_PRESENCE_SENSOR_DISTANCE_SID:
          case TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, 
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, unit); 
          break;


          case TUYA_PRESENCE_SENSOR_RELAY_SWITCH_SID:
          case TUYA_PRESENCE_SENSOR_RADAR_SWITCH_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway, device, first_free_slot, sub_id, name, func); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1:
      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX: {
        
        switch (sub_id) {
          
          case TUYA_PRESENCE_SENSOR_PRESENCE_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_PRESENCE_SENSOR_TEMPHUMIDITY_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func); 
          break;

      
          case TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5: {
        
        switch (sub_id) {
          
          case TUYA_PRESENCE_SENSOR_PRESENCE_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, "PRESENCE", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR); 
          break;

      
          case TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "ILLUMINANCE",
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx"); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE: {
        
        switch (sub_id) {
          
          case SONOFF_SMART_VALVE_ON_OFF_SID:
          case SONOFF_SMART_VALVE_RUN_PROGRAM_SID:
          case SONOFF_SMART_VALVE_RUN_PROGRAM_2_SID:

           addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, sub_id, name, func); 
          break;

      
          case SONOFF_SMART_VALVE_FLOW_SID: 
          case SONOFF_SMART_VALVE_MODE_SID:
          case SONOFF_SMART_VALVE_CYCLE_NUMBER_SID:
          case SONOFF_SMART_VALVE_CYCLES_COUNT_SID:
          case SONOFF_SMART_VALVE_TIME_SID:
          case SONOFF_SMART_VALVE_PAUSE_SID:
          case SONOFF_SMART_VALVE_VOLUME_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break; 

/******************************************************************************/     

      case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE: {
        
        switch (sub_id) {
          
          //case SONOFF_SMART_VALVE_ON_OFF_SID:
          case SONOFF_SMART_VALVE_RUN_PROGRAM_SID:
          case SONOFF_SMART_VALVE_RUN_PROGRAM_2_SID:

           addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, sub_id, name, func); 
          break;


          case SONOFF_SMART_VALVE_FLOW_SID:
          case SONOFF_SMART_DUAL_VALVE_TIME_SID:
          case SONOFF_SMART_DUAL_VALVE_VOLUME_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_DUAL_WATER_VALVE: {
        
        switch (sub_id) {
          
          case TUYA_DUAL_WATER_VALVE_V1_STATE_SID:
          case TUYA_DUAL_WATER_VALVE_V2_STATE_SID:

           addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, sub_id, name, func); 
          break;

      
          case TUYA_DUAL_WATER_VALVE_V1_DURATION_SID: 
          case TUYA_DUAL_WATER_VALVE_V2_DURATION_SID:
          case TUYA_DUAL_WATER_VALVE_V1_STATUS_SID:
          case TUYA_DUAL_WATER_VALVE_V2_STATUS_SID:
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break; 

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR: {
        
        switch (sub_id) {
        
      
          case TUYA_WATER_LEVEL_SENSOR_DEPTH_SID: 
          case TUYA_WATER_LEVEL_SENSOR_DEPTH_PERCENTAGE_SID:
          case TUYA_WATER_LEVEL_SENSOR_DEPTH_STATE_SID:
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break; 
      
/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR: {
        
        switch (sub_id) {
          
          case TUYA_RAIN_SENSOR_RAIN_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, "RAIN", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR); 
          break;


          case TUYA_RAIN_SENSOR_ILLUMINANCE_SID: 
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "ILLUMINANCE", 
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "mV"); 
          break;


          case TUYA_RAIN_SENSOR_ILLUMINANCE_AVG_20_MIN_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "ILLUMINANCE AVG 20",
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "mV"); 
          break;


          case TUYA_RAIN_SENSOR_ILLUMINANCE_MAX_TODAY_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "ILLUMINANCE MAX TODAY",
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "mV"); 
          break;


          case TUYA_RAIN_SENSOR_RAIN_INTENSITY_SID: 
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "RAIN INTENSITY",
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "mV"); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR_2: {
        
        switch (sub_id) {
          
          case TUYA_RAIN_SENSOR_RAIN_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, "RAIN", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR); 
          break;


          case TUYA_RAIN_SENSOR_ILLUMINANCE_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, "ILLUMINANCE", 
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx"); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_ADEO_SMART_PIRTH_SENSOR: {
        
        switch (sub_id) {
          
          case IAS_ZONE_ALARM_1_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case IAS_ZONE_TAMPER_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case ADEO_SMART_PIRTH_SENSOR_ILLUMINANCE_SID: 
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;


          case ADEO_SMART_PIRTH_SENSOR_TEMPHUMI_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func); 
          break;
        }
      } break;

/******************************************************************************/     
/*
      case Z2S_DEVICE_DESC_DEVELCO_IAS_ZONE_ILLUM_TEMP_SENSOR: {
        
        switch (sub_id) {
          
          case IAS_ZONE_ALARM_1_SID:
          case IAS_ZONE_LOW_BATTERY_SID:
          case DEVELCO_PIRTL_SENSOR_OCCUPANCY_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;
          

          case DEVELCO_PIRTL_SENSOR_ILLUMINANCE_SID: 
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;


          case DEVELCO_PIRTL_SENSOR_TEMP_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false); 
          break;
        }
      } break;
*/
/******************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_MOTION_SENSOR:
      case Z2S_DEVICE_DESC_LUMI_MOTION_SENSOR_2: {
        
        switch (sub_id) {
          

          case LUMI_MOTION_SENSOR_OCCUPANCY_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case LUMI_MOTION_SENSOR_ILLUMINANCE_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_VIBRATION_SENSOR: {
        
        switch (sub_id) {
          

          case LUMI_VIBRATION_SENSOR_VIBRATION_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case LUMI_VIBRATION_SENSOR_STRENGTH_SID:
          case LUMI_VIBRATION_SENSOR_ACTION_SID:
          case LUMI_VIBRATION_SENSOR_ANGLE_SID:
          case LUMI_VIBRATION_SENSOR_X_AXIS_SID:
          case LUMI_VIBRATION_SENSOR_Y_AXIS_SID:
          case LUMI_VIBRATION_SENSOR_Z_AXIS_SID: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_SONOFF_PIR_SENSOR:
      case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR_1:
      case Z2S_DEVICE_DESC_DIY_MAIL_SENSOR: {
        
        addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
      
    } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR: {

        switch (sub_id) {


          case SONOFF_PRESENCE_SENSOR_OCCUPANCY_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func);
          break;


          case SONOFF_PRESENCE_SENSOR_ILLUMINANCE_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit);
          break;
        }
      } break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_DIY_BATTERY_CHARGING_SENSOR: {
        
        addZ2SDeviceIASzone(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "ALARM", 
          SUPLA_CHANNELFNC_BINARY_SENSOR); 

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();

        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }
      
      addZ2SDeviceGeneralPurposeMeasurement(
        device, first_free_slot, NO_CUSTOM_CMD_SID, "BATTERY VOLTAGE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "V");

      Z2S_setChannelFlags(
        first_free_slot, USER_DATA_FLAG_IGNORE_CHANNEL_BATTERY_LEVEL);
      
    } break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_GENERIC_BINARY_ANALOG_SENSOR: {
        
        addZ2SDeviceIASzone(
          device, first_free_slot, NO_CUSTOM_CMD_SID, "BINARY OUTPUT", 
          SUPLA_CHANNELFNC_BINARY_SENSOR); 

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();

        if (first_free_slot == 0xFF) {

          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }
      
      addZ2SDeviceGeneralPurposeMeasurement(
        device, first_free_slot, NO_CUSTOM_CMD_SID, "ANALOG OUTPUT", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");      
    } break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_GENERIC_ANALOG_SENSOR: {
        
      addZ2SDeviceGeneralPurposeMeasurement(
        device, first_free_slot, NO_CUSTOM_CMD_SID, "GENERIC GPM", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");      
    } break;

/******************************************************************************/
      
      case Z2S_DEVICE_DESC_ADEO_CONTACT_VIBRATION_SENSOR: 

        addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR:

        addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR_2:

        if (sub_id == TUYA_VIBRATION_SENSOR_VIBRATION_SID)
          addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
        else
          addZ2SDeviceGeneralPurposeMeasurement(
            device, first_free_slot, sub_id, name, func, unit);
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_CO_DETECTOR: {

        switch (sub_id) {
          
          case TUYA_CO_DETECTOR_CO_SID:
          case TUYA_CO_DETECTOR_SILENCE_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_CO_DETECTOR_CO_CONC_SID:
          case TUYA_CO_DETECTOR_SELF_TEST_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_CO2_DETECTOR: {


        addZ2SDeviceGeneralPurposeMeasurement(
          device, first_free_slot, sub_id, "CO2", func, "ppm"); 
        
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR: {

        switch (sub_id) {
          

          case TUYA_GAS_DETECTOR_GAS_SID:
          case TUYA_GAS_DETECTOR_PREHEAT_SID:
      
            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_GAS_DETECTOR_GAS_CONC_SID:
          case TUYA_GAS_DETECTOR_SELF_TEST_RESULT_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR: {

        switch (sub_id) {
          

          case TUYA_CO_GAS_DETECTOR_GAS_SID:
          case TUYA_CO_GAS_DETECTOR_CO_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_CO_GAS_DETECTOR_GAS_CONC_SID:
          case TUYA_CO_GAS_DETECTOR_CO_CONC_SID:
          case TUYA_CO_GAS_DETECTOR_SELF_TEST_RESULT_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_AIR_QUALITY_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_AIR_HOUSEKEEPER: {

        switch (sub_id) {
          
          case TUYA_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_AIR_QUALITY_SENSOR_CO2_SID:
          case TUYA_AIR_QUALITY_SENSOR_VOC_SID:
          case TUYA_AIR_QUALITY_SENSOR_FA_SID:
          case TUYA_AIR_QUALITY_SENSOR_PM25_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_DEVELCO_AIR_QUALITY_SENSOR: {

        switch (sub_id) {
          
          case DEVELCO_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func);
          break;


          case DEVELCO_AIR_QUALITY_SENSOR_VOC_SID:
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_IKEA_AIR_QUALITY_SENSOR: {

        switch (sub_id) {
          
          case IKEA_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func); 
          break;


          case IKEA_AIR_QUALITY_SENSOR_PM25_SID:
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;


          case IKEA_AIR_QUALITY_SENSOR_VOC_SID:
          
            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_AIR_QUALITY_SENSOR: {

        switch (sub_id) {
          
          case LUMI_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func); 
          break;

          
          case LUMI_AIR_QUALITY_SENSOR_VOC_SID:
          case LUMI_AIR_QUALITY_SENSOR_AIR_QUALITY_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        }
      } break;

/******************************************************************************/     
     
      case Z2S_DEVICE_DESC_TUYA_RF_CLONER_8_SLOTS: {

        if (sub_id == TUYA_RF_CLONER_ILLUMINANCE_SID)
          addZ2SDeviceGeneralPurposeMeasurement(
            device, first_free_slot, sub_id, name, func, unit); 
        else
          addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, sub_id, name, 
            SUPLA_CHANNELFNC_POWERSWITCH);
      } break;

/******************************************************************************/     
     
      case Z2S_DEVICE_DESC_IR_REMOTE_CONTROL:
      case Z2S_DEVICE_DESC_DP_IR_REMOTE_CONTROL:
      case Z2S_DEVICE_DESC_MOES_IR_REMOTE_CONTROL:

        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, "IR REMOTE", 
          0); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_WINDOW_COVERING_SINGLE:
      case Z2S_DEVICE_DESC_TUYA_WINDOW_COVERING_SINGLE:

        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, 
          "ROLLER SHUTTER", SUPLA_CHANNELFNC_CONTROLLINGTHEROLLERSHUTTER); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER:
      case Z2S_DEVICE_DESC_LUMI_CURTAIN_DRIVER_1:

        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, 
          "CURTAIN DRIVER", SUPLA_CHANNELFNC_CONTROLLINGTHEROLLERSHUTTER); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_LORATAP_WINDOW_COVERING_SINGLE:

        if (device->endpoint == 1)
          addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, 
            "ROLLER SHUTTER", SUPLA_CHANNELFNC_CONTROLLINGTHEROLLERSHUTTER); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR:
      case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR_L3:
      case Z2S_DEVICE_DESC_ZEMISMART_SHADES_DRIVE_MOTOR:
      case Z2S_DEVICE_DESC_MOES_COVER:
      case Z2S_DEVICE_DESC_CURRYSMARTER_COVER:
      case Z2S_DEVICE_DESC_TUYA_MB60L_SMART_BLINDS_MOTOR:

        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, 
          "ROLLER SHUTTER", SUPLA_CHANNELFNC_CONTROLLINGTHEROLLERSHUTTER); 
      break;

/******************************************************************************/
        
      case Z2S_DEVICE_DESC_TUYA_SIREN_ALARM:

        addZ2SDeviceVirtualRelay(
          &zbGateway, device,first_free_slot, sub_id, name, func); 
      break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_SONOFF_SIREN:

        if (sub_id == SONOFF_CUSTOM_CLUSTER_TAMPER_SID)
          addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func);
        else
          addZ2SDeviceVirtualRelay(
            &zbGateway, device, first_free_slot, sub_id, name, func); 
      break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_MOES_ALARM:

        if (sub_id == MOES_ALARM_DISPLAY_SID)
          addZ2SDeviceGeneralPurposeMeasurement(
            device, first_free_slot, sub_id, name, func);
        else      
          addZ2SDeviceVirtualRelay(
            &zbGateway, device,first_free_slot, sub_id, name, func); 
      break;

/******************************************************************************/      

      case Z2S_DEVICE_DESC_ADEO_IAS_ACE_SMART_BUTTON_4F:
      case Z2S_DEVICE_DESC_ADEO_SMART_BUTTON_3F: 

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, name, SUPLA_CHANNELFNC_POWERSWITCH); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_ON_OFF_VALVE_DC: 
      case Z2S_DEVICE_DESC_TUYA_ON_OFF_VALVE_DC:
      case Z2S_DEVICE_DESC_TUYA_ON_OFF_VALVE_BATTERY:

        addZ2SDeviceVirtualValve(
          &zbGateway, device, first_free_slot, sub_id, 
          "VALVE", SUPLA_CHANNELFNC_VALVE_OPENCLOSE); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_LUMI_CUBE_T1_PRO:
      case Z2S_DEVICE_DESC_LUMI_CUBE_T1_PRO_1:

        addZ2SDeviceActionTrigger(
          device, first_free_slot, sub_id, 
          "CUBE T1 PRO", SUPLA_CHANNELFNC_POWERSWITCH); 
      break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP:
      case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP: {

        switch (sub_id) {

          case Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP_TEMP_SID:
          //case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_TEMP_SID:
          
            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false); 
          break;//TEMP only


          case Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP_SWITCH_SID:
          //case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_SWITCH_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway, device, first_free_slot, sub_id, name, func); 
          break;


          case Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP_EM_SID:
          //case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_EM_SID:

            addZ2SDeviceElectricityMeter(
              &zbGateway, device, false, false, first_free_slot, sub_id, true); //one-phase 
          break;
          

          case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_FAULT_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func); 
          break;         
        }                  
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR:
      case Z2S_DEVICE_DESC_TUYA_SZLM04U_SENSOR: {

        switch (sub_id) {

          case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_PIR_SID:
          case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_USB_SID:
          case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_SW_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_IL_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func); 
          break;
        }
      } break;

/******************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY: {

        switch (sub_id) {

          case TUYA_PRESENCE_SENSOR_PRESENCE_SID:

            addZ2SDeviceIASzone(device, first_free_slot, sub_id, name, func); 
          break;


          case TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID:
          case TUYA_PRESENCE_SENSOR_DISTANCE_SID:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func); 
          break;
          

          case TUYA_PRESENCE_SENSOR_RELAY_SWITCH_SID:
          case TUYA_PRESENCE_SENSOR_RELAY_MODE_SID:
          case TUYA_PRESENCE_SENSOR_RELAY_SENSOR_STATE_SID:

            addZ2SDeviceVirtualRelay(
              &zbGateway, device, first_free_slot, sub_id, name, func); 
          break;
        } 
      } break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_TUYA_TS0603_GATE_CONTROLLER: {

        addZ2SDeviceIASzone(
          device, first_free_slot, -1, "GATE CONTACT", 
          SUPLA_CHANNELFNC_OPENINGSENSOR_GATE);

        uint8_t contact_slot = first_free_slot;

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();

        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }

        addZ2SDeviceVirtualRelay(
          &zbGateway, device, first_free_slot, NO_CUSTOM_CMD_SID, 
          "OPEN/CLOSE GATE", SUPLA_CHANNELFNC_CONTROLLINGTHEGATE);
      } break;

/******************************************************************************/
    
      case Z2S_DEVICE_DESC_ZIBI_CUSTOM_CO_SENSOR:

        addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, NO_CUSTOM_CMD_SID, "CO CONCENTRATION", 
              SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppm"); 
          break;

/******************************************************************************/

      case Z2S_DEVICE_DESC_SONOFF_SMART_DIMMER: {

        
        addZ2SDeviceRGBCCT(
          device, first_free_slot, "DIMMER", SUPLA_CHANNELFNC_DIMMER);

        first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
        
        if (first_free_slot == 0xFF) {
          
          devices_table_full_error_func();
          return ADD_Z2S_DEVICE_STATUS_DT_FWA;
        }
        addZ2SDeviceElectricityMeter(
          &zbGateway, device, false, false, first_free_slot);
      } break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_SHELLY_WS90_WEATHER_STATION:

        switch (sub_id) {


          case SHELLY_WS90_WEATHER_STATION_RAIN_STATUS_SID:

            addZ2SDeviceIASzone(
              device, first_free_slot, sub_id, name, func); 
          break;


          /*case SHELLY_WS90_WEATHER_STATION_PRESSURE_SID: 

            addZ2SDevicePressure(device, first_free_slot, sub_id); 
          break;*/

      
          case SHELLY_WS90_WEATHER_STATION_TEMP_HUMI_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, true);
          break;


          default: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        } 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR:

        switch (sub_id) {
      

          case TUYA_SMART_POOL_SENSOR_TEMPERATURE_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false);
          break;


          default: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        } 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR:

        switch (sub_id) {
      

          case TUYA_WATER_QUALITY_MONITOR_PROBE_TEMPERATURE_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false);
          break;

          case TUYA_WATER_QUALITY_MONITOR_TH_SID: 

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, true);
          break;


          default: 

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit); 
          break;
        } 
      break;

/*****************************************************************************/     

      case Z2S_DEVICE_DESC_TUYA_HEAT_METER:

        switch (sub_id) {


          case TUYA_HEAT_METER_HEAT_SID:

            addZ2SDeviceGeneralPurposeMeter(
              device, first_free_slot, sub_id, name, func, unit, 2);
          break;


          case TUYA_HEAT_METER_WATER_SID:

            addZ2SDeviceGeneralPurposeMeter(
              device, first_free_slot, sub_id, name, func, unit, 3);
          break;


          case TUYA_HEAT_METER_INLET_TEMPERATURE_SID:
          case TUYA_HEAT_METER_OUTLET_TEMPERATURE_SID:

            addZ2SDeviceTempHumidity(
              device, first_free_slot, sub_id, name, func, false);
          break;


          default:

            addZ2SDeviceGeneralPurposeMeasurement(
              device, first_free_slot, sub_id, name, func, unit);
          break;
        }
      break;

/******************************************************************************/     

      default : {
        
        log_i("Device (0x%x), endpoint (0x%x), model (0x%x) unknown", 
              device->short_addr, device->endpoint, device->model_id);
        return ADD_Z2S_DEVICE_STATUS_DUN;
      } break;
    }

    return ADD_Z2S_DEVICE_STATUS_OK;

  } else { //anchor

    log_i(
      "Device (0x%x), endpoint (0x%x) already present(index 0x%x)", 
      device->short_addr, device->endpoint, z2s_core->getZ2SChannelIndex());

    uint16_t short_addr = z2s_core->getChannelShortAddress();

    if ( short_addr != device->short_addr) {
      
      Z2S_Core::updateZ2SCoresShortAddress(short_addr, device->short_addr);

      log_i("Device short address updated");
    }

    z2s_core = Z2S_findZ2SCore(device->short_addr, device->endpoint,
      device->cluster_id, SUPLA_CHANNELTYPE_ELECTRICITY_METER, 
      NO_CUSTOM_CMD_SID);

    if (z2s_core) {
      
      auto Supla_ElectricityMeter = static_cast<
        Supla::Sensor::Z2S_ElectricityMeter *>(z2s_core->getZ2SElementPtr());

      Supla_ElectricityMeter->clearCounters();
    }
    
    return ADD_Z2S_DEVICE_STATUS_DAP; 
  }
}

/*****************************************************************************/

void setRemoteRelay(uint8_t Supla_channel, bool state) {

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(Supla_channel);
  
  if (z2s_core) {

    auto Supla_Z2S_RemoteRelay = z2s_core->getRemoteRelayPtr();

    if (Supla_Z2S_RemoteRelay) {
      
      log_i("setting remote relay(%u) to %u", Supla_channel, state);
      
      Supla_Z2S_RemoteRelay->Z2S_setOnOff(state);
      return;
    }
  } 
  log_e("No valid remote relay channel");
}

/*****************************************************************************/

bool getRemoteRelayState(uint8_t Supla_channel, bool *state) {

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(Supla_channel);
  auto remote_relay = z2s_core ? z2s_core->getRemoteRelayPtr() : nullptr;

  if (!remote_relay)
    return false;

  *state = remote_relay->isOn();
  return true;
}

/*****************************************************************************/

void updateHvacFixedCalibrationTemperature(
  uint8_t channel_index, int32_t hvac_fixed_calibration_temperature,
  bool set_trv_interface) {

  Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelIndex(channel_index);

  if (!z2s_core) {
  
    return;
  }  

  if (z2s_core->getZ2SChannelType() ==SUPLA_CHANNELTYPE_HVAC) {

    if (z2s_core->setHvacFixedTemperatureCorrection(
      hvac_fixed_calibration_temperature)) {

      log_i(
        "Device(channel %d) fixed calibration temperature updated and saved.",
        z2s_core->getZ2SChannelNumber());
  

      if (set_trv_interface) {

        auto Supla_Z2S_TRVInterface = static_cast<
          Supla::Control::Z2S_TRVInterface *>(z2s_core->getZ2SElementPtr());

        Supla_Z2S_TRVInterface->enableExternalSensorDetection(
          false, EXTERNAL_TEMPERATURE_SENSOR_USE_FIXED, 
          Supla_Z2S_TRVInterface->getZ2SSecondaryChannelNumber());

        Supla_Z2S_TRVInterface->setFixedTemperatureCalibration(
          hvac_fixed_calibration_temperature);
      }
    }
  }
  else
    log_i(
      "Fixed calibration temperature update only allowed for "
      "SUPLA_CHANNELTYPE_HVAC");
}

/*****************************************************************************/

void updateDeviceTemperature(uint8_t channel_index, int32_t temperature) {

  Supla::Element *element = Z2S_Core::getZ2SElementByChannelIndex(
    channel_index);
  
  if (element && (element->getChannel()->getChannelType() == 
      SUPLA_CHANNELTYPE_THERMOMETER)) {

    auto VT1 = static_cast<Supla::Sensor::VirtualThermometer *>(element);

    VT1->setValue(double(temperature)/100);
  }
  else
    log_i("set temperature only allowed for virtual thermometer");
}

/*****************************************************************************/

class Z2S_Condition : public Supla::Condition {
 public:
  Z2S_Condition(
    uint16_t action_index, uint16_t condition_type, double threshold1, 
    double threshold2 = 0, bool useAlternativeMeasurement = false)
    : Supla::Condition(threshold1, useAlternativeMeasurement),
    action_index(action_index), condition_type(condition_type), 
    threshold2(threshold2) {
  }

  Z2S_Condition(
    uint16_t action_index, uint16_t condition_type, double threshold1, 
    double threshold2, Supla::ConditionGetter *getter)
    : Supla::Condition(threshold1, getter), action_index(action_index), 
    condition_type(condition_type), threshold2(threshold2) {
  }

  uint16_t getActionIndex() const {
    return action_index;
  }

  uint16_t getConditionType() const {
    return condition_type;
  }

  double getThreshold1() const {
    return threshold;
  }

  double getThreshold2() const {
    return threshold2;
  }

  void setThresholds(double t1, double t2 = 0) {
    threshold2 = t2;
    setThreshold(t1);  
    // user change: no priming, the next report evaluates the new
    // thresholds as before (fires if the condition holds)
  }

  // Silent priming after a planned restart only: the source channel
  // already shows its restored value, so start from "already fired" if the
  // condition holds - the first real report then fires only on a genuine
  // crossing, as if there had been no restart. Conditions added, edited
  // (GUI, telnet, setThresholds) or re-enabled by the user are NOT primed:
  // they evaluate on the next report as before. Invalid value: no-op.
  // Same idea as Supla::Condition::baseline() (SDK 26.12), which reads only
  // through stateSource (ChannelHandle) and so does nothing for Z2S
  // conditions (source = local element).
  void prime(const char *reason) {

#if Z2S_SDK_HAS_SUPLAN
    if (stateSource)    // remote (SupLAN) condition: the SDK baselines it
      return;
#endif
    if (!source || !source->getChannel())
      return;

    Supla::Channel *channel = source->getChannel();

    Z2S_Core *source_core = 
      Z2S_Core::getZ2SCoreByChannelNumber(channel->getChannelNumber());
    if (!source_core || !source_core->isValueRestored())
      return;     // not a restored value: user change, nothing to do

    bool valid = true;
    double value = 0;

    if (getter) {
      value = getter->getValue(source, &valid);
    } else {
      // value and validity as Supla::Condition::handleAction() reads them
      switch (channel->getChannelType()) {
        case SUPLA_CHANNELTYPE_THERMOMETER:
          value = channel->getValueDouble();
          valid = value >= -273;
          break;
        case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR:
        case SUPLA_CHANNELTYPE_HUMIDITYSENSOR:
          value = useAlternativeValue ? channel->getValueDoubleSecond()
                                      : channel->getValueDoubleFirst();
          valid = useAlternativeValue ? (value >= 0) : (value >= -273);
          break;
        case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
        case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER:
          value = channel->getValueDouble();
          valid = !isnan(value);
          break;
        default:
          return;
      }
    }

    if (!valid) {
      log_i("condition %u on channel %d not primed (%s): no valid value yet",
            action_index, channel->getChannelNumber(), reason);
      return;
    }

    alreadyFired = condition(value, valid);
    log_i("condition %u on channel %d primed (%s): value %f, already fired %u",
          action_index, channel->getChannelNumber(), reason, value,
          alreadyFired);
  }

#if Z2S_SDK_HAS_SUPLAN
  // if a future SDK baselines conditions of local channels too
  void baselineState() override {

    if (stateSource)
      Supla::Condition::baseline();
    else
      prime("baseline");
  }
#endif

  bool condition(double val, bool isValid) override {
    if (!isValid) {
      return false;
    }
    switch (condition_type) {
      case Supla::ON_LESS:
        return val < threshold;
      case Supla::ON_LESS_EQ:
        return val <= threshold;
      case Supla::ON_GREATER:
        return val > threshold;
      case Supla::ON_GREATER_EQ:
        return val >= threshold;
      case Supla::ON_BETWEEN:
        return val > threshold && val < threshold2;
      case Supla::ON_BETWEEN_EQ:
        return val >= threshold && val <= threshold2;
      case Supla::ON_EQUAL:
        return std::fabs(val - threshold) < 1e-4;
      default:
        return false;
    }
  }

 protected:
  uint16_t condition_type = 0;
  double threshold2 = 0;
  uint16_t action_index = 0xFFFF;
};

/*****************************************************************************/

#if Z2S_SDK_HAS_SUPLAN
Supla::Z2S_SupLanRemote *getSupLanRemotePtr(uint8_t Supla_channel_number) {

  auto z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(Supla_channel_number);

  if (!z2s_core || (z2s_core->getZ2SLocalChannelType() !=
      LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE))
    return nullptr;

  return static_cast<Supla::Z2S_SupLanRemote *>(z2s_core->getZ2SElementPtr());
}

/*****************************************************************************/
#endif

Supla::LocalAction *getLocalActionPtr(uint8_t Supla_channel_number) {

#if Z2S_SDK_HAS_SUPLAN
  // the SDK sends the events of a remote channel from its handle
  if (auto remote = getSupLanRemotePtr(Supla_channel_number))
    return remote->getHandle();
#endif

  auto Supla_element = Z2S_Core::getSuplaElementByChannelNumber(
    Supla_channel_number);

  if (!Supla_element)
    return nullptr;
  
  auto Supla_channel = Supla_element->getChannel();

  if (Supla_channel)
    return static_cast<Supla::LocalAction *>(Supla_channel);
  else
    return static_cast<Supla::LocalActionHandler *>(Supla_element);
}

/*****************************************************************************/

Supla::ElementWithChannelActions *getElementWithChannelActionsPtr(
  uint8_t Supla_channel_number) {

  auto Supla_element = Z2S_Core::getSuplaElementByChannelNumber(
    Supla_channel_number);

  if (!Supla_element)
    return nullptr;

  auto Supla_channel = Supla_element->getChannel();

  if (Supla_channel && 
      (Supla_channel->getChannelType() != SUPLA_CHANNELTYPE_ACTIONTRIGGER))
    return static_cast<Supla::ElementWithChannelActions *>(Supla_element);
  else
    return nullptr;
}

/*****************************************************************************/

Supla::ActionHandler *getActionHandlerPtr(uint8_t Supla_channel_number) {

#if Z2S_SDK_HAS_SUPLAN
  // also when its source is read only, or saved actions would be removed at
  // the next start; it refuses them itself
  if (auto remote = getSupLanRemotePtr(Supla_channel_number))
    return remote;
#endif

  auto *Supla_element = Z2S_Core::getSuplaElementByChannelNumber(
    Supla_channel_number);

  if (!Supla_element)
    return nullptr;

  auto *Supla_channel = Supla_element->getChannel();

  if (Supla_channel) {

    auto *z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(Supla_channel_number);
    uint8_t local_type = z2s_core ? z2s_core->getZ2SLocalChannelType() : 0;

    switch (Supla_channel->getChannelType()) {

      case SUPLA_CHANNELTYPE_RELAY:
        if (Supla_channel->isRollerShutterRelayType()) {
          return (static_cast<Supla::Control::RollerShutterInterface *>(
            Supla_element))->getRealClient();
        }
        return (static_cast<Supla::Control::Relay *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE:
        return (static_cast<Supla::Control::ValveBase *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_HVAC:
        return (static_cast<Supla::Control::HvacBase *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_DIMMER:
        if (local_type == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
          return (static_cast<Supla::Control::LocalPWM *>(
            Supla_element))->getRealClient();
        }
        return (static_cast<Supla::Control::Z2S_RGBCCTInterface *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
        return (static_cast<Supla::Control::Z2S_RGBCCTInterface *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
        return (static_cast<Supla::Control::Z2S_RGBCCTInterface *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_ACTIONTRIGGER:
        return (static_cast<Supla::Control::ActionTrigger *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_BINARYSENSOR:
        if (local_type == LOCAL_CHANNEL_TYPE_GPIO_BINARY)
          return nullptr;
        return (static_cast<Supla::Sensor::VirtualBinary *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_ELECTRICITY_METER:
        return (static_cast<Supla::Sensor::ElectricityMeter *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
        if (local_type == LOCAL_CHANNEL_TYPE_GPIO_HCSR04 ||
            local_type == LOCAL_CHANNEL_TYPE_GPIO_BH1750 ||
            local_type == LOCAL_CHANNEL_TYPE_GPIO_MAX44009 ||
            local_type == LOCAL_CHANNEL_TYPE_I2C_GROUP_GPM)
          return nullptr;
        return (static_cast<Supla::Sensor::VirtualGeneralPurposeMeasurement *>(
          Supla_element))->getRealClient();

      case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER:
        return nullptr;   // device-reported total: no actions accepted

      case SUPLA_CHANNELTYPE_THERMOMETER:
        if (local_type == LOCAL_CHANNEL_TYPE_GPIO_DS18B20 ||
            local_type == LOCAL_CHANNEL_TYPE_I2C_BMP280)
          return nullptr;
        return (static_cast<Supla::Sensor::VirtualThermometerWithActions *>(
          Supla_element))->getRealClient();

      default:
        return nullptr;
    }
  } 
  else {
    return (static_cast<Supla::LocalActionHandler *>(
      Supla_element))->getRealClient();
  }
}

/*****************************************************************************/

Supla::ActionHandlerClient *getActionClientPtr(
  uint8_t src_channel_id, uint16_t Supla_action, uint8_t dst_channel_id, 
  uint16_t Supla_event, bool condition, bool expected_enabled,
  uint16_t action_index) {
  
  auto ptr = Supla::LocalAction::getClientListPtr();
  auto local_action_ptr = getLocalActionPtr(src_channel_id);
  auto action_handler_ptr = getActionHandlerPtr(dst_channel_id);

  if (condition)
    Supla_event = Supla::ON_CHANGE;

  Supla::ActionHandlerClient *matched_ptr = nullptr;
  
  while (ptr) {
    if (ptr->client) {
      bool is_condition_client = (ptr->client != ptr->client->getRealClient());

      if ((condition == is_condition_client) &&
          (ptr->trigger && ptr->trigger == local_action_ptr) && 
          (ptr->onEvent == Supla_event) &&
          (ptr->client->getRealClient() == action_handler_ptr) && 
          (ptr->action == Supla_action)) {
        
        if (condition) {
          auto z2s_cond = static_cast<Z2S_Condition *>(ptr->client);
          if (z2s_cond->getActionIndex() == action_index) {
            return ptr;
          }
        } else if (ptr->isEnabled() == expected_enabled) {
          matched_ptr = ptr; 
        }
      }
    }
    ptr = ptr->next;
  }
  return matched_ptr;
}

/*****************************************************************************/

uint32_t getSuplaChannelType(uint8_t Supla_channel_number) {

  auto Supla_element = Z2S_Core::getSuplaElementByChannelNumber(
    Supla_channel_number);

  if (Supla_element && Supla_element->getChannel())
      return (Supla_element->getChannel()->getChannelType());
  else
    return 0;
}

/*****************************************************************************/

class GpmCalculatedValueGetter : public Supla::ConditionGetter {
 public:
  double getValue(Supla::Element *element, bool *isValid) override {
    if (isValid) {
      *isValid = false;
    }
    if (!element) {
      return 0.0;
    }

    auto channel = element->getChannel();
    if (!channel) {
      return 0.0;
    }

    int channelType = channel->getChannelType();
    if (channelType == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT ||
        channelType == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER) {
      
      auto gpm = static_cast<Supla::Sensor::GeneralPurposeChannelBase *>(element);
      double val = gpm->getCalculatedValue();
      if (isValid) {
        *isValid = !isnan(val);
      }
      return val;
    }
    return 0.0;
  }
};

Supla::ConditionGetter *GpmCalculatedValue() {
  return new GpmCalculatedValueGetter();
}

/*****************************************************************************/

Supla::Condition *getSuplaCondition(
  uint16_t supla_condition, uint32_t supla_channel_type, double threshold_1, 
  double threshold_2, uint16_t action_index) {

  // ON_xxx_ALT = ON_xxx on the channel's second value
  bool alt_requested = Supla::isAltCondition(supla_condition);
  uint16_t base_condition = Supla::baseCondition(supla_condition);

  switch (base_condition) {
    case Supla::ON_LESS:
    case Supla::ON_LESS_EQ:
    case Supla::ON_GREATER:
    case Supla::ON_GREATER_EQ:
    case Supla::ON_BETWEEN:
    case Supla::ON_BETWEEN_EQ:
    case Supla::ON_EQUAL:
      break;
    default:
      return nullptr;
  }

  Supla::ConditionGetter *condition_getter = nullptr;

  if (supla_channel_type == SUPLA_CHANNELTYPE_ELECTRICITY_METER) {
    condition_getter = EmTotalPowerActiveW();
  } else if (supla_channel_type == 
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT ||
             supla_channel_type == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER) {
    condition_getter = GpmCalculatedValue();
  }

  if (condition_getter) {

    if (alt_requested)
      log_w("condition %u: channel type %lu has no second value - "
            "using the main value", supla_condition, 
            (unsigned long)supla_channel_type);

    return new Z2S_Condition(
      action_index, base_condition, threshold_1, threshold_2, 
      condition_getter);
  }

  // humidity-only channels keep humidity as the second value
  bool use_alt = 
    (supla_channel_type == SUPLA_CHANNELTYPE_HUMIDITYSENSOR) ||
    (alt_requested && 
     ((supla_channel_type == SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR) ||
      (supla_channel_type == SUPLA_CHANNELTYPE_DIMMERANDRGBLED)));

  if (alt_requested && !use_alt)
    log_w("condition %u: channel type %lu has no second value - "
          "using the main value", supla_condition, 
          (unsigned long)supla_channel_type);

  return new Z2S_Condition(
    action_index, base_condition, threshold_1, threshold_2, use_alt);
}
/*****************************************************************************/

bool Z2S_add_action(
  const char *action_name, uint8_t src_channel_id, uint16_t Supla_action, 
  uint8_t dst_channel_id, uint16_t Supla_event, bool condition, 
  double threshold_1, double threshold_2, uint16_t action_index) {

  auto local_action_ptr = getLocalActionPtr(src_channel_id);
  auto action_handler_ptr = getActionHandlerPtr(dst_channel_id);

  if (!(local_action_ptr && action_handler_ptr)) {

    log_e(
      "local_action_ptr = 0x%08X\t\taction_handler_ptr = 0x%08X",
      local_action_ptr, action_handler_ptr);
    return false;
  }

#if Z2S_SDK_HAS_SUPLAN
  if (condition) {

    if (auto remote = getSupLanRemotePtr(src_channel_id)) {

      // The channel's type is known only when its first value arrives, and the
      // SDK reads the value by itself then. This type gives a condition
      // without a getter that keeps the choice of the second value.
      Supla::Condition *Supla_condition = getSuplaCondition(
        Supla_event, SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, threshold_1,
        threshold_2, action_index);

      if (!Supla_condition) {

        log_e("unknown Supla condition (%u)- adding failed!", Supla_event);
        return false;
      }
      remote->getHandle()->addAction(
        Supla_action, action_handler_ptr, Supla::ON_CHANGE, Supla_condition);
      return true;
    }
  }
#endif

  if (condition) {

    auto element_with_channel_actions =  getElementWithChannelActionsPtr(
      src_channel_id);

    if (!element_with_channel_actions) {

      log_e("Supla condition requires ElementWithChannelActions object!");
      return false;
    }

    Supla::Condition *Supla_condition = getSuplaCondition(
    Supla_event, getSuplaChannelType(src_channel_id), threshold_1, 
    threshold_2, action_index);

    if (!Supla_condition) {

      log_e("unknown Supla condition (%u)- adding failed!", Supla_event);
      return false;
    }

    element_with_channel_actions->addAction(
      Supla_action, action_handler_ptr, Supla_condition);

    // boot after a planned restart: start from the restored value (no-op
    // unless the source value was restored), see prime()
    if (s_boot_actions_loading)
      static_cast<Z2S_Condition *>(Supla_condition)->prime("restored");
    return true;
  }

  local_action_ptr->addAction(Supla_action, action_handler_ptr, Supla_event);
  
  return true;
}

/*****************************************************************************/

void updateSuplaBatteryLevel(
  uint16_t short_addr, uint8_t msg_id, uint32_t msg_value, bool restore) {

  Z2S_DevicesLock lock;

  uint8_t battery_level = 0xFF;  

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByShortAddress(short_addr);

  if (!device) {

    log_e("missing ZigBee device for short address 0x%04X", short_addr);
    return;
  }

  uint8_t battery_voltage_max = 33;
  uint8_t battery_voltage_min = 28;


    if (device->getBatteryVoltageMax() > 0)
      battery_voltage_max = device->getBatteryVoltageMax(); 
    
    if (device->getBatteryVoltageMin() > 0)
      battery_voltage_min = device->getBatteryVoltageMin();
  
  uint16_t battery_voltage_step = 0;
  
  if (battery_voltage_max > battery_voltage_min) {
    
    battery_voltage_step = 1000 / (battery_voltage_max - battery_voltage_min);
  }

  switch (msg_id) {
    
    
    case ZBD_BATTERY_PERCENTAGE_MSG:

      battery_level = msg_value / 2; 
    break;


    case ZBD_BATTERY_VOLTAGE_MSG:
      if (battery_voltage_step > 0 && msg_value <= battery_voltage_max) {

        uint32_t diff = (battery_voltage_max > msg_value) ? 
          (battery_voltage_max - msg_value) : 0;
        
        battery_level = (1000 - (battery_voltage_step * diff)) / 10;
      }
    break;


    case ZBD_BATTERY_LEVEL_MSG:
    case ZBD_BATTERY_STATE_MSG:
    case ZBD_LOW_BATTERY_MSG:
      
      battery_level = msg_value; 
    break;


    case ZBD_BATTERY_RESTORE_MSG:

      battery_level = (msg_value < 0xFF) ? (msg_value - 0x80) : 0xFF; 
    break;
  }

  if (device->checkDeviceUserDataFlags(ZBD_USER_DATA_FLAG_DISABLE_BATTERY_MSG))
    battery_level = 0xFF;

  if ((msg_id == ZBD_BATTERY_VOLTAGE_MSG) &&
        device->checkDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_DISABLE_BATTERY_VOLTAGE_MSG))
    battery_level = 0xFF;

  if ((msg_id == ZBD_BATTERY_PERCENTAGE_MSG) &&
        device->checkDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG))
    battery_level = 0xFF;

    
  device->setBatteryPercentage(battery_level, false);
}

/*****************************************************************************/

void log_i_telnet2(char *log_line, bool toTelnet) {
#ifdef USE_TELNET_CONSOLE
  log_i_telnet(log_line, toTelnet);
#elif 
  log_i("\n\r---------------------\n\r%s\n\r---------------------", log_line);
#endif //USE_TELNET_CONSOLE
}

/*****************************************************************************/

void onTuyaCustomClusterReceive(void (*callback)(
  uint8_t command_id, uint16_t payload_size, uint8_t * payload_data)) {

  _on_Tuya_custom_cluster_receive = callback;
}


/*****************************************************************************/
/*****************************************************************************/

// Cloud default precision for a GPM just added (used by the server for the
// channel's first configuration)
static void Z2S_setGPMDefaultPrecision(
  zbg_device_params_t *joined_device, int8_t sub_id, uint8_t precision) {

  Supla::Element *element = Z2S_findZ2SElement(
    joined_device->short_addr, joined_device->endpoint,
    joined_device->cluster_id, SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
    sub_id);

  if (element)
    static_cast<Supla::Sensor::GeneralPurposeChannelBase *>(element)->
      setDefaultValuePrecision(precision);
}

/*****************************************************************************/

void Z2S_buildSuplaChannels(
  zbg_device_params_t *joined_device, uint8_t endpoint_counter) {

  log_i(
    "endpoint counter = 0x%02X, endpoint id = 0x%02X, model id = 0x%04X", 
    endpoint_counter, joined_device->endpoint, joined_device->model_id);

  switch (joined_device->model_id) {

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SLACKY_DIY_REPEATER: {

      Z2S_addZ2SDevice(
        joined_device, SLACKY_DIY_REPEATER_UPTIME_SID, "UPTIME",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "s");

      Z2S_addZ2SDevice(
        joined_device, SLACKY_DIY_REPEATER_VOLTAGE_SID, "VOLTAGE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "100 mV");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SWITCH_4X3: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_HELD_SID);
    } break;
    
/*****************************************************************************/

    case Z2S_DEVICE_DESC_SMART_BUTTON_2F: {
      
      Z2S_addZ2SDevice(joined_device, CUSTOM_CMD_BUTTON_PRESSED_SID);

      //Z2S_addZ2SDevice(joined_device, CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);
      //Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_HELD_SID);
    } break;
    
/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_2X3: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_1_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_1_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_1_HELD_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_2_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_2_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_2_HELD_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_1X3: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_1_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_1_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_1_HELD_SID);
    } break;


/*****************************************************************************/
    
    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_5F: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_ROTATE_RIGHT_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_ROTATE_LEFT_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_3F: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_HELD_SID);
    } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_3F: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_HELD_SID);
    } break;

/*****************************************************************************/

      case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_4X4F: {
      
      Z2S_addZ2SDevice(joined_device, CUSTOM_CMD_BUTTON_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, CUSTOM_CMD_BUTTON_HELD_SID);

      Z2S_addZ2SDevice(joined_device, CUSTOM_CMD_BUTTON_TRIPLE_PRESSED_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_2F: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON: {
      
      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_1_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_2_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_3_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_3_HELD_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_4_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_4_HELD_SID);
    } break;
    
/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON_2F: {
      
      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_1_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_2_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2489: {
      
      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BILRESA_ON_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BILRESA_ON_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_ON_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BILRESA_OFF_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_BILRESA_OFF_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_OFF_DOUBLE_PRESSED_SID);

    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2490: {
      
      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_WHEEL_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_WHEEL_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_WHEEL_TRIPLE_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_RIGHT_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_LEFT_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TRADFRI_REMOTE: {

      for (int8_t sid = IKEA_CUSTOM_CMD_TRADFRI_REMOTE_TOGGLE_PRESSED_SID;
           sid <= IKEA_CUSTOM_CMD_TRADFRI_REMOTE_RIGHT_HELD_SID; sid++) {
        Z2S_addZ2SDevice(joined_device, sid);
      }
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_EGLO_99099: {
      
      for (uint8_t sid = 0x00; sid <= 0x38; sid++) {
        Z2S_addZ2SDevice(joined_device, sid);
      }

    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_1:
    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_1: {
      
      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_SYMFONISK_PLAY_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_UP_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_DOWN_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_NEXT_TRACK_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_PREV_TRACK_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_2:
    case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_1: {
      
      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOT_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOT_SHORT_RELEASED_SID);

      Z2S_addZ2SDevice(joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOT_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOT_LONG_RELEASED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOT_DOUBLE_PRESSED_SID);
    } break;

/*****************************************************************************/
    
    case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB20: 
    case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB21: {
  
      /*Z2S_addZ2SDevice(joined_device, 
                       LIVARNO_DIMMER_SWITCH_REMOTE_TURN_ON_SID,
                       "REMOTE TURN ON");*/

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_ON_PRESSED_SID,"ON PRESSED");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_OFF_PRESSED_SID,"OFF PRESSED");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_DIM_UP_PRESSED_SID,
        "DIM UP PRESSED");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_DIM_UP_HOLD_SID, "DIM UP HOLD");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_DIM_UP_LONG_PRESSED_SID,
        "DIM UP LONG PRESSED");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_DIM_DOWN_PRESSED_SID,
        "DIM DOWN PRESSED");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_DIM_DOWN_HOLD_SID,
        "DIM DOWN HOLD");

      Z2S_addZ2SDevice(
        joined_device, LIVARNO_DIMMER_SWITCH_DIM_DOWN_LONG_PRESSED_SID,
        "DIM DOWN LONG PRESSED");
    } break;

/*****************************************************************************/
    
    case Z2S_DEVICE_DESC_ADEO_ENKI_REMOTE_CONTROL: {
  
      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ON_PRESSED_SID,"ON PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_OFF_PRESSED_SID,"OFF PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_UP_PRESSED_SID, "UP PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_DOWN_PRESSED_SID, 
        "DOWN PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ROUND_WUP_PRESSED_SID,
        "DIMMER UP PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ROUND_WDOWN_PRESSED_SID,
        "DIMMER DOWN PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ROUND_CUP_PRESSED_SID,
        "COLOR UP PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ROUND_CDOWN_PRESSED_SID,
        "COLOR DOWN PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ROUND_CLEFT_PRESSED_SID,
        "COLOR LEFT PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_ROUND_CRIGHT_PRESSED_SID,
        "COLOR RIGHT PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_SCENE_1_PRESSED_SID,
        "SCENE 1 PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_SCENE_2_PRESSED_SID,
        "SCENE 2 PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_SCENE_3_PRESSED_SID,
        "SCENE 3 PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_ENKI_REMOTE_CONTROL_SCENE_4_PRESSED_SID,
        "SCENE 4 PRESSED");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_3: 
    case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_2: {
      
      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOTS_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOTS_SHORT_RELEASED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOTS_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOTS_LONG_RELEASED_SID);

      Z2S_addZ2SDevice(
        joined_device, IKEA_CUSTOM_CMD_SYMFONISK_DOTS_DOUBLE_PRESSED_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_2: {
      
      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_ON_PRESS_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_ON_PRESS_RELEASE_SID);

      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_ON_HOLD_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_ON_HOLD_RELEASE_SID);
      
      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_UP_PRESS_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_UP_PRESS_RELEASE_SID);

      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_UP_HOLD_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_UP_HOLD_RELEASE_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_DOWN_PRESS_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_DOWN_PRESS_RELEASE_SID);

      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_DOWN_HOLD_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_DOWN_HOLD_RELEASE_SID);

      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_OFF_PRESS_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_OFF_PRESS_RELEASE_SID);

      Z2S_addZ2SDevice(joined_device, PHILIPS_HUE_DIMMER_SWITCH_OFF_HOLD_SID);

      Z2S_addZ2SDevice(
        joined_device, PHILIPS_HUE_DIMMER_SWITCH_OFF_HOLD_RELEASE_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM: {
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_5F_WXKG12LM_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_5F_WXKG12LM_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(joined_device, LUMI_SMART_BUTTON_5F_WXKG12LM_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_5F_WXKG12LM_RELEASED_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_5F_WXKG12LM_SHAKED_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_6F_WXKG11LM: {
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_6F_WXKG11LM_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_6F_WXKG11LM_DOUBLE_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_6F_WXKG11LM_TRIPLE_PRESSED_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_6F_WXKG11LM_QUADRUPLE_PRESSED_SID);


      Z2S_addZ2SDevice(joined_device, LUMI_SMART_BUTTON_6F_WXKG11LM_HELD_SID);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMART_BUTTON_6F_WXKG11LM_RELEASED_SID);

    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_REMOTE_2G_WXKG17LM: {

      switch (joined_device->endpoint) {

        case 1:
        case 2: {

          bool is_left = (joined_device->endpoint == 1);

          Z2S_addZ2SDevice(
            joined_device, LUMI_REMOTE_2G_WXKG17LM_PRESSED_SID,
            is_left ? "LEFT PRESSED" : "RIGHT PRESSED",
            SUPLA_CHANNELFNC_POWERSWITCH);

          Z2S_addZ2SDevice(
            joined_device, LUMI_REMOTE_2G_WXKG17LM_DOUBLE_PRESSED_SID,
            is_left ? "LEFT DOUBLE PRESSED" : "RIGHT DOUBLE PRESSED",
            SUPLA_CHANNELFNC_POWERSWITCH);

          Z2S_addZ2SDevice(
            joined_device, LUMI_REMOTE_2G_WXKG17LM_HELD_SID,
            is_left ? "LEFT HELD" : "RIGHT HELD",
            SUPLA_CHANNELFNC_POWERSWITCH);
        } break;

        case LUMI_REMOTE_2G_WXKG17LM_BOTH_EP:

          Z2S_addZ2SDevice(
            joined_device, LUMI_REMOTE_2G_WXKG17LM_PRESSED_SID,
            "BOTH PRESSED", SUPLA_CHANNELFNC_POWERSWITCH);
        break;
      }
    } break;

/*****************************************************************************/
    
    case Z2S_DEVICE_DESC_LUMI_DOUBLE_SWITCH: {
      
      switch (endpoint_counter) {

        case 0: {

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_LEFT_PRESSED_SID,"LEFT PRESSED");

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_LEFT_DOUBLE_PRESSED_SID,
            "LEFT DOUBLE PRESSED");

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_BOTH_PRESSED_SID,"BOTH PRESSED");

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_BOTH_DOUBLE_PRESSED_SID,
            "BOTH DOUBLE PRESSED");

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_LEFT_SWITCH_SID, "LEFT SWITCH");
        } break;

        case 1: {

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_RIGHT_PRESSED_SID,
            "RIGHT PRESSED");

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_RIGHT_DOUBLE_PRESSED_SID,
            "RIGHT DOUBLE PRESSED");

          Z2S_addZ2SDevice(
            joined_device, LUMI_DOUBLE_SWITCH_RIGHT_SWITCH_SID, 
            "RIGHT SWITCH");
        } break;
      }
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_DIMMER_DOUBLE_SWITCH: {

      Z2S_addZ2SDevice(joined_device, TUYA_DOUBLE_DIMMER_SWITCH_1_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_DOUBLE_DIMMER_SWITCH_2_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_LCD_3_RELAYS: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_RELAY_1_SID, "RELAY 1");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_RELAY_2_SID, "RELAY 2");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_RELAY_3_SID, "RELAY 3");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_TURN_ON_SID, "TURN ON");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_TURN_OFF_SID, "TURN OFF");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_TV_MODE_SID, "TV MODE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_MEETING_MODE_SID, 
        "MEETING MODE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_SLEEP_MODE_SID, "SLEEP MODE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_COFFE_BREAK_MODE_SID,
        "COFFE BREAK MODE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_SHUTTER_CLOSE_SID,
        "CLOSE SHUTTER");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_SHUTTER_STOP_SID, 
        "PAUSE SHUTTER");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_SHUTTER_OPEN_SID, 
        "OPEN SHUTTER");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_CURTAIN_MOVE_UP_SID,
        "CURTAIN UP");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_CURTAIN_STOP_SID,
        "CURTAIN STOP");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_CURTAIN_MOVE_DOWN_SID,
        "CURTAIN DOWN");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_AC_ON_SID, "AC ON");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_AC_OFF_SID, "AC OFF");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_COOL_ON_SID, "COOLING");

      Z2S_addZ2SDevice(
        joined_device, TUYA_LCD_PANEL_3_RELAYS_HEAT_ON_SID, "HEATING");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_8_RELAYS_DP_CONTROLLER:
    case Z2S_DEVICE_DESC_TUYA_6_RELAYS_DP_CONTROLLER: 
    case Z2S_DEVICE_DESC_TUYA_4_RELAYS_DP_CONTROLLER: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_1_SID, "RELAY 1");

      Z2S_addZ2SDevice(
        joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_2_SID, "RELAY 2");

      Z2S_addZ2SDevice(
        joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_3_SID, "RELAY 3");

      Z2S_addZ2SDevice(
        joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_4_SID, "RELAY 4");

      if ((joined_device->model_id == 
            Z2S_DEVICE_DESC_TUYA_6_RELAYS_DP_CONTROLLER) ||
          (joined_device->model_id == 
            Z2S_DEVICE_DESC_TUYA_8_RELAYS_DP_CONTROLLER)) {

        Z2S_addZ2SDevice(
          joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_5_SID, "RELAY 5");

        Z2S_addZ2SDevice(
          joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_6_SID, "RELAY 6");
      }
      
      if (joined_device->model_id == 
            Z2S_DEVICE_DESC_TUYA_8_RELAYS_DP_CONTROLLER) {

        Z2S_addZ2SDevice(
          joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_7_SID, "RELAY 7");

        Z2S_addZ2SDevice(
          joined_device, TUYA_X_RELAYS_CONTROLLER_RELAY_8_SID, "RELAY 8");

        Z2S_addZ2SDevice(
          joined_device, TUYA_8_RELAYS_CONTROLLER_STATUS_SID, "STATUS ?");
      }
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_RF_CLONER_8_SLOTS: {

      static const char* const RF_SLOT_NAMES[TUYA_RF_CLONER_SLOTS] = {
        "RF 1", "RF 2", "RF 3", "RF 4", "RF 5", "RF 6", "RF 7", "RF 8" };

      for (uint8_t slot = 0; slot < TUYA_RF_CLONER_SLOTS; slot++)
        Z2S_addZ2SDevice(
          joined_device, TUYA_RF_CLONER_SLOT_1_SID + slot, 
          RF_SLOT_NAMES[slot]);

      Z2S_addZ2SDevice(
        joined_device, TUYA_RF_CLONER_LEARNING_MODE_SID, "RF LEARNING MODE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_RF_CLONER_LONG_PACKET_SID, "RF LONG PACKET");

      Z2S_addZ2SDevice(
        joined_device, TUYA_RF_CLONER_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID);
                       
      Z2S_addZ2SDevice(joined_device, TUYA_PRESENCE_SENSOR_MOTION_STATE_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID);
                       
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID);
    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_TEMPHUMIDITY_SID, "T&H");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");
    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_DISTANCE_SID, "DISTANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_SID, 
        "SWITCH (FOR MANUAL MODE)",SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_RELAY_MODE_SID, "SWITCH AUTO MODE",
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_RELAY_SENSOR_STATE_SID, 
        "SENSOR STATE", SUPLA_CHANNELFNC_POWERSWITCH);
    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_SID, 
        "SWITCH (FOR MANUAL MODE)",SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_RADAR_SWITCH_SID, "RADAR SWITCH",
        SUPLA_CHANNELFNC_POWERSWITCH);
    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_MOTION_STATE_SID, "MOTION STATE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "[0..2]");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_DISTANCE_SID, "DISTANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "cm");

    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_MOTION_STATE_SID, "MOTION STATE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "[0..4]");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_DISTANCE_SID, "DISTANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "cm");
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_MOTION_STATE_SID, "MOTION STATE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "[0..5]");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_DISTANCE_SID, "DISTANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "cm");
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_DISTANCE_SID, "DISTANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "cm");
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_MOTION_STATE_SID, "MOTION STATE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "[0..2]");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_DISTANCE_SID, "DISTANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "cm");
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_SID, 
        "DISTANCE SWITCH",SUPLA_CHANNELFNC_POWERSWITCH);

    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG104PLV: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

    } break;

/*****************************************************************************/                                         

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_MWPS3Z: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_PRESENCE_SID, "PRESENCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_MOTION_STATE_SID, "MOTION STATE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "[0..3?4?5]");
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_228WZH: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMOKE_DETECTOR_SMOKE_SID, "SMOKE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMOKE_DETECTOR_SELF_TEST_SID, "SELF TEST STATUS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMOKE_DETECTOR_TEMPHUMIDITY_SID, "T/H");

    }break;
/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS2SA1:
    case Z2S_DEVICE_DESC_MOES_SMOKE_DETECTOR_ZSSHMSSD01: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMOKE_DETECTOR_SMOKE_SID, "SMOKE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMOKE_DETECTOR_SELF_TEST_SID, "SELF TEST STATUS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS1SAEPLUS: {

      Z2S_addZ2SDevice(
        joined_device, HEIMAN_SMOKE_DETECTOR_SMOKE_SID, "SMOKE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, HEIMAN_SMOKE_DETECTOR_TEMPERATURE_SID, "TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, HEIMAN_SMOKE_DETECTOR_SMOKE_CONCENTRATION_SID, 
        "SMOKE CONCENTRATION");

      Z2S_addZ2SDevice(
        joined_device, HEIMAN_SMOKE_DETECTOR_CHAMBER_CONTAMINATION_SID, 
        "SMOKE CHAMBER CONTAMINATION");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_SMOKE_DETECTOR: {

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_SMOKE_SID, "SMOKE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_SMOKE_DENSITY_SID, "SMOKE DENSITY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_SELFTEST_SID, "RUN SELFTEST", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_SELFTEST_STATE_SID, "TEST STATE", 
        SUPLA_CHANNELFNC_BINARY_SENSOR);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_BUZZER_SID, "BUZZER MUTE/ALARM", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_BUZZER_MANUAL_MUTE_SID, 
        "BUZZER MUTED MANUALLY", SUPLA_CHANNELFNC_BINARY_SENSOR);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_BUZZER_MANUAL_ALARM_SID, 
        "BUZZER ALARMED MANUALLY", SUPLA_CHANNELFNC_BINARY_SENSOR);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_HEARTBEAT_INDICATOR_SID, 
        "ENABLE HEARTBEAT INDICATOR", SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_LINKAGE_ALARM_SID, 
        "ENABLE LINKAGE ALARM", SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, LUMI_SMOKE_DETECTOR_LINKAGE_ALARM_STATE_SID, 
        "LINKAGE_ALARM_STATE", SUPLA_CHANNELFNC_BINARY_SENSOR);

      
    }break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_RAIN_SENSOR_RAIN_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_RAIN_SENSOR_ILLUMINANCE_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_RAIN_SENSOR_ILLUMINANCE_AVG_20_MIN_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_RAIN_SENSOR_ILLUMINANCE_MAX_TODAY_SID);

      Z2S_addZ2SDevice(
        joined_device, TUYA_RAIN_SENSOR_RAIN_INTENSITY_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR_2: {
      
      Z2S_addZ2SDevice(joined_device, TUYA_RAIN_SENSOR_RAIN_SID);

      Z2S_addZ2SDevice(joined_device, TUYA_RAIN_SENSOR_ILLUMINANCE_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_3PHASES_ELECTRICITY_METER: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_ENERGY_SID, "ENERGY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kWh");

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_PRODUCED_ENERGY_SID,
        "PRODUCED ENERGY", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "kWh");

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_POWER_SID, "POWER", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "W");

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_POWER_FACTOR_SID, 
        "POWER FACTOR"); 

      Z2S_addZ2SDevice(joined_device, TUYA_3PHASES_ELECTRICITY_METER_SID);
    } break;

/*****************************************************************************/

case Z2S_DEVICE_DESC_TUYA_3PHASES_V1_ELECTRICITY_METER: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_ENERGY_SID, "ENERGY",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kWh");

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_POWER_SID, "POWER",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "W");

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_TEMPERATURE_SID,
        "TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_3PHASES_ELECTRICITY_METER_STATUS_SID, "STATUS",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(joined_device, TUYA_3PHASES_ELECTRICITY_METER_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SONOFF_RELAY_ELECTRICITY_METER: {
      
      Z2S_addZ2SDevice(
        joined_device, SONOFF_ON_OFF_SID, "SWITCH", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_ELECTRICITY_METER_SID, "EM");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_ELECTRICITY_METER_ENERGY_TODAY_SID, 
        "ENERGY (TODAY)", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kWh");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_ELECTRICITY_METER_ENERGY_MONTH_SID, 
        "ENERGY (MONTH)", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kWh");   

      Z2S_addZ2SDevice(
        joined_device, SONOFF_ELECTRICITY_METER_ENERGY_YESTERDAY_SID, 
        "ENERGY (YESTERDAY)", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "kWh");
    } break;
/*****************************************************************************/

    case Z2S_DEVICE_DESC_3PHASES_ELECTRICITY_METER: {
      
      /*Z2S_addZ2SDevice(
        joined_device, SONOFF_ON_OFF_SID, "SWITCH", 
        SUPLA_CHANNELFNC_POWERSWITCH);*/

      Z2S_addZ2SDevice(
        joined_device, ELECTRICITY_METER_SID, "EM");

      Z2S_addZ2SDevice(
        joined_device, ELECTRICITY_METER_TOTAL_ACTIVE_POWER_SID, 
        "TOTAL ACTIVE POWER", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "W");

      Z2S_addZ2SDevice(
        joined_device, ELECTRICITY_METER_TOTAL_REACTIVE_POWER_SID, 
        "TOTAL REACTIVE POWER", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "var");

      Z2S_addZ2SDevice(
        joined_device, ELECTRICITY_METER_TOTAL_APPARENT_POWER_SID, 
        "TOTAL APPARENT POWER", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "VA");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_ADEO_SMART_PIRTH_SENSOR: {
      
      
      Z2S_addZ2SDevice(
        joined_device, ADEO_SMART_PIRTH_SENSOR_TEMPHUMI_SID, "TH");


      Z2S_addZ2SDevice(
        joined_device, ADEO_SMART_PIRTH_SENSOR_ILLUMINANCE_SID, 
        "ILLUMINANCE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");


      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_1_SID, "ALARM_1", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);


      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_TAMPER_SID, "TAMPER", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);  
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_DIY_POWER_SOURCE_SENSOR: {
      
      switch (joined_device->endpoint) {


        case 0x01:

            Z2S_addZ2SDevice(
              joined_device, NO_CUSTOM_CMD_SID, "USB POWER SOURCE", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
        break;


        case 0x02:

            Z2S_addZ2SDevice(
              joined_device, NO_CUSTOM_CMD_SID, "230V POWER SOURCE", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
        break;
      }
    } break;

/*****************************************************************************/
/*
    case Z2S_DEVICE_DESC_DEVELCO_IAS_ZONE_ILLUM_TEMP_SENSOR: {
      
      switch (joined_device->endpoint) {


        case 0x22:
        case 0x28:
        case 0x29:

            Z2S_addZ2SDevice(
              joined_device, DEVELCO_PIRTL_SENSOR_OCCUPANCY_SID, "OCCUPANCY", 
              SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
        break;


        case 0x23: {

          Z2S_addZ2SDevice(
            joined_device, IAS_ZONE_ALARM_1_SID, "ALARM", 
            SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

          Z2S_addZ2SDevice(
            joined_device, IAS_ZONE_LOW_BATTERY_SID, "LOW BATTERY", 
            SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
        } break;


        case 0x26:

          Z2S_addZ2SDevice(joined_device, DEVELCO_PIRTL_SENSOR_TEMP_SID);
        break;


        case 0x27:

          Z2S_addZ2SDevice(
            joined_device, DEVELCO_PIRTL_SENSOR_ILLUMINANCE_SID, 
            "ILLUMINANCE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
            "lx");
      }      
    } break;
*/
/*****************************************************************************/

    case Z2S_DEVICE_DESC_ADEO_CONTACT_VIBRATION_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_1_SID, "CONTACT", 
        SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_2_SID, "VIBRATION", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_TAMPER_SID, "TAMPER", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_ADEO_IAS_ACE_SMART_BUTTON_4F: {
      
      Z2S_addZ2SDevice(
        joined_device, IAS_ACE_ARM_CMD_SID, "ARM", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ACE_PANIC_CMD_SID, "PANIC", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ACE_2_CMD_SID, "2 ?", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ACE_3_CMD_SID, "3 ?", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_ADEO_SMART_BUTTON_3F: {
      
      Z2S_addZ2SDevice(
        joined_device, ADEO_CUSTOM_CMD_BUTTON_PRESSED_SID, "PRESSED");

      Z2S_addZ2SDevice(
        joined_device, ADEO_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID, 
        "DOUBLE PRESSED");

      Z2S_addZ2SDevice(joined_device, ADEO_CUSTOM_CMD_BUTTON_HELD_SID, "HELD");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_T_B: {
      
      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_1_SID, "CONTACT", 
        SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_TAMPER_SID, "TAMPER", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_LOW_BATTERY_SID, "LOW BATTERY", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_SONOFF_T_B: {
      
      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_1_SID,"CONTACT", 
        SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_CUSTOM_CLUSTER_TAMPER_SID, "TAMPER", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_LOW_BATTERY_SID, "LOW BATTERY", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_2_T: {
      
      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_1_SID, "ALARM1", 
        SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_2_SID, "ALARM2", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_TAMPER_SID, "TAMPER", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IAS_ZONE_SENSOR_1_B:
    case Z2S_DEVICE_DESC_TUYA_IAS_ZONE_1_B_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_ALARM_1_SID, "ALARM1", 
        SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR);

      Z2S_addZ2SDevice(
        joined_device, IAS_ZONE_LOW_BATTERY_SID,  "LOW BATTERY", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_VIBRATION_SENSOR_VIBRATION_SID, "VIBRATION", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_VIBRATION_SENSOR_CONTACT_SID, "CONTACT", 
        SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR_2: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_VIBRATION_SENSOR_VIBRATION_SID, "VIBRATION", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_VIBRATION_SENSOR_X_Y_Z_POSITION_SID, 
        "X-Y-Z", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT);

      Z2S_addZ2SDevice(
        joined_device, TUYA_VIBRATION_SENSOR_VIBRATION_STATE_SID, 
        "STATE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_PIR_SID, 
        "PIR", SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_IL_SID,  
        "ILLUMINANCE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

    
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SZLM04U_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_PIR_SID, 
        "PIR", SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_IL_SID,  
        "ILLUMINANCE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_USB_SID, 
        "USB POWER", SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_SW_SID, 
        "SENSOR SWITCH", SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_MOTION_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_MOTION_SENSOR_OCCUPANCY_SID, "OCCUPANCY", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, LUMI_MOTION_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_VIBRATION_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_VIBRATION_SID, "VIBRATION", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_STRENGTH_SID, "STRENGTH", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_ACTION_SID, "ACTION", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "1=V/2=T/3=D");

      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_ANGLE_SID, "ANGLE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "DEG");

      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_X_AXIS_SID, "X AXIS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_Y_AXIS_SID, "Y AXIS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, LUMI_VIBRATION_SENSOR_Z_AXIS_SID, "Z AXIS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_MOTION_SENSOR_2: {
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_MOTION_SENSOR_OCCUPANCY_SID,
        "OCCUPANCY", SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SONOFF_PIR_SENSOR:
    case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR_1: {
      
      Z2S_addZ2SDevice(
        joined_device, SONOFF_PIR_SENSOR_OCCUPANCY_SID, "OCCUPANCY", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_PIR_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SONOFF_PRESENCE_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, SONOFF_PRESENCE_SENSOR_OCCUPANCY_SID, "OCCUPANCY", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_PRESENCE_SENSOR_ILLUMINANCE_SID, "ILLUMINANCE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_DIY_MAIL_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, NO_CUSTOM_CMD_SID, "MAILBOX", 
        SUPLA_CHANNELFNC_MAILSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SONOFF_SMART_VALVE: {
      
      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_ON_OFF_SID, "VALVE ON/OFF (MANUAL)", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_RUN_PROGRAM_SID, 
        "RUN SAVED PROGRAM (1)", SUPLA_CHANNELFNC_POWERSWITCH);
                        
      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_RUN_PROGRAM_2_SID, 
        "RUN SAVED PROGRAM (2)", SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_FLOW_SID, "FLOW", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m³/h");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_MODE_SID, "MODE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_CYCLE_NUMBER_SID, "CYCLE #", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_CYCLES_COUNT_SID, "TOTAL CYCLES", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_TIME_SID, "CYCLE TIME", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "s");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_PAUSE_SID, "CYCLE PAUSE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "s");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_VOLUME_SID, "CYCLE VOLUME", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "l");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SONOFF_SMART_DUAL_VALVE: {
      
      /*Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_ON_OFF_SID, "VALVE ON/OFF (MANUAL)", 
        SUPLA_CHANNELFNC_POWERSWITCH);*/

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_RUN_PROGRAM_SID, 
        "RUN SAVED PROGRAM (1)", SUPLA_CHANNELFNC_POWERSWITCH);
                        
      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_RUN_PROGRAM_2_SID, 
        "RUN SAVED PROGRAM (2)", SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_VALVE_FLOW_SID, "FLOW", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m³/h");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_DUAL_VALVE_TIME_SID, "CYCLE TIME", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "s");

      Z2S_addZ2SDevice(
        joined_device, SONOFF_SMART_DUAL_VALVE_VOLUME_SID, "CYCLE VOLUME", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "l");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_DUAL_WATER_VALVE: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_DUAL_WATER_VALVE_V1_STATE_SID, "VALVE #1 ON/OFF", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, TUYA_DUAL_WATER_VALVE_V2_STATE_SID, "VALVE #2 ON/OFF", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, TUYA_DUAL_WATER_VALVE_V1_DURATION_SID, 
        "VALVE #1 LAST IRRIGATION TIME", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "s");

      Z2S_addZ2SDevice(
        joined_device, TUYA_DUAL_WATER_VALVE_V2_DURATION_SID, 
        "VALVE #1 LAST IRRIGATION TIME", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "s");

      Z2S_addZ2SDevice(
        joined_device, TUYA_DUAL_WATER_VALVE_V1_STATUS_SID, "VALVE #1 STATUS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "0MAN/1AUT/2IDL");

      Z2S_addZ2SDevice(
        joined_device, TUYA_DUAL_WATER_VALVE_V2_STATUS_SID, "VALVE #2 STATUS", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "0MAN/1AUT/2IDL");
    } break;
/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR: {
      
    
      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_LEVEL_SENSOR_DEPTH_SID, 
        "DEPTH", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "cm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_LEVEL_SENSOR_DEPTH_PERCENTAGE_SID, 
        "DEPTH %", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "%");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_LEVEL_SENSOR_DEPTH_STATE_SID, 
        "LEVEL STATE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "0N/1L/2H");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SIREN_ALARM: {
      
      Z2S_addZ2SDevice(joined_device, 
                       IAS_WD_SILENT_ALARM_SID, 
                       "SILENT ALARM", 
                       SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(joined_device, 
                       IAS_WD_LOUD_ALARM_SID, 
                       "LOUD ALARM", 
                       SUPLA_CHANNELFNC_POWERSWITCH);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SONOFF_SIREN: {
      
      Z2S_addZ2SDevice(
        joined_device, SONOFF_SIREN_ALARM_SID, "SIREN", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, SONOFF_CUSTOM_CLUSTER_TAMPER_SID, "TAMPER", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_MOES_ALARM: {
      
      Z2S_addZ2SDevice(
        joined_device, MOES_ALARM_SWITCH_SID, "ALARM SWITCH", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, MOES_ALARM_MELODY_SID, "ALARM MELODY", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, MOES_ALARM_VOLUME_SID, "ALARM VOLUME", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, MOES_ALARM_DURATION_SID, "ALARM DURATION", 
        SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, MOES_ALARM_DISPLAY_SID, "ALARM DISPLAY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_CO_DETECTOR: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_DETECTOR_CO_SID,"CARBON MONOXIDE", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_DETECTOR_CO_CONC_SID, "CO CONCENTRATION", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_DETECTOR_SELF_TEST_SID, "SELF TEST RESULT", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "1..3");

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_DETECTOR_SILENCE_SID, "SILENCE");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_GAS_DETECTOR_GAS_SID, "GAS DETECTED", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_GAS_DETECTOR_GAS_CONC_SID, "GAS CONCENTRATION", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "%LEL");

      Z2S_addZ2SDevice(
        joined_device, TUYA_GAS_DETECTOR_SELF_TEST_RESULT_SID, 
        "SELF TEST RESULT", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "1..3");

      Z2S_addZ2SDevice(
        joined_device, TUYA_GAS_DETECTOR_PREHEAT_SID, "PREHEAT");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR: {
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_GAS_DETECTOR_GAS_SID, "GAS DETECTED", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_GAS_DETECTOR_GAS_CONC_SID, "GAS CONCENTRATION", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "%LEL");

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_GAS_DETECTOR_GAS_SID, "CO DETECTED", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_GAS_DETECTOR_GAS_CONC_SID, "CO CONCENTRATION", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_CO_GAS_DETECTOR_SELF_TEST_RESULT_SID, 
        "SELF TEST RESULT", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "1..3");

      Z2S_addZ2SDevice(
        joined_device, TUYA_GAS_DETECTOR_PREHEAT_SID, "PREHEAT");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_AIR_QUALITY_SENSOR: {
      
      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID,
                       "TEMPHUMIDITY");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_CO2_SID, 
                       "CO2", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "ppm");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_VOC_SID, 
                       "VOC", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "ppm");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_FA_SID, 
                       "FORMALDEHYDE", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "mg/m³");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_AIR_HOUSEKEEPER: {
      
      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID,
                       "TEMPHUMIDITY");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_CO2_SID, 
                       "CO2", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "ppm");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_VOC_SID, 
                       "VOC", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "ppb");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_FA_SID, 
                       "FORMALDEHYDE", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "µg/m³");

      Z2S_addZ2SDevice(joined_device, 
                       TUYA_AIR_QUALITY_SENSOR_PM25_SID, 
                       "PM 2.5", 
                       SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
                       "µg/m³");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_DEVELCO_AIR_QUALITY_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, DEVELCO_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID, 
        "TEMPHUMIDITY");

      Z2S_addZ2SDevice(
        joined_device, DEVELCO_AIR_QUALITY_SENSOR_VOC_SID, "VOC", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppb");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_IKEA_AIR_QUALITY_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, IKEA_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID, 
        "TEMPHUMIDITY");

      Z2S_addZ2SDevice(
        joined_device, IKEA_AIR_QUALITY_SENSOR_PM25_SID, "PM 2.5", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT);

      Z2S_addZ2SDevice(
        joined_device, IKEA_AIR_QUALITY_SENSOR_VOC_SID, "VOC", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_LUMI_AIR_QUALITY_SENSOR: {
      
      Z2S_addZ2SDevice(
        joined_device, LUMI_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID, "T/H");

      Z2S_addZ2SDevice(
        joined_device, LUMI_AIR_QUALITY_SENSOR_VOC_SID, "VOC", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppb");

      Z2S_addZ2SDevice(
        joined_device, LUMI_AIR_QUALITY_SENSOR_AIR_QUALITY_SID, "AIR QUALITY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "1-5");
    } break;
    
/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP: {

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP_TEMP_SID, 
        "TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP_SWITCH_SID, 
        "SWITCH", SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_BREAKER_EM_TEMP_EM_SID);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP: {

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_TEMP_SID, 
        "TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_SWITCH_SID, 
        "SWITCH", SUPLA_CHANNELFNC_POWERSWITCH);

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_EM_SID);

      Z2S_addZ2SDevice(
        joined_device, Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_FAULT_SID, 
        "FAULT CODE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");
    } break;

/*****************************************************************************/

    // CT-only lights (TUYA_DIMMER_CT_BULB, DIMMER_CT_BULB, IKEA_WS_BULB,
    // DIMMER_CT_LIGHT_SOURCE, TUYA_DIMMER_CT_LIGHT_SOURCE) pair like every
    // other light - default: NO_CUSTOM_CMD_SID -> one Dimmer + CCT channel.
    // (They used to ask for sub id 0x10, but the light is stored with -1, so
    // every pairing found nothing and added another channel.)

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_TEMP_PROBE:
    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE: {
            
      Z2S_addZ2SDevice(
        joined_device, TUYA_TH_SENSOR_TEMP_PROBE_INTERNAL_TH_SID, 
        "INTERNAL T/H");

      Z2S_addZ2SDevice(
        joined_device, TUYA_TH_SENSOR_TEMP_PROBE_EXTERNAL_TEMP_SID,
        "TEMPERATURE PROBE");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_SHELLY_WS90_WEATHER_STATION: {
            
      
      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_TEMP_HUMI_SID, "T/H");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_PRESSURE_SID, "PRESSURE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kPa");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_ILLUMINANCE_SID, 
        "ILLUMINANCE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_WIND_SPEED_SID, 
        "WIND SPEED", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m/s");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_WIND_DIRECTION_SID, 
        "WIND DIRECTION", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "°");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_GUST_SPEED_SID, 
        "GUST SPEED", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m/s");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_UV_INDEX_SID, 
        "UV INDEX");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_RAIN_STATUS_SID, 
        "RAIN STATUS");

      Z2S_addZ2SDevice(
        joined_device, SHELLY_WS90_WEATHER_STATION_RAIN_PRECIPITATION_SID, 
        "RAIN PRECIPITATION", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, 
        "mm");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR: {
            
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_TEMPERATURE_SID, "TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_TDS_SID, 
        "TOTAL DISSOLVED SOLIDS",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_PH_SID, "pH", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_EC_SID, 
        "ELECTRICAL CONDUCTIVITY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "uS/cm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_ORP_SID, 
        "OXIDATION REDUCTION POTENTIAL", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "mV");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_FREE_CHLORINE_SID, 
        "FREE CHLORINE", SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "mg/L");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SMART_POOL_SENSOR_SALINITY_SID, "SALT VALUE", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_HEAT_METER: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_HEAT_SID, "HEAT ENERGY",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_METER, "kWh");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_WATER_SID, "WATER VOLUME",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_METER, "m³");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_FLOW_RATE_SID, "FLOW RATE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m³/h");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_INLET_TEMPERATURE_SID,
        "INLET TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_OUTLET_TEMPERATURE_SID,
        "OUTLET TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_DAILY_WATER_SID, "WATER (TODAY)",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m³");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_MONTHLY_WATER_SID, "WATER (MONTH)",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "m³");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_FAULT_SID, "FAULT",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_TEMPERATURE_DIFFERENCE_SID,
        "TEMPERATURE DIFFERENCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "K");

      Z2S_addZ2SDevice(
        joined_device, TUYA_HEAT_METER_HEAT_POWER_SID, "HEAT POWER",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "kW");

      Z2S_setGPMDefaultPrecision(
        joined_device, TUYA_HEAT_METER_FLOW_RATE_SID, 3);
      Z2S_setGPMDefaultPrecision(
        joined_device, TUYA_HEAT_METER_DAILY_WATER_SID, 3);
      Z2S_setGPMDefaultPrecision(
        joined_device, TUYA_HEAT_METER_MONTHLY_WATER_SID, 3);
      Z2S_setGPMDefaultPrecision(
        joined_device, TUYA_HEAT_METER_TEMPERATURE_DIFFERENCE_SID, 2);
      Z2S_setGPMDefaultPrecision(
        joined_device, TUYA_HEAT_METER_HEAT_POWER_SID, 3);
    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR: {
            
      
      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_QUALITY_MONITOR_PROBE_TEMPERATURE_SID, 
        "PROBE TEMPERATURE");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_QUALITY_MONITOR_TH_SID, "T/H");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_QUALITY_MONITOR_TDS_SID, 
        "TOTAL DISSOLVED SOLIDS",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "ppm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_QUALITY_MONITOR_EC_SID, 
        "ELECTRICAL CONDUCTIVITY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "uS/cm");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_QUALITY_MONITOR_SALINITY_SID, "SALINITY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

      Z2S_addZ2SDevice(
        joined_device, TUYA_WATER_QUALITY_MONITOR_SG_SID, "SPECIFIC GRAVITY", 
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "");

    } break;

/*****************************************************************************/

    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F: {

      Z2S_addZ2SDevice(
        joined_device, TUYA_SOIL_SENSOR_3F_WATER_WARNING_SID, "WATER ALARM", 
        SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);

      if (joined_device->model_id == Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F)
        Z2S_addZ2SDevice(
          joined_device, TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_WARNING_SID,
          "SOIL FERTILITY ALARM", SUPLA_CHANNELFNC_ALARMARMAMENTSENSOR);
            
      Z2S_addZ2SDevice(joined_device, TUYA_SOIL_SENSOR_3F_TH_SID, "T/H");

      Z2S_addZ2SDevice(
        joined_device, TUYA_SOIL_SENSOR_3F_SOIL_MOISTURE_SID,"SOIL MOISTURE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "%");

      if ((joined_device->model_id == Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F) ||
          (joined_device->model_id == Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F))
        Z2S_addZ2SDevice(
        joined_device, TUYA_SOIL_SENSOR_4F_ILLUMINANCE_SID,"ILLUMINANCE",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "lx");

      if (joined_device->model_id == Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F)
        Z2S_addZ2SDevice(
        joined_device, TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_SID,"SOIL FERTILITY",
        SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT, "uS/cm");
    } break;

/*****************************************************************************/

    default: Z2S_addZ2SDevice(joined_device, NO_CUSTOM_CMD_SID);
  }
}

/*****************************************************************************/

void handleGatewayEvent(int event) {

  GatewayEventsInstance.handleAction(event, 0);
}

/*****************************************************************************/

void setGatewayEventHandler(_actionhandler_callback actionhandler_callback) {

  GatewayEventsInstance.setActionHandlerCallback(actionhandler_callback);
}

void disableGatewayActions() {

  GatewayEventsInstance.disableActions();
}


/*****************************************************************************/

void printSizeOfClasses() {

  log_i(
    "\n\rRelay %u - VirtualRelay %u - Z2S_VirtualRelay %u"
    "\n\rHvacBase %u - HvacBaseEE %u - Z2S_trv_interface %u"
    "\n\rVirtualSceneSwitch %u\n\rZ2S_GPM %u\n\rIPAddress %u"
    "\n\rNetworkServer %u\n\rNetworkClient %u\n\rZigbeeGateway %u"
    "\n\rSupla::Action %u\n\rSupla::Event %u",
    sizeof(Supla::Control::Relay), sizeof(Supla::Control::VirtualRelay),
    sizeof(Supla::Control::Z2S_VirtualRelay), sizeof(Supla::Control::HvacBase),
    sizeof(Supla::Control::HvacBaseEE), 
    sizeof(Supla::Control::Z2S_TRVInterface),
    sizeof(Supla::Control::VirtualRelaySceneSwitch),
    sizeof(Supla::Sensor::Z2S_GeneralPurposeMeasurement), sizeof(IPAddress),
    sizeof(NetworkServer), sizeof(NetworkClient), sizeof(ZigbeeGateway),
    sizeof(Supla::Action), sizeof(Supla::Event));
}

void printTaskInfo(bool toTelnet) {

    char task_info[512];

    vTaskGetRunTimeStats(task_info);    
    log_i_telnet2(task_info, toTelnet);
}

bool ZbConflictResolver::onChannelConflictReport(
  uint8_t *channelReport,uint8_t channelReportSize, 
  bool hasConflictInvalidType, bool hasConflictChannelMissingOnServer,
  bool hasConflictChannelMissingOnDevice) {

  if (hasConflictChannelMissingOnDevice) {
      
    log_i(
      "ConflictResolver: Channel conflict - channel missing "
      "on device. Not recoverable. Aborting...");
      
    return false;
  }
    
  if (hasConflictInvalidType) {
      
    log_i(
      "ConflictResolver: Channel conflict - channel type "
      "mismatch. Not recoverable. Aborting...");
      
    return false;
  }
    
  if (hasConflictChannelMissingOnServer) {
      
    log_i(
      "ConflictResolver: Channel conflict - channel missing "
      "on server. Trying to remove affected devices...");

    auto maxChannelNumber = Supla::RegisterDevice::getMaxChannelNumberUsed();

    uint8_t zb_device_slot = 0xFF;

    for (int i = 0; i <= maxChannelNumber; i++) {

      if ((i >= channelReportSize || channelReport[i] == 0) &&
          !Supla::RegisterDevice::isChannelNumberFree(i)) {
       
        log_i("%u, %u, %u", channelReportSize, i, channelReport[i]);
        
        Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(i);

        if (!z2s_core) {

          log_e("missing Z2S Core for channel number %u", i);

          auto element = Supla::Element::getElementByChannelNumber(i);
          if (element) {
            Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
            delete element;
            continue;
          }
          else
            break;
        }

        int16_t channel_number_slot = z2s_core->getZ2SChannelIndex();
        
        if ( channel_number_slot >= 0) {

          if ((zb_device_slot < 0xFF) && 
              (zb_device_slot != z2s_core->getZbDeviceId())) {

            log_e(
              "Unexpected SuplaDevice behavior - multiple subdevices "
              "conflict!!!");
            break;
          }
          
          zb_device_slot = z2s_core->getZbDeviceId();

          if ( zb_device_slot == 0xFF) {

            log_e("missing ZB device id for channel #%02u", i);
            //continue;
          } 

          uint16_t gui_control_id = z2s_core->getZ2SChannelGUIControlId();

          Z2S_removeChannel(channel_number_slot);

          if (zb_device_slot == 0xFF)
            sortChannelsSelectors();      
        }
      }
    }
    
    if ((zb_device_slot < 0xFF) &&
      (Z2S_Core::countZ2SChannelsByZbDeviceId(zb_device_slot) == 0)) {

      log_i("all channels removed - removing device %02u", zb_device_slot);

      Z2S_removeZbDevice(zb_device_slot);

      sortZbDevicesAndChannelsSelectors();
    }
  }
  return false;
}