#pragma once
#include "Z2S_log.h"

#include "soc/soc_caps.h"
#include "sdkconfig.h"
#if CONFIG_ZB_ENABLED || defined(USE_GEMINI_PROTOCOL)

#include "ZigbeeEP.h"
#include "ha/esp_zigbee_ha_standard.h"

#define ZB_DEFAULT_GATEWAY_CONFIG()                                                               \
  {                                                                                                  \
    .basic_cfg =                                                                                     \
      {                                                                                              \
        .zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,                                   \
        .power_source = ESP_ZB_ZCL_BASIC_POWER_SOURCE_DEFAULT_VALUE,                                 \
      },                                                                                             \
    .identify_cfg =                                                                                  \
      {                                                                                              \
        .identify_time = ESP_ZB_ZCL_IDENTIFY_IDENTIFY_TIME_DEFAULT_VALUE,                            \
      }                                                                                        \
  }


#define ESP_OTA_SERVER_ENDPOINT       1
#define OTA_UPGRADE_QUERY_JITTER      0x64
#define OTA_UPGRADE_CURRENT_TIME      0x0000
#define OTA_UPGRADE_IMAGE_COUNT       1

#define ZB_OTA_FILE_HEADER_OPTIONAL(fields, key, offset)                    \
{                                                                           \
    memcpy(&fields.key, image_info, sizeof(fields.key));                    \
    offset += sizeof(fields.key);                                           \
}

#define OTA_UPGRADE_FILE_MAGIC_VALUE    0x0BEEF11E
#define OTA_UPGRADE_FILE_HEADER_VERSION 0x0100

typedef uint8_t HeaderString[32];

/**
 * @brief The Zigbee ZCL OTA file header struct.
 *
 */
typedef struct esp_zb_ota_image_header_s {
    uint32_t upgrade_file_id;
    uint16_t header_version;
    uint16_t header_length;
    uint16_t field_control;
    uint16_t manufacturer_id;
    uint16_t image_type;
    uint32_t file_version;
    uint16_t stack_version;
    HeaderString  header_string;
    uint32_t image_size;
} __attribute__ ((packed)) esp_zb_ota_image_header_t;


#define GATEWAY_ENDPOINT_NUMBER                               1

#define TUYA_PRIVATE_CLUSTER_0                                0xE000
#define TUYA_PRIVATE_CLUSTER_1                                0xE001
#define TUYA_PRIVATE_CLUSTER_2                                0xE002

#define TUYA_PRIVATE_CLUSTER_1_POWER_ON_BEHAVIOR_ID           0xD010
#define TUYA_PRIVATE_CLUSTER_1_SWITCH_MODE_ID                 0xD020
#define TUYA_PRIVATE_CLUSTER_1_SWITCH_TYPE_ID                 0xD030

#define TUYA_PRIVATE_CLUSTER_EF00                             0xEF00
#define TUYA_CUSTOM_CLUSTER_EF00                              0xEF00

#define TUYA_REQUEST_CMD                                      0x00 //TUYA_PRIVATE_CLUSTER_EF00
#define TUYA_QUERY_CMD                                        0x03 //TUYA_PRIVATE_CLUSTER_EF00
#define TUYA_SEND_CMD                                         0x04 //TUYA_PRIVATE_CLUSTER_EF00
#define TUYA_SETUP_CMD                                        0xF0 //ESP_ZB_ZCL_CLUSTER_ID_BASIC 

#define TUYA_DATA_REPORT_CMD                                  0x02
#define TUYA_MCU_SYNC_TIME                                    0x24
#define TUYA_MCU_VERSION_REQUEST                              0x10                
#define TUYA_MCU_VERSION_RESPONSE                             0x11
#define TUYA_MCU_GATEWAY_CONNECTION_STATUS_REQUEST            0x25

#define TUYA_MANUFACTURER_CODE                                0x125D

#define IKEA_PRIVATE_CLUSTER                                  0xFC7F
#define IKEA_PRIVATE_CLUSTER_2                                0xFC80
#define IKEA_CUSTOM_CLUSTER_FC7E                              0xFC7E

#define IKEA_CUSTOM_CLUSTER_VOC_MEASUREMENT_ID                0x0000 //SINGLE

#define IKEA_MANUFACTURER_CODE                                0x117C
/*VALLHORN motion sensor (as in z2m lib/ikea.ts, written with manufacturer code)*/
#define IKEA_CUSTOM_CLUSTER_MOTION_SENSOR                     0xFC81
#define IKEA_CUSTOM_CLUSTER_MOTION_ON_ONLY_WHEN_DARK_ID       0x0000 //BOOL 0 always, 1 only when dark
#define IKEA_CUSTOM_CLUSTER_MOTION_ON_TIME_ID                 0x0002 //U16 10..65534 s, bound devices on-time

