#include "z2s_device_rgbcct.h"
#include <Z2S_new_element.h>

/*****************************************************************************/

// Light profiles live in z2s_devices_database.h (Z2S_LIGHT_PROFILES), like
// the electricity meter profiles: a device entity can select its own with
// .z2s_device_profile_id = Z2S_LIGHT_PROFILE(...), otherwise the default
// of its device desc (Z2S_LIGHT_DESC_DEFAULTS) is used.

uint8_t Z2S_getLightProfileId(
  uint32_t model_id, uint8_t zb_device_id, bool *from_entity) {

  if (from_entity)
    *from_entity = false;

  // 1. device entity (manufacturer + model) override
  Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByDeviceIndex(zb_device_id);

  if (z2s_device) {

    uint32_t list_idx = z2s_device->getDevicesListIdx();

    if (list_idx < Z2S_DEVICES_LIST_COUNT) {

      uint8_t profile_id = Z2S_DEVICES_LIST[list_idx].z2s_device_profile_id;

      if ((profile_id >= Z2S_LIGHT_PROFILE_ID_BASE) &&
          ((profile_id - Z2S_LIGHT_PROFILE_ID_BASE) < Z2S_LIGHT_PROFILE_COUNT)) {
        if (from_entity)
          *from_entity = true;
        return profile_id - Z2S_LIGHT_PROFILE_ID_BASE;
      }
    }
  }

  // 2. default of the device desc
  for (size_t i = 0; i < Z2S_LIGHT_DESC_DEFAULTS_COUNT; i++)
    if (Z2S_LIGHT_DESC_DEFAULTS[i].desc_id == model_id)
      return Z2S_LIGHT_DESC_DEFAULTS[i].profile_id;

  return 0xFF; // unknown
}

/*****************************************************************************/

z2s_light_profile_t Z2S_getLightProfile(
  uint32_t model_id, int8_t sub_id, uint8_t zb_device_id) {

  z2s_light_profile_t profile;

  bool from_entity = false;
  uint8_t profile_id = Z2S_getLightProfileId(
    model_id, zb_device_id, &from_entity);

  if (profile_id < Z2S_LIGHT_PROFILE_COUNT) {

    const z2s_light_profile_desc_t &p = Z2S_LIGHT_PROFILES[profile_id];

    // a profile chosen for this exact device wins over what it reports
    profile.fixed       = from_entity;

    profile.level_mode  = p.level_mode;
    profile.cct_mode    = p.cct_mode;
    profile.color_mode  = p.color_mode;
    profile.warm_mireds = p.warm_mireds;
    profile.cool_mireds = p.cool_mireds;
  }
  else {

    // unknown model - plain ZCL light with everything
    log_w("no light profile for model 0x%04lX - using ZCL defaults", 
          (unsigned long)model_id);
    profile.level_mode  = Z2S_LIGHT_LEVEL_ZCL;
    profile.cct_mode    = Z2S_LIGHT_CCT_ZCL;
    profile.color_mode  = Z2S_COLOR_HS_RGB;
  }

  if (profile.level_mode == Z2S_LIGHT_LEVEL_TUYA_GANG)
    profile.gang = (sub_id == TUYA_DOUBLE_DIMMER_SWITCH_2_SID) ? 2 : 1;

  return profile;
}

/*****************************************************************************/

void Z2S_getLightParts(
  uint32_t model_id, uint8_t zb_device_id, bool &dimmer, bool &cct, 
  bool &rgb) {

  uint8_t profile_id = Z2S_getLightProfileId(model_id, zb_device_id);

  if (profile_id >= Z2S_LIGHT_PROFILE_COUNT) {
    dimmer = cct = rgb = true;
    return;
  }

  const z2s_light_profile_desc_t &p = Z2S_LIGHT_PROFILES[profile_id];

  dimmer = (p.flags & Z2S_LIGHT_FLAG_WHITE);
  cct = dimmer && (p.cct_mode != Z2S_LIGHT_CCT_NONE);
  rgb = (p.color_mode != Z2S_COLOR_NONE);
}

/*****************************************************************************/

uint32_t Z2S_getLightDefaultFunction(uint32_t model_id, uint8_t zb_device_id) {

  bool dimmer, cct, rgb;

  Z2S_getLightParts(model_id, zb_device_id, dimmer, cct, rgb);

  if (dimmer && cct && rgb)
    return SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB;
  if (dimmer && rgb)
    return SUPLA_CHANNELFNC_DIMMERANDRGBLIGHTING;
  if (rgb)
    return SUPLA_CHANNELFNC_RGBLIGHTING;
  if (cct)
    return SUPLA_CHANNELFNC_DIMMER_CCT;
  return SUPLA_CHANNELFNC_DIMMER;
}

/*****************************************************************************/

