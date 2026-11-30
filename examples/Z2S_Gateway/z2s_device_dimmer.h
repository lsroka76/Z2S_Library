#ifndef Z2S_DEVICE_DIMMER_H_
#define Z2S_DEVICE_DIMMER_H_

#include "z2s_devices_table.h"
#include "z2s_device_rgbcct.h"

/*****************************************************************************/

// Channels of type SUPLA_CHANNELTYPE_DIMMER created by older versions
// (brightness, colour temperature, brightness + CCT, Tuya 2-gang dimmer).
// They are served by the unified light class (Z2S_RGBCCTInterface) in a
// legacy layout - same channel type, same saved state.

void initZ2SDeviceDimmer(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element = nullptr);

/*****************************************************************************/

// New pairings: create one SUPLA_CHANNELTYPE_DIMMERANDRGBLED channel
// (sub_id kept, function DIMMER or DIMMER_CCT from sub_id / model)

void addZ2SDeviceDimmer(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot,
  int8_t sub_id, const char *name = nullptr, uint32_t func = 0);

void addZ2SDeviceDimmer(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot,
  const char *name = nullptr, uint32_t func = 0);

void addZ2SDeviceDimmer(
  zbg_device_params_t *device, uint8_t free_slot,
  int8_t sub_id = NO_CUSTOM_CMD_SID,const char *name = nullptr,
  uint32_t function = SUPLA_CHANNELFNC_DIMMER);

/*****************************************************************************/

#endif
