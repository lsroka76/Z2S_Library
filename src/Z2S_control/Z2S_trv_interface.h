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

#ifndef SRC_SUPLA_CONTROL_Z2S_TRV_INTERFACE_H_
#define SRC_SUPLA_CONTROL_Z2S_TRV_INTERFACE_H_

#include "ZigbeeGateway.h"
#include "TuyaDatapoints.h"
#include "SalusIt600.h"

#include "hvac_base_ee.h"
#include "Z2S_trv_restored_output.h"
#include "Z2S_trv_program_guard.h"
#include "Z2S_trv_remote_sensor.h"
#include "Z2S_common.h"
#include "Z2S_boot_ready_timer.h"

#include <supla/element.h>
#include <Z2S_custom_actions_events.h>
#include <supla/action_handler.h>
#include <supla/control/remote_output_interface.h>
#include <Z2S_sensor/Z2S_virtual_therm_hygro_meter.h>
#include <Z2S_sensor/Z2S_virtual_thermometer.h>

#define EMPTY_CMD_SET 0xFF

/*****************************************************************************/

#define TRVZB_CMD_SET 0x40 //1-63 reserved for Tuya/Saswell/Moes and other TS0601 variants

#define TRVZB_CMD_SET_CHILD_LOCK                    0x0000 //BOOL
#define TRVZB_CMD_SET_TAMPER                        0x2000 //U8
#define TRVZB_CMD_SET_ILLUMINATION                  0x2001 //U8
#define TRVZB_CMD_SET_OPEN_WINDOW                   0x6000 //BOOL
#define TRVZB_CMD_SET_FROST_PROTECTION_TEMPERATURE  0x6002 //INT16
#define TRVZB_CMD_SET_IDLE_STEPS                    0x6003 //U16                    
#define TRVZB_CMD_SET_CLOSING_STEPS                 0x6004 //U16
#define TRVZB_CMD_SET_VALVE_OPENING_LIMIT_VOLTAGE   0x6005  //U16
#define TRVZB_CMD_SET_VALVE_CLOSING_LIMIT_VOLTAGE   0x6006 //U16
#define TRVZB_CMD_SET_VALVE_MOTOR_RUNNING_VOLTAGE   0x6007 //U16
#define TRVZB_CMD_SET_VALVE_OPENING_DEGREE          0x600B //U8
#define TRVZB_CMD_SET_VALVE_CLOSING_DEGREE          0x600C  //U8
#define TRVZB_CMD_SET_EXTERNAL_TEMPERATURE_INPUT    0x600D //INT16
#define TRVZB_CMD_SET_TEMPERATURE_SENSOR_SELECT     0x600E //U8

//#define TRVZB_CMD_SET_SCHEDULE_MODE_1           0x02 THERMOSTAT CLUSTER
//#define MEVZB_CMD_SET_SCHEDULE_MODE_ON          0x00

#define TRVZB_CMD_SET_HEATSETPOINT_MIN    0x0190 //400
#define TRVZB_CMD_SET_HEATSETPOINT_MAX    0x0DAC //3500
                    
/*****************************************************************************/

#define BOSCH_CMD_SET 0x41


#define BOSCH_CMD_SET_HEATSETPOINT_MIN    0x01F4 //500
#define BOSCH_CMD_SET_HEATSETPOINT_MAX    0x0BB8 //3000

/*****************************************************************************/

#define EUROTRONIC_CMD_SET 0x42

#define EUROTRONIC_CMD_SET_HEATSETPOINT_MIN    0x01F4 //500
#define EUROTRONIC_CMD_SET_HEATSETPOINT_MAX    0x0BB8 //3000

/*****************************************************************************/

#define LUMI_CMD_SET 0x43

#define LUMI_CMD_SET_HEATSETPOINT_MIN    0x01F4 //500
#define LUMI_CMD_SET_HEATSETPOINT_MAX    0x0BB8 //3000

#define LUMI_FFF2_CMD_ACTION_LINK_SENSOR      0x02
#define LUMI_FFF2_CMD_ACTION_UNLINK_SENSOR    0x04
#define LUMI_FFF2_CMD_ACTION_SEND_TEMPERATURE 0x05

/*****************************************************************************/

#define DANFOSS_CMD_SET 0x44

#define DANFOSS_CMD_SET_HEATSETPOINT_MIN    0x01F4 //500
#define DANFOSS_CMD_SET_HEATSETPOINT_MAX    0x0BB8 //3000

/*****************************************************************************/

#define LUMI_W500_CMD_SET 0x45

#define LUMI_W500_CMD_SET_HEATSETPOINT_MIN    0x01F4 //500
#define LUMI_W500_CMD_SET_HEATSETPOINT_MAX    0x0BB8 //3000

/*****************************************************************************/

#define SALUS_IT600_CMD_SET 0x46

#define SALUS_IT600_CMD_SET_HEATSETPOINT_MIN    0x01F4 // 500
#define SALUS_IT600_CMD_SET_HEATSETPOINT_MAX    0x0DAC // 3500

/*****************************************************************************/