#define SONOFF_CUSTOM_CLUSTER                                 0xFC11
#define SONOFF_MANUFACTURER_CODE                              0x1286
/*TRVZB attributes*/
#define SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID                   0x0000 //BOOL
#define SONOFF_CUSTOM_CLUSTER_OPEN_WINDOW_ID                  0x6000 //BOOL
#define SONOFF_CUSTOM_CLUSTER_FROST_PROTECTION_TEMPERATURE_ID 0x6002 //S16
#define SONOFF_CUSTOM_CLUSTER_IDLE_STEPS_ID                   0x6003 //U16
#define SONOFF_CUSTOM_CLUSTER_CLOSING_STEPS_ID                0x6004 //U16
#define SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_LIMIT_VOLTAGE     0x6005 //U16
#define SONOFF_CUSTOM_CLUSTER_VALVE_CLOSING_LIMIT_VOLTAGE     0x6006 //U16
#define SONOFF_CUSTOM_CLUSTER_VALVE_MOTOR_RUNNING_VOLTAGE     0x6007 //U16
#define SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_DEGREE            0x600B //U8
#define SONOFF_CUSTOM_CLUSTER_VALVE_CLOSING_DEGREE            0x600C //U8
#define SONOFF_CUSTOM_CLUSTER_EXTERNAL_TEMPERATURE_INPUT      0x600D //INT16
#define SONOFF_CUSTOM_CLUSTER_TEMPERATURE_SENSOR_SELECT       0x600E //U8
#define SONOFF_CUSTOM_CLUSTER_TEMPERATURE_ACCURACY            0x6011 //S16
#define SONOFF_CUSTOM_CLUSTER_TRVZB_PID_MODE                  0x6017 //8BITMAP
#define SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_RATIO_ID          0x6040 //U8 0..100 %, RO, TRV-ZBT (fw >= 1.1.6)
/*SNZB-04P attributes*/
#define SONOFF_CUSTOM_CLUSTER_TAMPER_ID                       0x2000 //U8
/*SNZB-03P attributes*/
#define SONOFF_CUSTOM_CLUSTER_ILLUMINATION_ID                 0x2001 //U8
/*SNZB-06P24 attributes*/
#define SONOFF_CUSTOM_CLUSTER_ENABLE_OCCUPANCY_ZONES_ID       0x2016 //16BITMAP
#define SONOFF_CUSTOM_CLUSTER_ILLUMINANCE_CALIBRATION_ID      0x2018 //INT16
#define SONOFF_CUSTOM_CLUSTER_RADAR_SENSITIVITY_ID            0x2021 //INT8
#define SONOFF_CUSTOM_CLUSTER_SPACIAL_LEARNING_CMD            0x0004 
/*SNZB-09P attributes (tamper: SONOFF_CUSTOM_CLUSTER_TAMPER_ID)*/
#define SONOFF_CUSTOM_CLUSTER_POWER_SUPPLY_MODE_ID            0x0024 //ENUM8 0 battery, 1 external
#define SONOFF_CUSTOM_CLUSTER_ALARM_LIGHT_ENABLE_ID           0x2022 //BOOL
#define SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID             0x2023 //ENUM8
#define SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID           0x2024 //ENUM8 0..3
#define SONOFF_CUSTOM_CLUSTER_ALARM_DURATION_ID               0x2025 //U16 1..900 s
#define SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_ENABLE_ID           0x2026 //BOOL
#define SONOFF_CUSTOM_CLUSTER_ALARM_STATUS_ID                 0x202E //U8 0 none, 1 manual, 2 scene (fw >= 1.1.9)
#define SONOFF_CUSTOM_CLUSTER_ALERT_CMD                       0x000F //LIST_UINT8
#define SONOFF_CUSTOM_CLUSTER_ALERT_CMD_ON                    0x00   //as in z2m
#define SONOFF_CUSTOM_CLUSTER_ALERT_CMD_OFF                   0x01   //as in z2m
#define SONOFF_CUSTOM_CLUSTER_ALERT_CMD_STATUS_REPORT         0x04   //device -> gw: {0x04, alarm status}
#define SONOFF_SIREN_LAST_SOUND_TYPE                          0x0E
#define SONOFF_SIREN_MAX_VOLUME                               0x03
#define SONOFF_SIREN_MIN_DURATION                             1
#define SONOFF_SIREN_MAX_DURATION                             900
/*SWV attributes*/
#define SONOFF_CUSTOM_CLUSTER_RT_IRRIGATION_DURATION_ID       0x5006 //U32
#define SONOFF_CUSTOM_CLUSTER_RT_IRRIGATION_VOLUME_ID         0x5007 //U32
#define SONOFF_CUSTOM_CLUSTER_TIME_IRRIGATION_CYCLE_ID        0x5008
#define SONOFF_CUSTOM_CLUSTER_VOLUME_IRRIGATION_CYCLE_ID      0x5009
#define SONOFF_CUSTOM_CLUSTER_IRRIGATION_CYCLE_MODE_ID        0x5010
/*SWV-ZF2 attributes*/
#define SONOFF_CUSTOM_CLUSTER_MANUAL_DEFAULT_SETTINGS_ID      0x501D //ARRAY
#define SONOFF_CUSTOM_CLUSTER_IRRIGATION_SCHEDULE_STATUS_ID   0x501F //ARRAY

/*EM attributes*/
#define SONOFF_CUSTOM_CLUSTER_AC_CURRENT_ID                   0x7004 //UINT32
#define SONOFF_CUSTOM_CLUSTER_AC_VOLTAGE_ID                   0x7005 //UINT32
#define SONOFF_CUSTOM_CLUSTER_AC_POWER_ID                     0x7006 //UINT32
#define SONOFF_CUSTOM_CLUSTER_AC_ENERGY_TODAY_ID              0x7009 //UINT32
#define SONOFF_CUSTOM_CLUSTER_AC_ENERGY_MONTH_ID              0x700A //UINT32
#define SONOFF_CUSTOM_CLUSTER_AC_ENERGY_YESTERDAY_ID          0x700B //UINT32
#define SONOFF_CUSTOM_CLUSTER_OUTLET_CONTROL_PROTECT_ID       0x7007 //U8
/*ZBMINIR2, MINI-ZB2GS(-L), ZBM5*/
#define SONOFF_CUSTOM_CLUSTER_NETWORK_LED_ID                  0x0001 //BOOL
#define SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_STATE_ID       0x0014 //BOOL (per endpoint on MINI-ZB2GS)
#define SONOFF_CUSTOM_CLUSTER_DELAYED_POWER_ON_TIME_ID        0x0015 //U16 0.5 s units (1..7199)
#define SONOFF_CUSTOM_CLUSTER_DEVICE_WORK_MODE_ID             0x0018 //U8 RO, ZBM5: 0 end device, 1 router
#define SONOFF_CUSTOM_CLUSTER_TURBO_MODE_ID                   0x0012 //S16
#define SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_ID          0x0017 //BOOL
#define SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_MODE_2_ID        0x0019 //8BITMAP MINI-ZB2GS(-L), ZBM5: bit0 ch1, bit1 ch2, bit2 ch3 (write on ep 1)
#define SONOFF_CUSTOM_CLUSTER_DETACHED_RELAY_EVENT_ID         0x0028
/*SNZB-02LD, SNZB-02WD, SNZB-02P*/
#define SONOFF_CUSTOM_CLUSTER_TEMPERATURE_UNITS_ID            0x0007 //U16 //0 Celcius 1 Fahrenheit
#define SONOFF_CUSTOM_CLUSTER_TEMPERATURE_CALIBRATION_ID      0x2003 //S16 -50 +50 0.1 Celcius
#define SONOFF_CUSTOM_CLUSTER_HUMIDITY_CALIBRATION_ID         0x2004 //S16 -50 +50 0.1 %
/*MINI-ZBRBS*/
#define SONOFF_CUSTOM_CLUSTER_EXTERNAL_TRIGGER_MODE_ID        0x0016 //U8
#define SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_ACTION_ID     0x5001 //U8
#define SONOFF_CUSTOM_CLUSTER_MOTOR_CALIBRATION_STATUS_ID     0x5012 //U8
#define SONOFF_CUSTOM_CLUSTER_MOTOR_RUN_STATUS_ID             0x5013 //U8
/*MINI-ZBDIM*/
#define SONOFF_CUSTOM_CLUSTER_DIMMER_CALIBRATION_ACTION_ID    0x001D//CHAR_STR
/*SNZB-02DR2*/
#define SONOFF_CUSTOM_CLUSTER_EXTERNAL_HUMIDITY_INPUT         0x6018 //U16

#define SONOFF_CUSTOM_CLUSTER_REMOTE_SENSOR_DATA              0x601E //ARRAY
/*TP-WGZBA attributes (as in z2m, written without manufacturer code)
  child lock 0x0000, open window 0x6000, frost protection 0x6002 - see TRVZB,
  remote temperature 0x601E - SONOFF_CUSTOM_CLUSTER_REMOTE_SENSOR_DATA*/
