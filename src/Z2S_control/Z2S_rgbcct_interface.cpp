/*
 Copyright (C) AC SOFTWARE SP. Z O.O.

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.
 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.
 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
*/

#include "ColorFormat.h"
#include "Z2S_rgbcct_interface.h"
#include "Z2S_remote_action.h"
#include "rgbhsv.h"

#include <cmath>

#include <supla/log_wrapper.h>
#include <supla/storage/storage.h>

// RGB units: a device colour report closer than this to the current colour
// is our own colour coming back through hue/saturation/XY rounding (measured
// worst case after rounding: ZCL HS 3, Tuya DP 61 2, XY 1)
#define Z2S_DEVICE_COLOR_TOLERANCE  6

// music programme (DP 52) after "on + music mode" (Z2M sends them as separate
// requests one after another)
#define Z2S_MUSIC_DATA_DELAY_MS     600

// Tuya LED controllers: status query this long after boot (network up)
#define Z2S_TUYA_STATUS_QUERY_DELAY_MS  20000

/*****************************************************************************/

static const uint8_t SCENE_ICE_LAND_BLUE[]    = {0x01, 0x15, 0x0a, 0x52, 0x52, 0xe0, 0x00, 0x00, 0x64, 0x00, 0xc1, 0x61, 0x00, 0xb4, 0x30, 0x00, 0xb5, 0x52, 0x00, 0xc4, 0x63};
static const uint8_t SCENE_GLACIER_EXPRESS[]  = {0x01, 0x16, 0x0a, 0x64, 0x64, 0x60, 0x00, 0x00, 0x64, 0x00, 0x92, 0x5f, 0x00, 0xc6, 0x60};
static const uint8_t SCENE_SEA_OF_CLOUDS[]    = {0x01, 0x17, 0x03, 0x5e, 0x5e, 0x60, 0x00, 0x00, 0x64, 0x00, 0x38, 0x2f, 0x00, 0x1e, 0x5c, 0x00, 0xd5, 0x45, 0x01, 0x1a, 0x64};
static const uint8_t SCENE_FIREWORKS_AT_SEA[] = {0x01, 0x18, 0x02, 0x64, 0x64, 0xe0, 0x00, 0x00, 0x64, 0x00, 0xb2, 0x39, 0x01, 0x0a, 0x64, 0x01, 0x2d, 0x64, 0x01, 0x3f, 0x64};
static const uint8_t SCENE_FIREFLY_NIGHT[]    = {0x01, 0x1a, 0x03, 0x4b, 0x4b, 0xe0, 0x00, 0x00, 0x64, 0x00, 0xe0, 0x39, 0x01, 0x09, 0x53};
static const uint8_t SCENE_GRASS_LAND[]       = {0x01, 0x1c, 0x0a, 0x5a, 0x5a, 0xe0, 0x00, 0x00, 0x52, 0x00, 0x9d, 0x64, 0x00, 0x8e, 0x64};
static const uint8_t SCENE_NORTHERN_LIGHTS[]  = {0x01, 0x1d, 0x03, 0x52, 0x52, 0xe0, 0x00, 0x00, 0x64, 0x00, 0xae, 0x64, 0x00, 0xa6, 0x64, 0x00, 0xc1, 0x64, 0x00, 0xcc, 0x64};
static const uint8_t SCENE_LATE_AUTUMN[]      = {0x01, 0x1e, 0x0a, 0x52, 0x52, 0xe0, 0x00, 0x00, 0x64, 0x00, 0x19, 0x64, 0x00, 0x22, 0x5e, 0x00, 0x2c, 0x5b, 0x00, 0x14, 0x64, 0x00, 0x0c, 0x64};
static const uint8_t SCENE_GAME[]             = {0x01, 0x1f, 0x02, 0x5f, 0x5f, 0x60, 0x00, 0x00, 0x64, 0x01, 0x10, 0x64, 0x00, 0xd2, 0x64, 0x00, 0xad, 0x64, 0x00, 0x8b, 0x64};
static const uint8_t SCENE_HOLIDAY[]          = {0x01, 0x20, 0x0a, 0x55, 0x55, 0x60, 0x00, 0x00, 0x64, 0x00, 0xc2, 0x58, 0x01, 0x3e, 0x33, 0x00, 0xff, 0x46, 0x01, 0x1d, 0x64};
static const uint8_t SCENE_PARTY[]            = {0x01, 0x22, 0x04, 0x64, 0x64, 0x60, 0x00, 0x00, 0x64, 0x00, 0xd7, 0x5c, 0x00, 0xbc, 0x53, 0x00, 0x37, 0x1e, 0x00, 0x2c, 0x3f, 0x01, 0x61, 0x3f};
static const uint8_t SCENE_TREND[]            = {0x01, 0x23, 0x02, 0x64, 0x64, 0x60, 0x00, 0x00, 0x64, 0x01, 0x08, 0x4b, 0x00, 0xb1, 0x2f, 0x00, 0xcd, 0x57};
static const uint8_t SCENE_MEDITATION[]       = {0x01, 0x25, 0x03, 0x43, 0x43, 0x60, 0x00, 0x00, 0x64, 0x00, 0xb7, 0x35, 0x00, 0x9b, 0x54, 0x00, 0xcd, 0x61};
static const uint8_t SCENE_DATING[]           = {0x01, 0x26, 0x01, 0x59, 0x59, 0xe0, 0x00, 0x00, 0x64, 0x01, 0x19, 0x47, 0x01, 0x49, 0x3d, 0x00, 0xcd, 0x61, 0x00, 0x26, 0x64};
static const uint8_t SCENE_VALENTINES_DAY[]   = {0x01, 0x2a, 0x01, 0x64, 0x64, 0x60, 0x00, 0x00, 0x64, 0x01, 0x15, 0x64, 0x01, 0x05, 0x64, 0x01, 0x45, 0x64, 0x01, 0x2f, 0x64};
static const uint8_t SCENE_NEON_WORLD[]       = {0x01, 0x37, 0x0a, 0x5a, 0x5a, 0x60, 0x00, 0x00, 0x64, 0x00, 0x33, 0x58, 0x00, 0x18, 0x64, 0x01, 0x00, 0x45, 0x00, 0xe3, 0x5e, 0x00, 0xac, 0x30};

struct GlSpiSceneEntry {
  const uint8_t *data;
  uint8_t len;
};

static constexpr GlSpiSceneEntry GL_SPI_SCENES[16] = {
  {SCENE_ICE_LAND_BLUE,    sizeof(SCENE_ICE_LAND_BLUE)},    // 0  (ID: 0x15)
  {SCENE_GLACIER_EXPRESS,  sizeof(SCENE_GLACIER_EXPRESS)},  // 1  (ID: 0x16)
  {SCENE_SEA_OF_CLOUDS,    sizeof(SCENE_SEA_OF_CLOUDS)},    // 2  (ID: 0x17)
  {SCENE_FIREWORKS_AT_SEA, sizeof(SCENE_FIREWORKS_AT_SEA)}, // 3  (ID: 0x18)
  {SCENE_FIREFLY_NIGHT,    sizeof(SCENE_FIREFLY_NIGHT)},    // 4  (ID: 0x1A)
  {SCENE_GRASS_LAND,       sizeof(SCENE_GRASS_LAND)},       // 5  (ID: 0x1C)
  {SCENE_NORTHERN_LIGHTS,  sizeof(SCENE_NORTHERN_LIGHTS)},  // 6  (ID: 0x1D)
  {SCENE_LATE_AUTUMN,      sizeof(SCENE_LATE_AUTUMN)},      // 7  (ID: 0x1E)
  {SCENE_GAME,             sizeof(SCENE_GAME)},             // 8  (ID: 0x1F)
  {SCENE_HOLIDAY,          sizeof(SCENE_HOLIDAY)},          // 9  (ID: 0x20)
  {SCENE_PARTY,            sizeof(SCENE_PARTY)},            // 10 (ID: 0x22)
  {SCENE_TREND,            sizeof(SCENE_TREND)},            // 11 (ID: 0x23)
  {SCENE_MEDITATION,       sizeof(SCENE_MEDITATION)},       // 12 (ID: 0x25)
  {SCENE_DATING,           sizeof(SCENE_DATING)},           // 13 (ID: 0x26)
  {SCENE_VALENTINES_DAY,   sizeof(SCENE_VALENTINES_DAY)},   // 14 (ID: 0x2A)
  {SCENE_NEON_WORLD,       sizeof(SCENE_NEON_WORLD)}        // 15 (ID: 0x37)
};

static constexpr uint8_t GL_SPI_MUSIC_BASE[31] = {
  0x01, 0x01, 0x00, 0x03, 0x64, 0x32, 0x01, 0x00,
  0x00, 0x64, 0x00, 0x00, 0x64, 0x00, 0x78, 0x64,
  0x00, 0xF0, 0x64, 0x00, 0x3C, 0x64, 0x00, 0xB4,
  0x64, 0x01, 0x2C, 0x64, 0x00, 0x00, 0x00
};

struct GlSpiMusicParams {
  uint8_t byte2;
  uint8_t byte3;
  uint8_t color_val; // 0x64 (100) for most modes, 0x50 (80) for jazz
};

// Mode IDs: 0=rock, 1=jazz, 2=classic, 3=rolling, 4=energy, 5=spectrum
static constexpr GlSpiMusicParams GL_SPI_MUSIC_MODES[6] = {
  {0x00, 0x03, 0x64}, // 0: rock
  {0x00, 0x02, 0x50}, // 1: jazz
  {0x00, 0x12, 0x64}, // 2: classic
  {0x01, 0x12, 0x64}, // 3: rolling
  {0x02, 0x12, 0x64}, // 4: energy
  {0x03, 0x12, 0x64}  // 5: spectrum
};

/*****************************************************************************/

/*****************************************************************************/

Supla::Control::Z2S_RGBCCTInterface *
  Supla::Control::Z2S_RGBCCTInterface::_first_light = nullptr;

/*****************************************************************************/

Supla::Control::Z2S_RGBCCTInterface::Z2S_RGBCCTInterface(
  uint32_t default_function, Z2S_LightLayout layout)
  : Z2S_Core(this), _layout(layout) {

  switch (_layout) {


    case Z2S_LightLayout::LEGACY_DIMMER:
    case Z2S_LightLayout::LEGACY_CCT:
    case Z2S_LightLayout::LEGACY_TUYA_GANG:

      channel.setType(SUPLA_CHANNELTYPE_DIMMER);
      channel.setDefault(SUPLA_CHANNELFNC_DIMMER);
    break;


    case Z2S_LightLayout::LEGACY_DIMMER_CCT:

      channel.setType(SUPLA_CHANNELTYPE_DIMMER);
      channel.setDefault(SUPLA_CHANNELFNC_DIMMER_CCT);
    break;


    case Z2S_LightLayout::LEGACY_RGB:

      channel.setType(SUPLA_CHANNELTYPE_RGBLEDCONTROLLER);
      channel.setDefault(SUPLA_CHANNELFNC_RGBLIGHTING);
    break;


    default:

      channel.setType(SUPLA_CHANNELTYPE_DIMMERANDRGBLED);
      channel.setFlag(SUPLA_CHANNEL_FLAG_RGBW_COMMANDS_SUPPORTED);
      channel.setFlag(SUPLA_CHANNEL_FLAG_RUNTIME_CHANNEL_CONFIG_UPDATE);
      channel.setFuncList(
        SUPLA_RGBW_BIT_FUNC_DIMMER | SUPLA_RGBW_BIT_FUNC_RGB_LIGHTING |
        SUPLA_RGBW_BIT_FUNC_DIMMER_AND_RGB_LIGHTING |
        SUPLA_RGBW_BIT_FUNC_DIMMER_CCT |
        SUPLA_RGBW_BIT_FUNC_DIMMER_CCT_AND_RGB);
      channel.setDefault(default_function);
      usedConfigTypes.set(SUPLA_CONFIG_TYPE_DEFAULT);
    break;
  }

  _next_light = _first_light;
  _first_light = this;
}

/*****************************************************************************/

