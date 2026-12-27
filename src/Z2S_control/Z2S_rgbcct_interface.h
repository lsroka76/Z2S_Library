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

#ifndef SRC_SUPLA_CONTROL_Z2S_RGBCCT_INTERFACE_H_
#define SRC_SUPLA_CONTROL_Z2S_RGBCCT_INTERFACE_H_

/*
  One light class for every Zigbee light (dimmer, CCT, RGB, RGBCCT, Tuya
  wall dimmer). Which parts are active follows the Supla channel function
  (DIMMER, DIMMER_CCT, RGBLIGHTING, DIMMERANDRGBLIGHTING, DIMMER_CCT_AND_RGB);
  how each part is sent to the device follows the light profile
  (Z2S_LIGHT_PROFILES in z2s_devices_database.h, chosen per device entity
  or per device desc - see z2s_device_rgbcct.cpp).

  Layouts keep channels created by older versions working unchanged - same
  Supla channel type and the same number of saved-state bytes, so the
  Cloud channels and the saved channel states stay valid:

    RGBCCT             SUPLA_CHANNELTYPE_DIMMERANDRGBLED, 12 state bytes
                       (all new pairings)
    LEGACY_DIMMER      SUPLA_CHANNELTYPE_DIMMER, slider = brightness, 4 B
    LEGACY_CCT         SUPLA_CHANNELTYPE_DIMMER, slider = colour temp., 4 B
    LEGACY_DIMMER_CCT  SUPLA_CHANNELTYPE_DIMMER with DIMMER_CCT, 4 B
    LEGACY_RGB         SUPLA_CHANNELTYPE_RGBLEDCONTROLLER, 0 B
    LEGACY_TUYA_GANG   SUPLA_CHANNELTYPE_DIMMER, Tuya 2-gang dimmer, 0 B
*/

#include <supla/action_handler.h>
#include <Z2S_custom_actions_events.h>
#include <supla/channel_element.h>

#include "ZigbeeGateway.h"
#include "TuyaDatapoints.h"
#include "Z2S_common.h"
#include "Z2S_light_defs.h"
#include "Z2S_sdk_features.h"

/*****************************************************************************/

// protocol constants and light profiles: Z2S_light_defs.h

// Tuya LED controller (GL-SPI-206P) send gap, ms (channel "refresh" field;
// 0 = default) - Z2M external converter for this MCU uses 350 ms
#define Z2S_TUYA_SEND_GAP_DEFAULT_MS          350
#define Z2S_TUYA_SEND_GAP_MIN_MS              100
#define Z2S_TUYA_SEND_GAP_MAX_MS              5000

#define RGBCCT_STATE_OFF                      0x00
#define RGBCCT_STATE_ON                       0x01
#define RGBCCT_STATE_UNKNOWN                  0xFF

#define RGBCCT_COLOR_MODE_HS                  0x00
#define RGBCCT_COLOR_MODE_XY                  0x01
#define RGBCCT_COLOR_MODE_CT                  0x02
#define RGBCCT_COLOR_MODE_UNKNOWN             0xFF

/*****************************************************************************/

typedef struct z2s_light_profile_s {
  uint8_t  level_mode   = Z2S_LIGHT_LEVEL_ZCL;
  uint8_t  cct_mode     = Z2S_LIGHT_CCT_NONE;
  uint8_t  color_mode   = Z2S_COLOR_NONE;
  uint16_t warm_mireds  = 500;  // slider 0 %
  uint16_t cool_mireds  = 153;  // slider 100 %
  uint8_t  gang         = 0;    // Tuya 2-gang dimmer: 1 or 2
  bool     fixed        = false;// chosen per device entity - the range and
                                // colour mode the device reports are ignored
} z2s_light_profile_t;

enum class Z2S_LightLayout : uint8_t {
  RGBCCT = 0,
  LEGACY_DIMMER,
  LEGACY_CCT,
  LEGACY_DIMMER_CCT,
  LEGACY_RGB,
  LEGACY_TUYA_GANG
};