#define SONOFF_CUSTOM_CLUSTER_TP_DEFAULT_DISPLAY_PAGE_ID      0x002A //U8 0 ambient, 1 target (fw >= 1.0.6)
#define SONOFF_CUSTOM_CLUSTER_TP_RADAR_SENSITIVITY_ID         0x6020 //U8 0 low, 1 medium, 2 high
#define SONOFF_CUSTOM_CLUSTER_TP_RADAR_DND_ENABLE_ID          0x6021 //BOOL
#define SONOFF_CUSTOM_CLUSTER_TP_SCREEN_WORKING_BRIGHTNESS_ID 0x6023 //U8 0..8
#define SONOFF_CUSTOM_CLUSTER_TP_SCREEN_STANDBY_BRIGHTNESS_ID 0x6024 //U8 0..8
#define SONOFF_CUSTOM_CLUSTER_TP_SCREEN_NIGHT_BRIGHTNESS_ID   0x6025 //U8 0..8
#define SONOFF_CUSTOM_CLUSTER_TP_SCREEN_NIGHT_MODE_ENABLE_ID  0x6026 //BOOL
#define SONOFF_CUSTOM_CLUSTER_TP_RELAY_OUTPUT_TYPE_ID         0x6028 //8BITMAP 0 NO, 1 NC
#define SONOFF_CUSTOM_CLUSTER_TP_HOLIDAY_ENABLE_ID            0x602B //BOOL (fw >= 1.0.6)
#define SONOFF_CUSTOM_CLUSTER_TP_ANTI_STUCK_ENABLE_ID         0x602D //BOOL (fw >= 1.0.6)
#define SONOFF_CUSTOM_CLUSTER_TP_NTC_TEMPERATURE_ID           0x6031 //S16 0.01 C, RO
#define SONOFF_CUSTOM_CLUSTER_TP_OVERHEAT_TEMPERATURE_ID      0x6032 //S16 20..50 C x100
#define SONOFF_CUSTOM_CLUSTER_TP_OVERHEAT_ENABLE_ID           0x6034 //BOOL
#define SONOFF_CUSTOM_CLUSTER_TP_RADAR_ENABLE_ID              0x6035 //BOOL
/*TP-WGZBA NTC fault codes reported in 0x6031 (raw U16)*/
#define SONOFF_TP_NTC_INVALID_UNKNOWN                         0x8000
#define SONOFF_TP_NTC_NOT_CONNECTED                           0x8100
#define SONOFF_TP_NTC_SHORT_CIRCUIT                           0x8200
#define SONOFF_TP_NTC_ADC_INVALID                             0x8300
#define SONOFF_TP_NTC_MINIMUM_RAW                             -27315

#define SONOFF_CUSTOM_CLUSTER_2                               0xFC12

#define SONOFF_CUSTOM_CLUSTER_2_BUTTON_ID                     0x0000 //U8

#define ZOSUNG_IR_CONTROL_CUSTOM_CLUSTER                      0xE004
#define ZOSUNG_IR_TRANSMIT_CUSTOM_CLUSTER                     0xED00

#define ADEO_CUSTOM_CLUSTER                                   0xFE00    

#define PHILIPS_CUSTOM_CLUSTER                                0xFC00
#define PHILIPS_MANUFACTURER_CODE                             0x100B

#define SALUS_IT600_CUSTOM_CLUSTER                            0xFC00
#define SALUS_IT600_MANUFACTURER_CODE                         0x1078
#define SALUS_IT600_THERMOSTAT_ENDPOINT                       0x09
#define SALUS_IT600_THERMOSTAT_DEVICE_NUM                     0x20

#define SALUS_IT600_CMD_SYNC_REQUEST                          0x10
#define SALUS_IT600_CMD_RECORD                                0x31
#define SALUS_IT600_CMD_WRITE                                 0x32
#define SALUS_IT600_CMD_ECHO                                  0x33
#define SALUS_IT600_CMD_SYNC_RESPONSE                         0x81

#define LUMI_CUSTOM_CLUSTER                                   0xFCC0
#define LUMI_MANUFACTURER_CODE                                0x115F
#define LUMI_BASIC_PREVENT_RESET_ID                           0xFFF0 //OCTET STRING, genBasic

#define LUMI_DOOR_LOCK_CLUSTER_VIBRATION_ACTION_ID            0x0055 //U16
#define LUMI_DOOR_LOCK_CLUSTER_VIBRATION_STRENGTH_ID          0x0503 //U16
#define LUMI_DOOR_LOCK_CLUSTER_ANGLE_ID                       0x0505 //U32
#define LUMI_DOOR_LOCK_CLUSTER_X_Y_Z_ID                       0x0508 //U48

#define LUMI_CUSTOM_CLUSTER_MODE_ID                           0x0009 //U8
#define LUMI_CUSTOM_CLUSTER_ILLUMINANCE_ID                    0x0112 //U32
#define LUMI_CUSTOM_CLUSTER_DISPLAY_UNIT_ID                   0x0114 //U8
#define LUMI_CUSTOM_CLUSTER_CLICK_MODE_ID                     0x0125 //U8 fast (single only): 1, multi: 2
#define LUMI_CUSTOM_CLUSTER_AIR_QUALITY_ID                    0x0129 //U8

#define LUMI_CUSTOM_CLUSTER_TRV_SYSTEM_MODE_ID                0x0271 //U8
#define LUMI_CUSTOM_CLUSTER_TRV_PRESET_ID                     0x0272 //U8 manual: 0, auto: 1, away: 2
#define LUMI_CUSTOM_CLUSTER_TRV_WINDOW_DETECTION_ID           0x0273 //U8
#define LUMI_CUSTOM_CLUSTER_TRV_CHILD_LOCK_ID                 0x0277 //U8
#define LUMI_CUSTOM_CLUSTER_TRV_SENSOR_TYPE_ID                0x027E //
#define LUMI_CUSTOM_CLUSTER_TRV_BATTERY_ID                    0x040A //
#define LUMI_CUSTOM_CLUSTER_TRV_SCHEDULE_MODE_ID              0x027D //U8

#define LUMI_CUSTOM_CLUSTER_W500_HYSTERESIS_ID                0x030C //U8
#define LUMI_CUSTOM_CLUSTER_W500_PRESET_ID                    0x0311//U8 manual:8

#define LUMI_CUSTOM_CLUSTER_SMOKE_ALARM_ID                    0x013A
#define LUMI_CUSTOM_CLUSTER_SMOKE_DENSITY_ID                  0x013B
#define LUMI_CUSTOM_CLUSTER_BUZZER_1_ID                       0x013E //U32
#define LUMI_CUSTOM_CLUSTER_BUZZER_2_ID                       0x0126 //U8
#define LUMI_CUSTOM_CLUSTER_BUZZER_MANUAL_MUTE_ID             0x0126 //U8
#define LUMI_CUSTOM_CLUSTER_BUZZER_MANUAL_ALARM_ID            0x013D //U8
#define LUMI_CUSTOM_CLUSTER_HEARTBEAT_INDICATOR_ID            0x013C //U8
#define LUMI_CUSTOM_CLUSTER_SELFTEST_ID                       0x0127 //BOOL
#define LUMI_CUSTOM_CLUSTER_LINKAGE_ALARM_ID                  0x014B //U8

#define LUMI_CUSTOM_CLUSTER_FFF2_CMD_ID                       0xFFF2 //0x41