Supla::Control::Z2S_RGBCCTInterface::~Z2S_RGBCCTInterface() {

  Z2S_RGBCCTInterface **light_ptr = &_first_light;

  while (*light_ptr) {

    if (*light_ptr == this) {
      *light_ptr = _next_light;
      break;
    }
    light_ptr = &((*light_ptr)->_next_light);
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setLightProfile(
  const z2s_light_profile_t &profile) {

  _profile = profile;

  if (_profile.warm_mireds <= _profile.cool_mireds) {

    _profile.warm_mireds = 500;
    _profile.cool_mireds = 153;
  }

  _profile_cool_mireds = _profile.cool_mireds;
  _profile_warm_mireds = _profile.warm_mireds;

  // HS+XY capable devices are driven in XY
  switch (_profile.color_mode) {

    case Z2S_COLOR_HS_XY_RGB:         _profile.color_mode = Z2S_COLOR_XY_RGB;
    break;
    case Z2S_TUYA_COLOR_HS_XY_RGB:    _profile.color_mode = Z2S_TUYA_COLOR_XY_RGB;
    break;
    case Z2S_PHILIPS_COLOR_HS_XY_RGB: _profile.color_mode = Z2S_PHILIPS_COLOR_XY_RGB;
    break;
  }

  // old colour temperature channels exist only for devices that have it
  if (((_layout == Z2S_LightLayout::LEGACY_CCT) || 
       (_layout == Z2S_LightLayout::LEGACY_DIMMER_CCT)) &&
      (_profile.cct_mode == Z2S_LIGHT_CCT_NONE))
    _profile.cct_mode = Z2S_LIGHT_CCT_ZCL;

  if (_profile.level_mode != Z2S_LIGHT_LEVEL_ZCL)
    _fresh_start = isZclDevice();
}

/*****************************************************************************/

// Colour temperature range and HS/XY support reported by ZCL lights
// (ColorTempPhysicalMinMireds/MaxMireds, ColorCapabilities). Kept in the
// channel record of the light (light_ct_*_mireds, light_color_capabilities,
// light_detect_flags/marker - see z2s_device_params_t).

#define ZCL_COLOR_CAPABILITY_HS       (1 << 0)
#define ZCL_COLOR_CAPABILITY_XY       (1 << 3)

static bool Z2S_isGenericZclColorMode(uint8_t color_mode) {

  return (color_mode == Z2S_COLOR_HS_RGB) || 
         (color_mode == Z2S_COLOR_XY_RGB) ||
         (color_mode == Z2S_PHILIPS_COLOR_HS_RGB) || 
         (color_mode == Z2S_PHILIPS_COLOR_XY_RGB);
}

static bool Z2S_isValidMiredsRange(uint16_t cool_mireds, uint16_t warm_mireds) {

  return (cool_mireds >= 50) && (warm_mireds <= 1000) && 
         (cool_mireds + 20 <= warm_mireds);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::loadDetectedCapabilities() {

  // colour temperature range set by the user wins over profile/detection
  // (also for "fixed" profiles - it is an explicit user choice)
  if (isUserCTRange()) {

    uint16_t cool_mireds = getLightCTCoolMireds();
    uint16_t warm_mireds = getLightCTWarmMireds();

    if (Z2S_isValidMiredsRange(cool_mireds, warm_mireds)) {

      log_i("light %d: user colour temperature range %u..%u mireds",
            getChannelNumber(), warm_mireds, cool_mireds);

      _profile.cool_mireds = cool_mireds;
      _profile.warm_mireds = warm_mireds;
    }
    else
      clearRGBCCTFlags(Z2S_RGBCCT_FLAG_USER_CT_RANGE);
  }

  if (!isLightDetectDataValid())
    return;

  _device_ct_min_mireds = getLightCTCoolMireds();
  _device_ct_max_mireds = getLightCTWarmMireds();

  _device_color_capabilities_known = 
    (getLightDetectFlags() & Z2S_LIGHT_DETECT_FLAG_CAPS_KNOWN);
  _device_color_capabilities = getLightColorCapabilities();

  applyDetectedCapabilities();
}

/*****************************************************************************/

bool Supla::Control::Z2S_RGBCCTInterface::needsCapabilityDetection() {

  if (!isZclDevice() || _profile.fixed)
    return false;

  bool need_mireds = (_profile.cct_mode == Z2S_LIGHT_CCT_ZCL) &&
    !isUserCTRange() &&
    ((_device_ct_min_mireds == 0) || (_device_ct_max_mireds == 0));

  bool need_caps = Z2S_isGenericZclColorMode(_profile.color_mode) &&
    !_device_color_capabilities_known;

  return need_mireds || need_caps;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::applyDetectedCapabilities() {

  if (_profile.fixed)
    return;

  if ((_profile.cct_mode == Z2S_LIGHT_CCT_ZCL) && !isUserCTRange() &&
      Z2S_isValidMiredsRange(_device_ct_min_mireds, _device_ct_max_mireds) &&
      ((_profile.cool_mireds != _device_ct_min_mireds) ||
       (_profile.warm_mireds != _device_ct_max_mireds))) {

    log_i("light %d: colour temperature range from device %u..%u mireds "
          "(was %u..%u)", getChannelNumber(), _device_ct_max_mireds, 
          _device_ct_min_mireds, _profile.warm_mireds, _profile.cool_mireds);

    _profile.cool_mireds = _device_ct_min_mireds;
    _profile.warm_mireds = _device_ct_max_mireds;
  }

  if (_device_color_capabilities_known &&
      Z2S_isGenericZclColorMode(_profile.color_mode)) {

    bool has_hs = _device_color_capabilities & ZCL_COLOR_CAPABILITY_HS;
    bool has_xy = _device_color_capabilities & ZCL_COLOR_CAPABILITY_XY;
    bool philips = (_profile.color_mode >= Z2S_PHILIPS_COLOR_HS_RGB);
    bool profile_xy = (_profile.color_mode == Z2S_COLOR_XY_RGB) ||
                      (_profile.color_mode == Z2S_PHILIPS_COLOR_XY_RGB);

    uint8_t color_mode = _profile.color_mode;

    if (!profile_xy && !has_hs && has_xy)
      color_mode = philips ? Z2S_PHILIPS_COLOR_XY_RGB : Z2S_COLOR_XY_RGB;
    else if (profile_xy && !has_xy && has_hs)
      color_mode = philips ? Z2S_PHILIPS_COLOR_HS_RGB : Z2S_COLOR_HS_RGB;

    if (color_mode != _profile.color_mode) {

      log_i("light %d: colour mode from device 0x%02X (was 0x%02X)", 
            getChannelNumber(), color_mode, _profile.color_mode);
      _profile.color_mode = color_mode;
    }
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::storeDetectedCapabilities() {

  uint8_t detect_flags = _device_color_capabilities_known ? 
    Z2S_LIGHT_DETECT_FLAG_CAPS_KNOWN : 0;

  bool changed = !isLightDetectDataValid() ||
    (getLightCTCoolMireds() != _device_ct_min_mireds) ||
    (getLightCTWarmMireds() != _device_ct_max_mireds) ||
    (getLightColorCapabilities() != _device_color_capabilities) ||
    (getLightDetectFlags() != detect_flags) ||
    (getRGBColorMode() != _profile.color_mode);

  if (!changed)
    return;

  // one write for the whole set
  setLightCTCoolMireds(_device_ct_min_mireds, false);
  setLightCTWarmMireds(_device_ct_max_mireds, false);
  setLightColorCapabilities(_device_color_capabilities, false);
  setLightDetectFlags(detect_flags, false);
  setLightDetectDataValid(false);
  setRGBColorMode(_profile.color_mode, false);
  saveChannelData();
}

/*****************************************************************************/

uint8_t Supla::Control::Z2S_RGBCCTInterface::toDeviceCT(
  uint8_t whiteTemperature) {

  if (whiteTemperature > 100)
    whiteTemperature = 100;

  return isColorTemperatureInverted() ? 100 - whiteTemperature : 
                                        whiteTemperature;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setColorTemperatureInverted(
  bool inverted) {

  if (inverted == isColorTemperatureInverted())
    return;

  if (inverted)
    setRGBCCTFlags(Z2S_RGBCCT_FLAG_INVERT_CT);
  else
    clearRGBCCTFlags(Z2S_RGBCCT_FLAG_INVERT_CT);

  log_i("light %d: colour temperature inverted %u", getChannelNumber(), 
        inverted);

  // show the change at once (from iterateAlways - may be called from GUI)
  _resend_ct = true;
}

/*****************************************************************************/

bool Supla::Control::Z2S_RGBCCTInterface::setUserCTRange(
  uint16_t cool_mireds, uint16_t warm_mireds) {

  if ((cool_mireds == 0) || (warm_mireds == 0)) {

    if (!isUserCTRange())
      return true;

    // back to the profile now, the device is asked again after restart
    _profile.cool_mireds = _profile_cool_mireds;
    _profile.warm_mireds = _profile_warm_mireds;
    _device_ct_min_mireds = 0;
    _device_ct_max_mireds = 0;

    setLightCTCoolMireds(0, false);
    setLightCTWarmMireds(0, false);
    clearRGBCCTFlags(Z2S_RGBCCT_FLAG_USER_CT_RANGE, false);
    saveChannelData();

    log_i("light %d: user colour temperature range removed (%u..%u mireds)",
          getChannelNumber(), _profile.warm_mireds, _profile.cool_mireds);
    return true;
  }

  if (!Z2S_isValidMiredsRange(cool_mireds, warm_mireds))
    return false;

  _profile.cool_mireds = cool_mireds;
  _profile.warm_mireds = warm_mireds;
  _device_ct_min_mireds = cool_mireds;
  _device_ct_max_mireds = warm_mireds;

  // the marker keeps loadDetectedCapabilities() working for the rest of
  // the record (colour capabilities stay as they are)
  if (!isLightDetectDataValid()) {
    setLightColorCapabilities(0, false);
    setLightDetectFlags(0, false);
    setLightDetectDataValid(false);
  }
  setLightCTCoolMireds(cool_mireds, false);
  setLightCTWarmMireds(warm_mireds, false);
  setRGBCCTFlags(Z2S_RGBCCT_FLAG_USER_CT_RANGE, false);
  saveChannelData();

  log_i("light %d: user colour temperature range %u..%u mireds",
        getChannelNumber(), warm_mireds, cool_mireds);
  return true;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setSupportedParts(
  bool dimmer, bool cct, bool rgb) {

  if (_layout != Z2S_LightLayout::RGBCCT)
    return;

  uint32_t func_list = 0;

  if (dimmer)
    func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER;
  if (dimmer && cct)
    func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER_CCT;
  if (rgb)
    func_list |= SUPLA_RGBW_BIT_FUNC_RGB_LIGHTING;
  if (dimmer && rgb)
    func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER_AND_RGB_LIGHTING;
  if (dimmer && cct && rgb)
    func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER_CCT_AND_RGB;

  // never drop the function the user already uses
  switch (channel.getDefaultFunction()) {

    case SUPLA_CHANNELFNC_DIMMER:
      func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER;
    break;
    case SUPLA_CHANNELFNC_DIMMER_CCT:
      func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER_CCT;
    break;
    case SUPLA_CHANNELFNC_RGBLIGHTING:
      func_list |= SUPLA_RGBW_BIT_FUNC_RGB_LIGHTING;
    break;
    case SUPLA_CHANNELFNC_DIMMERANDRGBLIGHTING:
      func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER_AND_RGB_LIGHTING;
    break;
    case SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB:
      func_list |= SUPLA_RGBW_BIT_FUNC_DIMMER_CCT_AND_RGB;
    break;
  }

  if (func_list)
    channel.setFuncList(func_list);
}

/*****************************************************************************/

// The number and order of bytes per layout must never change - otherwise
// saved channel states of the whole gateway are dropped at the next boot.

void Supla::Control::Z2S_RGBCCTInterface::onLoadState() {

  switch (_layout) {


    case Z2S_LightLayout::LEGACY_RGB:
    case Z2S_LightLayout::LEGACY_TUYA_GANG:
    break;


    case Z2S_LightLayout::LEGACY_DIMMER:
    case Z2S_LightLayout::LEGACY_CCT:
    case Z2S_LightLayout::LEGACY_DIMMER_CCT:

      Supla::Storage::ReadState(
        (unsigned char *)&_brightness, sizeof(_brightness));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_brightness, sizeof(_last_brightness));
      Supla::Storage::ReadState(
        (unsigned char *)&_whiteTemperature, sizeof(_whiteTemperature));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_whiteTemperature,
        sizeof(_last_whiteTemperature));
    break;


    default:

      Supla::Storage::ReadState(
        (unsigned char *)&_brightness, sizeof(_brightness));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_brightness, sizeof(_last_brightness));
      Supla::Storage::ReadState(
        (unsigned char *)&_colorBrightness, sizeof(_colorBrightness));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_colorBrightness,
        sizeof(_last_colorBrightness));
      Supla::Storage::ReadState(
        (unsigned char *)&_whiteTemperature, sizeof(_whiteTemperature));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_whiteTemperature,
        sizeof(_last_whiteTemperature));
      Supla::Storage::ReadState((unsigned char *)&_red, sizeof(_red));
      Supla::Storage::ReadState((unsigned char *)&_last_red, sizeof(_last_red));
      Supla::Storage::ReadState((unsigned char *)&_green, sizeof(_green));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_green, sizeof(_last_green));
      Supla::Storage::ReadState((unsigned char *)&_blue, sizeof(_blue));
      Supla::Storage::ReadState(
        (unsigned char *)&_last_blue, sizeof(_last_blue));
    break;
  }

  // values from old versions may be out of range (0xFF = never set)
  if (_brightness > 100) _brightness = 100;
  if (_last_brightness > 100) _last_brightness = 100;
  if (_colorBrightness > 100) _colorBrightness = 100;
  if (_last_colorBrightness > 100) _last_colorBrightness = 100;
  if (_whiteTemperature > 100) _whiteTemperature = 100;
  if (_last_whiteTemperature > 100) _last_whiteTemperature = 0;

  if ((_brightness == 0) && (_last_brightness == 0))
    _last_brightness = 100;

  _last_active_rgb = (_colorBrightness > 0);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::onSaveState() {

  switch (_layout) {


    case Z2S_LightLayout::LEGACY_RGB:
    case Z2S_LightLayout::LEGACY_TUYA_GANG:
    break;


    case Z2S_LightLayout::LEGACY_DIMMER:
    case Z2S_LightLayout::LEGACY_CCT:
    case Z2S_LightLayout::LEGACY_DIMMER_CCT:

      Supla::Storage::WriteState(
        (unsigned char *)&_brightness, sizeof(_brightness));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_brightness, sizeof(_last_brightness));
      Supla::Storage::WriteState(
        (unsigned char *)&_whiteTemperature, sizeof(_whiteTemperature));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_whiteTemperature,
        sizeof(_last_whiteTemperature));
    break;


    default:

      Supla::Storage::WriteState(
        (unsigned char *)&_brightness, sizeof(_brightness));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_brightness, sizeof(_last_brightness));
      Supla::Storage::WriteState(
        (unsigned char *)&_colorBrightness, sizeof(_colorBrightness));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_colorBrightness,
        sizeof(_last_colorBrightness));
      Supla::Storage::WriteState(
        (unsigned char *)&_whiteTemperature, sizeof(_whiteTemperature));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_whiteTemperature,
        sizeof(_last_whiteTemperature));
      Supla::Storage::WriteState((unsigned char *)&_red, sizeof(_red));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_red, sizeof(_last_red));
      Supla::Storage::WriteState((unsigned char *)&_green, sizeof(_green));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_green, sizeof(_last_green));
      Supla::Storage::WriteState((unsigned char *)&_blue, sizeof(_blue));
      Supla::Storage::WriteState(
        (unsigned char *)&_last_blue, sizeof(_last_blue));
    break;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::onInit() {

  //at this stage ZigBee is still not active
  if ((_brightness == 0) && (_last_brightness == 0))
    _last_brightness = 100;

  if ((_colorBrightness == 0) && (_last_colorBrightness == 0))
    _last_colorBrightness = 100;

  channel.setNewValue(
    _red, _green, _blue, _colorBrightness, _brightness,
    (_layout == Z2S_LightLayout::LEGACY_CCT) ? 0 : _whiteTemperature);
}