Supla::Control::Z2S_RGBCCTInterface *Z2S_createLightElement(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Z2S_LightLayout layout, Supla::Element *element) {

  Supla::Control::Z2S_RGBCCTInterface *Supla_Z2S_Light = nullptr;

  if (element) {

    Supla_Z2S_Light =
      static_cast<Supla::Control::Z2S_RGBCCTInterface *>(element);
  }
  else {

    uint32_t function = _z2s_channel->Supla_channel_func;

    if (function == 0)
      function = Z2S_getLightDefaultFunction(
        _z2s_channel->model_id, _z2s_channel->Zb_device_id);

    Supla_Z2S_Light =
      new Supla::Control::Z2S_RGBCCTInterface(function, layout);

    Supla_Z2S_Light->setZ2SChannel(channel_index, _z2s_channel);

    Supla_Z2S_Light->getChannel()->setChannelNumber(
      _z2s_channel->Supla_channel);

    Supla_Z2S_Light->setInitialCaption(_z2s_channel->Supla_channel_name);

    if (layout == Z2S_LightLayout::RGBCCT)
      Supla_Z2S_Light->setDefaultFunction(function);
  }

  z2s_light_profile_t profile = Z2S_getLightProfile(
    _z2s_channel->model_id, _z2s_channel->sub_id, _z2s_channel->Zb_device_id);

  Supla_Z2S_Light->setLightProfile(profile);

  // colour temperature range / HS-XY reported by the device earlier
  Supla_Z2S_Light->loadDetectedCapabilities();

  // stored in the channel record - write only when it really changes
  if (Supla_Z2S_Light->getRGBColorMode() !=
        Supla_Z2S_Light->getLightProfile().color_mode)
    Supla_Z2S_Light->setRGBColorMode(
      Supla_Z2S_Light->getLightProfile().color_mode);

  bool dimmer, cct, rgb;

  Z2S_getLightParts(
    _z2s_channel->model_id, _z2s_channel->Zb_device_id, dimmer, cct, rgb);
  Supla_Z2S_Light->setSupportedParts(dimmer, cct, rgb);

  return Supla_Z2S_Light;
}

/*****************************************************************************/

void initZ2SDeviceRGBCCT(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel,
  Supla::Element *element) {

  Z2S_createLightElement(
    channel_index, _z2s_channel, Z2S_LightLayout::RGBCCT, element);
} //initZ2SDeviceRGBCCT

/*****************************************************************************/

void addZ2SDeviceRGBCCT(
  zbg_device_params_t *device, uint8_t free_slot, const char *name,
  uint32_t func, int8_t sub_id) {

  if (func == 0)
    func = Z2S_getLightDefaultFunction(device->model_id, device->zb_device_id);

  if (name == nullptr)
    name = "LIGHT";

  auto Supla_Z2S_RGBCCTInterface =
    Z2S_newElement<Supla::Control::Z2S_RGBCCTInterface>(
    func);

  if (Supla_Z2S_RGBCCTInterface) {

    Z2S_setChannelData(
      Supla_Z2S_RGBCCTInterface->getZ2SCorePtr(), device, free_slot,
      Supla_Z2S_RGBCCTInterface->getChannelNumber(),
      SUPLA_CHANNELTYPE_DIMMERANDRGBLED, sub_id, name, func);

    Supla_Z2S_RGBCCTInterface->setInitialCaption(name);
    Supla_Z2S_RGBCCTInterface->setDefaultFunction(func);

    initZ2SDeviceRGBCCT(
      free_slot, Supla_Z2S_RGBCCTInterface->getZ2SChannel(),
      Supla_Z2S_RGBCCTInterface->getZ2SElementPtr());

    Supla_Z2S_RGBCCTInterface->getChannel()->setSubDeviceId(
      device->zb_device_id + 1);
    Supla_Z2S_RGBCCTInterface->getChannel()->setFlag(
      SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);

    Supla_Z2S_RGBCCTInterface->onLoadConfig(&SuplaDevice);
    Supla_Z2S_RGBCCTInterface->onInit();

    if (!Supla::Storage::IsStateStorageValid())
      Supla::Storage::WriteStateStorage();

    Supla::Storage::ConfigInstance()->commit();
  }
}

/*****************************************************************************/

void msgZ2SDeviceRGBCCT(
  Supla::Element* element, RGBCCTMessage rgbcct_msg, uint32_t value) {

  if (element == nullptr)
    return;

  auto Supla_Z2S_RGBCCTInterface = static_cast<
    Supla::Control::Z2S_RGBCCTInterface *>(element);

  Supla_Z2S_RGBCCTInterface->setZbDeviceLastSeenMs(millis());
  Supla_Z2S_RGBCCTInterface->handleDeviceMessage(rgbcct_msg, value);
}

/*****************************************************************************/

uint8_t msgZ2SDeviceLight(
  uint16_t short_addr, int16_t endpoint, RGBCCTMessage rgbcct_msg,
  uint32_t value, int8_t sub_id) {

  return Supla::Control::Z2S_RGBCCTInterface::dispatchDeviceMessage(
    short_addr, endpoint, rgbcct_msg, value, sub_id);
}
