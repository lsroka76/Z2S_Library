#include "z2s_device_dimmer.h"

/*****************************************************************************/

void initZ2SDeviceDimmer(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element) {

  Z2S_LightLayout layout;

  if (_z2s_channel->model_id == Z2S_DEVICE_DESC_TUYA_DIMMER_DOUBLE_SWITCH)
    layout = Z2S_LightLayout::LEGACY_TUYA_GANG;
  else
    switch (_z2s_channel->sub_id) {


      case DIMMER_FUNC_BRIGHTNESS_SID:

        layout = Z2S_LightLayout::LEGACY_DIMMER;
      break;


      case DIMMER_FUNC_COLOR_TEMPERATURE_SID:

        layout = Z2S_LightLayout::LEGACY_CCT;
      break;


      case DIMMER_FUNC_BRIGHTNESS_COLOR_TEMPERATURE_SID:

        layout = Z2S_LightLayout::LEGACY_DIMMER_CCT;
      break;


      default:

        log_e(
          "initZ2SDeviceDimmer error - dimmer id 0x%x, model id 0x%x",
          _z2s_channel->sub_id, _z2s_channel->model_id);
      return;
    }

  Z2S_createLightElement(channel_index, _z2s_channel, layout, element);
}

/*****************************************************************************/

static uint32_t Z2S_dimmerFunctionFromSubId(
  zbg_device_params_t *device, int8_t sub_id, uint32_t func) {

  if (device->model_id == Z2S_DEVICE_DESC_TUYA_DIMMER_DOUBLE_SWITCH)
    return SUPLA_CHANNELFNC_DIMMER;

  switch (sub_id) {

    case DIMMER_FUNC_COLOR_TEMPERATURE_SID:
    case DIMMER_FUNC_BRIGHTNESS_COLOR_TEMPERATURE_SID:
      return SUPLA_CHANNELFNC_DIMMER_CCT;

    case DIMMER_FUNC_BRIGHTNESS_SID:
      return SUPLA_CHANNELFNC_DIMMER;
  }

  return (func != 0) ? func : 
    Z2S_getLightDefaultFunction(device->model_id, device->zb_device_id);
}

/*****************************************************************************/

void addZ2SDeviceDimmer(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot,
  int8_t sub_id, const char *name, uint32_t func) {

  (void)(gateway);

  addZ2SDeviceRGBCCT(
    device, free_slot, name,
    Z2S_dimmerFunctionFromSubId(device, sub_id, func), sub_id);
}

/*****************************************************************************/

void addZ2SDeviceDimmer(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot,
  const char *name, uint32_t func) {

  addZ2SDeviceDimmer(gateway, device, free_slot, -1, name, func);
}

/*****************************************************************************/

void addZ2SDeviceDimmer(
  zbg_device_params_t *device, uint8_t free_slot, int8_t sub_id,
  const char *name, uint32_t function) {

  addZ2SDeviceDimmer(nullptr, device, free_slot, sub_id, name, function);
}
