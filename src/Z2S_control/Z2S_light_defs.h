#ifndef SRC_Z2S_CONTROL_Z2S_LIGHT_DEFS_H_
#define SRC_Z2S_CONTROL_Z2S_LIGHT_DEFS_H_

/*
  Light protocol constants and light profile types - shared by the light
  profile table in z2s_devices_database.h and the unified light class
  (Z2S_rgbcct_interface.h). Same idea as the electricity meter profiles.
*/

#include <stdint.h>

/*****************************************************************************/

// colour (RGB) protocols - stored in the channel record (rgb_color_mode)

#define Z2S_COLOR_NONE                        0x00
#define Z2S_COLOR_HS_RGB                      0x01
#define Z2S_COLOR_HS_XY_RGB                   0x02  // sent as XY
#define Z2S_COLOR_XY_RGB                      0x03
#define Z2S_TUYA_COLOR_HS_RGB                 0x11
#define Z2S_TUYA_COLOR_HS_XY_RGB              0x12  // sent as Tuya XY
#define Z2S_TUYA_COLOR_XY_RGB                 0x13
#define Z2S_PHILIPS_COLOR_HS_RGB              0x21
#define Z2S_PHILIPS_COLOR_HS_XY_RGB           0x22  // sent as XY
#define Z2S_PHILIPS_COLOR_XY_RGB              0x23
#define Z2S_TUYA_DP_COLOR_HS_RGB              0x30

// brightness (level) protocols

#define Z2S_LIGHT_LEVEL_NONE                  0x00
#define Z2S_LIGHT_LEVEL_ZCL                   0x01  // On/Off + MoveToLevel
#define Z2S_LIGHT_LEVEL_TUYA_F0               0x02  // level cmd 0xF0, 0..1000
#define Z2S_LIGHT_LEVEL_TUYA_RGBWCT           0x03  // Tuya EF00 LED DP packet
#define Z2S_LIGHT_LEVEL_TUYA_GANG             0x04  // Tuya EF00 wall dimmer

// colour temperature protocols

#define Z2S_LIGHT_CCT_NONE                    0x00
#define Z2S_LIGHT_CCT_ZCL                     0x01  // MoveToColorTemperature
#define Z2S_LIGHT_CCT_TUYA_E0                 0x02  // colour cmd 0xE0, 0..1000
#define Z2S_LIGHT_CCT_TUYA_RGBWCT             0x03  // in Tuya EF00 LED packet

/*****************************************************************************/

// Light profiles. A device entity (manufacturer + model) selects one with
//   .z2s_device_profile_id = Z2S_LIGHT_PROFILE(Z2S_LIGHT_PROFILE_...)
// - the same byte electricity meters use for Z2S_EM_PROFILE_*. Light
// profile ids start at 0x80, so the EM code (ids < Z2S_EM_PROFILE_COUNT)
// and the light code never mistake each other's ids. Entities without a
// light profile use the default of their device desc (Z2S_LIGHT_DESC_DEFAULTS).

#define Z2S_LIGHT_PROFILE_ID_BASE             0x80
#define Z2S_LIGHT_PROFILE(profile_id)         \
  ((uint8_t)(Z2S_LIGHT_PROFILE_ID_BASE + (profile_id)))

#define Z2S_LIGHT_FLAG_WHITE                  (1 << 0) // has a white/dimmer part

enum Z2S_LightProfileId : uint8_t {
  Z2S_LIGHT_PROFILE_ZCL_DIMMER = 0,           // ZCL level
  Z2S_LIGHT_PROFILE_TUYA_F0_DIMMER,           // Tuya level 0xF0
  Z2S_LIGHT_PROFILE_TUYA_GANG_DIMMER,         // Tuya EF00 2-gang wall dimmer
  Z2S_LIGHT_PROFILE_ZCL_CT_500_158,           // ZCL level + CT 500..158
  Z2S_LIGHT_PROFILE_TUYA_F0_E0_CT,            // Tuya level 0xF0 + CT 0xE0
  Z2S_LIGHT_PROFILE_ZCL_RGB_HS,               // colour only, HS
  Z2S_LIGHT_PROFILE_ZCL_RGB_XY,               // colour only, XY
  Z2S_LIGHT_PROFILE_TUYA_RGBW_XY,             // white + Tuya XY, no CT
  Z2S_LIGHT_PROFILE_TUYA_RGBCCT_HS_158,       // Tuya HS + CT 500..158
  Z2S_LIGHT_PROFILE_TUYA_RGBCCT_XY_158,       // Tuya XY + CT 500..158
  Z2S_LIGHT_PROFILE_ZCL_RGBCCT_HS_158,        // HS + CT 500..158
  Z2S_LIGHT_PROFILE_ZCL_RGBCCT_XY_158,        // XY + CT 500..158
  Z2S_LIGHT_PROFILE_PHILIPS_RGBCCT_XY_153,    // Philips XY + CT 500..153
  Z2S_LIGHT_PROFILE_ZCL_RGBCCT_HS_153,        // HS + CT 500..153
  Z2S_LIGHT_PROFILE_ZCL_RGBCCT_XY_153,        // XY + CT 500..153
  Z2S_LIGHT_PROFILE_ZCL_RGBCCT_XY_111,        // XY + CT 500..111 (Lumi)
  Z2S_LIGHT_PROFILE_TUYA_RGBWCT_EF00,         // Tuya EF00 LED (DP 1/2/3/4/61)
  Z2S_LIGHT_PROFILE_PHILIPS_DIMMER,           // ZCL level, Philips CT range
  Z2S_LIGHT_PROFILE_COUNT
};

typedef struct z2s_light_profile_desc_s {
  uint8_t  id;
  uint8_t  level_mode;
  uint8_t  cct_mode;
  uint8_t  color_mode;
  uint16_t warm_mireds;   // slider 0 %
  uint16_t cool_mireds;   // slider 100 %
  uint8_t  flags;         // Z2S_LIGHT_FLAG_*
} z2s_light_profile_desc_t;

typedef struct z2s_light_desc_default_s {
  uint32_t desc_id;       // Z2S_DEVICE_DESC_*
  uint8_t  profile_id;    // Z2S_LIGHT_PROFILE_*
} z2s_light_desc_default_t;

/*****************************************************************************/

#endif //SRC_Z2S_CONTROL_Z2S_LIGHT_DEFS_H_
