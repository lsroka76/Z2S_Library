#ifndef Z2S_DEVICE_RGBCCT_H_
#define Z2S_DEVICE_RGBCCT_H_

#include "z2s_devices_table.h"

#include <Z2S_control/Z2S_rgbcct_interface.h>

/*****************************************************************************/

// Light profile id of a device: its entity's Z2S_LIGHT_PROFILE(...) from
// Z2S_DEVICES_LIST, else the default of its desc; 0xFF = unknown model
uint8_t Z2S_getLightProfileId(
  uint32_t model_id, uint8_t zb_device_id, bool *from_entity = nullptr);

// Runtime light profile; sub_id selects the gang of the Tuya 2-gang dimmer
z2s_light_profile_t Z2S_getLightProfile(
  uint32_t model_id, int8_t sub_id, uint8_t zb_device_id);

// Which parts the device has (white/dimmer, colour temperature, colour)
void Z2S_getLightParts(
  uint32_t model_id, uint8_t zb_device_id, bool &dimmer, bool &cct, 
  bool &rgb);

// Supla function for a new pairing, from the parts above
uint32_t Z2S_getLightDefaultFunction(uint32_t model_id, uint8_t zb_device_id);

// Creates the unified light element of any layout for a stored channel
Supla::Control::Z2S_RGBCCTInterface *Z2S_createLightElement(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Z2S_LightLayout layout, Supla::Element *element);

/*****************************************************************************/

void initZ2SDeviceRGBCCT(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element = nullptr);

/*****************************************************************************/

// New pairings of every light model; func 0 = from the model's parts
void addZ2SDeviceRGBCCT(
  zbg_device_params_t *device, uint8_t free_slot, const char *name = nullptr,
  uint32_t func = 0, int8_t sub_id = -1);

/*****************************************************************************/

void msgZ2SDeviceRGBCCT(
  Supla::Element* element, RGBCCTMessage rgbcct_msg, uint32_t value);

// Device report to every light channel of the device (all layouts);
// returns the number of channels that got it
uint8_t msgZ2SDeviceLight(
  uint16_t short_addr, int16_t endpoint, RGBCCTMessage rgbcct_msg,
  uint32_t value, int8_t sub_id = -1);

/*****************************************************************************/

#endif