/*****************************************************************************/

int32_t Supla::Control::Z2S_RGBCCTInterface::handleNewValueFromServer(
  TSD_SuplaChannelNewValue *newValue) {

  uint8_t whiteTemperature = static_cast<uint8_t>(newValue->value[7]);
  uint8_t command = static_cast<uint8_t>(newValue->value[6]);
  uint8_t toggleOnOff = static_cast<uint8_t>(newValue->value[5]);
  uint8_t red = static_cast<uint8_t>(newValue->value[4]);
  uint8_t green = static_cast<uint8_t>(newValue->value[3]);
  uint8_t blue = static_cast<uint8_t>(newValue->value[2]);
  uint8_t colorBrightness = static_cast<uint8_t>(newValue->value[1]);
  uint8_t brightness = static_cast<uint8_t>(newValue->value[0]);

  SUPLA_LOG_DEBUG(
      "[%d]: red=%d, green=%d, blue=%d, colorBrightness=%d, brightness=%d, "
      "command=%d, toggleOnOff=%d, whiteTemperature=%d", getChannelNumber(),
      red, green, blue, colorBrightness, brightness, command, toggleOnOff,
      whiteTemperature);

  if (colorBrightness > 100) colorBrightness = 100;
  if (brightness > 100) brightness = 100;
  if (whiteTemperature > 100) whiteTemperature = 100;

  // old channel types have no RGBW commands
  if (_layout != Z2S_LightLayout::RGBCCT)
    command = RGBW_COMMAND_NOT_SET;

  switch (command) {


    case RGBW_COMMAND_NOT_SET:

      dropStaleOtherPart(red, green, blue, colorBrightness, brightness);

      applyTarget(
        red, green, blue, colorBrightness, brightness, whiteTemperature,
        toggleOnOff > 0);
    break;


    case RGBW_COMMAND_TURN_ON_DIMMER:

      turnOnDimmer();
    break;


    case RGBW_COMMAND_TURN_OFF_DIMMER:

      applyTarget(-1, -1, -1, -1, 0, -1);
    break;


    case RGBW_COMMAND_TOGGLE_DIMMER:

      if (_brightness > 0)
        applyTarget(-1, -1, -1, -1, 0, -1);
      else
        turnOnDimmer();
    break;


    case RGBW_COMMAND_TURN_ON_RGB:

      turnOnRGB();
    break;


    case RGBW_COMMAND_TURN_OFF_RGB:

      applyTarget(-1, -1, -1, 0, -1, -1);
    break;


    case RGBW_COMMAND_TOGGLE_RGB:

      if (_colorBrightness > 0)
        applyTarget(-1, -1, -1, 0, -1, -1);
      else
        turnOnRGB();
    break;


    case RGBW_COMMAND_TURN_ON_ALL:

      turnOn();
    break;


    case RGBW_COMMAND_TURN_OFF_ALL:

      turnOff();
    break;


    case RGBW_COMMAND_TOGGLE_ALL:

      toggle();
    break;


    case RGBW_COMMAND_SET_BRIGHTNESS_WITHOUT_TURN_ON:

      if (_brightness > 0)
        applyTarget(-1, -1, -1, -1, brightness, -1);
      else if (brightness > 0)
        _last_brightness = brightness;
    break;


    case RGBW_COMMAND_SET_COLOR_BRIGHTNESS_WITHOUT_TURN_ON:

      if (_colorBrightness > 0)
        applyTarget(-1, -1, -1, colorBrightness, -1, -1);
      else if (colorBrightness > 0)
        _last_colorBrightness = colorBrightness;
    break;


    case RGBW_COMMAND_SET_RGB_WITHOUT_TURN_ON:

      if (_colorBrightness > 0)
        applyTarget(red, green, blue, -1, -1, -1);
      else {
        _red = _last_red = red;
        _green = _last_green = green;
        _blue = _last_blue = blue;
        _lastDeviceMsgReceivedMs = millis() | 1; // channel value only
      }
    break;


    case RGBW_COMMAND_SET_WHITE_TEMPERATURE_WITHOUT_TURN_ON:

      if (_brightness > 0)
        applyTarget(-1, -1, -1, -1, -1, whiteTemperature);
      else {
        _whiteTemperature = _last_whiteTemperature = whiteTemperature;
        _lastDeviceMsgReceivedMs = millis() | 1; // channel value only
      }
    break;


    case RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_DIMMER_START:
      _adjust_mode |= 0x01;
    break;

    case RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_COLOR_START:
      _adjust_mode |= 0x02;
    break;

    case RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_ALL_START:
      _adjust_mode = 0x03;
    break;

    case RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_DIMMER_STOP:
      _adjust_mode &= ~0x01;
    break;

    case RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_COLOR_STOP:
      _adjust_mode &= ~0x02;
    break;

    case RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_ALL_STOP:
      _adjust_mode = 0;
    break;


    default:

      log_i("unsupported RGBW command %u", command);
    break;
  }

  return -1;
}

/*****************************************************************************/

#if Z2S_SDK_HAS_SUPLAN
uint8_t Supla::Control::Z2S_RGBCCTInterface::handleRemoteAction(
  uint32_t actionId, const uint8_t *params, size_t length) {

  if (actionId != ACTION_SET_RGBW_PARAMETERS)
    return SUPLA_RESULTCODE_ACTION_UNSUPPORTED;

  const auto c = Z2S_Remote::parseLight(
    params, length, RGBW_COMMAND_SET_WHITE_TEMPERATURE_WITHOUT_TURN_ON);

  if (!c.valid) return SUPLA_RESULTCODE_INCORRECT_PARAMETERS;

  if (c.command) {

    TSD_SuplaChannelNewValue value = {};
    channel.fillRawValue(value.value);
    if (c.brightness >= 0) value.value[0] = c.brightness;
    if (c.color_brightness >= 0) value.value[1] = c.color_brightness;
    if (c.red >= 0) {
      value.value[2] = c.blue;
      value.value[3] = c.green;
      value.value[4] = c.red;
    }
    value.value[5] = 0;
    value.value[6] = c.command;
    if (c.white_temp >= 0) value.value[7] = c.white_temp;
    handleNewValueFromServer(&value);
    return SUPLA_RESULTCODE_TRUE;
  }

  if (c.hasValues())
    applyTarget(c.red, c.green, c.blue, c.color_brightness, c.brightness,
                c.white_temp);
  if (c.on_off == 0)
    turnOff();
  else if (c.on_off == 1)
    turnOn();

  return SUPLA_RESULTCODE_TRUE;
}

/*****************************************************************************/
#endif

// The app sends the full RGBW value with every slider step and keeps the
// values it last showed for the part it is not driving. After a mode switch
// (e.g. dimmer slider moved while RGB was on) the next steps of a drag still
// carry the old RGB brightness, and applyTarget() would switch back to RGB,
// then to the dimmer again, and so on. Within a short window after a mode
// switch a part that is off and comes back with exactly the values it had
// when it was switched off is such a stale echo - drop it. The window is
// extended by each dropped echo, so long drags work too.