#define LUMI_CUSTOM_FIRMWARE_VERSION_ID                       0x00EE //U32
#define LUMI_CUSTOM_FLIP_INDICATOR_LIGHT_ID                   0x00F0 //U8
#define LUMI_CUSTOM_SWITCH_OPERATION_MODE_ID                  0x0200 //U8
#define LUMI_CUSTOM_POWER_OUTAGE_MEMORY_ID                    0x0201 //BOOL
#define LUMI_CUSTOM_CHARGING_PROTECTION_ID                    0x0202 //BOOL
#define LUMI_CUSTOM_LED_INDICATOR_ID                          0x0203 //BOOL
#define LUMI_CUSTOM_CHARGING_PROTECTION_POWER_LIMIT_ID        0x0206 //ESP_ZB_ZCL_ATTR_TYPE_SINGLE
#define LUMI_CUSTOM_OVERLOAD_PROTECTION_ID                    0x020B //ESP_ZB_ZCL_ATTR_TYPE_SINGLE
#define LUMI_ATTRIBUTE_TRAVERSE_TIME_ID                       0x0403 //U8
#define LUMI_ATTRIBUTE_CURTAIN_MOTOR_STATE_ID                 0x0404
#define LUMI_CUSTOM_CURTAIN_CALIBRATION_CMD_ID                0x0407 //U8
#define LUMI_CUSTOM_CURTAIN_POSITION_ID                       0x041F //U8
#define LUMI_CUSTOM_CURTAIN_CURRENT_STATUS_ID                 0x0421 //U8
#define LUMI_CUSTOM_MINIMAL_DIMMING_RANGE_ID                  0x0515 //U8
#define LUMI_CUSTOM_MAXIMAL_DIMMING_RANGE_ID                  0x0516 //U8           
#define LUMI_CUSTOM_POWER_ON_BEHAVIOR_ID                      0x0517 //U8

#define LUMI_ATTRIBUTE_BATTERY_ID                             0x01 //ESP_ZB_ZCL_ATTR_TYPE_U16
#define LUMI_ATTRIBUTE_CONTACT_ID                             0x64 //ESP_ZB_ZCL_ATTR_TYPE_BOOL
#define LUMI_ATTRIBUTE_TEMPERATURE_ID                         0x64 //ESP_ZB_ZCL_ATTR_TYPE_S16
#define LUMI_ATTRIBUTE_HUMIDITY_ID                            0x65 //ESP_ZB_ZCL_ATTR_TYPE_U16
#define LUMI_ATTRIBUTE_PRESSURE_ID                            0x66 //ESP_ZB_ZCL_ATTR_TYPE_S32
#define LUMI_ATTRIBUTE_VOC_ID                                 0x66 //ESP_ZB_ZCL_ATTR_TYPE_U16
#define LUMI_ATTRIBUTE_AIR_QUALITY_ID                         0x67 //ESP_ZB_ZCL_ATTR_TYPE_U8
#define LUMI_ATTRIBUTE_ENERGY_ID                              0x95 //ESP_ZB_ZCL_ATTR_TYPE_SINGLE
#define LUMI_ATTRIBUTE_VOLTAGE_ID                             0x96 //ESP_ZB_ZCL_ATTR_TYPE_SINGLE
#define LUMI_ATTRIBUTE_CURRENT_ID                             0x97 //ESP_ZB_ZCL_ATTR_TYPE_SINGLE
#define LUMI_ATTRIBUTE_POWER_ID                               0x98 //ESP_ZB_ZCL_ATTR_TYPE_SINGLE

#define LUMI_ATTRIBUTE_RSD_BATTERY_ID                         0x65 //U8

#define LUMI_ATTRIBUTE_SMOKE_ID                               0x0A0 //U16
#define LUMI_ATTRIBUTE_SMOKE_DENSITY_ID                       0x0A1 //U8
#define LUMI_ATTRIBUTE_TEST_STATE_ID                          0x0A2 //U8
#define LUMI_ATTRIBUTE_BUZZER_MANUAL_MUTE_ID                  0x0A3 //U8
#define LUMI_ATTRIBUTE_HEARTBEAT_INDICATOR_ID                 0x0A4 //U8
#define LUMI_ATTRIBUTE_LINKAGE_ALARM_ID                       0x0A5 //U8
#define LUMI_ATTRIBUTE_BUZZER_MANUAL_MUTE_2_ID                0x126
#define LUMI_ATTRIBUTE_TEST_STATE_2_ID                        0x127
#define LUMI_ATTRIBUTE_SMOKE_2_ID                             0x13A
#define LUMI_ATTRIBUTE_SMOKE_DENSITY_2_ID                     0x13B
#define LUMI_ATTRIBUTE_HEARTBEAT_INDICATOR_2_ID               0x13C
#define LUMI_ATTRIBUTE_BUZZER_MANUAL_ALARM_ID                 0x13D
#define LUMI_ATTRIBUTE_LINKAGE_ALARM_2_ID                     0x14B
#define LUMI_ATTRIBUTE_LINKAGE_ALARM_STATE_ID                 0x14C


#define DEVELCO_CUSTOM_CLUSTER                                0xFC03
#define DEVELCO_MANUFACTURER_CODE                             0x1015

#define DEVELCO_CUSTOM_CLUSTER_MEASURED_VALUE_ID              0x0000
#define DEVELCO_CUSTOM_CLUSTER_MIN_MEASURED_VALUE_ID          0x0001
#define DEVELCO_CUSTOM_CLUSTER_MAX_MEASURED_VALUE_ID          0x0002
#define DEVELCO_CUSTOM_CLUSTER_RESOLUTION_ID                  0x0003

#define BOSCH_TRV_OPERATING_MODE_ID                           0x4007 //ENUM8 
#define BOSCH_TRV_EXTERNAL_TEMPERATURE_INPUT_ID               0x4040 //S16
#define BOSCH_MANUFACTURER_CODE                               0x1209
#define BOSCH_HEATING_DEMAND_ID                               0x4020

#define EUROTRONIC_MANUFACTURER_CODE                          0x1037
#define EUROTRONIC_CURRENT_HEATING_SETPOINT_ID                0x4003 //S16
#define EUROTRONIC_VALVE_POSITION_ID                          0x4001 //U8 
#define EUROTRONIC_HOST_FLAGS_ID                              0x4008 //U24 bit 0 =1, bit 1=1 OFF, bit 2=1 HEAT, CHILD LOCK bit3

#define DANFOSS_MANUFACTURER_CODE                             0x1246

#define DANFOSS_EXTERNAL_TEMPERATURE_INPUT_ID                 0x4015 //S16
#define DANFOSS_RADIATOR_COVERED_ID                           0x4016 //BOOL

#define SHELLY_RPC_CLUSTER_ENDPOINT_ID                        0xEF

#define SHELLY_MANUFACTURER_CODE                              0x1490

#define SHELLY_CUSTOM_CLUSTER_ID_RPC                          0xFC01
#define SHELLY_CUSTOM_CLUSTER_ID_WS90_WIND                    0xFC01

#define SHELLY_WS90_WIND_WIND_SPEED_ID                        0x0000 //U16
#define SHELLY_WS90_WIND_WIND_DIRECTION_ID                    0x0004 //U16
#define SHELLY_WS90_WIND_GUST_SPEED_ID                        0x0007 //U16

#define SHELLY_CUSTOM_CLUSTER_ID_WS90_UV                      0xFC02

#define SHELLY_WS90_UV_UV_INDEX_ID                            0x0000 //U8

#define SHELLY_CUSTOM_CLUSTER_ID_WS90_RAIN                    0xFC03

#define SHELLY_WS90_RAIN_RAIN_STATUS_ID                       0x0000 //BOOL
#define SHELLY_WS90_RAIN_PRECIPITATION_ID                     0x0001 //U24

#define ZIBI_CUSTOM_CLUSTER_ID_CARBON_MONOXIDE_MEASUREMENT    0x840C