// messages from the device (feedback) - value meaning in comments
enum class RGBCCTMessage {
  LEGACY_MSG,
  ON_OFF_STATE_MSG,       // 0 / 1
  LEVEL_CONTROL_MSG,      // ZCL CurrentLevel 0..254
  COLOR_TEMPERATURE_MSG,  // ZCL mireds
  HUE_MSG,                // ZCL CurrentHue 0..254
  SATURATION_MSG,         // ZCL CurrentSaturation 0..254
  COLOR_MODE_MSG,         // ZCL ColorMode 0 HS, 1 XY, 2 CT
  LEVEL_1000_MSG,         // Tuya level 0..1000 (0xF000, EF00 DP)
  CCT_1000_MSG,           // Tuya colour temperature 0..1000 (0xE000, DP)
  COLOR_CAPABILITIES_MSG, // ZCL ColorCapabilities 0x400A (bit 0 HS, 3 XY)
  CT_PHYSICAL_MIN_MSG,    // ZCL ColorTempPhysicalMinMireds 0x400B (cool)
  CT_PHYSICAL_MAX_MSG,    // ZCL ColorTempPhysicalMaxMireds 0x400C (warm)
  CURRENT_X_MSG,          // ZCL CurrentX 0x0003 (x * 65536)
  CURRENT_Y_MSG,          // ZCL CurrentY 0x0004 (y * 65536)
  TUYA_HSV_MSG,           // Tuya EF00 DP 61: hue 0..360 << 20 |
                          // saturation 0..1000 << 10 | value 10..1000
  WHITE_LEVEL_1000_MSG,   // Tuya EF00 DP 3: white brightness 10..1000
  TUYA_WORK_MODE_MSG      // Tuya EF00 DP 2 raw: 0 white, 1 colour, 2 scene,
                          // 3 music
};

/*****************************************************************************/