//SONOFF TP-WGZBA - TRVZB set, external temperature via 0xFC11/0x601E ARRAY
#define TP_WGZBA_CMD_SET 0x47

#define TP_WGZBA_CMD_SET_HEATSETPOINT_MIN       0x01F4 // 500
#define TP_WGZBA_CMD_SET_HEATSETPOINT_MAX       0x0BB8 // 3000

#define TP_WGZBA_REMOTE_SENSOR_LOCAL            0x00
#define TP_WGZBA_REMOTE_SENSOR_REMOTE           0x01
#define TP_WGZBA_EXTERNAL_TEMPERATURE_MAX       9990   // 99.9 C x100

/*****************************************************************************/

#define EXTERNAL_TEMPERATURE_SENSOR_IGNORE          0x0000
#define EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE   0x0001
#define EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT       0x0002
#define EXTERNAL_TEMPERATURE_SENSOR_USE_FIXED       0x0004

/*****************************************************************************/

//TRV boot (init) sequence states - _init_sequence
//Purpose: after gateway boot make the TRV take the Supla setpoint and
//force a fresh running state (heating/idle) report, while TRV setpoint
//reports are NOT passed to HVAC (stale TRV value must not overwrite Supla).

#define TRV_INIT_DONE       0x00  //normal operation
#define TRV_INIT_RESTORE    0x01  //send Supla setpoint, wait for echo
#define TRV_INIT_DRIVE_MIN  0x02  //send minimum setpoint, wait for echo
#define TRV_INIT_QUERY      0x03  //send Supla setpoint + Tuya query
#define TRV_INIT_START      0x04  //not started yet (waiting for HVAC on)

#define TRV_INIT_QUERY_RESEND_TICKS     6   //x _refresh_ms = 30 s
#define TRV_INIT_QUERY_MAX_TICKS        12  //x _refresh_ms = 60 s -> DRIVE_MIN
#define TRV_INIT_DRIVE_MIN_MAX_TICKS    12  //x _refresh_ms = 60 s -> RESTORE
#define TRV_INIT_RESTORE_MAX_SENDS      4   //x 3 * _refresh_ms = 60 s -> DONE

//EUROTRONIC host flags (0x4008) bits - same as Z2M
#define EUROTRONIC_HOST_FLAG_ALWAYS_1     0x01
#define EUROTRONIC_HOST_FLAG_HEAT         0x04
#define EUROTRONIC_HOST_FLAG_AUTO         0x10
#define EUROTRONIC_HOST_FLAG_OFF          0x20
#define EUROTRONIC_HOST_FLAG_CHILD_LOCK   0x80

/*****************************************************************************/

typedef struct lumi_fff2_cmd_header_s {

  uint8_t cmd_start;
  uint8_t cmd_category;
  uint8_t cmd_size;
  uint8_t cmd_type;
  uint8_t counter;
  uint8_t integrity;
  uint8_t cmd_action;
  uint8_t data_type;
  uint8_t params_size;
} __attribute__((packed)) lumi_fff2_cmd_header_t;

typedef struct lumi_sensor_link_params_1_s {

  uint32_t timestamp;
  uint8_t  const_value_3d;
  uint8_t  link_id;
  esp_zb_ieee_addr_t device_address;
  esp_zb_ieee_addr_t sensor_address;
  uint8_t shared_const_value[4];
  uint8_t const_value_link_1[11];
  uint8_t const_common_value[7];
  uint8_t const_value_64;
  uint8_t const_end_65;
} __attribute__((packed)) lumi_sensor_link_params_1_t;

typedef struct lumi_sensor_link_params_2_s {

  uint32_t timestamp;
  uint8_t  const_value_3d;
  uint8_t  link_id;
  esp_zb_ieee_addr_t device_address;
  esp_zb_ieee_addr_t sensor_address;
  uint8_t const_value_link_2[18];
  uint8_t const_common_value[7];
  uint8_t const_value_04;
  uint8_t const_end_65;
} __attribute__((packed)) lumi_sensor_link_params_2_t;

typedef struct lumi_sensor_unlink_params_s {

  uint32_t timestamp;
  uint8_t  const_value_3d;
  uint8_t  link_id;
  esp_zb_ieee_addr_t device_address;
  uint8_t sensor_address[12];
} __attribute__((packed)) lumi_sensor_unlink_params_t;

typedef struct lumi_sensor_send_temperature_params_s {

  esp_zb_ieee_addr_t sensor_address;
  uint8_t const_value[4];
  float temperature_100;
} __attribute__((packed)) lumi_sensor_send_temperature_params_t;


inline constexpr lumi_fff2_cmd_header_t 
  lumi_fff2_cmd_header_template PROGMEM = {
  
    .cmd_start    = 0xAA, 
    .cmd_category = 0x71, 
    .cmd_size     = 0x31, 
    .cmd_type     = 0x44, 
    .counter      = 0x10, 
    .integrity    = 0x60, //512 - sum(cmd_start..counter)
    .cmd_action   = 0x02, 
    .data_type    = 0x41, 
    .params_size  = 0x2E
};

