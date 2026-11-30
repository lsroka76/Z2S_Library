#ifndef Z2S_DEVICE_RGB_H_
#define Z2S_DEVICE_RGB_H_

#include "z2s_devices_table.h"
#include "z2s_device_rgbcct.h"

/*****************************************************************************/

// Channels of type SUPLA_CHANNELTYPE_RGBLEDCONTROLLER created by older
// versions - served by the unified light class in the LEGACY_RGB layout.

void initZ2SDeviceRGB(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element = nullptr);

/*****************************************************************************/

// New pairings: one SUPLA_CHANNELTYPE_DIMMERANDRGBLED channel (RGBLIGHTING)

void addZ2SDeviceRGB(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot,
  const char *name = nullptr, uint32_t func = 0);

/*****************************************************************************/

#endif