namespace Supla {
namespace Control {

class Z2S_RGBCCTInterface : public ChannelElement, public ActionHandler,
  public Z2S_Core {

public:
  explicit Z2S_RGBCCTInterface(
    uint32_t default_function = SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB,
    Z2S_LightLayout layout = Z2S_LightLayout::RGBCCT);
  ~Z2S_RGBCCTInterface() override;

  void onLoadState() override;
  void onSaveState() override;

  ApplyConfigResult applyChannelConfig(
    TSD_ChannelConfig *result, bool local) override;

  int32_t handleNewValueFromServer(
    TSD_SuplaChannelNewValue *newValue) override;

#if Z2S_SDK_HAS_SUPLAN
  // from another device over SupLAN
  uint8_t handleRemoteAction(
    uint32_t actionId, const uint8_t *params, size_t length) override;
#endif

  void onInit() override;
  void onRegistered(Supla::Protocol::SuplaSrpc *suplaSrpc) override;
  void iterateAlways() override;

  virtual void handleAction(int event, int action) override;

  /***** configuration *****/

  Z2S_LightLayout getLayout() const { return _layout; }

  void setLightProfile(const z2s_light_profile_t &profile);

  // colour temperature range and HS/XY support reported by the device,
  // stored in the channel record (light_* fields) - applied at boot from
  // there, read from the device once when missing
  void loadDetectedCapabilities();
  const z2s_light_profile_t &getLightProfile() const { return _profile; }

  // limits the functions offered in Supla to what the device can do
  // (RGBCCT layout only; the current function is always kept)
  void setSupportedParts(bool dimmer, bool cct, bool rgb);

  void setMinCoolCCT(uint16_t min_cool_cct) {
    _profile.cool_mireds = min_cool_cct;
  }
  void setMaxWarmCCT(uint16_t max_warm_cct) {
    _profile.warm_mireds = max_warm_cct;
  }

  /***** colour temperature user options (rgbcct_flags) *****/

  // channel has a colour temperature (CCT part or old CCT-only channel)
  bool hasColorTemperature() {
    return isCCTSupported() || (_layout == Z2S_LightLayout::LEGACY_CCT);
  }

  // colour temperature sent/read in mireds (ZCL) - Tuya lights use 0..1000
  bool usesMireds() const {
    return _profile.cct_mode == Z2S_LIGHT_CCT_ZCL;
  }

  // warm <-> cold swapped at the device side (e.g. strip with WW/CW reversed)
  bool isColorTemperatureInverted() {
    return checkRGBCCTFlags(Z2S_RGBCCT_FLAG_INVERT_CT);
  }
  void setColorTemperatureInverted(bool inverted);

  // range used now (profile, detected or set by user)
  uint16_t getCoolMireds() const { return _profile.cool_mireds; }
  uint16_t getWarmMireds() const { return _profile.warm_mireds; }

  // Tuya EF00 LED controller (GL-SPI-206P) - scenes and music mode
  bool isTuyaLEDController() const {
    return _profile.level_mode == Z2S_LIGHT_LEVEL_TUYA_RGBWCT;
  }

  // DIM actions stop at 1 % instead of switching off (app, TURN_OFF and Lua
  // set_brightness(0) still switch off)
  bool isDimStoppingAtMin() {
    return checkRGBCCTFlags(Z2S_RGBCCT_FLAG_DIM_STOPS_AT_MIN);
  }
  void setDimStoppingAtMin(bool stop_at_min) {
    if (stop_at_min)
      setRGBCCTFlags(Z2S_RGBCCT_FLAG_DIM_STOPS_AT_MIN);
    else
      clearRGBCCTFlags(Z2S_RGBCCT_FLAG_DIM_STOPS_AT_MIN);
  }
  // old CCT-only channel: its "brightness" is the colour temperature
  // Tuya LED controllers: status query after delay_ms (e.g. when the MCU
  // reports after a power-up - it comes back with its own state)
  void scheduleTuyaStatusQuery(uint32_t delay_ms) {
    if (isTuyaLEDController())
      _tuya_query_due_ms = (millis() + delay_ms) | 1;
  }

  // Tuya LED controllers: minimum time between frames sent to the MCU - it
  // hangs (until a power cycle) when frames come too fast. Channel "refresh"
  // in ms; 0 = default
  uint32_t getTuyaSendGapMs() {
    uint32_t gap_ms = getRefreshMs();
    if (gap_ms == 0)
      return Z2S_TUYA_SEND_GAP_DEFAULT_MS;
    if (gap_ms < Z2S_TUYA_SEND_GAP_MIN_MS)
      return Z2S_TUYA_SEND_GAP_MIN_MS;
    if (gap_ms > Z2S_TUYA_SEND_GAP_MAX_MS)
      return Z2S_TUYA_SEND_GAP_MAX_MS;
    return gap_ms;
  }

  bool isLegacyCCT() const {
    return _layout == Z2S_LightLayout::LEGACY_CCT;
  }

  bool isUserCTRange() {
    return checkRGBCCTFlags(Z2S_RGBCCT_FLAG_USER_CT_RANGE);
  }
  // user range in mireds, stored in light_ct_*_mireds; 0 in either value
  // removes it (profile range now, detection from the device after restart)
  // returns false when the range is not valid (50..1000, cool + 20 <= warm)
  bool setUserCTRange(uint16_t cool_mireds, uint16_t warm_mireds);

  /***** control *****/

  bool isOn() {
    return _colorBrightness || _brightness;
  }

  void turnOn();
  void turnOnDimmer();
  void turnOnRGB();
  void turnOff();
  void toggle();

  // brightness from scripts (Lua) - goes through the normal state path
  void setDimmerBrightness(uint8_t brightness);

  // colour from scripts (Lua) - normal state path; colour brightness 1..100,
  // -1 = keep (colour off: turns colour on at its last brightness)
  void setRGBColor(uint8_t red, uint8_t green, uint8_t blue,
                   int16_t color_brightness = -1);
  // 0 turns the colour part off; colour off + > 0: on with the last colour
  void setColorBrightness(uint8_t color_brightness);

  // colour temperature in Supla scale 0..100 (0 = warm); white off: stored
  // for the next white on; old CCT-only channels: their slider
  uint8_t getColorTemperaturePct();
  void setColorTemperaturePct(int16_t color_temperature);

  // raw send, kept for compatibility - does not change the channel state
  virtual void sendValueToDevice(
    uint8_t red, uint8_t green, uint8_t blue, uint8_t colorBrightness,
    uint8_t brightness, uint8_t whiteTemperature);

  /***** feedback from the device *****/

  void handleDeviceMessage(RGBCCTMessage msg, uint32_t value);

  // sends the message to every light channel of this device (all layouts,
  // also old multi-channel setups); sub_id < 0 = any. Returns channels hit.
  static uint8_t dispatchDeviceMessage(
    uint16_t short_addr, int16_t endpoint, RGBCCTMessage msg, uint32_t value,
    int8_t sub_id = -1);

  // kept for compatibility
  virtual void setStateOnServer(bool state) {
    handleDeviceMessage(RGBCCTMessage::ON_OFF_STATE_MSG, state ? 1 : 0);
  }
  virtual void setDeviceColorMode(uint8_t device_color_mode) {
    handleDeviceMessage(RGBCCTMessage::COLOR_MODE_MSG, device_color_mode);
  }
  virtual void setValueOnServer(
    uint8_t red, uint8_t green, uint8_t blue, uint8_t colorBrightness,
    uint8_t brightness, uint8_t whiteTemperature);

  void syncDevice();
  virtual void ping();

protected:

  bool isDimmerSupported() {
    if (_layout == Z2S_LightLayout::LEGACY_CCT)
      return true;
    switch (channel.getDefaultFunction()) {
      case SUPLA_CHANNELFNC_DIMMER:
      case SUPLA_CHANNELFNC_DIMMER_CCT:
      case SUPLA_CHANNELFNC_DIMMERANDRGBLIGHTING:
      case SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB:
        return true;
      default:
        return false;
    }
  }

  bool isCCTSupported() {
    switch (channel.getDefaultFunction()) {
      case SUPLA_CHANNELFNC_DIMMER_CCT:
      case SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB:
        return true;
      default:
        return false;
    }
  }

  bool isRGBSupported() {
    if ((_layout != Z2S_LightLayout::RGBCCT) &&
        (_layout != Z2S_LightLayout::LEGACY_RGB))
      return false;
    switch (channel.getDefaultFunction()) {
      case SUPLA_CHANNELFNC_RGBLIGHTING:
      case SUPLA_CHANNELFNC_DIMMERANDRGBLIGHTING:
      case SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB:
        return true;
      default:
        return false;
    }
  }

  bool isZclDevice() const {
    return (_profile.level_mode != Z2S_LIGHT_LEVEL_TUYA_RGBWCT) &&
           (_profile.level_mode != Z2S_LIGHT_LEVEL_TUYA_GANG);
  }

  // -1 = keep current value
  void applyTarget(
    int16_t red, int16_t green, int16_t blue, int16_t colorBrightness,
    int16_t brightness, int16_t whiteTemperature, bool toggle_on = false,
    bool instant = false);

  void increaseBrightness(int8_t add_to_brightness);
  void increaseColorBrightness(int8_t add_to_color_brightness);
  // white or colour part, whichever is on (white when off and supported)
  void increaseActiveBrightness(int8_t add_to_brightness);
  // colour part must be on; hue in degrees (wraps), saturation in %
  void changeHue(int16_t add_to_hue);
  void changeSaturation(int16_t add_to_saturation);
  void applyHueSaturation(float hue, float saturation);
  void getHueSaturation(float &hue, float &saturation);
  // colour reported by the device (full value) -> Supla state
  void applyDeviceColor(float red, float green, float blue);
  // colour profile sends XY (device colour reports come as CurrentX/Y)
  bool profileSendsXY() const;
  void iterateBrightnessAdjustment();
  void markDeviceUpdate();

  bool needsCapabilityDetection();
  void applyDetectedCapabilities();
  void storeDetectedCapabilities();

  void sendOnOffCmd(bool state);
  void sendColorToDevice(
    uint8_t red, uint8_t green, uint8_t blue, uint8_t colorBrightness);
  void sendWhiteToDevice(uint8_t brightness, uint8_t whiteTemperature);
  void sendColorTemperatureToDevice(uint8_t whiteTemperature);
  // Supla 0..100 (0 = warm) <-> device side, applies Z2S_RGBCCT_FLAG_INVERT_CT
  uint8_t toDeviceCT(uint8_t whiteTemperature);
  void sendTuyaGangBrightness(uint8_t brightness);

  bool sendSceneById(uint8_t scene_id);

  // Tuya LED controller: a frame went out now (send gap reference)
  void noteTuyaTx() { if (isTuyaLEDController()) _tuya_last_tx_ms = millis() | 1; }
  // send the current state now, or hold it until the send gap has passed
  void requestDeviceSend();
  // with_on_and_mode: DP 1 on + DP 2 music in the same frame (only when the
  // controller is already on in music mode does it apply the programme
  // from such a frame - otherwise send sendMusicPrepare() first)
  bool sendMusicMode(uint8_t mode_id, uint8_t sensitivity,
                     bool with_on_and_mode = false);
  bool sendMusicPrepare();
  void activateMusicMode(uint8_t mode_id);
  // white <-> colour; when off: the part that was not on last time
  void switchWhiteRGB();
  // keep one colour part (0 red, 1 green, 2 blue), clear the other two;
  // colour brightness unchanged
  void setSingleColorPart(uint8_t part);
  void nextColorTemperaturePreset();

  Z2S_LightLayout _layout = Z2S_LightLayout::RGBCCT;
  z2s_light_profile_t _profile;

  // colour temperature range of the profile (before detection/user range)
  uint16_t _profile_cool_mireds = 153;
  uint16_t _profile_warm_mireds = 500;

  bool _fresh_start = true;
  uint8_t _sync_attempts = 0;

  // values reported by the device (0 = not known)
  uint16_t _device_ct_min_mireds = 0;
  uint16_t _device_ct_max_mireds = 0;
  uint16_t _device_color_capabilities = 0;
  bool     _device_color_capabilities_known = false;
  uint32_t _detect_store_ms = 0; // store to the record once the burst ends
  volatile bool _resend_ct = false; // colour temperature option changed

  // music mode: the controller ignores the programme (DP 52) when the same
  // frame turns it on / into music mode - so on + mode first, DP 52 later
  bool     _music_active = false;    // last known: on, in music mode
  uint32_t _music_send_ms = 0;       // DP 52 pending since (0 = none)
  uint8_t  _music_pending_mode = 0;
  bool     _tuya_status_queried = false; // start-up status query sent
  uint32_t _tuya_query_due_ms = 0;       // scheduled status query (0 = none)
  uint32_t _tuya_last_tx_ms = 0;         // last frame to a Tuya LED controller
  bool     _tuya_send_pending = false;   // state change held by the send gap

  uint8_t _device_state = RGBCCT_STATE_UNKNOWN;
  uint8_t _device_color_mode = RGBCCT_COLOR_MODE_UNKNOWN;
  uint8_t _device_hue = 0xFF;
  uint8_t _device_saturation = 0xFF;
  int32_t _device_x = -1;
  int32_t _device_y = -1;

  uint32_t _last_ping_ms  = 0;
  uint32_t _last_seen_ms  = 0;
  uint32_t _last_sync_ms  = 0;
  uint32_t _last_send_ms  = 0;

  // 0 off, 1 on, 2 values only, 3 on + values then 2
  uint8_t turnOnOff = 0x00;

  // which part was used last (for TURN_ON / device "on" report)
  bool _last_active_rgb = false;

  // RGBW_COMMAND_BRIGHTNESS_ADJUSTMENT_*: bit 0 dimmer, bit 1 rgb
  uint8_t _adjust_mode = 0;
  int8_t  _adjust_dir_dimmer = 1;
  int8_t  _adjust_dir_rgb = 1;
  uint32_t _last_adjust_ms = 0;

  uint8_t _last_red = 0;
  uint8_t _last_green = 0;
  uint8_t _last_blue = 0;
  uint8_t _last_colorBrightness = 0;
  uint8_t _last_brightness= 0;
  uint8_t _last_whiteTemperature = 0;
  float _last_hue = 0.0f; // 0..1 - kept when saturation goes down to 0
  // exact hue/saturation of the last hue/saturation action, used while the
  // colour is still the one it produced (no drift from 8-bit RGB rounding)
  float _hs_hue = 0.0f;
  float _hs_saturation = 0.0f;
  int16_t _hs_red = -1;
  int16_t _hs_green = -1;
  int16_t _hs_blue = -1;

  uint8_t _red = 0;
  uint8_t _green = 255;
  uint8_t _blue = 0;
  uint8_t _colorBrightness = 0;
  uint8_t _brightness = 0;
  uint8_t _whiteTemperature = 0;

  uint32_t _lastServerMsgReceivedMs = 0;
  uint32_t _lastDeviceMsgReceivedMs = 0;

  // set when one part (RGB / dimmer) switched the other off - see
  // dropStaleOtherPart()
  uint32_t _mode_switch_ms = 0;

  void dropStaleOtherPart(
    uint8_t red, uint8_t green, uint8_t blue,
    uint8_t &colorBrightness, uint8_t &brightness);

  Z2S_RGBCCTInterface *_next_light = nullptr;
  static Z2S_RGBCCTInterface *_first_light;
}; //Z2S_RGBCCTInterface

}; //Control
}; //Supla

#endif //SRC_SUPLA_CONTROL_Z2S_RGBCCT_INTERFACE_H_