inline constexpr lumi_sensor_link_params_1_t 
  lumi_sensor_link_params_1_template PROGMEM = {

  .timestamp          = 0x00000000,
  .const_value_3d     = 0x3D,
  .link_id            = 04,
  .device_address     = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
  .sensor_address     = { 0x00, 0x15, 0x8D, 0x00, 0x01, 0x9D, 0x1B, 0x98 },//some static value - seems enough
  .shared_const_value = { 0x00, 0x01, 0x00, 0x55 },
  .const_value_link_1 = { 0x13, 0x0A, 0x02, 0x00, 0x00, 0x64,
                          0x04, 0xCE, 0xC2, 0xB6, 0xC8 },
  .const_common_value = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x3D },
  .const_value_64     = 0x64,
  .const_end_65       = 0x65,
};

inline constexpr lumi_sensor_link_params_2_t 
  lumi_sensor_link_params_2_template PROGMEM = {

  .timestamp          = 0x00000000,
  .const_value_3d     = 0x3D,
  .link_id            = 05,
  .device_address     = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
  .sensor_address     = { 0x00, 0x15, 0x8D, 0x00, 0x01, 0x9D, 0x1B, 0x98 },//some static value - seems enough
  .const_value_link_2 = {0x08, 0x00, 0x07, 0xFD, 0x16, 0x0A, 0x02, 0x0A, 0xC9,
                         0xE8, 0xB1, 0xB8, 0xD4, 0xDA, 0xCF, 0xDF, 0xC0, 0xEB},	
  .const_common_value = {0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x3D},
  .const_value_04     = 0x04,
  .const_end_65       = 0x65,
};

inline constexpr lumi_sensor_unlink_params_t 
  lumi_sensor_unlink_params_template PROGMEM = {

  .timestamp          = 0x00000000,
  .const_value_3d     = 0x3D,
  .link_id            = 05,
  .device_address     = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
  .sensor_address     = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                         0x00, 0x00, 0x00, 0x0}
};

inline constexpr lumi_sensor_unlink_params_t 
lumi_sensor_unlink_params_2 PROGMEM = {

  .timestamp          = 0x00000000,
  .const_value_3d     = 0x3D,
  .link_id            = 04,
  .device_address     = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
  .sensor_address     = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                         0x00, 0x00, 0x00, 0x0}
};

inline constexpr lumi_sensor_send_temperature_params_t 
  lumi_sensor_send_temperature_params_template PROGMEM = {

  .sensor_address    = { 0x00, 0x15, 0x8D, 0x00, 0x01, 0x9D, 0x1B, 0x98 },//some static value - seems enough
  .const_value       = {0x00, 0x01, 0x00, 0x55},
  .temperature_100   = -27500
};


typedef struct ts0601_command_set_s {

  uint32_t ts0601_cmd_set_id;
  
  uint8_t ts0601_cmd_on_dp_id;
  uint8_t ts0601_cmd_on_dp_type;
  uint8_t ts0601_cmd_on_dp_value_on;

  uint8_t ts0601_cmd_off_dp_id;
  uint8_t ts0601_cmd_off_dp_type;
  uint8_t ts0601_cmd_off_dp_value_off;
  
  uint8_t ts0601_cmd_set_target_heatsetpoint_dp_id;
  uint8_t ts0601_cmd_set_target_heatsetpoint_dp_type;
  uint8_t ts0601_cmd_set_temperature_calibration_dp_id;
  uint8_t ts0601_cmd_set_temperature_calibration_dp_type;

  uint8_t ts0601_cmd_set_local_temperature_dp_id;
  uint8_t ts0601_cmd_set_local_temperature_dp_type;

  uint8_t ts0601_cmd_set_running_state_dp_id;
  uint8_t ts0601_cmd_set_running_state_dp_type;
  uint8_t ts0601_cmd_set_running_state_dp_value_idle;
  uint8_t ts0601_cmd_set_running_state_dp_value_heat;

  uint8_t ts0601_cmd_set_schedule_mode_dp_id;
  uint8_t ts0601_cmd_set_schedule_mode_dp_type;
  uint8_t ts0601_cmd_set_schedule_mode_dp_value_on;
  uint8_t ts0601_cmd_set_schedule_mode_dp_value_off;

  uint8_t ts0601_cmd_set_child_lock_dp_id;
  uint8_t ts0601_cmd_set_child_lock_dp_type;
  uint8_t ts0601_cmd_set_child_lock_dp_value_on;
  uint8_t ts0601_cmd_set_child_lock_dp_value_off;

  uint8_t ts0601_cmd_set_window_detect_dp_id;
  uint8_t ts0601_cmd_set_window_detect_dp_type;
  uint8_t ts0601_cmd_set_window_detect_dp_value_on;
  uint8_t ts0601_cmd_set_window_detect_dp_value_off;
  
  uint8_t ts0601_cmd_set_anti_freeze_protect_dp_id;
  uint8_t ts0601_cmd_set_anti_freeze_protect_dp_type;
  uint8_t ts0601_cmd_set_anti_freeze_protect_dp_value_on;
  uint8_t ts0601_cmd_set_anti_freeze_protect_dp_value_off;

  uint8_t ts0601_cmd_set_limescale_protect_dp_id;
  uint8_t ts0601_cmd_set_limescale_protect_dp_type;
  uint8_t ts0601_cmd_set_limescale_protect_dp_value_on;
  uint8_t ts0601_cmd_set_limescale_protect_dp_value_off;

  uint8_t ts0601_cmd_set_battery_level_dp_id;
  uint8_t ts0601_cmd_set_battery_level_dp_type;
  uint8_t ts0601_cmd_set_low_battery_dp_id;
  uint8_t ts0601_cmd_set_low_battery_dp_type;

  uint8_t ts0601_cmd_set_target_heatsetpoint_factor;
  uint8_t ts0601_cmd_set_local_temperature_factor;
  uint8_t ts0601_cmd_set_temperature_calibration_factor;

  uint16_t ts0601_cmd_set_target_heatsetpoint_min;
  uint16_t ts0601_cmd_set_target_heatsetpoint_max;

//extended 
  uint8_t ts0601_cmd_set_temperature_hysteresis_dp_id;
  uint8_t ts0601_cmd_set_temperature_hysteresis_dp_type;
  uint16_t ts0601_cmd_set_temperature_hysteresis_factor;

  uint8_t ts0601_cmd_set_pi_heating_demand_dp_id;
  uint8_t ts0601_cmd_set_sunday_schedule_dp_id;
  uint8_t ts0601_cmd_set_humidity_dp_id;
} ts0601_command_set_t;