#define SLACKY_DIY_CUSTOM_CLUSTER                             0xFF65

#define SLACKY_DIY_CUSTOM_CLUSTER_TX_POWER_ID                 0x0000 //ENUM8

#define SLACKY_DIY_MANUFACTURER_CODE                          0x6565


#define HEIMAN_CUSTOM_CLUSTER                                 0xFC90

#define HEIMAN_CUSTOM_CLUSTER_SMOKE_CONCENTRATION_LEVEL_ID    0x0016 //U8
#define HEIMAN_CUSTOM_CLUSTER_SMOKE_CHAMBER_CONT_LEVEL_ID     0x0017 //U8
#define HEIMAN_CUSTOM_CLUSTER_SMOKE_CONCENTRATION_UNIT_ID     0x0018 //U8

#define HEIMAN_MANUFACTURER_CODE                              0x120B

#define OSRAM_CUSTOM_CLUSTER                                  0xFC0F

#define OSRAM_CUSTOM_CLUSTER_SAVE_STARTUP_PARAMS_CMD_ID       0x0001 //no payload
#define OSRAM_CUSTOM_CLUSTER_RESET_STARTUP_PARAMS_CMD_ID      0x0002 //no payload
#define OSRAM_CUSTOM_CLUSTER_SET_POWER_ON_STATE_CMD_ID        0x000C //U8

#define OSRAM_MANUFACTURER_CODE                               0x110C


#define CUSTOM_CMD_SYNC                                       true
#define CUSTOM_CMD_ASYNC                                      false

#define ZCL_CMD_TSN_UNKNOWN 0x00
#define ZCL_CMD_TSN_SYNC    0x01
#define ZCL_CMD_TSN_ASYNC   0x02


#define ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID 0x0021
#define ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID              0x0020


typedef struct findcb_userdata_s {
  uint8_t   _endpoint;
  uint8_t   _device_endpoint;
  uint16_t  _device_address;
  uint16_t  _cluster_id;
} findcb_userdata_t;

typedef struct query_basic_cluster_data_s {
  char zcl_manufacturer_name[32];
  uint8_t zcl_version_id;
  uint8_t zcl_application_version_id;
  uint8_t zcl_power_source_id;
  char zcl_model_name[32];
  char software_build_ID[16];
} query_basic_cluster_data_t;

typedef struct zbg_device_params_s {
  uint32_t model_id;
  esp_zb_ieee_addr_t ieee_addr;
  uint8_t zb_device_id;
  uint8_t endpoint;
  //uint8_t endpoint_counter;
  uint16_t cluster_id;
  uint16_t short_addr;
  //uint32_t user_data;
} zbg_device_params_t;

typedef struct zbg_device_unit_s {
  uint8_t record_id;
  esp_zb_ieee_addr_t ieee_addr;
  uint16_t short_addr;
  //uint32_t model_id;
  uint32_t last_seen_ms;
  //uint32_t keep_alive_ms;
  //uint32_t timeout_ms;
  int8_t last_rssi;
} zbg_device_unit_t;

class GeminiBridge;

class ZigbeeGateway : public ZigbeeEP {

friend class GeminiBridge;

public:
  ZigbeeGateway(uint8_t endpoint);
  ~ZigbeeGateway() {};

  /*std::list<zbg_device_params_t *> getGatewayDevices() const {
    return _gateway_devices;
  }
  void addGatewayDevice(zbg_device_params_t * device){ 
    if (device) _gateway_devices.push_back(device);
  }*/
  std::list<zbg_device_params_t *> getJoinedDevices() const {
    return _joined_devices;
  }
  zbg_device_params_t * getLastJoinedDevice() { 

    zbg_device_params_t *last_joined_device = NULL;
    
    if (!_joined_devices.empty()) {
      
      last_joined_device = _joined_devices.back();
      _joined_devices.pop_back(); 
    }
    return last_joined_device;
  }
  void printGatewayDevices();
  void printJoinedDevices();
  static bool isNewDeviceJoined() {
    return _new_device_joined;
  }
  static void clearNewDeviceJoined() {

    _new_device_joined = false;
  }

  static void lockJoinedDevices();
  static void unlockJoinedDevices();
  void pushJoinedDevice(const zbg_device_params_t *incoming);
  zbg_device_params_t *popJoinedDevice();
  void clearNewDeviceJoinedIfEmpty();
  

  static void setActivePairing(bool active_pairing) {

    _active_pairing = active_pairing;
  }

  static bool getActivePairing() {

    return _active_pairing;
  }

  static query_basic_cluster_data_t * getQueryBasicClusterData() {
    return &_last_device_query;
  }
  static void clearQueryBasicClusterData() {
    memset(&_last_device_query, 0, sizeof(query_basic_cluster_data_t));
  }
  static esp_zb_zcl_attribute_t * getReadAttrLastResult() {
    return &_read_attr_last_result;
  }
  static esp_zb_zcl_read_report_config_resp_variable_t * 
    getReportConfigRespVariableLastResult() {
    return &_read_report_config_resp_variable_last_result;
  }


  static esp_zb_zcl_status_t * getReadAttrStatusLastResult() {
    return &_read_attr_status_last_result;
  }

  static esp_zb_zcl_status_t * getConfigReportStatusLastResult() {
    return &_config_report_status_last_result;
  }

  static esp_zb_zcl_status_t * getWriteAttrStatusLastResult() {
    return &_write_attr_status_last_result;
  }

  static esp_zb_zcl_status_t * getCustomCmdStatusLastResult() {
    return &_custom_cmd_status_last_result;
  }

  static uint16_t * getWriteAttrAttributeIdLastResult() {
    return &_write_attr_attribute_id_last_result;
  }

  static uint8_t * getCustomCmdRespToCmdLastResult() {
    return &_custom_cmd_resp_to_cmd_last_result;
  }

  void zbPrintDeviceDiscovery (zbg_device_params_t * device);

  static void bindDeviceCluster(
    zbg_device_params_t *, uint16_t cluster_id, uint8_t groupcast_flag = 0);

  static void bindDeviceCluster2(zbg_device_params_t *, uint16_t cluster_id);

  static void bindDevices(
  esp_zb_ieee_addr_t src_ieee_addr, esp_zb_ieee_addr_t dst_ieee_addr,
  uint16_t dst_short_addr, uint8_t src_endpoint, uint8_t dst_endpoint, 
  uint16_t cluster_id, bool unbind = false);

  static void unbindLocalDeviceCluster(
    zbg_device_params_t *, uint16_t cluster_id);

  bool zbQueryDeviceBasicCluster(
    zbg_device_params_t * device, bool single_attribute = false, 
    uint16_t attribute_id = 0x00);

  void zbReadBasicCluster(
    esp_zb_zcl_addr_t src_address, uint16_t src_endpoint, uint16_t cluster_id,
    esp_zb_zcl_attribute_t *attribute, uint8_t tsn = 0,
    esp_zb_zcl_status_t status = ESP_ZB_ZCL_STATUS_SUCCESS,
    bool is_read_resp = false) override;

  bool setClusterReporting(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id,
    uint8_t attribute_type, uint16_t min_interval, uint16_t max_interval, 
    uint16_t delta, bool ack, 
    uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
    uint8_t disable_default_response = 1, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0);

