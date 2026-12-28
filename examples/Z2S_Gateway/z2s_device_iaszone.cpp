#include "z2s_device_iaszone.h"
#include <Z2S_new_element.h>
#include <supla/device/notifications.h>
#include <supla/storage/config.h>
#include <supla/storage/storage.h>

/*****************************************************************************/

// Tuya alarm channels whose value has always been 1 = detected
static bool Z2S_isTuyaGasAlarmChannel(uint32_t model_id, int8_t sub_id) {

  switch (model_id) {

    case Z2S_DEVICE_DESC_TUYA_CO_DETECTOR:
      return (sub_id == TUYA_CO_DETECTOR_CO_SID);

    case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR:
      return (sub_id == TUYA_GAS_DETECTOR_GAS_SID);

    case Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR:
      return (sub_id == TUYA_CO_GAS_DETECTOR_GAS_SID) ||
             (sub_id == TUYA_CO_GAS_DETECTOR_CO_SID);

    // smoke channel: sub_id -1 (older descs) or TUYA_SMOKE_DETECTOR_SMOKE_SID;
    // not TUYA_SMOKE_DETECTOR_2 (288WZ) - it already reported "1 = active"
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_1:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_228WZH:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS2SA1:
    case Z2S_DEVICE_DESC_MOES_SMOKE_DETECTOR_ZSSHMSSD01:
      return (sub_id == -1) || (sub_id == TUYA_SMOKE_DETECTOR_SMOKE_SID);

    default:
      return false;
  }
}

/*****************************************************************************/

void initZ2SDeviceIASzone(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel, 
  Supla::Element *element) {
  
  Supla::Sensor::Z2S_VirtualBinary *Supla_Z2S_VirtualBinary = nullptr;

  if (element) {

    Supla_Z2S_VirtualBinary = static_cast<
      Supla::Sensor::Z2S_VirtualBinary *>(element);
  }
  else {

    Supla_Z2S_VirtualBinary = new Supla::Sensor::Z2S_VirtualBinary(true);

    Supla_Z2S_VirtualBinary->getChannel()->setChannelNumber(
      _z2s_channel->Supla_channel);

    Supla_Z2S_VirtualBinary->setZ2SChannel(channel_index, _z2s_channel);
  }

   
  Supla_Z2S_VirtualBinary->setInitialCaption(
    _z2s_channel->Supla_channel_name);
  Supla_Z2S_VirtualBinary->setDefaultFunction(
    _z2s_channel->Supla_channel_func);

  // Function set in Supla Cloud that this supla-device version does not list
  // for binary channels (smoke / CO / gas sensor, protocol 29): the library
  // rejects it when the config is loaded ("invalid function") and the
  // channel registers with the function from the record until the server
  // sends the config. Those two functions map the value the other way round,
  // so the first value after every restart read as "alarm" in the Cloud
  // (notifications). Start a restored channel with the stored function.
  if (element == nullptr) {

    auto cfg = Supla::Storage::ConfigInstance();
    int32_t cfg_func =
      cfg ? cfg->getChannelFunction(_z2s_channel->Supla_channel) : -1;

    if ((cfg_func > 0) &&
        ((uint32_t)cfg_func != _z2s_channel->Supla_channel_func) &&
        Supla::Sensor::Z2S_VirtualBinary::isActiveHighFunction(cfg_func) &&
        !Supla_Z2S_VirtualBinary->getChannel()->isFunctionValid(cfg_func)) {

      log_i("Binary[%u] starting with Cloud function %ld (record %lu)",
            _z2s_channel->Supla_channel, (long)cfg_func,
            (unsigned long)_z2s_channel->Supla_channel_func);

      Supla_Z2S_VirtualBinary->setDefaultFunction(cfg_func);
    }
  }

  // Tuya gas / CO / smoke alarms: value 1 = detected for every function (as
  // before 1.7.110), so channels set to Gas / CO / Smoke / Binary sensor in
  // Supla Cloud and the default "alarm armament" ones keep their meaning
  Supla_Z2S_VirtualBinary->setFixedActiveHigh(
    Z2S_isTuyaGasAlarmChannel(_z2s_channel->model_id, _z2s_channel->sub_id));

  if (_z2s_channel->user_data_flags & USER_DATA_FLAG_SET_SORWNS_ON_START) {
    
    Supla_Z2S_VirtualBinary->getChannel()->\
      setStateOfflineRemoteWakeupNotSupported();
    Supla_Z2S_VirtualBinary->setRWNSFlag(true);
  }

  Supla::Notification::RegisterNotification(
    _z2s_channel->Supla_channel, false, true);
}

/*****************************************************************************/

void addZ2SDeviceIASzone(
  zbg_device_params_t *device, uint8_t free_slot, int8_t sub_id, 
  const char *name, uint32_t func) {

  auto Supla_Z2S_VirtualBinary =
    Z2S_newElement<Supla::Sensor::Z2S_VirtualBinary>(true);

  if (name == nullptr)
    name = (char*)default_vb_name;

  Supla_Z2S_VirtualBinary->setInitialCaption(name);
  
  if (func == 0)
    func = SUPLA_CHANNELFNC_BINARY_SENSOR;

  Supla_Z2S_VirtualBinary->setDefaultFunction(func);  

  Z2S_setChannelData(
    Supla_Z2S_VirtualBinary->getZ2SCorePtr(), device, free_slot,
    Supla_Z2S_VirtualBinary->getChannelNumber(), 
    SUPLA_CHANNELTYPE_BINARYSENSOR, sub_id, name, func);

  initZ2SDeviceIASzone(
    free_slot, Supla_Z2S_VirtualBinary->getZ2SChannel(), 
    Supla_Z2S_VirtualBinary->getZ2SElementPtr());

  Supla_Z2S_VirtualBinary->getChannel()->setSubDeviceId(
    device->zb_device_id + 1);
  Supla_Z2S_VirtualBinary->getChannel()->setFlag(
    SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);

  Supla_Z2S_VirtualBinary->onLoadConfig(&SuplaDevice);
  Supla_Z2S_VirtualBinary->onInit();

  if (!Supla::Storage::IsStateStorageValid()) 
    Supla::Storage::WriteStateStorage();
          
  Supla::Storage::ConfigInstance()->commit();
}

/*****************************************************************************/

void msgZ2SDeviceIASzone(
  Supla::Element* element, bool state, bool check_flags) {


  auto Supla_Z2S_VirtualBinary = static_cast<
    Supla::Sensor::Z2S_VirtualBinary *>(element);
        
  if (check_flags && (Supla_Z2S_VirtualBinary->getChannelUserDataFlags() & 
      USER_DATA_FLAG_MSG_DISABLED)) {

    log_i("Warning: USER_DATA_FLAG_MSG_DISABLED set, no message is sent");
    return;
  }

  Supla_Z2S_VirtualBinary->setZbDeviceLastSeenMs(millis());

  // state = active (alarm / open / motion / occupancy). The channel value
  // polarity depends on the Supla function - see setActive().
  bool state_changed = (state != Supla_Z2S_VirtualBinary->isActive());

  Supla_Z2S_VirtualBinary->setActive(state);
              
  if (state_changed && sendIASNotifications && 
      (!(Supla_Z2S_VirtualBinary->getChannelUserDataFlags() & 
      USER_DATA_FLAG_DISABLE_NOTIFICATIONS))) {

    Supla::Notification::SendF(
      Supla_Z2S_VirtualBinary->getChannelNumber(), 
      Supla_Z2S_VirtualBinary->getZ2SChannelName(),
      "State changed - now is %s", state ? "ON" : "OFF");
  }
}

/*****************************************************************************/