void Supla::Control::Z2S_RGBCCTInterface::dropStaleOtherPart(
  uint8_t red, uint8_t green, uint8_t blue,
  uint8_t &colorBrightness, uint8_t &brightness) {

  static constexpr uint32_t STALE_ECHO_WINDOW_MS = 3000;

  if (!isRGBSupported() || !isDimmerSupported())
    return;
  if ((colorBrightness == 0) || (brightness == 0))
    return;
  if ((_mode_switch_ms == 0) ||
      ((millis() - _mode_switch_ms) > STALE_ECHO_WINDOW_MS))
    return;

  if ((_colorBrightness == 0) && (_brightness > 0) &&
      (colorBrightness == _last_colorBrightness) &&
      (red == _last_red) && (green == _last_green) && (blue == _last_blue)) {

    log_i("stale RGB part (%u) ignored - dimmer is driven", colorBrightness);
    colorBrightness = 0;
    _mode_switch_ms = millis() | 1;
  }
  else if ((_brightness == 0) && (_colorBrightness > 0) &&
           (brightness == _last_brightness)) {

    log_i("stale dimmer part (%u) ignored - RGB is driven", brightness);
    brightness = 0;
    _mode_switch_ms = millis() | 1;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::applyTarget(
  int16_t red, int16_t green, int16_t blue, int16_t colorBrightness,
  int16_t brightness, int16_t whiteTemperature, bool toggle_on, bool instant) {

  if (red < 0) red = _red;
  if (green < 0) green = _green;
  if (blue < 0) blue = _blue;
  if (colorBrightness < 0) colorBrightness = _colorBrightness;
  if (brightness < 0) brightness = _brightness;
  if (whiteTemperature < 0) whiteTemperature = _whiteTemperature;

  if (!isRGBSupported())
    colorBrightness = 0;
  if (!isDimmerSupported())
    brightness = 0;
  if (!isCCTSupported() && (_layout != Z2S_LightLayout::LEGACY_CCT))
    whiteTemperature = 0;

  bool modeSwitched = false;
  bool wasOn = isOn();

  // a light is either white or colour - switching one on switches the
  // other one off (only matters when both parts are supported)
  if ((_colorBrightness == 0) && (colorBrightness > 0)) {

    log_i("RGB ON");
    brightness = 0;
    modeSwitched = true;

    if (toggle_on && (_last_colorBrightness > 0) && (colorBrightness == 100))
      colorBrightness = _last_colorBrightness;
  }
  else if ((_brightness == 0) && (brightness > 0)) {

    log_i("DIMMER ON");
    colorBrightness = 0;
    modeSwitched = true;

    if ((whiteTemperature == 0) && isCCTSupported())
      whiteTemperature = _last_whiteTemperature;

    if ((brightness == 100) && (_last_brightness > 0) &&
        (_layout != Z2S_LightLayout::LEGACY_CCT))
      brightness = _last_brightness;
  }

  if ((_colorBrightness > 0) && (colorBrightness == 0)) {

    log_i("RGB OFF");
    _last_red = _red;
    _last_green = _green;
    _last_blue = _blue;
    _last_colorBrightness = _colorBrightness;
  }

  if ((_brightness > 0) && (brightness == 0)) {

    log_i("DIMMER OFF");
    _last_brightness = _brightness;
    _last_whiteTemperature = _whiteTemperature;
  }

  if (modeSwitched)
    _mode_switch_ms = millis() | 1;

  bool isNowOn = (colorBrightness > 0) || (brightness > 0);

  if (!isNowOn)
    turnOnOff = 0;
  else if (!wasOn)
    turnOnOff = 1;
  else
    turnOnOff = 2;

  if (colorBrightness > 0)
    _last_active_rgb = true;
  else if (brightness > 0)
    _last_active_rgb = false;

  _red = red;
  _green = green;
  _blue = blue;
  _colorBrightness = colorBrightness;
  _brightness = brightness;
  _whiteTemperature = whiteTemperature;

  // on/off and mode switches are sent at once, slider moves are debounced
  if ((turnOnOff == 2) && !modeSwitched && !instant)
    _lastServerMsgReceivedMs = millis() | 1;
  else
    _lastServerMsgReceivedMs = 1;

  Supla::Storage::ScheduleSave(5000, 2000);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setValueOnServer(
  uint8_t red, uint8_t green, uint8_t blue, uint8_t colorBrightness,
  uint8_t brightness, uint8_t whiteTemperature) {

  if (_colorBrightness > 0) {
    _last_red = _red;
    _last_green = _green;
    _last_blue = _blue;
    _last_colorBrightness = _colorBrightness;
  }
  if (_brightness > 0) {
    _last_brightness = _brightness;
    _last_whiteTemperature = _whiteTemperature;
  }

  _red = red;
  _green = green;
  _blue = blue;
  _colorBrightness = colorBrightness;
  _brightness = brightness;
  _whiteTemperature = whiteTemperature;

  markDeviceUpdate();
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::markDeviceUpdate() {

  _lastDeviceMsgReceivedMs = millis() | 1;
}

/*****************************************************************************/

uint8_t Supla::Control::Z2S_RGBCCTInterface::dispatchDeviceMessage(
  uint16_t short_addr, int16_t endpoint, RGBCCTMessage msg, uint32_t value,
  int8_t sub_id) {

  uint8_t lights_hit = 0;

  for (auto light = _first_light; light; light = light->_next_light) {

    if ((light->getChannelShortAddress() == short_addr) &&
        ((endpoint < 0) || (light->getChannelEndpoint() == endpoint)) &&
        ((sub_id < 0) || (light->getChannelSubId() == sub_id))) {

      light->setZbDeviceLastSeenMs(millis());
      light->handleDeviceMessage(msg, value);
      lights_hit++;
    }
  }
  return lights_hit;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::handleDeviceMessage(
  RGBCCTMessage msg, uint32_t value) {

  _last_seen_ms = millis();
  _last_ping_ms = _last_seen_ms;

  if (!channel.isStateOnline())
    channel.setStateOnline();

  // our own command coming back - values are already set
  // (also while a change is held by the Tuya send gap - it is newer)
  bool echo = _tuya_send_pending ||
    ((_last_send_ms != 0) && (millis() - _last_send_ms < 1500));

  switch (msg) {


    case RGBCCTMessage::ON_OFF_STATE_MSG: {

      bool state = (value != 0);
      _device_state = state ? RGBCCT_STATE_ON : RGBCCT_STATE_OFF;

      // at start the stored Supla state is pushed to the device (sync),
      // and a colour temperature-only legacy channel has no on/off
      if (_fresh_start || echo || (_layout == Z2S_LightLayout::LEGACY_CCT))
        return;

      // an old RGB channel can't tell whether "on" means white or colour
      if (state && (_layout == Z2S_LightLayout::LEGACY_RGB))
        return;

      if (state && !isOn()) {

        bool use_rgb = isRGBSupported() &&
          (!isDimmerSupported() || _last_active_rgb ||
           (_device_color_mode == RGBCCT_COLOR_MODE_HS) ||
           (_device_color_mode == RGBCCT_COLOR_MODE_XY));

        if (use_rgb) {

          _colorBrightness = _last_colorBrightness ? _last_colorBrightness : 100;
          if ((_red == 0) && (_green == 0) && (_blue == 0)) {
            _red = _last_red; _green = _last_green; _blue = _last_blue;
          }
        }
        else if (isDimmerSupported()) {

          _brightness = _last_brightness ? _last_brightness : 100;
          if (_whiteTemperature == 0)
            _whiteTemperature = _last_whiteTemperature;
        }
        turnOnOff = 2;
        markDeviceUpdate();
      }

      if (!state && isOn()) {

        if (_colorBrightness > 0) {
          _last_red = _red; _last_green = _green; _last_blue = _blue;
          _last_colorBrightness = _colorBrightness;
          _colorBrightness = 0;
        }
        if (_brightness > 0) {
          _last_brightness = _brightness;
          _last_whiteTemperature = _whiteTemperature;
          _brightness = 0;
        }
        turnOnOff = 0;
        markDeviceUpdate();
      }
    } break;


    case RGBCCTMessage::LEVEL_CONTROL_MSG:
    case RGBCCTMessage::LEVEL_1000_MSG: {

      if (_fresh_start || echo ||
          (_layout == Z2S_LightLayout::LEGACY_CCT) ||
          (_layout == Z2S_LightLayout::LEGACY_RGB))
        return;

      int32_t level_pct = (msg == RGBCCTMessage::LEVEL_CONTROL_MSG) ?
        mapFloat(value, 1, 254, 1, 100) : mapFloat(value, 10, 1000, 1, 100);

      level_pct = constrain(level_pct, 1, 100);

      if (_colorBrightness > 0)
        _colorBrightness = level_pct;
      else if (_brightness > 0)
        _brightness = level_pct;
      else {
        // device off - remember it for the next "on"
        if (_last_active_rgb && isRGBSupported())
          _last_colorBrightness = level_pct;
        else
          _last_brightness = level_pct;
        return;
      }
      markDeviceUpdate();
    } break;


    case RGBCCTMessage::COLOR_TEMPERATURE_MSG:
    case RGBCCTMessage::CCT_1000_MSG: {

      if (_fresh_start || echo || (value == 0))
        return;

      int32_t cct_pct;

      if (msg == RGBCCTMessage::COLOR_TEMPERATURE_MSG)
        cct_pct = mapFloat(
          value, _profile.warm_mireds, _profile.cool_mireds, 0, 100);
      else
        cct_pct = mapFloat(value, 0, 1000, 0, 100);

      cct_pct = toDeviceCT(constrain(cct_pct, 0, 100)); // same both ways

      // publish only real changes (Tuya LED controllers answer every
      // keepalive query with all values)
      if (_layout == Z2S_LightLayout::LEGACY_CCT) {
        // the slider of this old channel is the colour temperature
        if (_brightness != cct_pct) {
          _brightness = cct_pct;
          markDeviceUpdate();
        }
        return;
      }

      if (!isCCTSupported())
        return;

      if (_brightness > 0) {
        if (_whiteTemperature != cct_pct) {
          _whiteTemperature = cct_pct;
          markDeviceUpdate();
        }
      }
      else
        _last_whiteTemperature = cct_pct;
    } break;


    case RGBCCTMessage::HUE_MSG:
    case RGBCCTMessage::SATURATION_MSG: {

      if (msg == RGBCCTMessage::HUE_MSG)
        _device_hue = value;
      else
        _device_saturation = value;

      if (_fresh_start || echo || !isRGBSupported() ||
          (_device_hue == 0xFF) || (_device_saturation == 0xFF))
        return;

      // hue/saturation are only the colour in HS mode - in XY and CT mode
      // many bulbs keep old values there; mode unknown (RGB-only lights
      // don't read it): trust them only if HS is what we send
      if ((_device_color_mode == RGBCCT_COLOR_MODE_XY) ||
          (_device_color_mode == RGBCCT_COLOR_MODE_CT) ||
          ((_device_color_mode == RGBCCT_COLOR_MODE_UNKNOWN) &&
           profileSendsXY())) {

        log_i("light %d: hue/saturation ignored (color mode %u)",
              getChannelNumber(), _device_color_mode);
        return;
      }

      ColorHSV hsv;
      hsv.m_h = (float)_device_hue / 254;
      hsv.m_s = (float)_device_saturation / 254;
      hsv.m_v = 1.0f;

      if (hsv.m_s > 0.0f)
        _last_hue = hsv.m_h;

      ColorRGB rgb = hsvToRgb(hsv);
      applyDeviceColor(rgb.m_r, rgb.m_g, rgb.m_b);
    } break;


    case RGBCCTMessage::CURRENT_X_MSG:
    case RGBCCTMessage::CURRENT_Y_MSG: {

      if (msg == RGBCCTMessage::CURRENT_X_MSG)
        _device_x = value & 0xFFFF;
      else
        _device_y = value & 0xFFFF;

      if (_fresh_start || echo || !isRGBSupported() ||
          (_device_x < 0) || (_device_y < 0))
        return;

      // the same rule the other way round
      if ((_device_color_mode == RGBCCT_COLOR_MODE_HS) ||
          (_device_color_mode == RGBCCT_COLOR_MODE_CT) ||
          ((_device_color_mode == RGBCCT_COLOR_MODE_UNKNOWN) &&
           !profileSendsXY())) {

        log_i("light %d: x/y ignored (color mode %u)", getChannelNumber(),
              _device_color_mode);
        return;
      }

      ColorRGB rgb;

      if (!xyToRgb((float)_device_x / 65535, (float)_device_y / 65535, rgb))
        return;

      ColorHSV hsv = rgbToHsv(rgb);

      if (hsv.m_s > 0.0f)
        _last_hue = hsv.m_h;

      applyDeviceColor(rgb.m_r, rgb.m_g, rgb.m_b);
    } break;


    case RGBCCTMessage::TUYA_HSV_MSG: {

      if (_fresh_start || echo || !isRGBSupported())
        return;

      uint16_t hue_360 = (value >> 20) & 0x3FF;
      uint16_t saturation_1000 = (value >> 10) & 0x3FF;
      uint16_t value_1000 = value & 0x3FF;

      if (hue_360 > 360) hue_360 = 360;
      if (saturation_1000 > 1000) saturation_1000 = 1000;

      ColorHSV hsv;
      hsv.m_h = (float)(hue_360 % 360) / 360;
      hsv.m_s = (float)saturation_1000 / 1000;
      hsv.m_v = 1.0f;

      if (hsv.m_s > 0.0f)
        _last_hue = hsv.m_h;

      int32_t color_brightness_pct = constrain(
        mapFloat(value_1000, 10, 1000, 1, 100), 1, 100);

      // colour brightness - published on its own when only it changed
      // (applyDeviceColor() ignores a colour within rounding tolerance)
      if (_colorBrightness > 0) {
        if (_colorBrightness != color_brightness_pct) {
          _colorBrightness = color_brightness_pct;
          markDeviceUpdate();
        }
      }
      else
        _last_colorBrightness = color_brightness_pct;

      ColorRGB rgb = hsvToRgb(hsv);
      applyDeviceColor(rgb.m_r, rgb.m_g, rgb.m_b);
    } break;


    case RGBCCTMessage::TUYA_WORK_MODE_MSG:

      // remote / button may change the mode - keep track for music mode
      _music_active = (value == 3);
    break;


    case RGBCCTMessage::WHITE_LEVEL_1000_MSG: {

      if (_fresh_start || echo || !isDimmerSupported())
        return;

      int32_t brightness_pct = constrain(
        mapFloat(value, 10, 1000, 1, 100), 1, 100);

      if (_brightness > 0) {
        if (_brightness != brightness_pct) {
          _brightness = brightness_pct;
          markDeviceUpdate();
        }
      }
      else
        _last_brightness = brightness_pct;
    } break;


    case RGBCCTMessage::COLOR_MODE_MSG: {

      uint8_t old_color_mode = _device_color_mode;
      _device_color_mode = value;

      if (_fresh_start || echo || (old_color_mode == value) ||
          !isRGBSupported() || !isDimmerSupported() || !isOn())
        return;

      // white <-> colour switched on the device (remote, other app)
      if ((value == RGBCCT_COLOR_MODE_CT) && (_colorBrightness > 0)) {

        _last_red = _red; _last_green = _green; _last_blue = _blue;
        _last_colorBrightness = _colorBrightness;
        _brightness = _colorBrightness;
        _colorBrightness = 0;
        _last_active_rgb = false;
        markDeviceUpdate();
      }
      else if ((value != RGBCCT_COLOR_MODE_CT) && (_brightness > 0)) {

        _last_brightness = _brightness;
        _last_whiteTemperature = _whiteTemperature;
        _colorBrightness = _brightness;
        _brightness = 0;
        _last_active_rgb = true;
        if ((_red == 0) && (_green == 0) && (_blue == 0)) {
          _red = _last_red; _green = _last_green; _blue = _last_blue;
        }
        markDeviceUpdate();
      }
    } break;


    case RGBCCTMessage::COLOR_CAPABILITIES_MSG:
    case RGBCCTMessage::CT_PHYSICAL_MIN_MSG:
    case RGBCCTMessage::CT_PHYSICAL_MAX_MSG: {

      if (_profile.fixed || !isZclDevice())
        return;

      if (msg == RGBCCTMessage::COLOR_CAPABILITIES_MSG) {
        _device_color_capabilities = value & 0xFFFF;
        _device_color_capabilities_known = true;
      }
      else if (isUserCTRange())
        return; // light_ct_*_mireds hold the user range - keep it
      else if (msg == RGBCCTMessage::CT_PHYSICAL_MIN_MSG)
        _device_ct_min_mireds = value & 0xFFFF;
      else
        _device_ct_max_mireds = value & 0xFFFF;

      applyDetectedCapabilities();
      // the three attributes come one by one - one record write for all
      _detect_store_ms = millis() | 1;
    } break;


    default:

      log_e("Unknown RGBCCT message %u", (uint8_t)msg);
    break;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::sendOnOffCmd(bool state) {

  switch (_profile.level_mode) {


    case Z2S_LIGHT_LEVEL_TUYA_RGBWCT:

      // "on" is part of the colour/white DP packet
      if (!state)
        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, TUYA_RGBWCT_LED_EF00_SWITCH_DP, false);
    break;


    case Z2S_LIGHT_LEVEL_TUYA_GANG:

      sendTuyaRequestCmdBool(
        _short_addr, _endpoint, (_profile.gang == 2) ?
          TUYA_DOUBLE_DIMMER_SWITCH_2_STATE_DP :
          TUYA_DOUBLE_DIMMER_SWITCH_1_STATE_DP, state);
    break;


    default:

      zbGateway.sendOnOffCmd(_short_addr, _endpoint, state);
    break;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::requestDeviceSend() {

  // Tuya LED controller (GL-SPI-206P): its MCU hangs when frames come too
  // fast (e.g. the app sending white -> colour -> white within 0.4 s) - a
  // change within the send gap after the last frame is held and goes out
  // later as one frame with the newest state (iterateAlways)
  if (isTuyaLEDController() && _tuya_last_tx_ms &&
      (millis() - _tuya_last_tx_ms < getTuyaSendGapMs())) {

    if (!_tuya_send_pending)
      log_i("light %d: Tuya send held (gap %lu ms)", getChannelNumber(),
            getTuyaSendGapMs());

    _tuya_send_pending = true;
    return;
  }

  sendValueToDevice(
    _red, _green, _blue, _colorBrightness, _brightness, _whiteTemperature);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::sendValueToDevice(
  uint8_t red, uint8_t green, uint8_t blue, uint8_t colorBrightness,
  uint8_t brightness, uint8_t whiteTemperature) {

  if (!Zigbee.started())
    return;

  // any other command leaves music mode (and cancels a pending programme)
  _music_active = false;
  _music_send_ms = 0;

  _last_send_ms = millis();
  if (_last_send_ms == 0)
    _last_send_ms = 1;

  _tuya_send_pending = false;
  noteTuyaTx();

  log_i(
    "layout %u, turnOnOff %u, func %lu", (uint8_t)_layout, turnOnOff,
    channel.getDefaultFunction());

  // old colour temperature-only channel: the slider is the temperature
  if (_layout == Z2S_LightLayout::LEGACY_CCT) {

    sendColorTemperatureToDevice(brightness);
    return;
  }

  switch (turnOnOff) {

    case 0:
      sendOnOffCmd(false);
      return;

    case 1:
      sendOnOffCmd(true);
    break;

    case 3:
      sendOnOffCmd(true);
      turnOnOff = 2;
    break;

    default:
    break;
  }

  if (isRGBSupported() && (colorBrightness > 0))
    sendColorToDevice(red, green, blue, colorBrightness);

  if (isDimmerSupported() && (brightness > 0))
    sendWhiteToDevice(brightness, whiteTemperature);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::sendColorToDevice(
  uint8_t red, uint8_t green, uint8_t blue, uint8_t colorBrightness) {

  log_i(
    "red %d, green %d, blue %d, color brightness %d", red, green, blue,
    colorBrightness);

  bool legacy_rgb = (_layout == Z2S_LightLayout::LEGACY_RGB);

  // old RGB channels fold the colour brightness into the colour and leave
  // the level to their separate brightness channel
  uint8_t red_cb = legacy_rgb ? (red * colorBrightness) / 100 : red;
  uint8_t green_cb = legacy_rgb ? (green * colorBrightness) / 100 : green;
  uint8_t blue_cb = legacy_rgb ? (blue * colorBrightness) / 100 : blue;

  ColorHSV hsv;
  ColorRGB rgb;

  rgb.m_r = (float)red_cb / 255;
  rgb.m_g = (float)green_cb / 255;
  rgb.m_b = (float)blue_cb / 255;

  hsv = rgbToHsv(rgb);

  // ZCL: hue = CurrentHue * 360 / 254, saturation = CurrentSaturation / 254
  // - straight from the float values and rounded (truncating through
  // whole degrees and percent lost up to 7 RGB units on the way back)
  uint8_t  _hue = constrain(lroundf(hsv.m_h * 254), 0, 254);
  uint8_t  _saturation = constrain(lroundf(hsv.m_s * 254), 0, 254);
  uint8_t  _value = mapFloat(colorBrightness, 1, 100, 1, 254);

  uint8_t light_mode = 0x01;

  switch (_profile.color_mode) {


    case Z2S_COLOR_HS_RGB:
    case Z2S_PHILIPS_COLOR_HS_RGB:

      zbGateway.sendColorMoveToHueAndSaturationCmd(
        _short_addr, _endpoint, _hue, _saturation, 1);
      if (!legacy_rgb)
        zbGateway.sendLevelMoveToLevelCmd(_short_addr, _endpoint, _value, 1);
    break;


    case Z2S_COLOR_XY_RGB:
    case Z2S_PHILIPS_COLOR_XY_RGB: {

      espXyColor_t xy_color = espRgbToXYColor(red_cb, green_cb, blue_cb);
      xy_color.x = map(xy_color.x, 0, 0xFFFF, 0, 0xFEFF);
      xy_color.y = map(xy_color.y, 0, 0xFFFF, 0, 0xFEFF);

      log_i("XY color mode x:0x%x, y:0x%x", xy_color.x, xy_color.y);

      zbGateway.sendColorMoveToColorCmd(
        _short_addr, _endpoint, xy_color.x, xy_color.y, 1);
      if (!legacy_rgb)
        zbGateway.sendLevelMoveToLevelCmd(_short_addr, _endpoint, _value, 1);
    } break;


    case Z2S_TUYA_COLOR_HS_RGB:

      zbGateway.sendCustomClusterCmd(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 0xF0,
        ESP_ZB_ZCL_ATTR_TYPE_U8, 1, &light_mode, false);

      zbGateway.sendColorMoveToHueAndSaturationCmd(
        _short_addr, _endpoint, _hue, _saturation, 1);
    break;


    case Z2S_TUYA_COLOR_XY_RGB: {

      zbGateway.sendCustomClusterCmd(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 0xF0,
        ESP_ZB_ZCL_ATTR_TYPE_U8, 1, &light_mode, false);

      espXyColor_t xy_color = espRgbToXYColor(red_cb, green_cb, blue_cb);
      xy_color.x = map(xy_color.x, 0, 0xFFFF, 0, 0xFEFF);
      xy_color.y = map(xy_color.y, 0, 0xFFFF, 0, 0xFEFF);

      log_i("Tuya XY color mode x:0x%x, y:0x%x", xy_color.x, xy_color.y);

      zbGateway.sendColorMoveToColorCmd(
        _short_addr, _endpoint, xy_color.x, xy_color.y, 1);
    } break;


    case Z2S_TUYA_DP_COLOR_HS_RGB: {

      // full colour, brightness separately (DP 61)
      rgb.m_r = (float)red / 255;
      rgb.m_g = (float)green / 255;
      rgb.m_b = (float)blue / 255;
      hsv = rgbToHsv(rgb);

      uint16_t _hue_360 = lroundf(hsv.m_h * 360) % 360;
      uint16_t _saturation_1000 = constrain(lroundf(hsv.m_s * 1000), 0, 1000);
      uint16_t _color_brightness_1000 = map(colorBrightness, 0, 100, 0, 1000);

      uint8_t test_buffer[27];
      uint16_t seq_num = random() & 0xFFFF;

      test_buffer[0] = (seq_num >> 8) & 0x00FF;
      test_buffer[1] = seq_num & 0x00FF;

      test_buffer[2] = TUYA_RGBWCT_LED_EF00_SWITCH_DP;
      test_buffer[3] = TUYA_DP_TYPE_BOOL;
      test_buffer[4] = 0x00;
      test_buffer[5] = 0x01;
      test_buffer[6] = 0x01;

      test_buffer[7]  = TUYA_RGBWCT_LED_EF00_MODE_DP;
      test_buffer[8]  = TUYA_DP_TYPE_ENUM;
      test_buffer[9]  = 0x00;
      test_buffer[10] = 0x01;
      test_buffer[11] = 0x01;           // COLOUR mode

      test_buffer[12] = TUYA_RGBWCT_LED_EF00_COLOR_DP;
      test_buffer[13] = TUYA_DP_TYPE_RAW;
      test_buffer[14] = 0x00;
      test_buffer[15] = 11;
      test_buffer[16] = 0x00;
      test_buffer[17] = 0x01; // COLOR
      test_buffer[18] = 0x00; // GRADIENT
      test_buffer[19] = 0x14;
      test_buffer[20] = 0x00; // SEGMENT
      test_buffer[21] = (_hue_360 >> 8) & 0x00FF;
      test_buffer[22] = _hue_360 & 0x00FF;
      test_buffer[23] = (_saturation_1000 >> 8) & 0x00FF;
      test_buffer[24] = _saturation_1000 & 0x00FF;
      test_buffer[25] = (_color_brightness_1000 >> 8) & 0x00FF;
      test_buffer[26] = _color_brightness_1000 & 0x00FF;

      zbGateway.sendCustomClusterCmd(
        _short_addr, _endpoint, TUYA_PRIVATE_CLUSTER_EF00,
        TUYA_REQUEST_CMD, ESP_ZB_ZCL_ATTR_TYPE_SET, 27, test_buffer,
        false);
    } break;


    default:

      log_e("no colour protocol for this light (mode 0x%02X)",
            _profile.color_mode);
    break;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::sendTuyaGangBrightness(
  uint8_t brightness) {

  uint32_t dp_brightness = mapFloat(brightness, 1, 100, 10, 1000);

  sendTuyaRequestCmdValue32(
    _short_addr, _endpoint, (_profile.gang == 2) ?
      TUYA_DOUBLE_DIMMER_SWITCH_2_BRIGHTNESS_DP :
      TUYA_DOUBLE_DIMMER_SWITCH_1_BRIGHTNESS_DP, dp_brightness);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::sendWhiteToDevice(
  uint8_t brightness, uint8_t whiteTemperature) {

  switch (_profile.level_mode) {


    case Z2S_LIGHT_LEVEL_TUYA_RGBWCT: {

      uint8_t test_buffer[28];
      uint16_t seq_num = random() & 0xFFFF;

      test_buffer[0] = (seq_num >> 8) & 0x00FF;
      test_buffer[1] = seq_num & 0x00FF;

      test_buffer[2] = TUYA_RGBWCT_LED_EF00_SWITCH_DP;
      test_buffer[3] = TUYA_DP_TYPE_BOOL;
      test_buffer[4] = 0x00;
      test_buffer[5] = 0x01;
      test_buffer[6] = 0x01;

      test_buffer[7]  = TUYA_RGBWCT_LED_EF00_MODE_DP;
      test_buffer[8]  = TUYA_DP_TYPE_ENUM;
      test_buffer[9]  = 0x00;
      test_buffer[10] = 0x01;
      test_buffer[11] = 0x00;           // WHITE mode

      uint16_t _white_brightness_1000 = mapFloat(brightness, 1, 100, 10, 1000);

      test_buffer[12] = TUYA_RGBWCT_LED_EF00_BRIGHTNESS_DP;
      test_buffer[13] = TUYA_DP_TYPE_VALUE;
      test_buffer[14] = 0x00;
      test_buffer[15] = 0x04;
      test_buffer[16] = 0x00;
      test_buffer[17] = 0x00;
      test_buffer[18] = (_white_brightness_1000 >> 8) & 0x00FF;
      test_buffer[19] = _white_brightness_1000 & 0x00FF;

      uint16_t packet_len = 20;

      if (isCCTSupported() &&
          (_profile.cct_mode == Z2S_LIGHT_CCT_TUYA_RGBWCT)) {

        uint16_t color_temperature = 
          mapFloat(toDeviceCT(whiteTemperature), 0, 100, 0, 1000);

        test_buffer[20] = TUYA_RGBWCT_LED_EF00_COLOR_TEMPERATURE_DP;
        test_buffer[21] = TUYA_DP_TYPE_VALUE;
        test_buffer[22] = 0x00;
        test_buffer[23] = 0x04;
        test_buffer[24] = 0x00;
        test_buffer[25] = 0x00;
        test_buffer[26] = (color_temperature >> 8) & 0x00FF;
        test_buffer[27] = color_temperature & 0x00FF;
        packet_len = 28;
      }

      zbGateway.sendCustomClusterCmd(
        _short_addr, _endpoint, TUYA_PRIVATE_CLUSTER_EF00, TUYA_REQUEST_CMD,
        ESP_ZB_ZCL_ATTR_TYPE_SET, packet_len, test_buffer, false);
    } return; // colour temperature already sent


    case Z2S_LIGHT_LEVEL_TUYA_GANG:

      sendTuyaGangBrightness(brightness);
    return;


    case Z2S_LIGHT_LEVEL_TUYA_F0: {

      uint16_t F0_brightness = mapFloat(brightness, 1, 100, 1, 1000);

      zbGateway.sendCustomClusterCmd(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_LEVEL_CONTROL, 0xF0,
        ESP_ZB_ZCL_ATTR_TYPE_U16, 2, (uint8_t *)&F0_brightness, false);
    } break;


    case Z2S_LIGHT_LEVEL_ZCL: {

      uint8_t level = mapFloat(brightness, 1, 100, 1, 254);
      zbGateway.sendLevelMoveToLevelCmd(_short_addr, _endpoint, level, 1);
    } break;


    default:
    break;
  }

  if (isCCTSupported())
    sendColorTemperatureToDevice(whiteTemperature);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::sendColorTemperatureToDevice(
  uint8_t whiteTemperature) {

  log_i("white temperature %u, cct mode %u, inverted %u", whiteTemperature,
        _profile.cct_mode, isColorTemperatureInverted());

  whiteTemperature = toDeviceCT(whiteTemperature);

  switch (_profile.cct_mode) {


    case Z2S_LIGHT_CCT_ZCL: {

      uint16_t color_temperature = mapFloat(
        whiteTemperature, 0, 100, _profile.warm_mireds, _profile.cool_mireds);

      zbGateway.sendColorMoveToColorTemperatureCmd(
        _short_addr, _endpoint, color_temperature, 1);
    } break;


    case Z2S_LIGHT_CCT_TUYA_E0: {

      uint16_t E0_color_temperature = mapFloat(whiteTemperature, 0, 100, 0, 1000);

      zbGateway.sendCustomClusterCmd(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 0xE0,
        ESP_ZB_ZCL_ATTR_TYPE_U16, 2, (uint8_t *)&E0_color_temperature, false);
    } break;


    case Z2S_LIGHT_CCT_TUYA_RGBWCT: {

      uint32_t dp_color_temperature = mapFloat(whiteTemperature, 0, 100, 0, 1000);

      sendTuyaRequestCmdEnum8(
        _short_addr, _endpoint, TUYA_RGBWCT_LED_EF00_MODE_DP, 0);
      sendTuyaRequestCmdValue32(
        _short_addr, _endpoint, TUYA_RGBWCT_LED_EF00_COLOR_TEMPERATURE_DP,
        dp_color_temperature);
    } break;


    default:
    break;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::syncDevice() {

  if (!Zigbee.started())
    return;

  // Tuya EF00 devices and devices that never answer: stop after 3 rounds
  if (!isZclDevice() || (_sync_attempts >= 3)) {

    log_i("sync done (%u attempts)", _sync_attempts);
    _fresh_start = false;

    if (_layout != Z2S_LightLayout::LEGACY_CCT)
      turnOnOff = isOn() ? 1 : 0;
    _lastServerMsgReceivedMs = 1;
    return;
  }

  _sync_attempts++;

  if (needsCapabilityDetection()) {

    log_i("reading light capabilities (colour temperature range, HS/XY)...");

    uint16_t attributes[3] = { 0x400A, 0x400B, 0x400C };

    zbGateway.sendAttributesRead(
      _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL, 3, 
      &attributes[0]);
  }

  uint8_t sync_counter = 0;

  if (_device_state == RGBCCT_STATE_UNKNOWN) {

    log_i("syncing light device state...");

    zbGateway.sendAttributeRead(
      _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
      ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, false);
  }
  else
    sync_counter++;

  // colour mode only matters when white and colour share the device
  bool need_color_mode = isRGBSupported() && isDimmerSupported();

  if (need_color_mode && (_device_color_mode == RGBCCT_COLOR_MODE_UNKNOWN)) {

    log_i("syncing light device color mode...");

    zbGateway.sendAttributeRead(
      _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_COLOR_CONTROL,
      ESP_ZB_ZCL_ATTR_COLOR_CONTROL_COLOR_MODE_ID, false);
  }
  else
    sync_counter++;

  if (_layout == Z2S_LightLayout::LEGACY_CCT)
    sync_counter = 2; // no on/off, nothing to wait for

  if (sync_counter == 2) {

    _fresh_start = false;
    log_i("sync done...");

    // push the stored Supla state to the device (as before)
    if (_layout != Z2S_LightLayout::LEGACY_CCT)
      turnOnOff = isOn() ? 1 : 0;
    _lastServerMsgReceivedMs = 1;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::ping() {

  if (!Zigbee.started())
    return;

  _fresh_start = false;

  if (!isZclDevice()) {

    // Tuya LED controllers (GL-SPI-206P): a status query - answered by the
    // MCU with all its DPs, so Supla follows what the controller really does
    // (e.g. off after a power cut). One frame per keepalive, no burst
    if (isTuyaLEDController()) {
      noteTuyaTx();
      sendTuyaQueryCmd(_short_addr, _endpoint);
      return;
    }

    // answered by the Zigbee module of Tuya devices - no MCU traffic
    zbGateway.sendAttributeRead(
      _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_BASIC,
      ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID);
    return;
  }

  zbGateway.sendAttributeRead(
    _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
    ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, false);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::turnOn() {

  if (isRGBSupported() && (_last_active_rgb || !isDimmerSupported()))
    turnOnRGB();
  else
    turnOnDimmer();
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::turnOnRGB() {

  if (!isRGBSupported() || (_colorBrightness > 0))
    return;

  if ((_red == 0) && (_green == 0) && (_blue == 0)) {

    if ((_last_red > 0) || (_last_green > 0) || (_last_blue > 0)) {
      _red = _last_red;
      _green = _last_green;
      _blue = _last_blue;
    }
    else
      _green = 255;
  }

  applyTarget(
    -1, -1, -1, (_last_colorBrightness > 0) ? _last_colorBrightness : 100,
    -1, -1);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::turnOnDimmer() {

  if (!isDimmerSupported() || (_brightness > 0))
    return;

  applyTarget(
    -1, -1, -1, -1, (_last_brightness > 0) ? _last_brightness : 100,
    (_whiteTemperature == 0) ? _last_whiteTemperature : -1);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::turnOff() {

  if (isOn())
    applyTarget(-1, -1, -1, 0, 0, -1);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::toggle() {

  if (isOn())
    turnOff();
  else
    turnOn();
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setDimmerBrightness(
  uint8_t brightness) {

  if (brightness > 100)
    brightness = 100;

  applyTarget(-1, -1, -1, -1, brightness, -1, false, true);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setRGBColor(
  uint8_t red, uint8_t green, uint8_t blue, int16_t color_brightness) {

  if (!isRGBSupported())
    return;

  if (color_brightness > 100)
    color_brightness = 100;

  if (color_brightness <= 0)
    color_brightness = (_colorBrightness > 0) ? -1 :
      ((_last_colorBrightness > 0) ? _last_colorBrightness : 100);

  applyTarget(red, green, blue, color_brightness, -1, -1, false, true);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setColorBrightness(
  uint8_t color_brightness) {

  if (!isRGBSupported())
    return;

  if (color_brightness > 100)
    color_brightness = 100;

  if ((color_brightness > 0) && (_colorBrightness == 0) &&
      (_red == 0) && (_green == 0) && (_blue == 0)) {

    // colour off and no colour stored yet - the last one, or green
    if ((_last_red > 0) || (_last_green > 0) || (_last_blue > 0)) {
      _red = _last_red;
      _green = _last_green;
      _blue = _last_blue;
    }
    else
      _green = 255;
  }

  applyTarget(-1, -1, -1, color_brightness, -1, -1, false, true);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::onRegistered(
  Supla::Protocol::SuplaSrpc *suplaSrpc) {

  Supla::ChannelElement::onRegistered(suplaSrpc);

  log_i("Function is %lu", channel.getDefaultFunction());
}

/*****************************************************************************/

Supla::ApplyConfigResult Supla::Control::Z2S_RGBCCTInterface::applyChannelConfig(
    TSD_ChannelConfig *result, bool local) {

  (void)(result);
  (void)(local);

  log_i("applyChannelConfig - Function is %lu", channel.getDefaultFunction());

  bool stateChanged = false;

  if (!isRGBSupported() && (_colorBrightness > 0)) {

    log_i("RGB no longer supported by function - switching RGB OFF");
    _last_red = _red;
    _last_green = _green;
    _last_blue = _blue;
    _last_colorBrightness = _colorBrightness;
    _colorBrightness = 0;
    stateChanged = true;
  }

  if (!isDimmerSupported() && (_brightness > 0)) {

    log_i("Dimmer no longer supported by function - switching Dimmer OFF");
    _last_brightness = _brightness;
    _last_whiteTemperature = _whiteTemperature;
    _brightness = 0;
    _whiteTemperature = 0;
    stateChanged = true;
  }

  if (!isCCTSupported() && (_layout != Z2S_LightLayout::LEGACY_CCT) &&
      (_whiteTemperature > 0)) {

    log_i("CCT no longer supported by function - resetting whiteTemperature");
    _last_whiteTemperature = _whiteTemperature;
    _whiteTemperature = 0;
    stateChanged = true;
  }

  if (stateChanged) {

    turnOnOff = isOn() ? 2 : 0;
    _lastServerMsgReceivedMs = 1;
    Supla::Storage::ScheduleSave(5000, 2000);
  }

  return ApplyConfigResult::Success;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::iterateBrightnessAdjustment() {

  if (!_adjust_mode || (millis() - _last_adjust_ms < 500))
    return;

  _last_adjust_ms = millis();

  int16_t brightness = -1;
  int16_t colorBrightness = -1;

  if ((_adjust_mode & 0x01) && isDimmerSupported()) {

    int16_t value = (_brightness == 0) ? 5 : _brightness +
      10 * _adjust_dir_dimmer;

    if (value >= 100) { value = 100; _adjust_dir_dimmer = -1; }
    if (value <= 5)   { value = 5;   _adjust_dir_dimmer = 1; }
    brightness = value;
  }

  if ((_adjust_mode & 0x02) && isRGBSupported() && (brightness < 0)) {

    int16_t value = (_colorBrightness == 0) ? 5 : _colorBrightness +
      10 * _adjust_dir_rgb;

    if (value >= 100) { value = 100; _adjust_dir_rgb = -1; }
    if (value <= 5)   { value = 5;   _adjust_dir_rgb = 1; }
    colorBrightness = value;
  }

  if ((brightness >= 0) || (colorBrightness >= 0))
    applyTarget(-1, -1, -1, colorBrightness, brightness, -1, false, true);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::iterateAlways() {

  if (_fresh_start && ((millis() - _last_sync_ms) > 5000)) {

    _last_sync_ms = millis();
    syncDevice();
    return;
  }

  iterateBrightnessAdjustment();

  // Tuya LED controllers (GL-SPI-206P) are not synced at start (nothing is
  // pushed, so a running music mode or scene survives a gateway restart) -
  // ask once for their state: the reports (DP 1/2/3/4/61) update Supla and
  // the music-mode tracking; no answer (offline) = Supla keeps its state
  if (_tuya_query_due_ms && Zigbee.started() &&
      ((int32_t)(millis() - _tuya_query_due_ms) >= 0)) {

    _tuya_query_due_ms = 0;
    log_i("light %d: Tuya status query (MCU power-up)", getChannelNumber());
    noteTuyaTx();
    sendTuyaQueryCmd(_short_addr, _endpoint);
  }

  if (!_tuya_status_queried && isTuyaLEDController() && Zigbee.started() &&
      (millis() > Z2S_TUYA_STATUS_QUERY_DELAY_MS)) {

    _tuya_status_queried = true;
    log_i("light %d: Tuya status query", getChannelNumber());
    noteTuyaTx();
    sendTuyaQueryCmd(_short_addr, _endpoint);
  }

  if (_detect_store_ms && (millis() - _detect_store_ms > 2000)) {

    _detect_store_ms = 0;
    storeDetectedCapabilities();
  }

  if (_music_send_ms && (millis() - _music_send_ms >
      ((getTuyaSendGapMs() > Z2S_MUSIC_DATA_DELAY_MS) ?
        getTuyaSendGapMs() : Z2S_MUSIC_DATA_DELAY_MS))) {

    _music_send_ms = 0;

    if (Zigbee.started())
      sendMusicMode(_music_pending_mode, getMusicSensitivity());
  }

  if (_resend_ct) {

    _resend_ct = false;

    // only when the white part is on - otherwise it is used at next turn on
    if (Zigbee.started() && hasColorTemperature() &&
        ((_brightness > 0) || (_layout == Z2S_LightLayout::LEGACY_CCT))) {

      _last_send_ms = millis() | 1;
      noteTuyaTx();
      sendColorTemperatureToDevice(
        (_layout == Z2S_LightLayout::LEGACY_CCT) ? _brightness :
                                                   _whiteTemperature);
    }
  }

  // Tuya LED controller: the change held by the send gap - now the newest
  // state (everything in between merged into one frame)
  if (_tuya_send_pending &&
      (millis() - _tuya_last_tx_ms >= getTuyaSendGapMs())) {

    _tuya_send_pending = false;
    log_i("light %d: held Tuya send", getChannelNumber());
    sendValueToDevice(
      _red, _green, _blue, _colorBrightness, _brightness, _whiteTemperature);
  }

  if ((_lastServerMsgReceivedMs != 0) &&
      (millis() - _lastServerMsgReceivedMs >= 400)) {

    _lastServerMsgReceivedMs = 0;
    _lastDeviceMsgReceivedMs = 0;

    log_i(
      "[S] red %d, green %d, blue %d, color brightness %d, brightness %d, "
      "whiteTemperature %d", _red, _green, _blue, _colorBrightness,
      _brightness, _whiteTemperature);

    channel.setNewValue(
      _red, _green, _blue, _colorBrightness, _brightness,
      (_layout == Z2S_LightLayout::LEGACY_CCT) ? 0 : _whiteTemperature);

    Supla::Storage::ScheduleSave(5000, 2000);

    requestDeviceSend();
  }

  if ((_lastDeviceMsgReceivedMs != 0) &&
      (millis() - _lastDeviceMsgReceivedMs >= 400)) {

    _lastDeviceMsgReceivedMs = 0;

    log_i(
      "[D] red %d, green %d, blue %d, color brightness %d, brightness %d, "
      "whiteTemperature %d", _red, _green, _blue, _colorBrightness,
      _brightness, _whiteTemperature);

    channel.setNewValue(
      _red, _green, _blue, _colorBrightness, _brightness,
      (_layout == Z2S_LightLayout::LEGACY_CCT) ? 0 : _whiteTemperature);

    Supla::Storage::ScheduleSave(5000, 2000);
  }

  if (getKeepAliveMs() && ((millis() - _last_ping_ms) > getKeepAliveMs())) {

    _last_seen_ms = getZbDeviceLastSeenMs();

    if ((millis() - _last_seen_ms) > getKeepAliveMs()) {
      ping();
      _last_ping_ms = millis();
    }
    else {
      _last_ping_ms = _last_seen_ms;
      if (!channel.isStateOnline())
        channel.setStateOnline();
    }
  }

  if (getTimeoutMs() && channel.isStateOnline() &&
      ((millis() - _last_seen_ms) > getTimeoutMs())) {

    _last_seen_ms = getZbDeviceLastSeenMs();

    if ((millis() - _last_seen_ms) > getTimeoutMs())
      channel.setStateOffline();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::increaseBrightness(
  int8_t add_to_brightness) {

  if (!isDimmerSupported())
    return;

  int16_t new_brightness = _brightness + add_to_brightness;

  if (new_brightness < 0) new_brightness = 0;
  if (new_brightness > 100) new_brightness = 100;

  // option: dimming never switches the light off (old CCT-only channels:
  // the value is the colour temperature, 0 is valid there)
  if ((add_to_brightness < 0) && (_brightness > 0) && (new_brightness < 1) &&
      !isLegacyCCT() && isDimStoppingAtMin())
    new_brightness = 1;

  applyTarget(-1, -1, -1, -1, new_brightness, -1);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::increaseColorBrightness(
  int8_t add_to_color_brightness) {

  if (!isRGBSupported())
    return;

  if (_colorBrightness == 0) {

    // colour off: brighten = turn colour on at the step (like white does),
    // dim = nothing to do
    if (add_to_color_brightness <= 0)
      return;

    if ((_red == 0) && (_green == 0) && (_blue == 0)) {

      if ((_last_red > 0) || (_last_green > 0) || (_last_blue > 0)) {
        _red = _last_red;
        _green = _last_green;
        _blue = _last_blue;
      }
      else
        _green = 255;
    }
  }

  int16_t new_color_brightness = _colorBrightness + add_to_color_brightness;

  if (new_color_brightness < 0) new_color_brightness = 0;
  if (new_color_brightness > 100) new_color_brightness = 100;

  if ((add_to_color_brightness < 0) && (_colorBrightness > 0) &&
      (new_color_brightness < 1) && isDimStoppingAtMin())
    new_color_brightness = 1;

  applyTarget(-1, -1, -1, new_color_brightness, -1, -1);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::increaseActiveBrightness(
  int8_t add_to_brightness) {

  // white and colour are never on together (see applyTarget)
  if (_colorBrightness > 0)
    increaseColorBrightness(add_to_brightness);
  else if ((_brightness > 0) || isDimmerSupported())
    increaseBrightness(add_to_brightness);
  else
    increaseColorBrightness(add_to_brightness);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::changeHue(int16_t add_to_hue) {

  if (!isRGBSupported() || (_colorBrightness == 0)) {

    log_i("light %d: hue change ignored - colour is off", getChannelNumber());
    return;
  }

  float hue, saturation;
  getHueSaturation(hue, saturation);

  hue += (float)add_to_hue / 360.0f;
  hue -= floorf(hue); // wrap 0..1

  applyHueSaturation(hue, saturation);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::changeSaturation(
  int16_t add_to_saturation) {

  if (!isRGBSupported() || (_colorBrightness == 0)) {

    log_i("light %d: saturation change ignored - colour is off", 
          getChannelNumber());
    return;
  }

  float hue, saturation;
  getHueSaturation(hue, saturation);

  saturation += (float)add_to_saturation / 100.0f;

  if (saturation < 0.0f) saturation = 0.0f;
  if (saturation > 1.0f) saturation = 1.0f;

  applyHueSaturation(hue, saturation);
}

/*****************************************************************************/

bool Supla::Control::Z2S_RGBCCTInterface::profileSendsXY() const {

  switch (_profile.color_mode) {

    case Z2S_COLOR_XY_RGB:
    case Z2S_COLOR_HS_XY_RGB:
    case Z2S_TUYA_COLOR_XY_RGB:
    case Z2S_TUYA_COLOR_HS_XY_RGB:
    case Z2S_PHILIPS_COLOR_XY_RGB:
    case Z2S_PHILIPS_COLOR_HS_XY_RGB:
      return true;

    default:
      return false;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::applyDeviceColor(
  float red, float green, float blue) {

  uint8_t r = constrain(lroundf(red * 255), 0, 255);
  uint8_t g = constrain(lroundf(green * 255), 0, 255);
  uint8_t b = constrain(lroundf(blue * 255), 0, 255);

  // a report of the colour we already have comes back slightly different
  // (ZCL hue/saturation 0..254, Tuya 0..360/0..1000, XY) - keep Supla's
  // exact value then, so it never drifts and small steps aren't undone
  // reports are at full value (brightness is separate), Supla's colour may
  // not be (e.g. 200,0,0) - compare both at full value
  auto same_colour = [](uint8_t r1, uint8_t g1, uint8_t b1,
                        uint8_t r2, uint8_t g2, uint8_t b2) {
    int max2 = r2;
    if (g2 > max2) max2 = g2;
    if (b2 > max2) max2 = b2;
    if (max2 == 0)
      return false;
    int r2f = (r2 * 255 + max2 / 2) / max2;
    int g2f = (g2 * 255 + max2 / 2) / max2;
    int b2f = (b2 * 255 + max2 / 2) / max2;
    return (abs((int)r1 - r2f) <= Z2S_DEVICE_COLOR_TOLERANCE) &&
           (abs((int)g1 - g2f) <= Z2S_DEVICE_COLOR_TOLERANCE) &&
           (abs((int)b1 - b2f) <= Z2S_DEVICE_COLOR_TOLERANCE);
  };

  if ((_colorBrightness > 0) ? same_colour(r, g, b, _red, _green, _blue) :
      same_colour(r, g, b, _last_red, _last_green, _last_blue))
    return;

  if (_colorBrightness > 0) {
    _red = r; _green = g; _blue = b;
    markDeviceUpdate();
  }
  else {
    _last_red = r; _last_green = g; _last_blue = b;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::getHueSaturation(
  float &hue, float &saturation) {

  // still the colour of the last hue/saturation action - exact values
  if ((_red == _hs_red) && (_green == _hs_green) && (_blue == _hs_blue)) {

    hue = _hs_hue;
    saturation = _hs_saturation;
    return;
  }

  ColorRGB rgb = { (float)_red / 255, (float)_green / 255, 
                   (float)_blue / 255 };
  ColorHSV hsv = rgbToHsv(rgb);

  // white has no hue - use the last one, so going back to colours
  // doesn't always start from red
  hue = (hsv.m_s > 0.0f) ? hsv.m_h : _last_hue;
  saturation = hsv.m_s;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::applyHueSaturation(
  float hue, float saturation) {

  if (saturation > 0.0f)
    _last_hue = hue;

  // Supla keeps colours at full value, brightness is separate
  ColorHSV hsv = { hue, saturation, 1.0f };
  ColorRGB rgb = hsvToRgb(hsv);

  int16_t red   = constrain(lroundf(rgb.m_r * 255), 0, 255);
  int16_t green = constrain(lroundf(rgb.m_g * 255), 0, 255);
  int16_t blue  = constrain(lroundf(rgb.m_b * 255), 0, 255);

  _hs_hue = hue;
  _hs_saturation = saturation;
  _hs_red = red;
  _hs_green = green;
  _hs_blue = blue;

  log_i("light %d: hue %u, saturation %u -> red %d, green %d, blue %d",
        getChannelNumber(), (uint16_t)lroundf(hue * 360), 
        (uint16_t)lroundf(saturation * 100), red, green, blue);

  applyTarget(red, green, blue, -1, -1, -1);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::switchWhiteRGB() {

  // both parts are needed to switch between them
  if (!isRGBSupported() || !isDimmerSupported())
    return;

  if (_colorBrightness > 0)
    turnOnDimmer();       // switches colour off (applyTarget)
  else if (_brightness > 0)
    turnOnRGB();          // switches white off
  else if (_last_active_rgb)
    turnOnDimmer();       // off: the other part than last time
  else
    turnOnRGB();
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setSingleColorPart(uint8_t part) {

  if (!isRGBSupported() || (part > 2))
    return;

  // current colour, or the stored one when the colour part is off
  uint8_t current[3] = {
    (_colorBrightness > 0) ? _red : _last_red,
    (_colorBrightness > 0) ? _green : _last_green,
    (_colorBrightness > 0) ? _blue : _last_blue };

  uint8_t rgb[3] = { 0, 0, 0 };

  // keep the value of the selected part - full when it was 0 (e.g. SET RED
  // on pure blue), otherwise the result would be black
  rgb[part] = current[part] ? current[part] : 255;

  log_i("light %d: single colour part %u -> red %u, green %u, blue %u",
        getChannelNumber(), part, rgb[0], rgb[1], rgb[2]);

  if (_colorBrightness > 0) {

    applyTarget(rgb[0], rgb[1], rgb[2], -1, -1, -1);
    return;
  }

  // colour off - like SET RGB WITHOUT TURN ON: used at the next colour on
  _red = _last_red = rgb[0];
  _green = _last_green = rgb[1];
  _blue = _last_blue = rgb[2];
  _lastDeviceMsgReceivedMs = millis() | 1; // channel value only
}

/*****************************************************************************/

uint8_t Supla::Control::Z2S_RGBCCTInterface::getColorTemperaturePct() {

  // old CCT-only channel: the slider is the colour temperature
  if (_layout == Z2S_LightLayout::LEGACY_CCT)
    return _brightness;

  return (_brightness > 0) ? _whiteTemperature : _last_whiteTemperature;
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::setColorTemperaturePct(
  int16_t color_temperature) {

  if (!hasColorTemperature())
    return;

  if (color_temperature < 0) color_temperature = 0;
  if (color_temperature > 100) color_temperature = 100;

  log_i("light %d: colour temperature %d%%", getChannelNumber(), 
        color_temperature);

  // the normal path - ZCL mireds (user range too), Tuya E0 / EF00 DP 4 and
  // the invert option are all handled in sendColorTemperatureToDevice()
  if (_layout == Z2S_LightLayout::LEGACY_CCT) {

    applyTarget(-1, -1, -1, -1, color_temperature, -1);
    return;
  }

  if (_brightness > 0) {

    applyTarget(-1, -1, -1, -1, -1, color_temperature);
    return;
  }

  // white off (colour on or light off) - used at the next white on, no mode
  // switch (like SET RED with the colour off)
  _whiteTemperature = _last_whiteTemperature = color_temperature;
  _lastDeviceMsgReceivedMs = millis() | 1; // channel value only
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::nextColorTemperaturePreset() {

  // warm -> neutral -> cool -> warm; from anywhere in between: the next
  // preset towards cool
  static constexpr uint8_t presets[] = { 0, 50, 100 };

  uint8_t current = getColorTemperaturePct();
  uint8_t next = presets[0];

  for (uint8_t preset : presets) {

    if (preset > current) {
      next = preset;
      break;
    }
  }

  setColorTemperaturePct(next);
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::activateMusicMode(uint8_t mode_id) {

  if (!isTuyaLEDController()) {

    log_i("light %d: music mode not supported", getChannelNumber());
    return;
  }

  if (mode_id > 5)
    mode_id = 0;

  // already on in music mode - the programme alone (like Z2M)
  if (_music_active && isOn()) {

    if (sendMusicMode(mode_id, getMusicSensitivity()))
      setCurrentMusicModeId(mode_id);
    return;
  }

  // off or another mode: on + music mode now, programme a moment later
  // (iterateAlways) - in one frame the controller ignores the programme
  if (sendMusicPrepare()) {

    _music_pending_mode = mode_id;
    _music_send_ms = millis() | 1;
    _music_active = true;
    setCurrentMusicModeId(mode_id);
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_RGBCCTInterface::handleAction(
  int event, int action) {

  (void)(event);

  switch (action) {


    case TURN_ON:

      if (!isOn())
        turnOn();
    break;


    case TURN_OFF:

      if (isOn())
        turnOff();
    break;


    case TOGGLE:

      toggle();
    break;


    case DIM_W:

      increaseBrightness(-10);
    break;


    case BRIGHTEN_W:

      increaseBrightness(10);
    break;


    case DIM_RGB:

      increaseColorBrightness(-10);
    break;


    case BRIGHTEN_RGB:

      increaseColorBrightness(10);
    break;


    case DIM_ALL:

      increaseActiveBrightness(-10);
    break;


    case BRIGHTEN_ALL:

      increaseActiveBrightness(10);
    break;


    case TURN_ON_W:

      turnOnDimmer();
    break;


    case TURN_OFF_W:

      if (_brightness > 0)
        applyTarget(-1, -1, -1, -1, 0, -1);
    break;


    case TOGGLE_W:

      if (_brightness > 0)
        applyTarget(-1, -1, -1, -1, 0, -1);
      else
        turnOnDimmer();
    break;


    case TURN_ON_RGB:

      turnOnRGB();
    break;


    case TURN_OFF_RGB:

      if (_colorBrightness > 0)
        applyTarget(-1, -1, -1, 0, -1, -1);
    break;


    case TOGGLE_RGB:

      if (_colorBrightness > 0)
        applyTarget(-1, -1, -1, 0, -1, -1);
      else
        turnOnRGB();
    break;


    case Z2S_SUPLA_ACTION_ACTIVATE_NEXT_SCENE: {

      if (!isTuyaLEDController())
        break;

      uint8_t next_scene_id = (getCurrentSceneId() < 15) ?
        (getCurrentSceneId()) + 1 : 0;

      if (sendSceneById(next_scene_id))
        setCurrentSceneId(next_scene_id);
    } break;


    case Z2S_SUPLA_ACTION_ACTIVATE_PREV_SCENE: {

      if (!isTuyaLEDController())
        break;

      uint8_t prev_scene_id = (getCurrentSceneId() > 0) ?
        (getCurrentSceneId() - 1) : 15;

      if (sendSceneById(prev_scene_id))
        setCurrentSceneId(prev_scene_id);
    } break;


    case Z2S_SUPLA_ACTION_SWITCH_WHITE_RGB:

      switchWhiteRGB();
    break;


    case Z2S_SUPLA_ACTION_SET_RED:

      setSingleColorPart(0);
    break;


    case Z2S_SUPLA_ACTION_SET_GREEN:

      setSingleColorPart(1);
    break;


    case Z2S_SUPLA_ACTION_SET_BLUE:

      setSingleColorPart(2);
    break;


    case Z2S_SUPLA_ACTION_NEXT_COLOR_TEMPERATURE_PRESET:

      nextColorTemperaturePreset();
    break;


    // one button: music not playing -> starts with the remembered programme,
    // playing -> next / previous programme
    case Z2S_SUPLA_ACTION_ACTIVATE_NEXT_MUSIC_MODE: {

      uint8_t music_mode_id = getCurrentMusicModeId();

      if (music_mode_id > 5)
        music_mode_id = 0;
      else if (_music_active && isOn())
        music_mode_id = (music_mode_id < 5) ? music_mode_id + 1 : 0;

      activateMusicMode(music_mode_id);
    } break;


    case Z2S_SUPLA_ACTION_ACTIVATE_PREV_MUSIC_MODE: {

      uint8_t music_mode_id = getCurrentMusicModeId();

      if (music_mode_id > 5)
        music_mode_id = 0;
      else if (_music_active && isOn())
        music_mode_id = (music_mode_id > 0) ? music_mode_id - 1 : 5;

      activateMusicMode(music_mode_id);
    } break;
  }

  if ((action >= Z2S_SUPLA_ACTION_BRIGHTEN_W_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_BRIGHTEN_W_WITH_STEP_LAST_ACTION)) {

    int16_t add_to_brightness = action -
      Z2S_SUPLA_ACTION_BRIGHTEN_W_WITH_STEP_FIRST_ACTION;

    increaseBrightness(add_to_brightness);
  }

  if ((action >= Z2S_SUPLA_ACTION_DIM_W_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_DIM_W_WITH_STEP_LAST_ACTION)) {

    int16_t add_to_brightness = -1 * (action -
      Z2S_SUPLA_ACTION_DIM_W_WITH_STEP_FIRST_ACTION);

    increaseBrightness(add_to_brightness);
  }

  if ((action >= Z2S_SUPLA_ACTION_BRIGHTEN_RGB_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_BRIGHTEN_RGB_WITH_STEP_LAST_ACTION))
    increaseColorBrightness(
      action - Z2S_SUPLA_ACTION_BRIGHTEN_RGB_WITH_STEP_FIRST_ACTION);

  if ((action >= Z2S_SUPLA_ACTION_DIM_RGB_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_DIM_RGB_WITH_STEP_LAST_ACTION))
    increaseColorBrightness(
      -1 * (action - Z2S_SUPLA_ACTION_DIM_RGB_WITH_STEP_FIRST_ACTION));

  if ((action >= Z2S_SUPLA_ACTION_HUE_UP_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_HUE_UP_WITH_STEP_LAST_ACTION))
    changeHue(action - Z2S_SUPLA_ACTION_HUE_UP_WITH_STEP_FIRST_ACTION);

  if ((action >= Z2S_SUPLA_ACTION_HUE_DOWN_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_HUE_DOWN_WITH_STEP_LAST_ACTION))
    changeHue(-1 * (action - Z2S_SUPLA_ACTION_HUE_DOWN_WITH_STEP_FIRST_ACTION));

  if ((action >= Z2S_SUPLA_ACTION_SATURATION_UP_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_SATURATION_UP_WITH_STEP_LAST_ACTION))
    changeSaturation(
      action - Z2S_SUPLA_ACTION_SATURATION_UP_WITH_STEP_FIRST_ACTION);

  if ((action >= Z2S_SUPLA_ACTION_SATURATION_DOWN_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_SATURATION_DOWN_WITH_STEP_LAST_ACTION))
    changeSaturation(
      -1 * (action - Z2S_SUPLA_ACTION_SATURATION_DOWN_WITH_STEP_FIRST_ACTION));

  if ((action >= Z2S_SUPLA_ACTION_BRIGHTEN_ACTIVE_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_BRIGHTEN_ACTIVE_WITH_STEP_LAST_ACTION))
    increaseActiveBrightness(
      action - Z2S_SUPLA_ACTION_BRIGHTEN_ACTIVE_WITH_STEP_FIRST_ACTION);

  if ((action >= Z2S_SUPLA_ACTION_DIM_ACTIVE_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_DIM_ACTIVE_WITH_STEP_LAST_ACTION))
    increaseActiveBrightness(
      -1 * (action - Z2S_SUPLA_ACTION_DIM_ACTIVE_WITH_STEP_FIRST_ACTION));

  // Supla scale: 0 = warm, 100 = cool
  if ((action >= Z2S_SUPLA_ACTION_WARMER_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_WARMER_WITH_STEP_LAST_ACTION))
    setColorTemperaturePct(getColorTemperaturePct() - 
      (action - Z2S_SUPLA_ACTION_WARMER_WITH_STEP_FIRST_ACTION));

  if ((action >= Z2S_SUPLA_ACTION_COOLER_WITH_STEP_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_COOLER_WITH_STEP_LAST_ACTION))
    setColorTemperaturePct(getColorTemperaturePct() + 
      (action - Z2S_SUPLA_ACTION_COOLER_WITH_STEP_FIRST_ACTION));

  if ((action >= Z2S_SUPLA_ACTION_SET_BRIGHTNESS_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_SET_BRIGHTNESS_LAST_ACTION) &&
      isDimmerSupported())
    setDimmerBrightness(
      action - Z2S_SUPLA_ACTION_SET_BRIGHTNESS_FIRST_ACTION);

  if ((action >= Z2S_SUPLA_ACTION_SET_COLOR_TEMPERATURE_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_SET_COLOR_TEMPERATURE_LAST_ACTION))
    setColorTemperaturePct(
      action - Z2S_SUPLA_ACTION_SET_COLOR_TEMPERATURE_FIRST_ACTION);

  if ((action >= Z2S_SUPLA_ACTION_ACTIVATE_MUSIC_MODE_FIRST_ACTION) &&
      (action <= Z2S_SUPLA_ACTION_ACTIVATE_MUSIC_MODE_LAST_ACTION))
    activateMusicMode(action - Z2S_SUPLA_ACTION_ACTIVATE_MUSIC_MODE_FIRST_ACTION);
}

/*****************************************************************************/

bool Supla::Control::Z2S_RGBCCTInterface::sendSceneById(
  uint8_t scene_id) {

  // a scene leaves music mode (and cancels a pending programme) and
  // replaces a change held by the send gap
  _music_active = false;
  _music_send_ms = 0;
  _tuya_send_pending = false;


  const uint8_t *scene_data = nullptr;
  uint8_t scene_len = 0;

  if (scene_id < 16) {

    scene_data = GL_SPI_SCENES[scene_id].data;
    scene_len  = GL_SPI_SCENES[scene_id].len;
  } 
  else {
    
    for (uint8_t i = 0; i < 16; i++) {
      
      if (GL_SPI_SCENES[i].data[1] == scene_id) {
        scene_data = GL_SPI_SCENES[i].data;
        scene_len  = GL_SPI_SCENES[i].len;
        break;
      }
    }
  }

  if (!scene_data || scene_len == 0) {
    return false; 
  }

  uint8_t test_buffer[40];
  uint16_t seq_num = random() & 0xFFFF;

  test_buffer[0] = (seq_num >> 8) & 0x00FF;
  test_buffer[1] = seq_num & 0x00FF;


  test_buffer[2] = 0x01;              
  test_buffer[3] = TUYA_DP_TYPE_BOOL; 
  test_buffer[4] = 0x00;
  test_buffer[5] = 0x01;              
  test_buffer[6] = 0x01;              

  test_buffer[7]  = 0x02;              
  test_buffer[8]  = TUYA_DP_TYPE_ENUM; 
  test_buffer[9]  = 0x00;
  test_buffer[10] = 0x01;              
  test_buffer[11] = 0x02;              

  test_buffer[12] = 51;                
  test_buffer[13] = TUYA_DP_TYPE_RAW;  
  test_buffer[14] = 0x00;
  test_buffer[15] = scene_len;        

  memcpy(&test_buffer[16], scene_data, scene_len);

  uint16_t total_len = 16 + scene_len;

  noteTuyaTx();
  zbGateway.sendCustomClusterCmd(
    _short_addr, _endpoint, TUYA_PRIVATE_CLUSTER_EF00, TUYA_REQUEST_CMD, 
    ESP_ZB_ZCL_ATTR_TYPE_SET, total_len, test_buffer, false);

  return true;
}

/*****************************************************************************/

bool Supla::Control::Z2S_RGBCCTInterface::sendMusicPrepare() {

  // DP 1 on + DP 2 = 3 (music)
  uint8_t test_buffer[12];
  uint16_t seq_num = random() & 0xFFFF;

  test_buffer[0] = (seq_num >> 8) & 0x00FF;
  test_buffer[1] = seq_num & 0x00FF;

  test_buffer[2] = 0x01;
  test_buffer[3] = TUYA_DP_TYPE_BOOL;
  test_buffer[4] = 0x00;
  test_buffer[5] = 0x01;
  test_buffer[6] = 0x01;

  test_buffer[7]  = 0x02;
  test_buffer[8]  = TUYA_DP_TYPE_ENUM;
  test_buffer[9]  = 0x00;
  test_buffer[10] = 0x01;
  test_buffer[11] = 0x03;

  // replaces a change held by the send gap
  _tuya_send_pending = false;
  noteTuyaTx();
  zbGateway.sendCustomClusterCmd(
    _short_addr, _endpoint, TUYA_PRIVATE_CLUSTER_EF00, TUYA_REQUEST_CMD,
    ESP_ZB_ZCL_ATTR_TYPE_SET, sizeof(test_buffer), test_buffer, false);

  return true;
}

/*****************************************************************************/

bool Supla::Control::Z2S_RGBCCTInterface::sendMusicMode(
  uint8_t mode_id, uint8_t sensitivity, bool with_on_and_mode) {

  if (mode_id >= 6) {
    return false; 
  }

  if (sensitivity < 1)   sensitivity = 1;
  if (sensitivity > 100) sensitivity = 100;

  uint8_t test_buffer[47];
  uint16_t seq_num = random() & 0xFFFF;

  test_buffer[0] = (seq_num >> 8) & 0x00FF;
  test_buffer[1] = seq_num & 0x00FF;

  uint8_t pos = 2;

  if (with_on_and_mode) {

    test_buffer[pos++] = 0x01;              // DP 1 on
    test_buffer[pos++] = TUYA_DP_TYPE_BOOL;
    test_buffer[pos++] = 0x00;
    test_buffer[pos++] = 0x01;
    test_buffer[pos++] = 0x01;

    test_buffer[pos++] = 0x02;              // DP 2 = 3 music
    test_buffer[pos++] = TUYA_DP_TYPE_ENUM;
    test_buffer[pos++] = 0x00;
    test_buffer[pos++] = 0x01;
    test_buffer[pos++] = 0x03;
  }

  test_buffer[pos++] = 52;                  // DP 52 programme
  test_buffer[pos++] = TUYA_DP_TYPE_RAW;
  test_buffer[pos++] = 0x00;
  test_buffer[pos++] = 31;

  uint8_t *dp52_payload = &test_buffer[pos];
  memcpy(dp52_payload, GL_SPI_MUSIC_BASE, 31);
  pos += 31;

  dp52_payload[2] = GL_SPI_MUSIC_MODES[mode_id].byte2;
  dp52_payload[3] = GL_SPI_MUSIC_MODES[mode_id].byte3;
  dp52_payload[5] = sensitivity;

  uint8_t c_val = GL_SPI_MUSIC_MODES[mode_id].color_val;
  if (c_val != 0x64) {
    dp52_payload[12] = c_val;
    dp52_payload[15] = c_val;
    dp52_payload[18] = c_val;
    dp52_payload[21] = c_val;
    dp52_payload[24] = c_val;
    dp52_payload[27] = c_val;
  }

  _tuya_send_pending = false;
  noteTuyaTx();
  zbGateway.sendCustomClusterCmd(
    _short_addr, _endpoint, TUYA_PRIVATE_CLUSTER_EF00, TUYA_REQUEST_CMD, 
    ESP_ZB_ZCL_ATTR_TYPE_SET, pos, test_buffer, false);

  return true;
}

/*****************************************************************************/
