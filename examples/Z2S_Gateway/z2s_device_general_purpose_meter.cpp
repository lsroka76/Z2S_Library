#include "z2s_device_general_purpose_meter.h"
#include <Z2S_new_element.h>

/*****************************************************************************/

static const char* default_gp_meter_name = "GP METER";

/*****************************************************************************/

void initZ2SDeviceGeneralPurposeMeter(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element) {

  Supla::Sensor::Z2S_GeneralPurposeMeter *Supla_Z2S_GeneralPurposeMeter =
    nullptr;

  if (element) {

    Supla_Z2S_GeneralPurposeMeter = static_cast<
      Supla::Sensor::Z2S_GeneralPurposeMeter *>(element);
  }
  else {

    Supla_Z2S_GeneralPurposeMeter =
      new Supla::Sensor::Z2S_GeneralPurposeMeter();

    Supla_Z2S_GeneralPurposeMeter->setZ2SChannel(
      channel_index, _z2s_channel);

    Supla_Z2S_GeneralPurposeMeter->getChannel()->setChannelNumber(
      _z2s_channel->Supla_channel);

    Supla_Z2S_GeneralPurposeMeter->setInitialCaption(
      _z2s_channel->Supla_channel_name);

    Supla_Z2S_GeneralPurposeMeter->setDefaultFunction(
      _z2s_channel->Supla_channel_func);
  }

  // unit, precision and counter type are loaded by the SDK from the
  // channel's own config keys (onLoadConfig), written when it was added

  if (_z2s_channel->user_data_flags & USER_DATA_FLAG_SET_SORWNS_ON_START) {

    Supla_Z2S_GeneralPurposeMeter->getChannel()->
      setStateOfflineRemoteWakeupNotSupported();

    Supla_Z2S_GeneralPurposeMeter->setRWNSFlag(true);
  }
}

/*****************************************************************************/

void addZ2SDeviceGeneralPurposeMeter(
  zbg_device_params_t *device, uint8_t free_slot, int8_t sub_id,
  const char *name, uint32_t func, const char *unit, uint8_t precision) {

  auto Supla_Z2S_GeneralPurposeMeter =
    Z2S_newElement<Supla::Sensor::Z2S_GeneralPurposeMeter>();

  if (name == nullptr)
    name = default_gp_meter_name;

  if (func == 0)
    func = SUPLA_CHANNELFNC_GENERAL_PURPOSE_METER;

  Z2S_setChannelData(
    Supla_Z2S_GeneralPurposeMeter->getZ2SCorePtr(), device, free_slot,
    Supla_Z2S_GeneralPurposeMeter->getChannelNumber(),
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER, sub_id, name, func);

  Supla_Z2S_GeneralPurposeMeter->setInitialCaption(name);

  Supla_Z2S_GeneralPurposeMeter->setDefaultFunction(func);

  if (unit)
    Supla_Z2S_GeneralPurposeMeter->setDefaultUnitAfterValue(unit);

  if (precision)
    Supla_Z2S_GeneralPurposeMeter->setDefaultValuePrecision(precision);

  initZ2SDeviceGeneralPurposeMeter(
    free_slot, Supla_Z2S_GeneralPurposeMeter->getZ2SChannel(),
    Supla_Z2S_GeneralPurposeMeter->getZ2SElementPtr());

  Supla_Z2S_GeneralPurposeMeter->getChannel()->setSubDeviceId(
    device->zb_device_id + 1);
  Supla_Z2S_GeneralPurposeMeter->getChannel()->setFlag(
    SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);

  Supla_Z2S_GeneralPurposeMeter->onLoadConfig(&SuplaDevice);

  // a device total only grows; saved under the final channel number,
  // so it must come after onLoadConfig(). Cloud config may change it later.
  Supla_Z2S_GeneralPurposeMeter->setCounterType(
    SUPLA_GENERAL_PURPOSE_METER_COUNTER_TYPE_ALWAYS_INCREMENT, true);

  Supla_Z2S_GeneralPurposeMeter->onInit();

  if (!Supla::Storage::IsStateStorageValid())
      Supla::Storage::WriteStateStorage();

  Supla::Storage::ConfigInstance()->commit();
}

/*****************************************************************************/

void msgZ2SDeviceGeneralPurposeMeter(Supla::Element* element, double value) {

  if (!element) {

    log_e("missing Supla::Element object!");
    return;
  }

  if (isnan(value))
    return;

  auto Supla_Z2S_GeneralPurposeMeter = static_cast<
    Supla::Sensor::Z2S_GeneralPurposeMeter *>(element);

  Supla_Z2S_GeneralPurposeMeter->setZbDeviceLastSeenMs(millis());
  Supla_Z2S_GeneralPurposeMeter->setCounter(value);
}

/*****************************************************************************/