enum ts0601_cmd_sets {

  saswell_cmd_set,
  me167_cmd_set,
  me167_no_pi_cmd_set,
  trv603_cmd_set,
  beca_cmd_set,
  moes_cmd_set,
  trv601_cmd_set,
  gtz10_cmd_set,
  trv602z_cmd_set,
  tv02_cmd_set,
  siterwell_cmd_set,
  trv16_cmd_set,
  zwt198_cmd_set,
  zwt100_cmd_set,
  bht002_cmd_set,
  tgm50_cmd_set,
  zhtsr_cmd_set,
  botr9v_cmd_set,
  eonebatb_cmd_set,
  eone230w_cmd_set,
  e40_cmd_set,
  hy_cmd_set,
  xgfeng_cmd_set,
  ts0601_cmd_sets_number
};

inline constexpr ts0601_command_set_t ts0601_command_sets_table[] PROGMEM = {

  { .ts0601_cmd_set_id                               =  saswell_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x65,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x65,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x67,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x1B,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x66,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x6C,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id             =  0x08,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x0A,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x82,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x69,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    
    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0BB8, //3000

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  me167_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x02,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x02,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x04,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2F,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x05,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x01,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x00,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x0E,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x24,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x27,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x06,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x23,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    
    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x65 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  me167_no_pi_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x02,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x02,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x04,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2F,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x05,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x01,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x00,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x0E,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x24,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x27,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x06,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x23,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    
    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  trv603_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x02,

    .ts0601_cmd_off_dp_id                            =  0x71,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x01,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x04,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x72, //0x2F,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x05,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x01,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x00,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x0E,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x24,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x27,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x06,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x23,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    
    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  beca_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x02,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_off_dp_value_off                     =  0x05,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x69,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x07,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x0D,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id             =  0x08,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x0E,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    
    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x01,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0BB8, //3000

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  moes_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x6A,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x00,

    .ts0601_cmd_off_dp_id                            =  0x6A,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x02,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2C,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x6D,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x64,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x04,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x02,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x68,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_RAW, ////00 RAW [0,35,5] on/off, temperature, operating time (min)
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x00,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x15,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x6E,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  trv601_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x02,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x65,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x06,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x0C,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id             =   0x08,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL, //7 open/close
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01, 
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x0D,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  gtz10_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x00,

    .ts0601_cmd_off_dp_id                            =  0x02,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x05,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x04,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2F,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x05,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x31,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id             =  0x0E,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL, //0x0F open/close
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x24,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x27,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x06,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0FA0, //4000

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  trv602z_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  03, //07,//0xAE, //0x03,

    .ts0601_cmd_off_dp_id                            =  0x02,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x04,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2F,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x05,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    //null
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0xB6, //0x04, //0xB6, 
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x0E,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL, //0x0F open/close
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x7A,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x06,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    
    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0D7A, //3450

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x72 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  tv02_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x6B,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x01,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x10,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x1B,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x18,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x6B,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x01,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x00,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id             =  0x08,
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL, //0x0F open/close
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x0A, //ON , OFF -0x02/1 manual
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x27,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x23,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0BB8, //3000

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  siterwell_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x04,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x02,

    .ts0601_cmd_off_dp_id                            =  0x04,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2C,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x0E,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x01,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x00,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x04,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id             =   0x12,// ALARM 0x11 ENUM
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x15,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0BB8, //3000

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

  /*****************************************************************************/

  { .ts0601_cmd_set_id                               =  trv16_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x02,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_on_dp_value_on                       =  0x00,

    .ts0601_cmd_off_dp_id                            =  0x02,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_off_dp_value_off                     =  0x06,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x04,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x2F,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x05,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0xFF,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x07,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x0E, //0x0F enum 1 open 0 close
    .ts0601_cmd_set_window_detect_dp_type            =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0x01,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0x00,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x24,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x27,
    .ts0601_cmd_set_limescale_protect_dp_type        =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0x01,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0x00,

    .ts0601_cmd_set_battery_level_dp_id              =  0x06,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x23,
    .ts0601_cmd_set_low_battery_dp_type              =  TUYA_DP_TYPE_BITMAP,

    
    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

//Wall thermostats section

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  zwt198_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x13,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x65,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x04,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x09,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x66, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x6B,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0x0A,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 }, 

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  zwt100_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x13,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x65,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x04,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x00,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x01,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x09,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x66, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x6B,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0x0A,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 }, 

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  bht002_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x10,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x1B,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x18,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x0E,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x66, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x01,
    .ts0601_cmd_set_local_temperature_factor         =  0x01,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x14,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0x01,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },
  
