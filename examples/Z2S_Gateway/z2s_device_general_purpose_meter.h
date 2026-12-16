#ifndef Z2S_DEVICE_GENERAL_PURPOSE_METER_H_
#define Z2S_DEVICE_GENERAL_PURPOSE_METER_H_

#include "z2s_devices_table.h"

#include <Z2S_sensor/Z2S_general_purpose_meter.h>

/*****************************************************************************/

void initZ2SDeviceGeneralPurposeMeter(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element = nullptr);

/*****************************************************************************/

// unit/precision are Cloud defaults, applied on the channel's first config
void addZ2SDeviceGeneralPurposeMeter(
  zbg_device_params_t *device, uint8_t free_slot, int8_t sub_id = -1,
  const char *name = nullptr, uint32_t func = 0, const char *unit = nullptr,
  uint8_t precision = 0);

/*****************************************************************************/

// value = absolute total reported by the device
void msgZ2SDeviceGeneralPurposeMeter(Supla::Element* element, double value);

/*****************************************************************************/

#endif