  bool setClusterReportingExt(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id,
    uint8_t attribute_type, uint16_t min_interval, uint16_t max_interval, 
    void *delta, bool ack, 
    uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
    uint8_t disable_default_response = 1, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0);

  void readClusterReportCmd(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id, 
    bool ack, uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
    uint8_t disable_default_response = 1, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0);

  bool readClusterReportCfgCmd(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id, 
    bool ack, uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
    uint8_t disable_default_response = 1, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0);

  bool sendAttributeRead(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id, 
    bool ack = false, uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
    uint8_t disable_default_response = 1, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0, uint8_t src_endpoint = GATEWAY_ENDPOINT_NUMBER);

  bool sendAttributeRead(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t cluster_id, 
    uint16_t attribute_id, bool ack = false, 
    uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
    uint8_t disable_default_response = 1, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0, uint8_t src_endpoint = GATEWAY_ENDPOINT_NUMBER);

  void sendAttributesRead(
    zbg_device_params_t * device, uint16_t cluster_id, uint8_t attr_number, 
    uint16_t *attribute_ids);

  void sendAttributesRead(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t cluster_id,
    uint8_t attr_number, uint16_t *attribute_ids);

  bool sendAttributeWrite(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id, 
    esp_zb_zcl_attr_type_t attribute_type, uint16_t attribute_size, 
    void *attribute_value, bool ack = false, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0, bool disable_default_response = false,
    uint8_t src_endpoint = GATEWAY_ENDPOINT_NUMBER);

  bool sendAttributeWrite(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t cluster_id, 
    uint16_t attribute_id, esp_zb_zcl_attr_type_t attribute_type, 
    uint16_t attribute_size, void *attribute_value, bool ack = false, 
    uint8_t manuf_specific = 0, uint16_t manuf_code = 0, 
    bool disable_default_response = false,
    uint8_t src_endpoint = GATEWAY_ENDPOINT_NUMBER);

  bool sendAttributeWriteExt(
    zbg_device_params_t * device, uint16_t cluster_id, uint16_t attribute_id, 
    esp_zb_zcl_attr_type_t attribute_type, uint16_t attribute_size, 
    void *attribute_value, bool ack = false, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0, bool disable_default_response = false, 
    uint16_t profile_id = ESP_ZB_AF_HA_PROFILE_ID);

  bool sendAttributeWriteExt(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t cluster_id, 
    uint16_t attribute_id, esp_zb_zcl_attr_type_t attribute_type, 
    uint16_t attribute_size, void *attribute_value, bool ack = false, 
    uint8_t manuf_specific = 0, uint16_t manuf_code = 0, 
    bool disable_default_response = false, 
    uint16_t profile_id = ESP_ZB_AF_HA_PROFILE_ID);

  void sendIASzoneEnrollResponseCmd(
    zbg_device_params_t *device, uint8_t enroll_rsp_code, uint8_t zone_id);

  void sendOnOffCmd(zbg_device_params_t *device, bool value);

  void sendOnOffCmd(uint16_t short_addr, uint8_t dst_endpoint, bool value); 

  void sendLevelMoveToLevelCmd(
    zbg_device_params_t *device, uint8_t level, uint16_t transition_time, 
    bool withOnOff = false);

  void sendLevelMoveToLevelCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint8_t level, 
    uint16_t transition_time, bool withOnOff = false);

  void sendColorMoveToHueCmd(
    zbg_device_params_t *device, uint8_t hue, uint8_t directon, 
    uint16_t transition_time);

  void sendColorMoveToHueCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint8_t hue, uint8_t directon, 
    uint16_t transition_time);

  void sendColorMoveToSaturationCmd(
    zbg_device_params_t *device, uint8_t saturation, uint16_t transition_time);
  
  void sendColorMoveToSaturationCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint8_t saturation, 
    uint16_t transition_time);

  void sendColorMoveToHueAndSaturationCmd(
    zbg_device_params_t *device, uint8_t hue, uint8_t saturation, 
    uint16_t transition_time);

  void sendColorMoveToHueAndSaturationCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint8_t hue, 
    uint8_t saturation, uint16_t transition_time);

  void sendColorEnhancedMoveToHueAndSaturationCmd(
    zbg_device_params_t *device, uint16_t enhanced_hue, uint8_t saturation, 
    uint16_t transition_time);

  void sendColorEnhancedMoveToHueAndSaturationCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t enhanced_hue, 
    uint8_t saturation, uint16_t transition_time);

  void sendColorMoveToColorCmd(
    zbg_device_params_t *device, uint16_t color_x, uint16_t color_y, 
    uint16_t transition_time);

  void sendColorMoveToColorCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t color_x, 
    uint16_t color_y, uint16_t transition_time);

  void sendColorMoveToColorTemperatureCmd(
    zbg_device_params_t *device, uint16_t color_temperature, 
    uint16_t transition_time);

  void sendColorMoveToColorTemperatureCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint16_t color_temperature, 
    uint16_t transition_time);

  void sendWindowCoveringCmd(
    zbg_device_params_t *device, uint8_t cmd_id, void *cmd_value);

  void sendWindowCoveringCmd(
    uint16_t short_addr, uint8_t dst_endpoint, uint8_t cmd_id, 
    void *cmd_value);

  void sendAddGroupRequestCmd(
    zbg_device_params_t *device, uint16_t group_id, bool local = false);

  void sendIEEEAddrReqCmd(zbg_device_params_t *device, bool ack);

  void sendDeviceLeaveRequest(
    esp_zb_ieee_addr_t ieee_addr, uint16_t short_addr, bool remove_children,
    bool rejoin);

  esp_err_t sendOTAUpgradeServerNotifyRequest(
    esp_zb_ieee_addr_t ieee_addr, uint8_t *ota_file_start, 
    esp_zb_ota_next_data_callback_t esp_zb_ota_next_data_callback);

  void clearLocalBindings();

  void sendSimpleDescriptorRequestCmd(
    uint16_t addr_of_interest, uint8_t endpoint, void *user_ctx);

  void sendDeviceFactoryReset(
    zbg_device_params_t *device, bool isTuya = false);

  bool sendCustomClusterCmd(
    zbg_device_params_t * device, int16_t custom_cluster_id, 
    uint16_t custom_command_id, esp_zb_zcl_attr_type_t data_type, 
    uint16_t custom_data_size, uint8_t *custom_data, bool ack = false, 
    uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 
    uint8_t disable_default_response = 0, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0);

  bool sendCustomClusterCmd(
    uint16_t short_addr, uint8_t dst_endpoint, int16_t custom_cluster_id, 
    uint16_t custom_command_id, esp_zb_zcl_attr_type_t data_type, 
    uint16_t custom_data_size, uint8_t *custom_data, bool ack = false, 
    uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 
    uint8_t disable_default_response = 0, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0);

  bool sendAPSDEDataRequestCmd(
    uint16_t short_addr, uint8_t tsn, uint8_t dst_endpoint, 
    uint16_t cluster_id, uint8_t command_id, uint8_t payload_size, 
    uint8_t *payload_data, uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 
    uint8_t disable_default_response = 0, uint8_t manuf_specific = 0, 
    uint16_t manuf_code = 0, bool is_global = false, 
    uint16_t profile_id = ESP_ZB_AF_HA_PROFILE_ID);

  void onElectricalMeasurementReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {
    _on_electrical_measurement_receive = callback;
  }
  void onBinaryInputReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {
    _on_binary_input_receive = callback;
  }
  void onMultistateInputReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *, bool)) {
    _on_multistate_input_receive = callback;
  }
  void onAnalogInputReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *, bool)) {
    _on_analog_input_receive = callback;
  }
  void onMeteringReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {
    _on_metering_receive = callback;
  }
  void onBasicReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {
    _on_basic_receive = callback;
  }
  
  void onDoorLockReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {

    _on_door_lock_receive = callback;
  }

  void onSonoffCustomClusterReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {

    _on_sonoff_custom_cluster_receive = callback;
  }

  void onFCXXCustomClusterReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {

    _on_fcxx_custom_cluster_receive = callback;
  }

  void onLumiCustomClusterReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_attribute_t *)) {

    _on_lumi_custom_cluster_receive = callback;
  }

  void onIkeaCustomClusterReceive(
    void (*callback)(uint16_t short_addr, uint16_t endpoint_id, 
    uint16_t cluster_id, const esp_zb_zcl_attribute_t *)) {

    _on_ikea_custom_cluster_receive = callback;
  }
  
  void onTemperatureReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_temperature_receive = callback;
  }

  void onHumidityReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_humidity_receive = callback;
  }

  void onPressureReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_pressure_receive = callback;
  }

  void onConcentrationReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_concentration_receive = callback;
  }

  void onIlluminanceReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_illuminance_receive = callback;
  }

  void onFlowReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_flow_receive = callback;
  }

  void onOccupancyReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_occupancy_receive = callback;
  }

  void onOnOffReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_on_off_receive = callback;
  }

  void onTimeReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {

    _on_time_receive = callback;
  }

  void onBatteryReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {
    _on_battery_receive = callback;
  }

  void onCurrentLevelReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {
    
    _on_current_level_receive = callback;
  }

  void onColorControlReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {
    
    _on_color_control_receive = callback;
  }

  void onThermostatReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {
    
    _on_thermostat_receive = callback;
  }

  void onThermostatUIReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {
    
    _on_thermostat_ui_receive = callback;
  }

  void onWindowCoveringReceive(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t,
    const esp_zb_zcl_attribute_t *)) {
    
    _on_window_covering_receive = callback;
  }

  void onIASzoneStatusChangeNotification(
    void (*callback)(uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_ias_zone_status_change_notification_message_t *, 
    const esp_zb_zcl_attribute_t *)) {
    
    _on_IAS_zone_status_change_notification = callback;
  }

  void onCustomCmdReceive(
    bool (*callback)(uint16_t short_addr, uint16_t endpoint_id, 
    uint16_t cluster_id, uint8_t cmd_id, uint16_t group_id, 
    uint8_t buffer_size, uint8_t *buffer)) {
    _on_custom_cmd_receive = callback;
  }

  void onCmdCustomClusterReceive(
    void (*callback)(uint8_t tsn, esp_zb_ieee_addr_t ieee_addr, 
    uint16_t short_addr, uint16_t endpoint_id, uint16_t cluster_id, 
    uint8_t command_id, uint16_t payload_size, uint8_t *payload)) {
    _on_cmd_custom_cluster_receive = callback;
  }
  void onBoundDevice(void (*callback)(zbg_device_params_t *, bool)) {
    _on_bound_device = callback;
  }
  void onBTCBoundDevice(
    bool (*callback)(zbg_device_params_t *, uint8_t count, 
    uint8_t position)) {
    _on_btc_bound_device = callback;
  }
  void onDeviceUpdate(void (*callback)(uint16_t, esp_zb_ieee_addr_t, uint8_t)) {
    _on_device_update = callback;
  }
  void onDeviceAnnce(uint8_t (*callback)(uint16_t, esp_zb_ieee_addr_t)) {
    _on_device_annce = callback;
  }
  void onDeviceRejoin(void (*callback)(uint16_t, esp_zb_ieee_addr_t)) {
    _on_device_rejoin = callback;
  }
  void onDeviceLeave(
    void (*callback)(uint16_t, esp_zb_ieee_addr_t, uint8_t)) {
    _on_device_leave = callback;
  }
  void onUpdateDeviceLastRssi(void (*callback)(uint16_t, int8_t)) {
    _on_update_device_last_rssi = callback;
    //_on_update_device_last_rssi = nullptr;
  }
  void onFillOTABuffer(size_t (*callback)(uint8_t *, uint32_t, uint8_t)) {
    _on_fill_ota_buffer = callback;
  }  

