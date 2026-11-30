#include "z2s_device_rgb.h"

/*****************************************************************************/

void initZ2SDeviceRGB(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element) {

  Z2S_createLightElement(
    channel_index, _z2s_channel, Z2S_LightLayout::LEGACY_RGB, element);
}

/*****************************************************************************/

void addZ2SDeviceRGB(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot,
  const char *name, uint32_t func) {

  (void)(gateway);

  addZ2SDeviceRGBCCT(
    device, free_slot, name,
    (func != 0) ? func : SUPLA_CHANNELFNC_RGBLIGHTING);
}