/*****************************************************************************/

{ .ts0601_cmd_set_id                               =  tgm50_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x13,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x65,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x04,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x09,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x66, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0DAC, //3500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x6B,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0x0A,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  zhtsr_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x32,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x65,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x10,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x2F,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x01,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x00,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x27,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0xFF,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x1194, //4500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x6E,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0x0A,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 },

  /*****************************************************************************/

  { .ts0601_cmd_set_id                               =  botr9v_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x10,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x6D,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x18,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x24,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x02,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x85, //0, 2
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x01,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x0A, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0x01,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0x00,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x6B,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x1770, //6000
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x70,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0x0A,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00,
    .ts0601_cmd_set_sunday_schedule_dp_id            =  0x47 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  eonebatb_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x10,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x1B,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x18,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x02,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x3A,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00, 

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0xFF,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x23,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x1194, //4500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x00,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  0xFF,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0xFF,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00,
    .ts0601_cmd_set_humidity_dp_id                   =  0x22 },


/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  eone230w_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x10,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x1B,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x18,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x02,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x3A,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00, 

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0xFF,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x23,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x1194, //4500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x00,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  0xFF,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0xFF,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00,
    .ts0601_cmd_set_humidity_dp_id                   =  0x22 },

  { .ts0601_cmd_set_id                               =  e40_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x10,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x1B,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x18,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x03,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00, 
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x02,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x3A,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x8A,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00, 

    .ts0601_cmd_set_child_lock_dp_id                 =  0x28,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF, 
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00, 
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0xFF,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x23,
    .ts0601_cmd_set_battery_level_dp_type            =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x0A,
    
    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x1194, //4500
    
    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x00,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  0xFF,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0xFF,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00,
    .ts0601_cmd_set_humidity_dp_id                   =  0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               = hy_cmd_set,

    .ts0601_cmd_on_dp_id                             = 0x7D,
    .ts0601_cmd_on_dp_type                           = TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       = 0x01,

    .ts0601_cmd_off_dp_id                            = 0x7D, 
    .ts0601_cmd_off_dp_type                          = TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     = 0x00,

    .ts0601_cmd_set_target_heatsetpoint_dp_id        = 0x7E,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      = TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    = 0x6D, 
    .ts0601_cmd_set_temperature_calibration_dp_type  = TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          = 0x7F, 
    .ts0601_cmd_set_local_temperature_dp_type        = TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              = 0x66,
    .ts0601_cmd_set_running_state_dp_type            = TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_running_state_dp_value_idle      = 0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      = 0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              = 0x80, 
    .ts0601_cmd_set_schedule_mode_dp_type            = TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        = 0x86,
    .ts0601_cmd_set_schedule_mode_dp_value_off       = 0x00,

    .ts0601_cmd_set_child_lock_dp_id                 = 0x81, 
    .ts0601_cmd_set_child_lock_dp_type               = TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           = 0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          = 0x00,

    .ts0601_cmd_set_window_detect_dp_id              = 0x00,
    .ts0601_cmd_set_window_detect_dp_type            = 0xFF,
    .ts0601_cmd_set_window_detect_dp_value_on        = 0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       = 0xFF,

    .ts0601_cmd_set_anti_freeze_protect_dp_id        = 0x00,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      = 0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  = 0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off = 0xFF,

    .ts0601_cmd_set_limescale_protect_dp_id          = 0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        = 0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    = 0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   = 0xFF,

    .ts0601_cmd_set_battery_level_dp_id              = 0x00, 
    .ts0601_cmd_set_battery_level_dp_type            = 0xFF,
    .ts0601_cmd_set_low_battery_dp_id                = 0x00,
    .ts0601_cmd_set_low_battery_dp_type              = 0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       = 0x0A, 
    .ts0601_cmd_set_local_temperature_factor         = 0x0A, 
    .ts0601_cmd_set_temperature_calibration_factor   = 0x0A, 

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, //500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x0BB8, //3000

    .ts0601_cmd_set_temperature_hysteresis_dp_id     = 0x6E,  
    .ts0601_cmd_set_temperature_hysteresis_dp_type   = TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_hysteresis_factor    = 0x0A,  

    .ts0601_cmd_set_pi_heating_demand_dp_id          = 0x00,
    .ts0601_cmd_set_humidity_dp_id                   = 0x00 },