private:
  // save instance of the class in order to use it in static functions
  static ZigbeeGateway *_instance;

  static volatile bool _active_pairing;

  static findcb_userdata_t findcb_userdata;
  static volatile bool _last_bind_success;
  static volatile esp_zb_zdp_status_t _last_bind_status;
  static volatile bool _in_binding;
  static volatile bool _new_device_joined;

  static query_basic_cluster_data_t _last_device_query;
  static esp_zb_zcl_attribute_t _read_attr_last_result;
  static uint8_t _read_attr_last_result_value_buffer[256];
  static esp_zb_zcl_read_report_config_resp_variable_t 
    _read_report_config_resp_variable_last_result;
  static esp_zb_zcl_status_t _config_report_status_last_result;
  static esp_zb_zcl_status_t _read_attr_status_last_result;
  static esp_zb_zcl_status_t _write_attr_status_last_result;
  static uint16_t _write_attr_attribute_id_last_result;
  static esp_zb_zcl_status_t _custom_cmd_status_last_result;
  static uint8_t _custom_cmd_resp_to_cmd_last_result;

  static volatile uint8_t _read_attr_last_tsn;
  static volatile uint8_t _read_attr_last_tsn_flag;
  static volatile uint8_t _custom_cmd_last_tsn;
  static volatile uint8_t _custom_cmd_last_tsn_flag;
  static volatile uint8_t _set_config_last_tsn;
  static volatile uint8_t _set_config_last_tsn_flag;
  static volatile uint8_t _read_config_last_tsn;
  static volatile uint8_t _read_config_last_tsn_flag;
  static volatile uint8_t _write_attr_last_tsn;
  static volatile uint8_t _write_attr_last_tsn_flag;
  static volatile bool     _basic_query_active;
  static volatile uint8_t  _basic_query_tsn;
  static volatile uint16_t _basic_query_short_addr;
  static volatile uint16_t _basic_query_attr_id;
  static volatile bool     _basic_query_attr_ok;

  static volatile uint8_t _write_ext_current_tsn;
  
  void (*_on_sonoff_custom_cluster_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_fcxx_custom_cluster_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_lumi_custom_cluster_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_ikea_custom_cluster_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_IAS_zone_status_change_notification)(
    uint16_t short_addr, uint16_t, uint16_t, 
    const esp_zb_zcl_ias_zone_status_change_notification_message_t *, 
    const esp_zb_zcl_attribute_t *);

  void (*_on_temperature_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_humidity_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_pressure_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_concentration_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_illuminance_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_flow_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_occupancy_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_on_off_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_time_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_electrical_measurement_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_binary_input_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_multistate_input_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *, 
    bool);

  void (*_on_analog_input_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *,
    bool);

  void (*_on_metering_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_basic_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_battery_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_current_level_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_color_control_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_thermostat_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_thermostat_ui_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_door_lock_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  void (*_on_window_covering_receive)(
    uint16_t short_addr, uint16_t, uint16_t, const esp_zb_zcl_attribute_t *);

  bool (*_on_custom_cmd_receive)(
    uint16_t short_addr, uint16_t, uint16_t, uint8_t, uint16_t, uint8_t, 
    uint8_t *);

  void (*_on_cmd_custom_cluster_receive)(
    uint8_t, esp_zb_ieee_addr_t ieee_addr, uint16_t, uint16_t, uint16_t, 
    uint8_t, uint16_t, uint8_t *);

  void (*_on_bound_device)(zbg_device_params_t *, bool);
  bool (*_on_btc_bound_device)(zbg_device_params_t *, uint8_t count, 
    uint8_t position);

  void (*_on_device_update)(uint16_t, esp_zb_ieee_addr_t, uint8_t);
  uint8_t (*_on_device_annce)(uint16_t, esp_zb_ieee_addr_t);
  void (*_on_device_rejoin)(uint16_t, esp_zb_ieee_addr_t);
  void (*_on_device_leave)(uint16_t, esp_zb_ieee_addr_t, uint8_t);
  void (*_on_update_device_last_rssi)(uint16_t, int8_t);
  
  size_t (*_on_fill_ota_buffer)(uint8_t *ota_buffer, uint32_t ota_offset, 
    uint8_t size);

  void findEndpoint(esp_zb_zdo_match_desc_req_param_t *cmd_req);

  bool zbRawCmdHandler(
    uint8_t seq_number, esp_zb_zcl_addr_t source, int8_t rssi, 
    uint8_t src_endpoint, uint8_t dst_endpoint, uint16_t cluster_id, 
    uint8_t cmd_id, uint16_t group_id, bool is_common_command, 
    bool disable_default_response, bool is_manuf_specific, 
    uint16_t manuf_specific, uint8_t buffer_size, uint8_t *buffer);

  static void bindCb(esp_zb_zdp_status_t zdo_status, void *user_ctx);
  static bool executeBindRequest(
    esp_zb_zdo_bind_req_param_t *bind_req, const zbg_device_params_t *device, bool unbind);
  static void bindDevicesCb(esp_zb_zdp_status_t zdo_status, void *user_ctx);
  static void find_Cb(
    esp_zb_zdp_status_t zdo_status, uint16_t addr, uint8_t endpoint, 
    void *user_ctx);
  static void ieee_Cb(
    esp_zb_zdp_status_t zdo_status, esp_zb_zdo_ieee_addr_rsp_t *resp, 
    void *user_ctx);
  static void leave_Cb(esp_zb_zdp_status_t zdo_status, void *user_ctx);
  static void simple_descriptor_req_Cb(
    esp_zb_zdp_status_t zdo_status, esp_zb_af_simple_desc_1_1_t *simple_desc, 
    void *user_ctx);

  static void Z2S_active_ep_req_cb(
    esp_zb_zdp_status_t zdo_status, uint8_t ep_count, uint8_t *ep_id_list, 
    void *user_ctx);

  static void Z2S_simple_desc_req_cb(
    esp_zb_zdp_status_t zdo_status, esp_zb_af_simple_desc_1_1_t *simple_desc,
    void *user_ctx);

  void zbAttributeReporting(
    esp_zb_zcl_addr_t src_address, uint16_t src_endpoint, uint16_t cluster_id, 
    const esp_zb_zcl_attribute_t *attribute) override;

  void zbProcessAttributeReporting(
    esp_zb_zcl_addr_t src_address, uint16_t src_endpoint, uint16_t cluster_id, 
    const esp_zb_zcl_attribute_t *attribute, bool reporting);
  
  void zbReadAttrResponse(
    uint8_t tsn, int8_t rssi, esp_zb_zcl_addr_t src_address, 
    uint16_t src_endpoint, uint16_t cluster_id, esp_zb_zcl_status_t status,
    const esp_zb_zcl_attribute_t *attribute) override;

  void zbWriteAttrResponse(
    uint8_t tsn, esp_zb_zcl_status_t status, uint16_t attribute_id) override;
  
  void zbIASZoneEnrollRequest(
    const esp_zb_zcl_ias_zone_enroll_request_message_t *message) override;
  
  void zbIASZoneStatusChangeNotification(
    const esp_zb_zcl_ias_zone_status_change_notification_message_t *message) override;

  void zbCmdDiscAttrResponse(
    esp_zb_zcl_addr_t src_address, uint16_t src_endpoint, uint16_t cluster_id, 
    const esp_zb_zcl_disc_attr_variable_t *variable) override;
  
  void zbCmdCustomClusterReq(
    uint8_t tsn, esp_zb_zcl_addr_t src_address, uint16_t src_endpoint, 
    uint16_t cluster_id, uint8_t command_id, uint16_t payload_size, 
    uint8_t *payload) override;
  
  void zbConfigReportResponse(
    uint8_t tsn, esp_zb_zcl_addr_t src_address, uint16_t src_endpoint, 
    uint16_t cluster_id, esp_zb_zcl_status_t status, uint8_t direction, 
    uint16_t attribute_id) override;
  
  void zbReadReportConfigResponse(
    const esp_zb_zcl_cmd_read_report_config_resp_message_t *message) override;

  void zbCmdDefaultResponse(
    uint8_t tsn, int8_t rssi, esp_zb_zcl_addr_t src_address, 
    uint16_t src_endpoint, uint16_t cluster_id, uint8_t resp_to_cmd, 
    esp_zb_zcl_status_t status_code) override;

  void zbOTAUpgradeServerStatus(
    const esp_zb_zcl_ota_upgrade_server_status_message_t *message) override;
  
  bool zbOTAUpgradeServerQueryImage(
    const esp_zb_zcl_ota_upgrade_server_query_image_message_t *message) 
    override;

  static esp_err_t zb_ota_next_data_handler(
    esp_zb_ota_zcl_information_t message, uint16_t index, uint8_t size, 
    uint8_t **data);

  void zbDeviceUpdate(
    uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr, uint8_t status) override;
  uint8_t zbDeviceAnnce(
    uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr) override;
  void zbDeviceRejoin(
    uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr) override;
  void zbDeviceLeave(
    uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr, uint8_t rejoin) 
    override;

  void addBoundDevice(
    zb_device_params_t *device, uint16_t cluster_id, uint8_t count, 
    uint8_t position) override;
  bool isDeviceBound(
    uint16_t short_addr, esp_zb_ieee_addr_t ieee_addr) override;

protected:

  static SemaphoreHandle_t gt_lock;

  static SemaphoreHandle_t _joined_mutex;
  static StaticSemaphore_t _joined_mutex_buf;
#if !defined(USE_GEMINI_PROTOCOL_HOST)
  static SemaphoreHandle_t gt_sync_mutex;
  static StaticSemaphore_t _gt_sync_mutex_buf;
#endif

  std::list<zbg_device_params_t *> _joined_devices;
};

extern ZigbeeGateway zbGateway;
#include "GeminiProtocol.h"
#endif  //SOC_IEEE802154_SUPPORTED && CONFIG_ZB_ENABLED