/*****************************************************************************/

  { .ts0601_cmd_set_id                               =  xgfeng_cmd_set,
    
    .ts0601_cmd_on_dp_id                             =  0x01,
    .ts0601_cmd_on_dp_type                           =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_on_dp_value_on                       =  0x01,

    .ts0601_cmd_off_dp_id                            =  0x01,
    .ts0601_cmd_off_dp_type                          =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_off_dp_value_off                     =  0x00,
    
    .ts0601_cmd_set_target_heatsetpoint_dp_id        =  0x02,
    .ts0601_cmd_set_target_heatsetpoint_dp_type      =  TUYA_DP_TYPE_VALUE,
    .ts0601_cmd_set_temperature_calibration_dp_id    =  0x13,
    .ts0601_cmd_set_temperature_calibration_dp_type  =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_local_temperature_dp_id          =  0x03,
    .ts0601_cmd_set_local_temperature_dp_type        =  TUYA_DP_TYPE_VALUE,

    .ts0601_cmd_set_running_state_dp_id              =  0x66,
    .ts0601_cmd_set_running_state_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_running_state_dp_value_idle      =  0x00,
    .ts0601_cmd_set_running_state_dp_value_heat      =  0x01,

    .ts0601_cmd_set_schedule_mode_dp_id              =  0x04,
    .ts0601_cmd_set_schedule_mode_dp_type            =  TUYA_DP_TYPE_ENUM,
    .ts0601_cmd_set_schedule_mode_dp_value_on        =  0x01,
    .ts0601_cmd_set_schedule_mode_dp_value_off       =  0x00,

    .ts0601_cmd_set_child_lock_dp_id                 =  0x09,
    .ts0601_cmd_set_child_lock_dp_type               =  TUYA_DP_TYPE_BOOL,
    .ts0601_cmd_set_child_lock_dp_value_on           =  0x01,
    .ts0601_cmd_set_child_lock_dp_value_off          =  0x00,

    .ts0601_cmd_set_window_detect_dp_id              =  0x00,
    .ts0601_cmd_set_window_detect_dp_type            =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_on        =  0xFF,
    .ts0601_cmd_set_window_detect_dp_value_off       =  0xFF,
    
    .ts0601_cmd_set_anti_freeze_protect_dp_id        =  0x00,
    .ts0601_cmd_set_anti_freeze_protect_dp_type      =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_on  =  0xFF,
    .ts0601_cmd_set_anti_freeze_protect_dp_value_off =  0xFF,

    .ts0601_cmd_set_limescale_protect_dp_id          =  0x00,
    .ts0601_cmd_set_limescale_protect_dp_type        =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_on    =  0xFF,
    .ts0601_cmd_set_limescale_protect_dp_value_off   =  0xFF,

    .ts0601_cmd_set_battery_level_dp_id              =  0x00,
    .ts0601_cmd_set_battery_level_dp_type            =  0xFF,
    .ts0601_cmd_set_low_battery_dp_id                =  0x00,
    .ts0601_cmd_set_low_battery_dp_type              =  0xFF,

    .ts0601_cmd_set_target_heatsetpoint_factor       =  0x0A,
    .ts0601_cmd_set_local_temperature_factor         =  0x0A,
    .ts0601_cmd_set_temperature_calibration_factor   =  0x01,

    .ts0601_cmd_set_target_heatsetpoint_min          =  0x01F4, // 500
    .ts0601_cmd_set_target_heatsetpoint_max          =  0x1194, // 4500

    .ts0601_cmd_set_temperature_hysteresis_dp_id     =  0x00,
    .ts0601_cmd_set_temperature_hysteresis_dp_type   =  0xFF,
    .ts0601_cmd_set_temperature_hysteresis_factor    =  0xFF,

    .ts0601_cmd_set_pi_heating_demand_dp_id          =  0x00 }
};

/*****************************************************************************/


namespace Supla {

namespace Control {

class Z2S_TRVInterface : public RemoteOutputInterface, public Element, 
public Z2S_Core {
 
 public:
  Z2S_TRVInterface(uint8_t trv_commands_set, bool onOffOnly = true);

  Supla::Control::HvacBaseEE *getTRVHvac();
  void setTRVHvac(Supla::Control::HvacBaseEE *trv_hvac);

  uint8_t getTRVCommandsSet() {

    return _trv_commands_set;
  }
  
  bool inInitSequence();
  bool inScheduleMode();
  bool isHvacWindowOpened();

  bool isReadyToSend() {

    return _ready_to_send;
  }

  void setReadyToSend(bool ready_to_send) {

    _ready_to_send = ready_to_send;
  }

  void setReadyToSendDelayMs(uint32_t ready_to_send_delay_ms) {

    _ready_to_send_delay_ms = ready_to_send_delay_ms;
  }

  //S3 host, BOTR9V: open sending 60 s after an S3-only restart. Set from the
  //saved setting before the channels are created (telnet BOTR9V-BOOT-TIMER)
  static void enableBootReadyTimer(bool enable) {

    _boot_ready_timer_enabled = enable;
  }

  void setFixedTemperatureCalibration(
    int32_t trv_fixed_temperature_calibration);

  void enableExternalSensorDetection(
    bool enable_external_sensor_detection, uint8_t external_sensor_mode, 
    uint8_t internal_sensor_channel);

  void setTRVTemperatureSetpoint(int32_t trv_temperature_setpoint);

  void setTRVSystemMode(uint8_t trv_system_mode);
  void setTRVRunningState(uint8_t trv_running_state);

  //false after a restart, until the TRV reports whether it is heating or its
  //last state from before a planned restart is restored
  bool isTRVRunningStateKnown() const {

    return _trv_running_state_updated || _restored_output.active;
  }

  //heating state (0/100) or valve opening (0..100) reported by the TRV
  void setTRVOutput(int32_t value);

  //a percentage is shown - an on/off report must not overwrite it
  bool isTRVPercentageKnown() const {

    return !isOnOffOnly() && (_trv_percentage_known ||
      (_restored_output.active && (getOutputValue() > 0)));
  }

  //the shown value is a valve opening: reported as one, or from before a
  //planned restart. Only on/off reported so far (Danfoss): false.
  bool isTRVValveOpeningKnown() const {

    return !isOnOffOnly() && 
      (_trv_percentage_known || _restored_output.active);
  }

  //TRV-ZBT: only newer firmware reports the valve opening. On/off until the
  //first one arrives, a percentage from then on.
  bool isOnOffOnly() const override {

    return RemoteOutputInterface::isOnOffOnly() && !_trv_percentage_reported;
  }

  //call before the first percentage is used
  void setTRVPercentageReported() {

    _trv_percentage_reported = true;
  }

  void setTRVPercentageKnown() {

    _trv_percentage_known = !isOnOffOnly();
  }

  //planned-restart snapshot (z2s_values_snapshot.cpp); age_ms = since the save
  void restoreTRVOutput(uint8_t value, uint32_t age_ms);

  void clearRestoredTRVOutput() {

    _restored_output.clear();
  }

  //0 when the shown state was reported since the last restart
  uint32_t getTRVOutputAgeMs() const {

    return _restored_output.isOnlyRestored() ? 
      _restored_output.ageNow(millis()) : 0;
  }

  void setTRVLocalTemperature(int32_t trv_local_temperature);
  void setTRVTemperatureCalibration(int32_t trv_temperature_calibration);
  void setTRVTemperatureHysteresis(int32_t trv_temperature_hysteresis);

  void setTRVTemperatureSensorType(uint8_t trv_temperature_sensor_type);

  void setTRVChildLock(uint8_t trv_child_lock);
  void setCooperativeChildLock(bool cooperative_child_lock);
  void turnOffTRVScheduleMode();

  void setHvacTemperatureSetpoint(int32_t hvac_temperature_setpoint);

  void setTimeoutSecs(uint32_t timeout_secs);
  void setKeepAliveSecs(uint32_t keep_alive_secs);
  void refreshTimeout();

  void iterateAlways() override;
  //void handleAction(int event, int action) override;

  void sendTRVBacklight(uint8_t backlight);
  void sendTRVChildLock(uint8_t trv_child_lock, bool send_value = true);

protected:

  uint8_t _trv_commands_set;

  HvacBaseEE *_trv_hvac = nullptr;

  bool _ready_to_send = true;

  uint8_t _trv_system_mode         = 0xFF; //unknown state
  bool    _trv_system_mode_updated = false;
  bool    _trv_turn_on = false;

  uint8_t _trv_running_state         = 0;
  bool    _trv_running_state_updated = false;
  bool    _trv_running_state_requested = false; //once per restart
  bool    _trv_percentage_known = false;
  bool    _trv_percentage_reported = false; //by a TRV created as on/off only

  Z2S_TRVRestoredOutput _restored_output;

  int32_t _trv_temperature_setpoint         = 0;
  bool    _trv_temperature_setpoint_updated = false;

  Z2S_TRVProgramGuard _program_guard;

  int32_t _trv_local_temperature         = INT32_MIN;
  int32_t _trv_last_local_temperature    = INT32_MIN;
  bool    _trv_local_temperature_updated = false;

  int32_t _trv_temperature_hysteresis         = INT32_MIN;
  bool    _trv_temperature_hysteresis_updated = false;
  bool    _trv_temperature_hysteresis_enabled = false;

  int32_t _trv_external_sensor_temperature    = INT32_MIN;
  int32_t _trv_last_external_sent             = INT32_MIN;
  bool _trv_external_sensor_detection_enabled = false;
  bool _trv_external_sensor_present           = false;
  bool _trv_external_sensor_changed           = false;       
  Z2S_TRVRemoteSensor _remote_sensor;
  uint8_t _trv_temperature_sensor_type        = 0xFF;
  uint8_t _trv_internal_sensor_channel        = 0xFF;
  uint8_t _trv_external_sensor_mode           = EXTERNAL_TEMPERATURE_SENSOR_IGNORE;

  int32_t _trv_temperature_calibration          = 0; //INT32_MIN;
  int32_t _trv_last_temperature_calibration     = INT32_MIN;
  bool _trv_fixed_temperature_calibration_updated = false;
  bool _calibration_write_pending = false;
  uint32_t _last_calibration_sent_ms = 0;
  //last calibration target the TRV did not accept (rejected or clamped) -
  //never re-sent until the target changes
  int32_t _calibration_not_accepted_target = INT32_MIN;
  uint32_t _calibration_min_interval_ms = 5 * 60 * 1000;
  uint32_t _last_calibration_change_ms = 0;
  bool _calibration_resent = false;

  uint8_t _trv_child_lock = 0xFF;
  bool _trv_child_lock_changed = false;
  bool _cooperative_child_lock = false;

  bool _trv_switch_schedule_off = false;

  uint8_t _in_schedule_mode = 0;
  int32_t _schedule_stored_temperature_setpoint = INT32_MIN;
  uint32_t _in_schedule_mode_timer = 0;

  int32_t _schedule_trv_temperature_setpoint_magic_number = 0;

  volatile int32_t _hvac_temperature_setpoint = INT32_MIN;
  volatile uint32_t _hvac_temperature_setpoint_pending_ms = 0;
  
  uint8_t _temperature_calibration_update_attempt = 0;
  int32_t _temperature_calibration_offset      = 0;
  int32_t _last_temperature_calibration_offset = 0;
  
  int32_t _trv_fixed_temperature_calibration = 0;
  bool  _trv_temperature_calibration_updated = false;

  uint8_t _trv_temperature_calibration_trigger = 100;
  
  //int32_t _temperature_calibration_offset_trigger = 500;

  //uint32_t  _temperature_calibration_update_ms      = 5 * 60 * 1000; //5 minutes
  //uint32_t  _temperature_calibration_last_update_ms = 0;

  bool _hvac_window_opened = false;
  //int32_t  _window_opened_hvac_temperature = INT32_MIN;

  uint8_t _init_sequence = TRV_INIT_DONE; //disabled by default
  uint32_t _init_temperature_setpoint = 0;
  int32_t _stored_temperature_setpoint = INT32_MIN;
  uint8_t _init_ticks = 0;
  bool _init_setpoint_confirmed = false;
  bool _init_running_state_seen = false;
  uint32_t _init_state_entered_ms = 0;

  uint32_t _temperature_ping_ms = 60 * 1000;
  uint32_t _last_temperature_ping_ms = 0;

  uint32_t _thermostat_ping_ms = 20 * 60 * 1000;
  uint32_t _last_thermostat_ping_ms = 0;

  uint32_t  _external_temperature_ping_ms = 10 * 60 * 1000;
  uint32_t  _last_external_temperature_ping_ms = 0;

  uint32_t _refresh_ms      = 5000;
  uint32_t _last_refresh_ms = 0;

  uint32_t  _last_keep_alive_ms = 0;
  uint32_t  _last_seen_ms = 0;
  uint32_t  _last_cmd_sent_ms = 0;

  uint32_t _ready_to_send_delay_ms = 0;

  inline static bool _boot_ready_timer_enabled = true;
  Z2S_BootReadyTimer _boot_ready_timer;

  bool isForcedTemperatureSet();
  void forceTRVTemperature();

  bool isTuyaCmdSet() const;
  bool hasTuyaRunningStateDp() const;
  int32_t quantizeSetpoint(int32_t temperature_setpoint) const;

  void enterInitState(uint8_t init_state, uint32_t millis_ms);
  void finishInitSequence(const char *reason);
  bool runInitSequence(uint32_t millis_ms);

  Z2S_TRVRestoredOutput::Phase getRestoredOutputPhase() const;
  void updateRestoredOutput(uint32_t millis_ms);

  void sendEurotronicHostFlags(uint8_t mode_flag, uint8_t child_lock);

  void sendTRVSystemMode(uint8_t trv_system_mode);
  void sendTRVTemperatureSetpoint(int32_t temperature_setpoint);
  void readTRVLocalTemperature(int32_t local_temperature);
  void sendTRVTemperatureCalibration(int32_t temperature_calibration);
  void sendTRVExternalSensorTemperature(int32_t external_sensor_temperature);
  void sendTRVExternalSensorInput(bool trv_external_sensor_present);
  void sendTPWGZBARemoteTemperature(
    uint8_t sensor_status, int32_t temperature);
  void sendTRVScheduleMode(uint8_t trv_schedule_mode);
  void sendTRVTemperatureHysteresis(int32_t temperature_hysteresis);
  bool readTRVRunningState();
  bool isSonoffTRVZBT();
  void requestRunningStateOnce(uint32_t millis_ms);
  void sendTRVPing();

  void sendHvacTemperatureSetpoint(int32_t temperature_setpoint);
  void updateProgramGuard(uint32_t millis_ms);
};

};  // namespace Control
};  // namespace Supla


#endif //SRC_SUPLA_CONTROL_Z2S_TRV_INTERFACE_H_
