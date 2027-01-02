#include <time.h>

#include "z2s_device_tuya_custom_cluster.h"
#include "z2s_device_rgbcct.h"
#include "z2s_device_iaszone.h"
#include "z2s_device_temphumidity.h"
#include "z2s_device_general_purpose_measurement.h"
#include "z2s_device_general_purpose_meter.h"
#include "z2s_device_action_trigger.h"
#include "z2s_device_hvac.h"
#include "z2s_device_electricity_meter.h"
#include "z2s_device_virtual_relay.h"
#include "z2s_device_virtual_valve.h"
#include "TuyaDatapoints.h"

#include <arduino_base64.hpp>
#include <math.h>


static union {
  uint8_t learned_ir_code[512];
  uint8_t ir_code_to_send[1024];
};
static char learned_ir_code_base64[768];

bool ir_code_learning = false;
bool ir_code_receiving = false;
uint32_t ir_message_position = 0;
uint32_t ir_message_last_position = 0;
uint32_t ir_message_chunk_last_position = 0xFFFFFFFF;
uint32_t ir_message_chunk_last_size = 0xFFFFFFFF;
uint32_t ir_message_length = 0;
uint16_t ir_message_seq = 0;
uint16_t learned_ir_code_base64_length = 0;
uint32_t ir_code_send_position = 0;
uint32_t ir_code_send_length  = 0;
uint16_t ir_code_send_seq = 0;

/*****************************************************************************/

static constexpr const char IR_JSON_PREAMBLE[] = 
  "{\"key_num\":1,\"delay\":300,\"key1\":{\"num\":1,\"freq\":38000,\"type\":1,"
  "\"key_code\":\"";

static constexpr const char IR_JSON_POSTAMBLE[] = "\"}}";

/*****************************************************************************/

bool Z2S_readTuyaDPvalue(
  Tuya_read_dp_result_t &Tuya_read_dp_result, uint8_t Tuya_dp_id, 
  uint16_t payload_size, uint8_t *payload) {

  Tuya_read_dp_result = {};

  if (!payload || payload_size < 7) {
    return false;
  }

  uint16_t payload_counter = 2;

  while ((payload_counter + 4) <= payload_size) {

    const uint8_t *dp_ptr = payload + payload_counter;
    uint8_t  dp_id   = dp_ptr[0];
    uint8_t  dp_type = dp_ptr[1];
    uint16_t dp_size = ((uint16_t)dp_ptr[2] << 8) | dp_ptr[3];

    if ((payload_counter + 4 + dp_size) > payload_size) {

      log_e(
        "Truncated Tuya DP (id=%u, size=%u, payload_size=%u)",dp_id, dp_size,
        payload_size);
      
      return false;
    }

    if (dp_id == Tuya_dp_id) {

      Tuya_read_dp_result.dp_id   = dp_id;
      Tuya_read_dp_result.dp_type = dp_type;
      Tuya_read_dp_result.dp_size = dp_size;

      const uint8_t *val_ptr = dp_ptr + 4;

      if (dp_type != 0) {

        switch (dp_size) {
          
          
          case 1:
            
            Tuya_read_dp_result.dp_value = val_ptr[0];
          break;


          case 2:
            
            Tuya_read_dp_result.dp_value =
              ((uint32_t)val_ptr[0] << 8) | val_ptr[1];
          break;


          case 4:
            
            Tuya_read_dp_result.dp_value =
              ((uint32_t)val_ptr[0] << 24) |
              ((uint32_t)val_ptr[1] << 16) |
              ((uint32_t)val_ptr[2] << 8)  |
              (uint32_t)val_ptr[3];
          break;


          default:
            log_e("Unrecognized Tuya DP size %u for DP %u", dp_size, dp_id);
            return false;
        }
      } 
      else {
        
        if (dp_size > sizeof(Tuya_read_dp_result.dp_raw_value_8)) {
          
          log_e("Tuya RAW DP size > 64 (%u)", dp_size);
          
          return false;
        }
        memcpy(Tuya_read_dp_result.dp_raw_value_8, val_ptr, dp_size);
      }

      Tuya_read_dp_result.bytes_read = 4 + dp_size;
      Tuya_read_dp_result.is_success = true;
      return true;
    }

    payload_counter += 4 + dp_size;
  }
  return false;
}

/*****************************************************************************/

static inline uint32_t readTuyaBigEndianValue(
  const uint8_t *val, uint16_t size) {
  
  switch (size) {
    
    case 1: return val[0];
    
    case 2: return ((uint32_t)val[0] << 8) | val[1];
    
    case 4: return ((uint32_t)val[0] << 24) | ((uint32_t)val[1] << 16) |
                   ((uint32_t)val[2] << 8)  | (uint32_t)val[3];
    
    default: return 0;
  }
}

/*****************************************************************************/

static inline int32_t readTuyaBigEndianSignedValue(
  const uint8_t *val, uint16_t size) {

  switch (size) {
    case 1: return (int8_t)val[0];
    case 2: return (int16_t)(((uint16_t)val[0] << 8) | val[1]);
    case 4: return (int32_t)(((uint32_t)val[0] << 24) |
                             ((uint32_t)val[1] << 16) |
                             ((uint32_t)val[2] << 8)  |
                             (uint32_t)val[3]);
    default: return 0;
  }
}

/*****************************************************************************/

// HVAC data reporting                         //

void processTuyaHvacDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  const ts0601_command_set_t* ts0601_command_set = nullptr;

  uint16_t bytes_read = payload_size - 2;

  //legacy compatibility + thermostats with humidity reporting
  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, NO_CUSTOM_CMD_SID);
                                                            
  if (element_1 == nullptr)
    element_1 = Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
      SUPLA_CHANNELTYPE_THERMOMETER, NO_CUSTOM_CMD_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_HVAC, 
    NO_CUSTOM_CMD_SID);

  if (element_2 == nullptr) {

    log_e(
      "Missing HVAC channel for 0x%04X(0x%02X)!", short_addr, endpoint);
      return;
  }

  uint8_t trv_commands_set = getZ2SDeviceHvacCmdSet(element_2);

  if ((trv_commands_set >= saswell_cmd_set) && 
      (trv_commands_set < ts0601_cmd_sets_number)) {

    if (ts0601_command_sets_table[trv_commands_set].ts0601_cmd_set_id == 
        trv_commands_set) {

      ts0601_command_set = ts0601_command_sets_table + trv_commands_set;
    } 
    else
      log_e(
        "ts0601_command_sets_table internal mismatch! %02x <> %02x", 
        ts0601_command_sets_table[trv_commands_set].ts0601_cmd_set_id,
        trv_commands_set);
  } else
    log_e("unsupported ts0601 commands set %02x", trv_commands_set);

  if (ts0601_command_set->ts0601_cmd_set_local_temperature_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, 
      ts0601_command_set->ts0601_cmd_set_local_temperature_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {
      
      msgZ2SDeviceTempHumidityTemp(
        element_1, (float)Tuya_read_dp_result.dp_value_signed / 
        ts0601_command_set->ts0601_cmd_set_local_temperature_factor);
                                   
      msgZ2SDeviceHvac(
        element_2, TRV_LOCAL_TEMPERATURE_MSG, 
        (Tuya_read_dp_result.dp_value_signed * 100) / 
        ts0601_command_set->ts0601_cmd_set_local_temperature_factor);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_target_heatsetpoint_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_target_heatsetpoint_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_HEATING_SETPOINT_MSG, 
        (Tuya_read_dp_result.dp_value * 100) / 
        ts0601_command_set->ts0601_cmd_set_target_heatsetpoint_factor);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_on_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, ts0601_command_set->ts0601_cmd_on_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      bool is_system_mode_on = 
        (ts0601_command_set->ts0601_cmd_on_dp_value_on < 0x80) ?
        (Tuya_read_dp_result.dp_value == 
          ts0601_command_set->ts0601_cmd_on_dp_value_on) :
        ((1 << Tuya_read_dp_result.dp_value) & 
          ts0601_command_set->ts0601_cmd_on_dp_value_on);
      
      if (is_system_mode_on) {
        msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 1);
      
        bytes_read -= (Tuya_read_dp_result.bytes_read);
        if (bytes_read == 0)
          return;
      }
    }
  }

  if (ts0601_command_set->ts0601_cmd_off_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, ts0601_command_set->ts0601_cmd_off_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {
     log_i("trv off %u", Tuya_read_dp_result.dp_value);
     log_i("off defined %u", ts0601_command_set->ts0601_cmd_off_dp_value_off);
      if (Tuya_read_dp_result.dp_value == 
            ts0601_command_set->ts0601_cmd_off_dp_value_off) {

        msgZ2SDeviceHvac(element_2, TRV_SYSTEM_MODE_MSG, 0);

        bytes_read -= (Tuya_read_dp_result.bytes_read);
        if (bytes_read == 0)
          return;
      }
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, 
      ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      if (Tuya_read_dp_result.dp_value < 7)
        if ((ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_value_on >=
             0x80) && ((1 << Tuya_read_dp_result.dp_value) & 
             ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_value_on)) {

          msgZ2SDeviceHvac(
            element_2, TRV_SCHEDULE_MODE_ALT_MSG, 
            Tuya_read_dp_result.dp_value);
          bytes_read -= (Tuya_read_dp_result.bytes_read);
        }
      
      if (Tuya_read_dp_result.dp_value == 
          ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_value_on) {

        msgZ2SDeviceHvac(element_2, TRV_SCHEDULE_MODE_MSG, 2); //adjusted
        bytes_read -= (Tuya_read_dp_result.bytes_read);
      }

      if (bytes_read == 0)
        return;
    }
  } 

  if (ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_id && 
      (ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_value_off < 0xFF)) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {
      
      if (Tuya_read_dp_result.dp_value == 
          ts0601_command_set->ts0601_cmd_set_schedule_mode_dp_value_off) {

        msgZ2SDeviceHvac(element_2, TRV_SCHEDULE_MODE_MSG, 0);

        bytes_read -= (Tuya_read_dp_result.bytes_read);
        if (bytes_read == 0)
          return;
      }
    }
  }

  if ((ts0601_command_set->ts0601_cmd_set_running_state_dp_id) &&
      (!ts0601_command_set->ts0601_cmd_set_pi_heating_demand_dp_id)) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_running_state_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {
      
      if (ts0601_command_set->ts0601_cmd_set_running_state_dp_value_heat < 2) {
        if (Tuya_read_dp_result.dp_value == 
            ts0601_command_set->ts0601_cmd_set_running_state_dp_value_idle) {

          msgZ2SDeviceHvac(element_2, TRV_RUNNING_STATE_MSG, 0);
          bytes_read -= (Tuya_read_dp_result.bytes_read);
        }
        else {

          msgZ2SDeviceHvac(element_2, TRV_RUNNING_STATE_MSG, 1);
          bytes_read -= (Tuya_read_dp_result.bytes_read);
        }
      }
      else {
        msgZ2SDeviceHvac(
          element_2, TRV_RUNNING_STATE_MSG, Tuya_read_dp_result.dp_value);
        bytes_read -= (Tuya_read_dp_result.bytes_read);
      }
      
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_pi_heating_demand_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_pi_heating_demand_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {
      
      uint32_t pi_heating_demand_dp_value = Tuya_read_dp_result.dp_value;

      //TRV602Z: always 0.1 %, so 50 is 5 %. Rounded up to stay "heating".
      if (ts0601_command_set->ts0601_cmd_set_id == trv602z_cmd_set)
        pi_heating_demand_dp_value = (pi_heating_demand_dp_value + 9) / 10;
      else if (pi_heating_demand_dp_value > 100)
        pi_heating_demand_dp_value /= 10;

      log_i("valve opening %lu%%", (unsigned long)pi_heating_demand_dp_value);

      msgZ2SDeviceHvac(
        element_2, TRV_RUNNING_STATE_MSG, pi_heating_demand_dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_temperature_calibration_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_temperature_calibration_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_TEMPERATURE_CALIBRATION_MSG, 
        (((int32_t)Tuya_read_dp_result.dp_value) * 100) / 
        ts0601_command_set->ts0601_cmd_set_temperature_calibration_factor);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_temperature_hysteresis_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_temperature_hysteresis_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_TEMPERATURE_HYSTERESIS_MSG, 
        (Tuya_read_dp_result.dp_value_signed * 100) / 
        ts0601_command_set->ts0601_cmd_set_temperature_hysteresis_factor);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }
  
  if (ts0601_command_set->ts0601_cmd_set_low_battery_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_low_battery_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      uint8_t battery_level = (Tuya_read_dp_result.dp_value == 0) ? 100 : 0; 
    
      updateSuplaBatteryLevel(
        short_addr, ZBD_LOW_BATTERY_MSG, battery_level);

      msgZ2SDeviceHvac(
        element_2,TRV_LOW_BATTERY_MSG, Tuya_read_dp_result.dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_battery_level_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_battery_level_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);

      msgZ2SDeviceHvac(
        element_2, TRV_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;      
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_child_lock_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_child_lock_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_CHILD_LOCK_MSG, Tuya_read_dp_result.dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_window_detect_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_window_detect_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_WINDOW_DETECT_MSG, Tuya_read_dp_result.dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_anti_freeze_protect_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_anti_freeze_protect_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_ANTI_FREEZE_MSG, Tuya_read_dp_result.dp_value);
      
      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_limescale_protect_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_limescale_protect_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_LIMESCALE_PROTECT_MSG, Tuya_read_dp_result.dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_sunday_schedule_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,
      ts0601_command_set->ts0601_cmd_set_sunday_schedule_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceHvac(
        element_2, TRV_SUNDAY_SCHEDULE_MSG, 1);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }

  if (ts0601_command_set->ts0601_cmd_set_humidity_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, ts0601_command_set->ts0601_cmd_set_humidity_dp_id, 
      payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceTempHumidityHumi(
        element_1, (float)Tuya_read_dp_result.dp_value);

      bytes_read -= (Tuya_read_dp_result.bytes_read);
      if (bytes_read == 0)
        return;
    }
  }
}

/*****************************************************************************/

void processTuyaDoubleDimmerSwitchDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  (void)(model_id);

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  // gang 1: DP 1 (state), DP 2 (brightness 0..1000)
  // gang 2: DP 7 (state), DP 8 (brightness 0..1000)
  // old DIMMER channels and new light channels alike (unified light class)

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DOUBLE_DIMMER_SWITCH_1_STATE_DP, payload_size,
    payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::ON_OFF_STATE_MSG, 
      Tuya_read_dp_result.dp_value, TUYA_DOUBLE_DIMMER_SWITCH_1_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,TUYA_DOUBLE_DIMMER_SWITCH_2_STATE_DP, payload_size,
    payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::ON_OFF_STATE_MSG, 
      Tuya_read_dp_result.dp_value, TUYA_DOUBLE_DIMMER_SWITCH_2_SID);
       
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DOUBLE_DIMMER_SWITCH_1_BRIGHTNESS_DP, 
    payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::LEVEL_1000_MSG, 
      Tuya_read_dp_result.dp_value, TUYA_DOUBLE_DIMMER_SWITCH_1_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DOUBLE_DIMMER_SWITCH_2_BRIGHTNESS_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::LEVEL_1000_MSG, 
      Tuya_read_dp_result.dp_value, TUYA_DOUBLE_DIMMER_SWITCH_2_SID);
}

/*****************************************************************************/

void processTuyaRGBWCTLedDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  // GL-SPI-206P and alike (Z2M: Gledopto GL-SPI-206P). Order matters:
  // work mode first (the light class uses it to decide what "on" means),
  // then colour temperature/colour/brightness, on/off last

  // DP 2 - work mode: 0 white, 1 colour, 2 scene, 3 music
  // (scene and music run on the colour LEDs - shown as colour in Supla)
  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RGBWCT_LED_EF00_MODE_DP, payload_size,
        payload)) {

    // raw mode first - the light class tracks music mode with it
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::TUYA_WORK_MODE_MSG,
      Tuya_read_dp_result.dp_value);

    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::COLOR_MODE_MSG,
      (Tuya_read_dp_result.dp_value == 0) ? RGBCCT_COLOR_MODE_CT :
                                            RGBCCT_COLOR_MODE_HS);
  }

  // DP 4 - colour temperature 0..1000 (0 = warm)
  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RGBWCT_LED_EF00_COLOR_TEMPERATURE_DP,
        payload_size, payload))
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::CCT_1000_MSG,
      Tuya_read_dp_result.dp_value);

  // DP 61 - colour: 0x00, mode (0x01 colour), gradient, 0x14, segment,
  // hue 0..360, saturation 0..1000, value 10..1000 (big endian)
  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RGBWCT_LED_EF00_COLOR_DP, payload_size,
        payload) &&
      (Tuya_read_dp_result.dp_type == TUYA_DP_TYPE_RAW) &&
      (Tuya_read_dp_result.dp_size >= 11) &&
      (Tuya_read_dp_result.dp_raw_value_8[1] != 0x00)) {

    const uint8_t *colour = Tuya_read_dp_result.dp_raw_value_8;

    uint32_t hue_360 = ((uint32_t)colour[5] << 8) | colour[6];
    uint32_t saturation_1000 = ((uint32_t)colour[7] << 8) | colour[8];
    uint32_t value_1000 = ((uint32_t)colour[9] << 8) | colour[10];

    if (hue_360 > 360) hue_360 = 360;
    if (saturation_1000 > 1000) saturation_1000 = 1000;
    if (value_1000 > 1000) value_1000 = 1000;

    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::TUYA_HSV_MSG,
      (hue_360 << 20) | (saturation_1000 << 10) | value_1000);
  }

  // DP 3 - white brightness 10..1000 (colour brightness is in DP 61)
  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RGBWCT_LED_EF00_BRIGHTNESS_DP, payload_size,
        payload))
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::WHITE_LEVEL_1000_MSG,
      Tuya_read_dp_result.dp_value);

  // DP 1 - on/off
  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RGBWCT_LED_EF00_SWITCH_DP, payload_size,
        payload))
    msgZ2SDeviceLight(
      short_addr, endpoint, RGBCCTMessage::ON_OFF_STATE_MSG,
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaSoilTempHumiditySensorReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, float divider) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_SOIL_SENSOR_TEMPERATURE_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceTempHumidityTemp(
      element, (float)Tuya_read_dp_result.dp_value_signed / divider);  
            
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_SOIL_SENSOR_MOISTURE_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceTempHumidityHumi(
      element, (float)Tuya_read_dp_result.dp_value);  
            
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_SOIL_SENSOR_BATTERY_LEVEL_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) { 

    log_i("Battery level 0x0F is %d", Tuya_read_dp_result.dp_value);

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);  
  }
}

/*****************************************************************************/

void processTuyaSoilSensor3FReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, float divider, uint32_t model_id) {

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_SOIL_SENSOR_3F_WATER_WARNING_SID);
    
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
    TUYA_SOIL_SENSOR_3F_TH_SID);
  
  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SOIL_SENSOR_3F_SOIL_MOISTURE_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SOIL_SENSOR_4F_ILLUMINANCE_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_SID);

  Supla::Element* element_6 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, 
    TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_WARNING_SID);

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  uint8_t water_warning_dp  = 0;
  uint8_t soil_warning_dp   = 0;
  uint8_t temperature_dp    = 0;
  uint8_t humidity_dp       = 0;
  uint8_t soil_moisture_dp  = 0;
  uint8_t battery_dp        = 0;
  uint8_t illuminance_dp    = 0;
  uint8_t battery_state_dp  = 0;
  uint8_t soil_fertility_dp = 0;

  switch (model_id) {


    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F: {
    
      water_warning_dp  = TUYA_SOIL_SENSOR_3F_WATER_WARNING_DP;
      temperature_dp    = TUYA_SOIL_SENSOR_3F_TEMPERATURE_DP;
      humidity_dp       = TUYA_SOIL_SENSOR_3F_HUMIDITY_DP;
      soil_moisture_dp  = TUYA_SOIL_SENSOR_3F_SOIL_MOISTURE_DP;
      battery_dp        = TUYA_SOIL_SENSOR_3F_BATTERY_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2: {
  
      water_warning_dp  = TUYA_SOIL_SENSOR_3F_2_WATER_WARNING_DP;
      temperature_dp    = TUYA_SOIL_SENSOR_3F_2_TEMPERATURE_DP;
      humidity_dp       = TUYA_SOIL_SENSOR_3F_2_HUMIDITY_DP;
      soil_moisture_dp  = TUYA_SOIL_SENSOR_3F_2_SOIL_MOISTURE_DP;
      battery_dp        = TUYA_SOIL_SENSOR_3F_2_BATTERY_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F: {
  
      water_warning_dp  = TUYA_SOIL_SENSOR_4F_WATER_WARNING_DP;
      temperature_dp    = TUYA_SOIL_SENSOR_4F_TEMPERATURE_DP;
      humidity_dp       = TUYA_SOIL_SENSOR_4F_HUMIDITY_DP;
      soil_moisture_dp  = TUYA_SOIL_SENSOR_4F_SOIL_MOISTURE_DP;
      illuminance_dp    = TUYA_SOIL_SENSOR_4F_ILLUMINANCE_DP;
      battery_state_dp  = TUYA_SOIL_SENSOR_4F_BATTERY_STATE_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F: {
  
      water_warning_dp  = TUYA_SOIL_SENSOR_5F_WATER_WARNING_DP;
      soil_warning_dp   = TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_WARNING_DP;
      temperature_dp    = TUYA_SOIL_SENSOR_5F_TEMPERATURE_DP;
      humidity_dp       = TUYA_SOIL_SENSOR_5F_HUMIDITY_DP;
      soil_moisture_dp  = TUYA_SOIL_SENSOR_5F_SOIL_MOISTURE_DP;
      illuminance_dp    = TUYA_SOIL_SENSOR_5F_ILLUMINANCE_DP;
      battery_dp        = TUYA_SOIL_SENSOR_5F_BATTERY_LEVEL_DP;
      soil_fertility_dp = TUYA_SOIL_SENSOR_5F_SOIL_FERTILITY_DP;
    } break;


    default: break;
  };

  if (water_warning_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, water_warning_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceIASzone(element_1, (Tuya_read_dp_result.dp_value == 1));
  }

  if (soil_warning_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, soil_warning_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceIASzone(element_6, (Tuya_read_dp_result.dp_value == 1));
  }

  if (temperature_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, temperature_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceTempHumidityTemp(
        element_2, (float)Tuya_read_dp_result.dp_value_signed / divider);  
  }

  if (humidity_dp) {
  
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, humidity_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceTempHumidityHumi(
        element_2, (float)Tuya_read_dp_result.dp_value);  
  }
  
  if (soil_moisture_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, soil_moisture_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);
  }

  if (illuminance_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, illuminance_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);
  }

  if (soil_fertility_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, soil_fertility_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);
  }

  if (battery_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) { 

      log_i("Battery level 0x0F is %d", Tuya_read_dp_result.dp_value);

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);  
    }
  }

  if (battery_state_dp) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_state_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) { 

      log_i("Battery state 0x0E is %d", Tuya_read_dp_result.dp_value * 50);

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_STATE_MSG, Tuya_read_dp_result.dp_value * 50);  
    }
  }
}

/*****************************************************************************/

void processTuyaTempHumiditySensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, float humidity_divider) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_TH_SENSOR_TEMPERATURE_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceTempHumidityTemp(
      element, (float)Tuya_read_dp_result.dp_value_signed / 10);
            
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_TH_SENSOR_HUMIDITY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceTempHumidityHumi(
      element, (float)Tuya_read_dp_result.dp_value / humidity_divider);  
            
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_TH_SENSOR_BATTERY_STATE_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) { 

    log_i("Battery state is %d", Tuya_read_dp_result.dp_value);

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_STATE_MSG, Tuya_read_dp_result.dp_value * 50);  
  }
  Z2S_readTuyaDPvalue(

    Tuya_read_dp_result, TUYA_TH_SENSOR_BATTERY_LEVEL_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    log_i("Battery level is %d", Tuya_read_dp_result.dp_value);
    
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);  
  }
}

/*****************************************************************************/

void processTuyaIlluminanceSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,uint8_t *payload){

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_ILLUMINANCE_SENSOR_ILLUMINANCE_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
            
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_ILLUMINANCE_SENSOR_BATTERY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) { 

    log_i("Battery level is %d", Tuya_read_dp_result.dp_value);
    
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value );  
  }
}

/*****************************************************************************/

void processTuya3PhasesElectricityMeterDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload) {

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_3PHASES_ELECTRICITY_METER_PRODUCED_ENERGY_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_3PHASES_ELECTRICITY_METER_POWER_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_3PHASES_ELECTRICITY_METER_POWER_FACTOR_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_ELECTRICITY_METER, TUYA_3PHASES_ELECTRICITY_METER_SID);

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      ((double)Tuya_read_dp_result.dp_value) / 100);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_PRODUCED_ENERGY_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      ((double)Tuya_read_dp_result.dp_value) / 100);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_FACTOR_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      (int32_t)Tuya_read_dp_result.dp_value);

  
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_AC_FREQUENCY_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_AC_FREQUENCY, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_VOLTAGE_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_VOLTAGE_A_SEL, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_CURRENT_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_CURRENT_A_SEL, (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACTIVE_POWER_A_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_FACTOR_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_POWER_FACTOR_A_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACT_FWD_ENERGY_A_SEL, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_PRODUCED_A_DP, 
    payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACT_RVR_ENERGY_A_SEL, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_VOLTAGE_B_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_VOLTAGE_B_SEL, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_CURRENT_B_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_CURRENT_B_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_B_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACTIVE_POWER_B_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_FACTOR_B_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_POWER_FACTOR_B_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_B_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACT_FWD_ENERGY_B_SEL, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_PRODUCED_B_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACT_RVR_ENERGY_B_SEL, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_VOLTAGE_C_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_VOLTAGE_C_SEL, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_CURRENT_C_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_CURRENT_C_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_C_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACTIVE_POWER_C_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_POWER_FACTOR_C_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_POWER_FACTOR_C_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_C_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACT_FWD_ENERGY_C_SEL, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_3PHASES_ELECTRICITY_METER_ENERGY_PRODUCED_C_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_5, Z2S_EM_ACT_RVR_ENERGY_C_SEL, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

static inline int32_t decodeTuya3PhasesV1PhasePower24(const uint8_t *raw) {

  uint32_t p = ((uint32_t)raw[5] << 16) |
               ((uint32_t)raw[6] << 8)  |
               (uint32_t)raw[7];

  if (p >= 0x99999BU) {
    return (int32_t)p - 0x1000000L;    // 24-bit two's complement
  }
  if (p >= 0x800000U) {
    return (int32_t)p - 0x99999AL;     // buggy unsigned-div-10 offset
  }
  return (int32_t)p;
}

/*****************************************************************************/

static inline int32_t decodeTuya3PhasesV1TotalPower32(uint32_t v) {

  if (v >= 0x80000000U) {
    return (int32_t)v;                 // 32-bit two's complement
  }
  if (v > 0x0FFFFFFFU) {
    return (int32_t)(v - 0x1999999CU); // buggy unsigned-div-10 offset (matches Z2M)
  }
  return (int32_t)v;
}

/*****************************************************************************/

void processTuya3PhasesV1ElectricityMeterDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload) {

  if (!payload || payload_size < 7)
    return;

  Supla::Element* element_em = nullptr;

  auto getEmElement = [&]() -> Supla::Element* {
    if (!element_em) {
      element_em = Z2S_findZ2SElement(
        short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
        SUPLA_CHANNELTYPE_ELECTRICITY_METER,
        TUYA_3PHASES_ELECTRICITY_METER_SID);
    }
    return element_em;
  };

  uint16_t offset = 2;

  while ((offset + 4) <= payload_size) {

    const uint8_t *dp_ptr = payload + offset;
    uint8_t  dp_id   = dp_ptr[0];
    uint8_t  dp_type = dp_ptr[1];
    uint16_t dp_size = ((uint16_t)dp_ptr[2] << 8) | dp_ptr[3];

    if ((offset + 4 + dp_size) > payload_size) {
      log_e("Truncated Tuya DP (id=%u, size=%u, payload_size=%u)",
            dp_id, dp_size, payload_size);
      return;
    }

    const uint8_t *val = dp_ptr + 4;
    offset += 4 + dp_size;

    switch (dp_id) {

      case TUYA_3PHASES_V1_ELECTRICITY_METER_PHASE_A_RAW_DP:
      case TUYA_3PHASES_V1_ELECTRICITY_METER_PHASE_B_RAW_DP:
      case TUYA_3PHASES_V1_ELECTRICITY_METER_PHASE_C_RAW_DP: {
        if (dp_type != TUYA_DP_TYPE_RAW || dp_size < 8)
          break;

        Supla::Element* em = getEmElement();
        if (!em)
          break;

        uint8_t phase = dp_id - TUYA_3PHASES_V1_ELECTRICITY_METER_PHASE_A_RAW_DP; // 0, 1, 2
        static constexpr uint8_t v_sel[3] = {
          Z2S_EM_VOLTAGE_A_SEL, Z2S_EM_VOLTAGE_B_SEL, Z2S_EM_VOLTAGE_C_SEL };
        static constexpr uint8_t i_sel[3] = {
          Z2S_EM_CURRENT_A_SEL, Z2S_EM_CURRENT_B_SEL, Z2S_EM_CURRENT_C_SEL };
        static constexpr uint8_t p_sel[3] = {
          Z2S_EM_ACTIVE_POWER_A_SEL, Z2S_EM_ACTIVE_POWER_B_SEL,
          Z2S_EM_ACTIVE_POWER_C_SEL };

        uint32_t voltage = ((uint32_t)val[0] << 8) | val[1];
        uint32_t current = ((uint32_t)val[2] << 16) | ((uint32_t)val[3] << 8) | val[4];
        int32_t  power   = decodeTuya3PhasesV1PhasePower24(val);

        msgZ2SDeviceElectricityMeter(em, v_sel[phase], voltage);
        msgZ2SDeviceElectricityMeter(em, i_sel[phase], current);
        msgZ2SDeviceElectricityMeter(em, p_sel[phase], power);
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_ENERGY_A_DP:
      case TUYA_3PHASES_V1_ELECTRICITY_METER_ENERGY_B_DP:
      case TUYA_3PHASES_V1_ELECTRICITY_METER_ENERGY_C_DP: {
        if (Supla::Element* em = getEmElement()) {
          uint8_t sel = (dp_id == TUYA_3PHASES_V1_ELECTRICITY_METER_ENERGY_A_DP) ? Z2S_EM_ACT_FWD_ENERGY_A_SEL :
                        (dp_id == TUYA_3PHASES_V1_ELECTRICITY_METER_ENERGY_B_DP) ? Z2S_EM_ACT_FWD_ENERGY_B_SEL :
                                                                                   Z2S_EM_ACT_FWD_ENERGY_C_SEL;
          msgZ2SDeviceElectricityMeter(em, sel, readTuyaBigEndianValue(val, dp_size));
        }
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_POWER_FACTOR_A_DP:
      case TUYA_3PHASES_V1_ELECTRICITY_METER_POWER_FACTOR_B_DP:
      case TUYA_3PHASES_V1_ELECTRICITY_METER_POWER_FACTOR_C_DP: {
        if (Supla::Element* em = getEmElement()) {
          uint8_t sel = (dp_id == TUYA_3PHASES_V1_ELECTRICITY_METER_POWER_FACTOR_A_DP) ? Z2S_EM_POWER_FACTOR_A_SEL :
                        (dp_id == TUYA_3PHASES_V1_ELECTRICITY_METER_POWER_FACTOR_B_DP) ? Z2S_EM_POWER_FACTOR_B_SEL :
                                                                                         Z2S_EM_POWER_FACTOR_C_SEL;
          msgZ2SDeviceElectricityMeter(
            em, sel, readTuyaBigEndianSignedValue(val, dp_size));
        }
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_AC_FREQUENCY_DP: {
        if (Supla::Element* em = getEmElement())
          msgZ2SDeviceElectricityMeter(
            em, Z2S_EM_AC_FREQUENCY, readTuyaBigEndianValue(val, dp_size));
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_ENERGY_DP: {
        if (Supla::Element* el = Z2S_findZ2SElement(
              short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
              TUYA_3PHASES_ELECTRICITY_METER_ENERGY_SID)) {
          msgZ2SDeviceGeneralPurposeMeasurement(
            el, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            ((double)readTuyaBigEndianValue(val, dp_size)) / 100.0);
        }
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_POWER_DP: {
        if (Supla::Element* el = Z2S_findZ2SElement(
              short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
              TUYA_3PHASES_ELECTRICITY_METER_POWER_SID)) {
          msgZ2SDeviceGeneralPurposeMeasurement(
            el, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            decodeTuya3PhasesV1TotalPower32(
              readTuyaBigEndianValue(val, dp_size)));
        }
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_TEMPERATURE_DP: {
        if (Supla::Element* el = Z2S_findZ2SElement(
              short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
              SUPLA_CHANNELTYPE_THERMOMETER,
              TUYA_3PHASES_ELECTRICITY_METER_TEMPERATURE_SID)) {
          msgZ2SDeviceTempHumidityTemp(
            el, (float)(int32_t)readTuyaBigEndianSignedValue(
              val, dp_size) / 10.0f);
        }
      } break;

      case TUYA_3PHASES_V1_ELECTRICITY_METER_STATUS_DP: {
        if (Supla::Element* el = Z2S_findZ2SElement(
              short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
              SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
              TUYA_3PHASES_ELECTRICITY_METER_STATUS_SID)) {
          msgZ2SDeviceGeneralPurposeMeasurement(
            el, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            readTuyaBigEndianValue(val, dp_size));
        }
      } break;

      default:
        break;
    }
  }
}

/*****************************************************************************/

void processTuya1PhaseElectricityMeterDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,uint8_t *payload, 
  uint32_t model_id) {

  
  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_ELECTRICITY_METER, NO_CUSTOM_CMD_SID);

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_1PHASE_ELECTRICITY_METER_AC_FREQUENCY_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_1, Z2S_EM_AC_FREQUENCY, 
      Tuya_read_dp_result.dp_value);

  switch (model_id) {


    case Z2S_DEVICE_DESC_TUYA_1PHASE_ELECTRICITY_METER: {  

      Z2S_readTuyaDPvalue(Tuya_read_dp_result,
        TUYA_1PHASE_ELECTRICITY_METER_VOLTAGE_A_DP, payload_size, payload);
      if (Tuya_read_dp_result.is_success)
        msgZ2SDeviceElectricityMeter(
        element_1, Z2S_EM_VOLTAGE_A_SEL, 
        Tuya_read_dp_result.dp_value);

      Z2S_readTuyaDPvalue(Tuya_read_dp_result,
        TUYA_1PHASE_ELECTRICITY_METER_CURRENT_A_DP, payload_size, payload);
      if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceElectricityMeter(
        element_1, Z2S_EM_CURRENT_A_SEL, 
        (int32_t)Tuya_read_dp_result.dp_value);

      Z2S_readTuyaDPvalue(Tuya_read_dp_result,
        TUYA_1PHASE_ELECTRICITY_METER_POWER_A_DP, payload_size, payload);
      if (Tuya_read_dp_result.is_success)
        msgZ2SDeviceElectricityMeter(
          element_1, Z2S_EM_ACTIVE_POWER_A_SEL, 
          (int32_t)Tuya_read_dp_result.dp_value);
    } break;


    case Z2S_DEVICE_DESC_TUYA_1PHASE_V1_ELECTRICITY_METER: {  
      
      Z2S_readTuyaDPvalue(Tuya_read_dp_result,
        TUYA_1PHASE_V1_ELECTRICITY_METER_VCP_RAW_DP, payload_size, payload);
      if (Tuya_read_dp_result.is_success) {

        msgZ2SDeviceElectricityMeter(
        element_1, Z2S_EM_VOLTAGE_A_SEL, 
        (Tuya_read_dp_result.dp_raw_value_8[0] << 8) + 
        Tuya_read_dp_result.dp_raw_value_8[1]);

        msgZ2SDeviceElectricityMeter(
        element_1, Z2S_EM_CURRENT_A_SEL, 
        (Tuya_read_dp_result.dp_raw_value_8[2] << 16) + 
        (Tuya_read_dp_result.dp_raw_value_8[3] << 8) + 
        Tuya_read_dp_result.dp_raw_value_8[4]);

        msgZ2SDeviceElectricityMeter(
        element_1, Z2S_EM_ACTIVE_POWER_A_SEL, 
        (Tuya_read_dp_result.dp_raw_value_8[5] << 16) + 
        (Tuya_read_dp_result.dp_raw_value_8[6] << 8) + 
        Tuya_read_dp_result.dp_raw_value_8[7]);
      }
    } break;
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_1PHASE_ELECTRICITY_METER_POWER_FACTOR_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_1, Z2S_EM_POWER_FACTOR_A_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_1PHASE_ELECTRICITY_METER_ENERGY_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_1, Z2S_EM_ACT_FWD_ENERGY_A_SEL, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_1PHASE_ELECTRICITY_METER_ENERGY_PRODUCED_A_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_1, Z2S_EM_ACT_RVR_ENERGY_A_SEL, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaEF00Switch2x3DataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_EF00_SWITCH_2X3_BUTTON_1_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {
    
    Z2S_Core* z2s_core_1 = Z2S_findZ2SCore(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
      SUPLA_CHANNELTYPE_ACTIONTRIGGER, Tuya_read_dp_result.dp_value);

    msgZ2SDeviceActionTriggerV2(
      z2s_core_1->getZ2SElementPtr(), z2s_core_1->isActionTriggerV2(),
      Tuya_read_dp_result.dp_value);
  }
            
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_EF00_SWITCH_2X3_BUTTON_2_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    Z2S_Core* z2s_core_1 = Z2S_findZ2SCore(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
      SUPLA_CHANNELTYPE_ACTIONTRIGGER, Tuya_read_dp_result.dp_value + 3);

    msgZ2SDeviceActionTriggerV2(
      z2s_core_1->getZ2SElementPtr(), z2s_core_1->isActionTriggerV2(),
      Tuya_read_dp_result.dp_value + 3);
  }
  
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_EF00_SWITCH_2X3_BATTERY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) { 
    
    log_i("Battery level is %d", Tuya_read_dp_result.dp_value);
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);  
  }
}

/*****************************************************************************/

void processTuyaSmokeDetectorReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  uint8_t smoke_dp_id = 0;
  uint8_t ppm_dp_id = 0;
  uint8_t self_test_dp_id = 0;
  uint8_t temperature_dp_id = 0;
  uint8_t humidity_dp_id  = 0;
  uint8_t battery_state_dp_id = 0;
  uint8_t battery_level_dp_id = 0;
  // DP value of "smoke": 0 for all supported models (z2m: trueFalse0,
  // 288WZ alarm = enum 0). The binary channel of the models that used 1
  // here before 1.7.110 keeps "1 = smoke" for every Supla function - see
  // Z2S_isTuyaGasAlarmChannel()
  uint8_t smoke_detected_value = 0;

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, NO_CUSTOM_CMD_SID);
    
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
    TUYA_SMOKE_DETECTOR_TEMPHUMIDITY_SID);
    
  switch (model_id) {


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR: {

      smoke_dp_id = TUYA_SMOKE_DETECTOR_SMOKE_DP;
      ppm_dp_id = TUYA_SMOKE_DETECTOR_PPM_DP;
      battery_level_dp_id = TUYA_SMOKE_DETECTOR_BATTERY_LEVEL_DP;
      smoke_detected_value = 0;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_1: {

      smoke_dp_id = TUYA_SMOKE_DETECTOR_SMOKE_DP;
      battery_state_dp_id = TUYA_SMOKE_DETECTOR_BATTERY_STATE_DP;
      smoke_detected_value = 0;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_2: {

      smoke_dp_id = TUYA_SMOKE_DETECTOR_SMOKE_DP;
      battery_level_dp_id = TUYA_SMOKE_DETECTOR_BATTERY_LEVEL_DP;
      smoke_detected_value = 0;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_228WZH: {

      smoke_dp_id = TUYA_SMOKE_DETECTOR_228WZH_SMOKE_DP;
      battery_state_dp_id = TUYA_SMOKE_DETECTOR_228WZH_BATTERY_STATE_DP;
      self_test_dp_id = TUYA_SMOKE_DETECTOR_228WZH_SELF_TEST_DP;
      temperature_dp_id = TUYA_SMOKE_DETECTOR_228WZH_TEMPERATURE_DP;
      humidity_dp_id = TUYA_SMOKE_DETECTOR_228WZH_HUMIDITY_DP;
      smoke_detected_value = 0;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS2SA1: {

      smoke_dp_id = TUYA_SMOKE_DETECTOR_HS2SA1_SMOKE_DP;
      battery_state_dp_id = TUYA_SMOKE_DETECTOR_HS2SA1_BATTERY_STATE_DP;
      self_test_dp_id = TUYA_SMOKE_DETECTOR_HS2SA1_SELF_TEST_DP;
      smoke_detected_value = 0;
    } break;


    case Z2S_DEVICE_DESC_MOES_SMOKE_DETECTOR_ZSSHMSSD01: {

      smoke_dp_id = MOES_SMOKE_DETECTOR_ZSSHMSSD01_SMOKE_DP;
      battery_state_dp_id = MOES_SMOKE_DETECTOR_ZSSHMSSD01_BATTERY_STATE_DP;
      self_test_dp_id = MOES_SMOKE_DETECTOR_ZSSHMSSD01_SELF_TEST_DP;
      battery_level_dp_id = MOES_SMOKE_DETECTOR_ZSSHMSSD01_BATTERY_LEVEL_DP;
      smoke_detected_value = 0;
    } break;
  }

  if (smoke_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, smoke_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceIASzone(
        element_1, (Tuya_read_dp_result.dp_value == smoke_detected_value));
  } 
  
  if (ppm_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, ppm_dp_id, payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM, 
        Tuya_read_dp_result.dp_value);
  }

  if (self_test_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, self_test_dp_id, payload_size, payload);
    
    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);
  }

  if (temperature_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, temperature_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceTempHumidityTemp(
        element_3, (float)Tuya_read_dp_result.dp_value_signed / 10);
  }

  if (humidity_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, humidity_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceTempHumidityHumi(
        element_3, (float)Tuya_read_dp_result.dp_value);
  }

  if (battery_level_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_level_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) { 
      
      log_i("Battery level 0x0F is %d", Tuya_read_dp_result.dp_value);
    
      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, 
        Tuya_read_dp_result.dp_value);
    }
  }

  if (battery_state_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_state_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) { 
      
      log_i("Battery state 0x0E is %d", Tuya_read_dp_result.dp_value * 50);
      
      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_STATE_MSG, 
        Tuya_read_dp_result.dp_value * 50);
    }
  }
}

/*****************************************************************************/

void processTuyaCOGasDetectorReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_CO_DETECTOR_CO_SID);
    
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_CO_DETECTOR_CO_CONC_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_CO_DETECTOR_SELF_TEST_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_CO_DETECTOR_SILENCE_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_GAS_DETECTOR_PREHEAT_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_DETECTOR_CO_DP, payload_size, payload);
  
  // DP 1: 0 = gas / CO detected, 1 = normal (z2m: trueFalse0)
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceIASzone(element_1, (Tuya_read_dp_result.dp_value == 0));

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_DETECTOR_CO_CONC_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_DETECTOR_SELF_TEST_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_DETECTOR_SILENCE_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceIASzone(
      element_4, (Tuya_read_dp_result.dp_value == 1));

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_DETECTOR_BATTERY_LEVEL_DP, payload_size, 
    payload);
  if (Tuya_read_dp_result.is_success) { 
    
    log_i("Battery level 0x0F is %d", Tuya_read_dp_result.dp_value);
    
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_GAS_DETECTOR_PREHEAT_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceIASzone(
      element_5, (Tuya_read_dp_result.dp_value == 1));
}

/*****************************************************************************/

void processTuyaCO2DetectorReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO2_DETECTOR_CO2_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaCOGasDetector2Report(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_CO_GAS_DETECTOR_GAS_SID);
    
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_CO_GAS_DETECTOR_GAS_CONC_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_CO_GAS_DETECTOR_CO_SID);
    
  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_CO_GAS_DETECTOR_CO_CONC_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_CO_GAS_DETECTOR_SELF_TEST_RESULT_SID);


  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_GAS_DETECTOR_GAS_DP, payload_size, payload);
  
  // 0 = detected, 1 = normal - same channel value as before 1.7.110
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceIASzone(element_1, (Tuya_read_dp_result.dp_value == 0));

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_GAS_DETECTOR_GAS_CONC_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_GAS_DETECTOR_CO_DP, payload_size, payload);
  
  // 0 = detected, 1 = normal - same channel value as before 1.7.110
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceIASzone(element_3, (Tuya_read_dp_result.dp_value == 0));

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_GAS_DETECTOR_CO_CONC_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM, 
      Tuya_read_dp_result.dp_value);


  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_CO_GAS_DETECTOR_SELF_TEST_RESULT_DP, 
    payload_size, payload);
  
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaAirQualitySensorReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
    TUYA_AIR_QUALITY_SENSOR_TEMPHUMIDITY_SID);
  
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_AIR_QUALITY_SENSOR_CO2_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_AIR_QUALITY_SENSOR_VOC_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_AIR_QUALITY_SENSOR_FA_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_AIR_QUALITY_SENSOR_TEMPERATURE_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {

    float temperature = Tuya_read_dp_result.dp_value;
    if (Tuya_read_dp_result.dp_value > 0x2000)
      temperature -= 0xFFFF;
    temperature /= 10;
    msgZ2SDeviceTempHumidityTemp(element_1, temperature);  
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_AIR_QUALITY_SENSOR_HUMIDITY_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceTempHumidityHumi(
      element_1, (float)Tuya_read_dp_result.dp_value / 10);  

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_AIR_QUALITY_SENSOR_CO2_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PPM, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_AIR_QUALITY_SENSOR_VOC_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  if (model_id == Z2S_DEVICE_DESC_TUYA_AIR_HOUSEKEEPER) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      TUYA_AIR_HOUSEKEEPER_FA_DP, payload_size, payload);
    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      TUYA_AIR_HOUSEKEEPER_PM25_DP, payload_size, payload);
    //device sends spurious big values, valid range is 0-1000 ug/m3
    if (Tuya_read_dp_result.is_success && 
        (Tuya_read_dp_result.dp_value <= 1000)) {

      Supla::Element* element_5 = Z2S_findZ2SElement(
        short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
        SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
        TUYA_AIR_QUALITY_SENSOR_PM25_SID);

      msgZ2SDeviceGeneralPurposeMeasurement(
        element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_PM25, 
        Tuya_read_dp_result.dp_value);
    }
    return;
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_AIR_QUALITY_SENSOR_FA_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaRelaysDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {


  static constexpr uint8_t TUYA_LCD_PANEL_3_RELAYS_DPS[] PROGMEM = {
   { TUYA_LCD_PANEL_3_RELAYS_RELAY_1_DP },
   { TUYA_LCD_PANEL_3_RELAYS_RELAY_2_DP },
   { TUYA_LCD_PANEL_3_RELAYS_RELAY_3_DP },
   { TUYA_LCD_PANEL_3_RELAYS_TURN_ON_DP },
   { TUYA_LCD_PANEL_3_RELAYS_TURN_OFF_DP },
   { TUYA_LCD_PANEL_3_RELAYS_TV_MODE_DP },
   { TUYA_LCD_PANEL_3_RELAYS_MEETING_MODE_DP },
   { TUYA_LCD_PANEL_3_RELAYS_SLEEP_MODE_DP },
   { TUYA_LCD_PANEL_3_RELAYS_COFFE_BREAK_MODE_DP },
   { TUYA_LCD_PANEL_3_RELAYS_SHUTTER_CLOSE_DP },
   { TUYA_LCD_PANEL_3_RELAYS_SHUTTER_STOP_DP },
   { TUYA_LCD_PANEL_3_RELAYS_SHUTTER_OPEN_DP },
   { TUYA_LCD_PANEL_3_RELAYS_CURTAIN_MOVE_UP_DP },
   { TUYA_LCD_PANEL_3_RELAYS_CURTAIN_STOP_DP },
   { TUYA_LCD_PANEL_3_RELAYS_CURTAIN_MOVE_DOWN_DP },
   { TUYA_LCD_PANEL_3_RELAYS_AC_ON_DP },
   { TUYA_LCD_PANEL_3_RELAYS_AC_OFF_DP },
   { TUYA_LCD_PANEL_3_RELAYS_COOL_ON_DP },
   { TUYA_LCD_PANEL_3_RELAYS_HEAT_ON_DP }
};

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  for (uint8_t dps_counter = 0; 
      dps_counter < sizeof(TUYA_LCD_PANEL_3_RELAYS_DPS); dps_counter++) {

      Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_LCD_PANEL_3_RELAYS_DPS[dps_counter], 
        payload_size, payload);
     
    if (dps_counter < 3) {
      
      Supla::Element* element = Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY,
      dps_counter);
    
      if (Tuya_read_dp_result.is_success) {

        msgZ2SDeviceVirtualRelay(element, Tuya_read_dp_result.dp_value);
      }
    } 
    else {

      Z2S_Core* z2s_core_1 = Z2S_findZ2SCore(
        short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
        SUPLA_CHANNELTYPE_ACTIONTRIGGER, dps_counter);

      if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceActionTriggerV2(
        z2s_core_1->getZ2SElementPtr(), z2s_core_1->isActionTriggerV2(),
        dps_counter);
      }
    }
  }
}

/*****************************************************************************/

void processTuyaXRelaysDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id, uint8_t relays_number) {

  
  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  for (uint8_t dps_counter = 1; dps_counter <= relays_number; dps_counter++) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      dps_counter, payload_size, payload);
     
    Supla::Element* element = Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
      SUPLA_CHANNELTYPE_RELAY, dps_counter);
  
    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceVirtualRelay(element, Tuya_read_dp_result.dp_value);
    }
  }
}

/*****************************************************************************/

void processTuyaDPRelayDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY, 
    NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DP_RELAY_STATE_DP, payload_size, payload);
     
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceVirtualRelay(
      element, Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaRFClonerDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  auto learning_mode_relay = static_cast<Supla::Control::Z2S_VirtualRelay *>(
    Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY,
      TUYA_RF_CLONER_LEARNING_MODE_SID));

  Supla::Control::Z2S_VirtualRelay *slot_relays[TUYA_RF_CLONER_SLOTS];

  for (uint8_t slot = 0; slot < TUYA_RF_CLONER_SLOTS; slot++)
    slot_relays[slot] = static_cast<Supla::Control::Z2S_VirtualRelay *>(
      Z2S_findZ2SElement(
        short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
        SUPLA_CHANNELTYPE_RELAY, TUYA_RF_CLONER_SLOT_1_SID + slot));

  // learning mode first - slot channels change meaning with it
  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RF_CLONER_LEARNING_MODE_DP, 
        payload_size, payload)) {

    log_i("RF cloner learning mode %u", Tuya_read_dp_result.dp_value);

    if (learning_mode_relay)
      msgZ2SDeviceVirtualRelay(
        learning_mode_relay, Tuya_read_dp_result.dp_value);

    for (uint8_t slot = 0; slot < TUYA_RF_CLONER_SLOTS; slot++)
      if (slot_relays[slot])
        slot_relays[slot]->Z2S_setRFLearningMode(
          Tuya_read_dp_result.dp_value);
  }

  bool learn_done = false;

  for (uint8_t slot = 0; slot < TUYA_RF_CLONER_SLOTS; slot++) {

    if (!slot_relays[slot])
      continue;

    // slot state: 0 = learning, 1 = saved, 2 = deleted
    if (Z2S_readTuyaDPvalue(
          Tuya_read_dp_result, TUYA_RF_CLONER_BUTTON_1_DP + slot, 
          payload_size, payload)) {

      log_i(
        "RF cloner slot %u state %u", slot + 1, Tuya_read_dp_result.dp_value);

      if (slot_relays[slot]->Z2S_updateRFSlotState(
            Tuya_read_dp_result.dp_value))
        learn_done = true;
    }

    // transmit echo - only refresh last seen, channel state stays as is
    if (Z2S_readTuyaDPvalue(
          Tuya_read_dp_result, TUYA_RF_CLONER_START_1_DP + slot, 
          payload_size, payload))
      slot_relays[slot]->setZbDeviceLastSeenMs(millis());
  }

  // code saved - leave learning mode so slot channels send again
  if (learn_done && learning_mode_relay && learning_mode_relay->isOn()) {

    log_i("RF cloner code saved - turning learning mode off");
    learning_mode_relay->turnOff();
  }

  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RF_CLONER_LONG_PACKET_DP, 
        payload_size, payload)) {

    Supla::Element* element = Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
      SUPLA_CHANNELTYPE_RELAY, TUYA_RF_CLONER_LONG_PACKET_SID);

    if (element)
      msgZ2SDeviceVirtualRelay(element, Tuya_read_dp_result.dp_value);
  }

  if (Z2S_readTuyaDPvalue(
        Tuya_read_dp_result, TUYA_RF_CLONER_ILLUMINANCE_DP, 
        payload_size, payload)) {

    Supla::Element* element = Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
      SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
      TUYA_RF_CLONER_ILLUMINANCE_SID);

    if (element)
      msgZ2SDeviceGeneralPurposeMeasurement(
        element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);
  }
}

/*****************************************************************************/

void processTuyaPresenceSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  uint8_t presence_dp_id      = 0x00;
  uint8_t motion_state_dp_id  = 0x00;
  uint8_t illuminance_dp_id   = 0x00;
  uint8_t temperature_dp_id   = 0x00;
  uint8_t humidity_dp_id      = 0x00;
  uint8_t battery_dp_id       = 0x00;
  uint8_t distance_dp_id      = 0x00;
  uint8_t relay_state_dp_id   = 0x00;
  uint8_t relay_mode_dp_id    = 0x00;
  
  uint8_t presence_value_on   = 0x01; 

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_PRESENCE_SENSOR_PRESENCE_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_PRESENCE_SENSOR_MOTION_STATE_SID);
  
  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_PRESENCE_SENSOR_ILLUMINANCE_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
    TUYA_PRESENCE_SENSOR_TEMPHUMIDITY_SID);
  
  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_PRESENCE_SENSOR_DISTANCE_SID);

  Supla::Element* element_6 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_RELAY, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_SID);

  Supla::Element* element_7 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_RELAY, TUYA_PRESENCE_SENSOR_RELAY_MODE_SID);

  switch(model_id) {


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR: {
      
      presence_dp_id = TUYA_PRESENCE_SENSOR_PRESENCE_DP;
      motion_state_dp_id = TUYA_PRESENCE_SENSOR_MOTION_STATE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ILLUMINANCE_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_BATTERY_DP;

      presence_value_on = 0x00;
    } break;

    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1: {
      
      presence_dp_id = TUYA_PRESENCE_SENSOR_PRESENCE_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_1_BATTERY_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_5_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_5_ILLUMINANCE_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_BATTERY_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ILLUMINANCE_DP;
      temperature_dp_id = TUYA_PRESENCE_SENSOR_4IN1_TEMPERATURE_DP;
      humidity_dp_id =  TUYA_PRESENCE_SENSOR_4IN1_HUMIDITY_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_4IN1_BATTERY_DP;

      presence_value_on = 0x01;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZX_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZX_ILLUMINANCE_DP;
      temperature_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZX_TEMPERATURE_DP;
      humidity_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZX_HUMIDITY_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZX_BATTERY_DP;

      presence_value_on = 0x01;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_RELAY_ILLUMINANCE_DP;
      distance_dp_id = TUYA_PRESENCE_SENSOR_RELAY_DISTANCE_DP;
      relay_state_dp_id = TUYA_PRESENCE_SENSOR_RELAY_SWITCH_STATE_DP;
      relay_mode_dp_id = TUYA_PRESENCE_SENSOR_RELAY_SWITCH_MODE_DP;

      presence_value_on = 0x00;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_PRESENCE_DP;
      motion_state_dp_id = TUYA_PRESENCE_SENSOR_NEO_HUMAN_MOTION_STATE_DP;
      distance_dp_id = TUYA_PRESENCE_SENSOR_NEO_CURRENT_DISTANCE_DP;

      presence_value_on = 0x01; // Z2M neo.ts/tuya.ts: DP1 trueFalse1 (1 = presence)
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z: {

      motion_state_dp_id = TUYA_PRESENCE_SENSOR_ZG205Z_PRESENCE_DP;//ENUM
      distance_dp_id = TUYA_PRESENCE_SENSOR_ZG205Z_TARGET_DISTANCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZG205Z_ILLUMINANCE_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_ZG205ZA_PRESENCE_DP;
      motion_state_dp_id = TUYA_PRESENCE_SENSOR_ZG205ZA_MOTION_STATE_DP;//ENUM
      distance_dp_id = TUYA_PRESENCE_SENSOR_ZG205ZA_TARGET_DISTANCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZG205ZA_ILLUMINANCE_DP;

      presence_value_on = 0x00;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_ZYM100S2_PRESENCE_DP;
      distance_dp_id = TUYA_PRESENCE_SENSOR_ZYM100S2_TARGET_DISTANCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZYM100S2_ILLUMINANCE_DP;

      presence_value_on = 0x01;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_WZM100_PRESENCE_DP;
      distance_dp_id = TUYA_PRESENCE_SENSOR_WZM100_TARGET_DISTANCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_WZM100_ILLUMINANCE_DP;

      presence_value_on = 0x00;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3: {

      motion_state_dp_id = TUYA_PRESENCE_SENSOR_ZYM10024GV3_PRESENCE_DP;
      distance_dp_id = TUYA_PRESENCE_SENSOR_ZYM10024GV3_DISTANCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZYM10024GV3_ILLUMINANCE_DP;
      relay_state_dp_id = TUYA_PRESENCE_SENSOR_ZYM10024GV3_FIND_SWITCH_DP;

      //presence_value_on = 0x01;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZE_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZE_ILLUMINANCE_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZE_BATTERY_DP;

      presence_value_on = 0x00;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZK_PRESENCE_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_ZG204ZK_BATTERY_DP;

      presence_value_on = 0x00;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG104PLV: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_ZG104PLV_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_ZG104PLV_ILLUMINANCE_DP;
      battery_dp_id = TUYA_PRESENCE_SENSOR_ZG104PLV_BATTERY_DP;

      presence_value_on = 0x01;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_MWPS3Z: {

      motion_state_dp_id = TUYA_PRESENCE_SENSOR_MWPS3Z_MOTION_STATE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_MWPS3Z_ILLUMINANCE_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T: {

      presence_dp_id = TUYA_PRESENCE_SENSOR_SZLR08T_PRESENCE_DP;
      illuminance_dp_id = TUYA_PRESENCE_SENSOR_SZLR08T_ILLUMINANCE_DP;
      
      relay_state_dp_id = TUYA_PRESENCE_SENSOR_SZLR08T_RELAY_SWITCH_DP;
      presence_value_on = 0x01;
    } break;
  }
  
  if (presence_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result,presence_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      msgZ2SDeviceIASzone(
        element_1, 
        (Tuya_read_dp_result.dp_value == presence_value_on));
  }

  if (motion_state_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, motion_state_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) { 

      log_i("MOTION STATE CHECK int %d, float %f", 
            Tuya_read_dp_result.dp_value, 
            Tuya_read_dp_result.dp_value);

      msgZ2SDeviceGeneralPurposeMeasurement(
        element_2, 
        ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_MOTION_STATE,
        Tuya_read_dp_result.dp_value);
    }                                         
  }

  if (illuminance_dp_id) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      illuminance_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_3, 
        ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_ILLUMINANCE,
        Tuya_read_dp_result.dp_value);
  }
  
  if (temperature_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, temperature_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceTempHumidityTemp(
        element_4, (float)Tuya_read_dp_result.dp_value_signed / 10);
  }

  if (humidity_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, humidity_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceTempHumidityHumi(
        element_4, (float)Tuya_read_dp_result.dp_value);
  }

  if (distance_dp_id) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      distance_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceGeneralPurposeMeasurement(
        element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
        Tuya_read_dp_result.dp_value);
  }

  if (relay_state_dp_id) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      relay_state_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceVirtualRelay(
        element_6, Tuya_read_dp_result.dp_value);
  }

  if (relay_mode_dp_id) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      relay_mode_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) 
      msgZ2SDeviceVirtualRelay(
        element_7, Tuya_read_dp_result.dp_value);
  }

  if (battery_dp_id) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      battery_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) { 

      log_i("Battery level  is %d", Tuya_read_dp_result.dp_value);

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, 
        Tuya_read_dp_result.dp_value);
    }
  }
}

/*****************************************************************************/

void processTuyaRainSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_RAIN_SENSOR_ILLUMINANCE_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_RAIN_SENSOR_ILLUMINANCE_AVG_20_MIN_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_RAIN_SENSOR_ILLUMINANCE_MAX_TODAY_SID);
  
  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_RAIN_SENSOR_RAIN_INTENSITY_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_RAIN_SENSOR_ILLUMINANCE_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_RAIN_SENSOR_ILLUMINANCE_AVG_20_MIN_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) { 
    
    log_i(
      "MOTION STATE CHECK int %d, float %f", Tuya_read_dp_result.dp_value, 
      Tuya_read_dp_result.dp_value);

    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      Tuya_read_dp_result.dp_value);}

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_RAIN_SENSOR_ILLUMINANCE_MAX_TODAY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      Tuya_read_dp_result.dp_value);
  
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_RAIN_SENSOR_RAIN_INTENSITY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      Tuya_read_dp_result.dp_value);

    auto Supla_Z2S_GeneralPurposeMeasurement = static_cast<
      Supla::Sensor::Z2S_GeneralPurposeMeasurement *>(element_4);

    if (Supla_Z2S_GeneralPurposeMeasurement->getChannelUserData1() > 0) {
      if (Tuya_read_dp_result.dp_value > 
          Supla_Z2S_GeneralPurposeMeasurement->getChannelUserData1())
        msgZ2SDeviceIASzone(element_5, true, false); 
      else
        msgZ2SDeviceIASzone(element_5, false, false); 
    }    
  }
}

/*****************************************************************************/

void processTuyaRainSensor2DataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_RAIN_SENSOR_ILLUMINANCE_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_RAIN_SENSOR_RAIN_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_RAIN_SENSOR_2_ILLUMINANCE_DP, payload_size, payload);
  
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      Tuya_read_dp_result.dp_value);

  /*Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_RAIN_SENSOR_2_RAIN_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceIASzone(
      element_2, Tuya_read_dp_result.dp_value);*/

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_RAIN_SENSOR_2_BATTERY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) { 

    log_i("Battery level  is %d", Tuya_read_dp_result.dp_value);

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, 
      Tuya_read_dp_result.dp_value);
  }
}

/*****************************************************************************/

void processMoesShadesDriveMotorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY, 
    NO_CUSTOM_CMD_SID);

  uint8_t cover_state_dp_id = 0x00;
  uint8_t cover_position_dp_id = 0x00;
  uint8_t cover_position_percetage_dp_id = 0x00;
  uint8_t cover_battery_level_dp_id = 0x00;

  switch (model_id) {


    case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR: {

      cover_state_dp_id = MOES_SHADES_DRIVE_MOTOR_STATE_DP;
      cover_position_dp_id = MOES_SHADES_DRIVE_MOTOR_STATE_COVER_POSITION_DP;
    } break;


    case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR_L3: {

      cover_state_dp_id = MOES_SHADES_DRIVE_MOTOR_STATE_DP;
      cover_position_dp_id = MOES_SHADES_DRIVE_MOTOR_STATE_COVER_POSITION_DP;
      cover_position_percetage_dp_id = 
        MOES_SHADES_DRIVE_MOTOR_STATE_COVER_POSITION_PERCENTAGE_DP;
    } break;


    case Z2S_DEVICE_DESC_ZEMISMART_SHADES_DRIVE_MOTOR: {

      cover_state_dp_id = MOES_SHADES_DRIVE_MOTOR_STATE_DP;
      cover_position_dp_id = MOES_SHADES_DRIVE_MOTOR_STATE_COVER_POSITION_DP;
      cover_position_percetage_dp_id = 
        MOES_SHADES_DRIVE_MOTOR_STATE_COVER_POSITION_PERCENTAGE_DP;
      cover_battery_level_dp_id = TUYA_COVER_MOTOR_BATTERY_LEVEL_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_MB60L_SMART_BLINDS_MOTOR: {

      cover_state_dp_id = TUYA_MB60L_SMART_BLINDS_MOTOR_COVER_STATE_DP;
      cover_position_dp_id = TUYA_MB60L_SMART_BLINDS_MOTOR_COVER_POSITION_DP;
      cover_battery_level_dp_id = TUYA_MB60L_SMART_BLINDS_MOTOR_BATTERY_DP;
    } break;
    
    
    case Z2S_DEVICE_DESC_MOES_COVER:
    case Z2S_DEVICE_DESC_CURRYSMARTER_COVER: {

      cover_state_dp_id = MOES_COVER_STATE_DP;
      cover_position_dp_id = MOES_COVER_STATE_COVER_POSITION_DP;
    } break;
  }

  if (cover_state_dp_id) {
    
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, cover_state_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success)
      log_i("state = %u", Tuya_read_dp_result.dp_value);
  }

  if (cover_position_percetage_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, cover_position_percetage_dp_id, payload_size, 
      payload);

    if (Tuya_read_dp_result.is_success) {
    
      log_i("position(%) = %u", Tuya_read_dp_result.dp_value);
  
      msgZ2SDeviceRollerShutter(element, RS_MOVING_DIRECTION_MSG, 0);

      msgZ2SDeviceRollerShutter(
        element, RS_CURRENT_POSITION_LIFT_PERCENTAGE_MSG, 
        100 - Tuya_read_dp_result.dp_value);
    }
  }

  if (cover_position_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, cover_position_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {
    
      log_i("position = %u", Tuya_read_dp_result.dp_value);
    
      msgZ2SDeviceRollerShutter(element, RS_MOVING_DIRECTION_MSG, 0);

      msgZ2SDeviceRollerShutter(
        element, RS_CURRENT_POSITION_LIFT_PERCENTAGE_MSG, 
        100 - Tuya_read_dp_result.dp_value);
    }
  } 

  if (cover_battery_level_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, cover_battery_level_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {
    
      log_i("battery level = %u", Tuya_read_dp_result.dp_value);

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
    }
  }
}

/*****************************************************************************/

void processMoesAlarmDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};
  char display_buffer[5] = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY, 
    MOES_ALARM_SWITCH_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY, 
    MOES_ALARM_MELODY_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY, 
    MOES_ALARM_VOLUME_SID);
  
  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, SUPLA_CHANNELTYPE_RELAY, 
    MOES_ALARM_DURATION_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, MOES_ALARM_DISPLAY_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    MOES_ALARM_SWITCH_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {
    
    msgZ2SDeviceVirtualRelay(element_1, Tuya_read_dp_result.dp_value);

    msgZ2SDeviceGeneralPurposeMeasurementDisplay(
      element_5, 9, 10, Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    MOES_ALARM_MELODY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceVirtualRelayValue(
      element_2, VRV_U8_ID, Tuya_read_dp_result.dp_value); 

    msgZ2SDeviceGeneralPurposeMeasurementDisplay(
      element_5, 7, 8, Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, MOES_ALARM_VOLUME_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceVirtualRelayValue(
      element_3, VRV_U8_ID, Tuya_read_dp_result.dp_value); 
    
    msgZ2SDeviceGeneralPurposeMeasurementDisplay(
      element_5, 5, 6, Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    MOES_ALARM_DURATION_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceVirtualRelayValue(
      element_4, VRV_U32_ID, Tuya_read_dp_result.dp_value);
    msgZ2SDeviceGeneralPurposeMeasurementDisplay(
    element_5, 1, 4, Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    MOES_ALARM_BATTERY_PERCENTAGE_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  }  
}

/*****************************************************************************/

void processTuyaVibrationSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, 
    TUYA_VIBRATION_SENSOR_VIBRATION_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, 
    TUYA_VIBRATION_SENSOR_CONTACT_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      TUYA_VIBRATION_SENSOR_VIBRATION_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceIASzone(element_1, (Tuya_read_dp_result.dp_value == 0));
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_CONTACT_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceIASzone(element_2, (Tuya_read_dp_result.dp_value == 0));
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_BATTERY_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  }  
}

/*****************************************************************************/

void processTuyaVibrationSensor2DataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, TUYA_VIBRATION_SENSOR_VIBRATION_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
    TUYA_VIBRATION_SENSOR_X_Y_Z_POSITION_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_VIBRATION_SENSOR_VIBRATION_STATE_SID);

  /*Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,TUYA_VIBRATION_SENSOR_VIBRATION_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceIASzone(
        element_1, (Tuya_read_dp_result.dp_value == 0));
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_CONTACT_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceIASzone(
      element_1, (Tuya_read_dp_result.dp_value == 0));
  }*/
 
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_2_X_POSITION_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
  }
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_2_Y_POSITION_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
  }
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_2_Z_POSITION_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_VIBRATION_SENSOR_2_VIBRATION_STATE_DP, 
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    msgZ2SDeviceIASzone(
        element_1, (Tuya_read_dp_result.dp_value > 0));

    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      TUYA_VIBRATION_SENSOR_BATTERY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  }  
}

/*****************************************************************************/

void processTuyaTempHumidityTempProbeSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR, 
    TUYA_TH_SENSOR_TEMP_PROBE_INTERNAL_TH_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_THERMOMETER, 
    TUYA_TH_SENSOR_TEMP_PROBE_EXTERNAL_TEMP_SID);

  uint8_t internal_temperature_dp = 0x00;
  uint8_t internal_humidity_dp = 0x00;
  uint8_t external_temperature_dp = 0x00;
  uint8_t battery_state_dp = 0x00;
  uint8_t battery_level_dp = 0x00;

  switch (model_id) {


    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_TEMP_PROBE: {

      internal_temperature_dp = 
        TUYA_TH_SENSOR_TEMP_PROBE_INTERNAL_TEMPERATURE_DP;
      internal_humidity_dp = 
        TUYA_TH_SENSOR_TEMP_PROBE_INTERNAL_HUMIDITY_DP;
      external_temperature_dp = 
        TUYA_TH_SENSOR_TEMP_PROBE_EXTERNAL_TEMPERATURE_DP;
      battery_state_dp = 
        TUYA_TH_SENSOR_TEMP_PROBE_BATTERY_STATE_DP;

    } break;

    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE: {

      internal_temperature_dp = 
        TUYA_TH_SENSOR_NTC_PROBE_INTERNAL_TEMPERATURE_DP;
      internal_humidity_dp = 
        TUYA_TH_SENSOR_NTC_PROBE_INTERNAL_HUMIDITY_DP;
      external_temperature_dp = 
        TUYA_TH_SENSOR_NTC_PROBE_NTC_TEMPERATURE_DP;
      battery_level_dp = 
        TUYA_TH_SENSOR_NTC_PROBE_BATTERY_LEVEL_DP;
    } break;
  }
  
  if (internal_temperature_dp) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, internal_temperature_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceTempHumidityTemp(
        element_1, (float)Tuya_read_dp_result.dp_value_signed / 10);
   }
  }

  if (internal_humidity_dp) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, internal_humidity_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceTempHumidityHumi(
        element_1, (float)Tuya_read_dp_result.dp_value);
    }
  }

  if (external_temperature_dp) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, external_temperature_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceTempHumidityTemp(
        element_2, (float)Tuya_read_dp_result.dp_value_signed / 10);
    }
  }

  if (battery_state_dp) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_state_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, 
        Tuya_read_dp_result.dp_value == 0 ? 10 : 
        Tuya_read_dp_result.dp_value == 1 ? 50 : 100);
    }
  }

  if (battery_level_dp) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_level_dp, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
    }
  }  
}

/*****************************************************************************/

void processTuyaPIRIlluminanceSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, 
    Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_PIR_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_IL_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, 
    Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_USB_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, 
    Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR_SW_SID);


  uint8_t pir_dp_id = 0x00;
  uint8_t illuminance_dp_id = 0x00;
  uint8_t battery_level_dp_id = 0x00;
  uint8_t usb_power_dp_id = 0x00;
  uint8_t sensor_switch_dp_id = 0x00;

  switch (model_id) {


    case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR: {

      pir_dp_id = TUYA_PIR_ILLUMINANCE_SENSOR_PIR_DP;
      illuminance_dp_id = TUYA_PIR_ILLUMINANCE_SENSOR_ILLUMINANCE_DP;
      battery_level_dp_id = TUYA_PIR_ILLUMINANCE_SENSOR_BATTERY_LEVEL_DP;
    } break;


    case Z2S_DEVICE_DESC_TUYA_SZLM04U_SENSOR: {

      pir_dp_id = TUYA_SZLM04U_SENSOR_PIR_DP;
      illuminance_dp_id = TUYA_SZLM04U_SENSOR_ILLUMINANCE_DP;
      battery_level_dp_id = TUYA_SZLM04U_SENSOR_BATTERY_LEVEL_DP;
      usb_power_dp_id = TUYA_SZLM04U_SENSOR_USB_POWER_DP;
      sensor_switch_dp_id = TUYA_SZLM04U_SENSOR_SWITCH_DP;
    } break;
  }

  if (pir_dp_id) {

    Z2S_readTuyaDPvalue(Tuya_read_dp_result, pir_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceIASzone(
        element_1, (Tuya_read_dp_result.dp_value == 0));
    }
  }

  if (illuminance_dp_id) {
  
    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, illuminance_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceGeneralPurposeMeasurement(
        element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
        Tuya_read_dp_result.dp_value);
    }
  }

  if (battery_level_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, battery_level_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      updateSuplaBatteryLevel(
        short_addr, ZBD_BATTERY_LEVEL_MSG, 
        Tuya_read_dp_result.dp_value);
    }
  }

  if (usb_power_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, usb_power_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceIASzone(
        element_3, (Tuya_read_dp_result.dp_value == 0));
    }
  } 
  
  if (sensor_switch_dp_id) {

    Z2S_readTuyaDPvalue(
      Tuya_read_dp_result, sensor_switch_dp_id, payload_size, payload);

    if (Tuya_read_dp_result.is_success) {

      msgZ2SDeviceIASzone(
        element_4, (Tuya_read_dp_result.dp_value == 0));
    }
  } 
}

/*****************************************************************************/

void processTuyaOnOffValveBatteryDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_VALVE_OPENCLOSE, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_ON_OFF_BATTERY_VALVE_STATE_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) {

    switch (Tuya_read_dp_result.dp_value) {


      case 1:
        
        msgZ2SDeviceVirtualValve(element, true); 
      break;
      

      case 2:

        msgZ2SDeviceVirtualValve(element, false); 
      break;


      case 0:
        
        log_i("valve state unknown!"); 
      break;
    }
  }

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,TUYA_ON_OFF_BATTERY_VALVE_BATTERY_LEVEL_DP, 
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  }  
}

/*****************************************************************************/

void processGiexSmartValveDataReport(
  uint16_t short_addr, uint8_t endpoint, 
  uint16_t payload_size, uint8_t *payload, 
  uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_STATE_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_MODE_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_IRRIGATION_START_TIME_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_IRRIGATION_END_TIME_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_CYCLE_IRRIGATION_NUMBER_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_IRRIGATION_TARGET_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_CYCLE_IRRIGATION_INTERVAL_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_WATER_CONSUMED_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_LAST_IRRIGATION_DURATION_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {
    
  }

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    GIEX_WATER_VALVE_BATTERY_DP, payload_size, payload);
  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, 
      Tuya_read_dp_result.dp_value);
  }  
}

/*****************************************************************************/

void processFingerbotPlusDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {
                                      
  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
      TUYA_FINGERBOT_PLUS_BATTERY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  } 
}

/*****************************************************************************/

void processTuyaZM35HQBattery(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {
                                      
  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_ZM35HQ_BATTERY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) {

    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  } 
}

/*****************************************************************************/

void processTuyaDINRCBOEMTemp(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_THERMOMETER, 
    Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_TEMP_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_RELAY, Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_SWITCH_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_ELECTRICITY_METER, 
    Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_EM_SID);


  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP_FAULT_SID);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_TEMPERATURE_DP, payload_size, payload);
    
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceTempHumidityTemp(
      element_1, (float)Tuya_read_dp_result.dp_value_signed);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_SWITCH_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceVirtualRelay(
      element_2, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_VOLTAGE_DP, payload_size, payload);
    
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_3, Z2S_EM_VOLTAGE_A_SEL, 
      Tuya_read_dp_result.dp_value);
    
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_CURRENT_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_3, Z2S_EM_CURRENT_A_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_POWER_DP, payload_size, payload);
  
  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_3, Z2S_EM_ACTIVE_POWER_A_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_ENERGY_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success)
    msgZ2SDeviceElectricityMeter(
      element_3, Z2S_EM_ACT_FWD_ENERGY_A_DELTA_SEL, 
      (int32_t)Tuya_read_dp_result.dp_value);
  
  Z2S_readTuyaDPvalue(Tuya_read_dp_result,
    TUYA_DIN_RCBO_EM_FAULT_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, 
      ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaTS0603GateControllerDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_BINARYSENSOR, NO_CUSTOM_CMD_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_RELAY, NO_CUSTOM_CMD_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_TS0603_GATE_CONTROLER_CONTACT_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceIASzone(element_1, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_TS0603_GATE_CONTROLER_STATE_DP, payload_size, 
    payload);
    
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceVirtualRelay(element_2, Tuya_read_dp_result.dp_value);  
}

/*****************************************************************************/

void processTuyaDualWaterValveDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_RELAY, TUYA_DUAL_WATER_VALVE_V1_STATE_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_RELAY, TUYA_DUAL_WATER_VALVE_V2_STATE_SID);
  
  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_DUAL_WATER_VALVE_V1_DURATION_SID);
  
  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_DUAL_WATER_VALVE_V2_DURATION_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_DUAL_WATER_VALVE_V1_STATUS_SID);
  
  Supla::Element* element_6 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_DUAL_WATER_VALVE_V2_STATUS_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DUAL_WATER_VALVE_V1_STATE_DP, payload_size, 
    payload);
    
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceVirtualRelay(element_1, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DUAL_WATER_VALVE_V2_STATE_DP, payload_size, 
    payload);
    
  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceVirtualRelay(element_2, Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DUAL_WATER_VALVE_V1_DURATION_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DUAL_WATER_VALVE_V2_DURATION_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DUAL_WATER_VALVE_V1_STATUS_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_DUAL_WATER_VALVE_V2_STATUS_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_6, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,TUYA_DUAL_WATER_VALVE_BATTERY_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
  }

/*****************************************************************************/

void processTuyaWaterLevelSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_LEVEL_SENSOR_DEPTH_SID);
  
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_LEVEL_SENSOR_DEPTH_PERCENTAGE_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_LEVEL_SENSOR_DEPTH_STATE_SID);
  
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_LEVEL_SENSOR_DEPTH_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_1, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_LEVEL_SENSOR_DEPTH_PERCENTAGE_DP, 
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_LEVEL_SENSOR_STATE_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaSmartPoolSensorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_THERMOMETER,
    TUYA_SMART_POOL_SENSOR_TEMPERATURE_SID);
  
  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SMART_POOL_SENSOR_TDS_SID);

  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SMART_POOL_SENSOR_PH_SID);
  
  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SMART_POOL_SENSOR_EC_SID);

  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SMART_POOL_SENSOR_ORP_SID);

  Supla::Element* element_6 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SMART_POOL_SENSOR_FREE_CHLORINE_SID);
  
  Supla::Element* element_7 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_SMART_POOL_SENSOR_SALINITY_SID);  

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_TEMPERATURE_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceTempHumidityTemp(
      element_1, (float)Tuya_read_dp_result.dp_value_signed / 10);
    
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_TDS_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_2, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_PH_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value > 99 ? 
      (float)Tuya_read_dp_result.dp_value /100 : 
      (float)Tuya_read_dp_result.dp_value / 10);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_EC_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_ORP_DP, payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_FREE_CHLORINE_DP, 
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_6, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      (float)Tuya_read_dp_result.dp_value / 10);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_SMART_POOL_SENSOR_SALINITY_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_7, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);
    
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,TUYA_SMART_POOL_SENSOR_BATTERY_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, 
      Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

void processTuyaWaterQualityMonitorDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size, 
  uint8_t *payload, uint32_t model_id) {

  Tuya_read_dp_result_t Tuya_read_dp_result = {};

  Supla::Element* element_1 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_THERMOMETER,
    TUYA_WATER_QUALITY_MONITOR_PROBE_TEMPERATURE_SID);

  Supla::Element* element_2 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR,
    TUYA_WATER_QUALITY_MONITOR_TH_SID);
  
  Supla::Element* element_3 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_QUALITY_MONITOR_TDS_SID);

  Supla::Element* element_4 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_QUALITY_MONITOR_SALINITY_SID);
  
  Supla::Element* element_5 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_QUALITY_MONITOR_EC_SID);

  Supla::Element* element_6 = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00, 
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, 
    TUYA_WATER_QUALITY_MONITOR_SG_SID);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_PROBE_TEMPERATURE_DP,
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceTempHumidityTemp(
      element_1, (float)Tuya_read_dp_result.dp_value_signed / 10);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_TEMPERATURE_DP,
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceTempHumidityTemp(
      element_2, (float)Tuya_read_dp_result.dp_value_signed / 100);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_HUMIDITY_DP,
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceTempHumidityHumi(
      element_2, (float)Tuya_read_dp_result.dp_value / 100);
  
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_TDS_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_3, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_SALINITY_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_4, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      (float)Tuya_read_dp_result.dp_value / 10);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_EC_DP, payload_size,
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_5, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      Tuya_read_dp_result.dp_value);

  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result, TUYA_WATER_QUALITY_MONITOR_SG_DP, payload_size, 
    payload);

  if (Tuya_read_dp_result.is_success) 
    msgZ2SDeviceGeneralPurposeMeasurement(
      element_6, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE, 
      (float)Tuya_read_dp_result.dp_value / 1000);
    
  Z2S_readTuyaDPvalue(
    Tuya_read_dp_result,TUYA_WATER_QUALITY_MONITOR_BATTERY_LEVEL_DP, 
    payload_size, payload);

  if (Tuya_read_dp_result.is_success) 
    updateSuplaBatteryLevel(
      short_addr, ZBD_BATTERY_LEVEL_MSG, Tuya_read_dp_result.dp_value);
}

/*****************************************************************************/

// Heat meter: TEMPERATURE DIFFERENCE and HEAT POWER from the current values
// of the inlet/outlet thermometers and the flow GPM (DPs may come in
// separate reports). Raw device values, no Cloud corrections/scaling.

#define TUYA_HEAT_METER_WATER_HEAT_CAPACITY   1.163 // kWh/(m3*K)

static void updateTuyaHeatMeterDerivedValues(
  uint16_t short_addr, uint8_t endpoint) {

  Supla::Element* inlet_element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
    SUPLA_CHANNELTYPE_THERMOMETER, TUYA_HEAT_METER_INLET_TEMPERATURE_SID);

  Supla::Element* outlet_element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
    SUPLA_CHANNELTYPE_THERMOMETER, TUYA_HEAT_METER_OUTLET_TEMPERATURE_SID);

  if (!inlet_element || !outlet_element)
    return;

  double inlet_temperature = static_cast<
    Supla::Sensor::Z2S_VirtualThermometer *>(inlet_element)->getValue();
  double outlet_temperature = static_cast<
    Supla::Sensor::Z2S_VirtualThermometer *>(outlet_element)->getValue();

  if (isnan(inlet_temperature) || (inlet_temperature <= -273) ||
      isnan(outlet_temperature) || (outlet_temperature <= -273))
    return;

  double delta_t = inlet_temperature - outlet_temperature;

  Supla::Element* delta_t_element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
    TUYA_HEAT_METER_TEMPERATURE_DIFFERENCE_SID);

  if (delta_t_element)
    msgZ2SDeviceGeneralPurposeMeasurement(
      delta_t_element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
      delta_t);

  Supla::Element* flow_element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
    TUYA_HEAT_METER_FLOW_RATE_SID);

  Supla::Element* power_element = Z2S_findZ2SElement(
    short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
    SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT,
    TUYA_HEAT_METER_HEAT_POWER_SID);

  if (!flow_element || !power_element)
    return;

  double flow_rate = static_cast<
    Supla::Sensor::Z2S_GeneralPurposeMeasurement *>(flow_element)->getValue();

  if (isnan(flow_rate))
    return;

  msgZ2SDeviceGeneralPurposeMeasurement(
    power_element, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
    flow_rate * delta_t * TUYA_HEAT_METER_WATER_HEAT_CAPACITY);
}

/*****************************************************************************/

static void logTuyaHeatMeterFaults(uint32_t fault_bitmap) {

  static const char* const fault_names[] = {
    "battery", "magnetism", "cover", "credit", "switch gaps", "meter body",
    "abnormal water", "arrearage", "overflow", "reverse flow",
    "over pressure", "empty pipe", "transducer" };

  if (fault_bitmap == 0) {

    log_i("heat meter fault: OK");
    return;
  }

  for (uint8_t bit = 0; bit < (sizeof(fault_names) / sizeof(fault_names[0]));
       bit++)
    if (fault_bitmap & (1UL << bit))
      log_i("heat meter fault: %s alarm", fault_names[bit]);
}

/*****************************************************************************/

void processTuyaHeatMeterDataReport(
  uint16_t short_addr, uint8_t endpoint, uint16_t payload_size,
  uint8_t *payload, uint32_t model_id) {

  if (!payload || payload_size < 7)
    return;

  auto findGPM = [&](int8_t sub_id) -> Supla::Element* {
    return Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
      SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT, sub_id);
  };

  auto findMeter = [&](int8_t sub_id) -> Supla::Element* {
    return Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
      SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER, sub_id);
  };

  auto findThermometer = [&](int8_t sub_id) -> Supla::Element* {
    return Z2S_findZ2SElement(
      short_addr, endpoint, TUYA_CUSTOM_CLUSTER_EF00,
      SUPLA_CHANNELTYPE_THERMOMETER, sub_id);
  };

  bool derived_dirty = false;

  uint16_t offset = 2;

  while ((offset + 4) <= payload_size) {

    const uint8_t *dp_ptr = payload + offset;
    uint8_t  dp_id   = dp_ptr[0];
    uint8_t  dp_type = dp_ptr[1];
    uint16_t dp_size = ((uint16_t)dp_ptr[2] << 8) | dp_ptr[3];

    if ((offset + 4 + dp_size) > payload_size) {
      log_e("Truncated Tuya DP (id=%u, size=%u, payload_size=%u)",
            dp_id, dp_size, payload_size);
      break;
    }

    const uint8_t *val = dp_ptr + 4;
    offset += 4 + dp_size;

    switch (dp_id) {

      case TUYA_HEAT_METER_CUMULATIVE_HEAT_DP: {

        if (Supla::Element* el = findMeter(TUYA_HEAT_METER_HEAT_SID))
          msgZ2SDeviceGeneralPurposeMeter(
            el, (double)readTuyaBigEndianValue(val, dp_size) / 100);
      } break;


      case TUYA_HEAT_METER_WATER_CONSUMED_DP: {

        if (Supla::Element* el = findMeter(TUYA_HEAT_METER_WATER_SID))
          msgZ2SDeviceGeneralPurposeMeter(
            el, (double)readTuyaBigEndianValue(val, dp_size) / 1000);
      } break;


      case TUYA_HEAT_METER_MONTHLY_WATER_DP:
      case TUYA_HEAT_METER_DAILY_WATER_DP: {

        // RAW: bytes 0..3 not used, bytes 4..7 BE value /1000 m3
        if (dp_size < 8)
          break;

        int8_t sub_id = (dp_id == TUYA_HEAT_METER_DAILY_WATER_DP) ?
          TUYA_HEAT_METER_DAILY_WATER_SID : TUYA_HEAT_METER_MONTHLY_WATER_SID;

        if (Supla::Element* el = findGPM(sub_id))
          msgZ2SDeviceGeneralPurposeMeasurement(
            el, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            (double)readTuyaBigEndianValue(val + 4, 4) / 1000);
      } break;


      case TUYA_HEAT_METER_FLOW_RATE_DP: {

        // RAW: bytes 0..3 BE value /1000 m3/h
        if (dp_size < 4)
          break;

        if (Supla::Element* el = findGPM(TUYA_HEAT_METER_FLOW_RATE_SID))
          msgZ2SDeviceGeneralPurposeMeasurement(
            el, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            (double)readTuyaBigEndianValue(val, 4) / 1000);

        derived_dirty = true;
      } break;


      case TUYA_HEAT_METER_INLET_TEMPERATURE_DP:
      case TUYA_HEAT_METER_OUTLET_TEMPERATURE_DP: {

        int8_t sub_id = (dp_id == TUYA_HEAT_METER_INLET_TEMPERATURE_DP) ?
          TUYA_HEAT_METER_INLET_TEMPERATURE_SID :
          TUYA_HEAT_METER_OUTLET_TEMPERATURE_SID;

        if (Supla::Element* el = findThermometer(sub_id))
          msgZ2SDeviceTempHumidityTemp(
            el, (double)readTuyaBigEndianSignedValue(val, dp_size) / 100);

        derived_dirty = true;
      } break;


      case TUYA_HEAT_METER_FAULT_DP: {

        uint32_t fault_bitmap = readTuyaBigEndianValue(val, dp_size);

        logTuyaHeatMeterFaults(fault_bitmap);

        if (Supla::Element* el = findGPM(TUYA_HEAT_METER_FAULT_SID))
          msgZ2SDeviceGeneralPurposeMeasurement(
            el, ZS2_DEVICE_GENERAL_PURPOSE_MEASUREMENT_FNC_NONE,
            fault_bitmap);
      } break;


      case TUYA_HEAT_METER_VOLTAGE_DP: {

        // raw in 10 mV units, battery message in 100 mV units
        updateSuplaBatteryLevel(
          short_addr, ZBD_BATTERY_VOLTAGE_MSG,
          readTuyaBigEndianValue(val, dp_size) / 10);
      } break;


      case TUYA_HEAT_METER_METER_ID_DP: {

        char meter_id[33] = {};
        uint16_t id_length = (dp_size < 32) ? dp_size : 32;

        if ((dp_type == TUYA_DP_TYPE_STRING) || (dp_type == TUYA_DP_TYPE_RAW)) {

          bool printable = true;
          for (uint16_t i = 0; i < id_length; i++)
            printable &= ((val[i] >= 0x20) && (val[i] < 0x7F));

          if (printable)
            memcpy(meter_id, val, id_length);
          else
            for (uint16_t i = 0; (i < id_length) && (i < 16); i++)
              snprintf(meter_id + (i * 2), 3, "%02X", val[i]);
        }
        log_i("heat meter id: %s", meter_id);
      } break;


      case TUYA_HEAT_METER_REPORT_PERIOD_DP:
      case TUYA_HEAT_METER_METERING_SWITCH_DP:

        log_i("heat meter DP 0x%02X = %lu", dp_id,
              (unsigned long)readTuyaBigEndianValue(val, dp_size));
      break;


      default:

        log_i("heat meter: unhandled DP 0x%02X (type %u, size %u)",
              dp_id, dp_type, dp_size);
      break;
    }
  }

  if (derived_dirty)
    updateTuyaHeatMeterDerivedValues(short_addr, endpoint);
}

/*****************************************************************************/

void processTuyaDataReport(
  uint16_t short_addr, uint16_t endpoint, uint16_t payload_size,
  uint8_t *payload) {

  /*int16_t channel_number_slot = Z2S_findChannelNumberSlot(
    short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, ALL_SUPLA_CHANNEL_TYPES, 
    NO_CUSTOM_CMD_SID); //first find anything to recognize model_id

  if (channel_number_slot < 0) {

    log_i("failed - no Supla channel for that device");
    return;
  }*/

  //first find anything to recognize model_id
  Z2S_Core* z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, ALL_SUPLA_CHANNEL_TYPES, 
    NO_CUSTOM_CMD_SID); 

  if (!z2s_core) {

    log_i("missing Supla channel for 0x%04X(EP#%02u)", short_addr, endpoint);
    return;
  }

  uint32_t model_id = z2s_core->getChannelModelId();

  switch (model_id) {
    

    case Z2S_DEVICE_DESC_TUYA_HVAC_6567C: 
    case Z2S_DEVICE_DESC_TUYA_HVAC_23457:
    case Z2S_DEVICE_DESC_TUYA_HVAC_LEGACY:
    case Z2S_DEVICE_DESC_TS0601_TRV_SASWELL:
    case Z2S_DEVICE_DESC_TS0601_TRV_ME167:
    case Z2S_DEVICE_DESC_TS0601_TRV_ME168:
    case Z2S_DEVICE_DESC_TS0601_TRV_BECA:
    case Z2S_DEVICE_DESC_TS0601_TRV_MOES:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV601:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV603:
    case Z2S_DEVICE_DESC_TS0601_TRV_GTZ10:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z:
    case Z2S_DEVICE_DESC_TS0601_TRV_TV02:
    case Z2S_DEVICE_DESC_TS0601_TRV_SITERWELL:
    case Z2S_DEVICE_DESC_TS0601_TRV_TRV16:
    case Z2S_DEVICE_DESC_TS0601_TRV_GTVZB:
    case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198:
    case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100:
    case Z2S_DEVICE_DESC_TS0601_HY08WE:
    case Z2S_DEVICE_DESC_TS0601_MOES_ZHTSR:
    case Z2S_DEVICE_DESC_TS0601_MOES_BHT002:
    case Z2S_DEVICE_DESC_TS0601_BOTR9V:
    case Z2S_DEVICE_DESC_TS0601_EONE_BATB:
    case Z2S_DEVICE_DESC_TS0601_EONE_BATW:
    case Z2S_DEVICE_DESC_TS0601_EONE_230W:
    case Z2S_DEVICE_DESC_TS0601_EONE_E40:
    case Z2S_DEVICE_DESC_TS0601_XGFENG:

      processTuyaHvacDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_DIMMER_DOUBLE_SWITCH: 

      processTuyaDoubleDimmerSwitchDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR:

      processTuyaSoilTempHumiditySensorReport(
        short_addr, endpoint, payload_size, payload, 10); 
    break;


    case Z2S_DEVICE_DESC_TUYA_SOIL_TEMPHUMIDITY_SENSOR_1:

      processTuyaSoilTempHumiditySensorReport(
        short_addr, endpoint, payload_size, payload, 1); 
    break;


    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_3F_2:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_4F:
    case Z2S_DEVICE_DESC_TUYA_SOIL_SENSOR_5F:

      processTuyaSoilSensor3FReport(
        short_addr, endpoint, payload_size, payload, 10, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_1:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_2:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4:
    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_5:

      processTuyaTempHumiditySensorDataReport(
        short_addr, endpoint, payload_size, payload, 1); 
    break;


    case Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_3:

      processTuyaTempHumiditySensorDataReport(
        short_addr, endpoint, payload_size, payload, 10); 
    break;


    case Z2S_DEVICE_DESC_TUYA_ILLUMINANCE_DP_SENSOR:

      processTuyaIlluminanceSensorDataReport(
        short_addr, endpoint, payload_size, payload); 
    break;


    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR: 
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_1:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_2:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_228WZH:
    case Z2S_DEVICE_DESC_TUYA_SMOKE_DETECTOR_HS2SA1:
    case Z2S_DEVICE_DESC_MOES_SMOKE_DETECTOR_ZSSHMSSD01:

      processTuyaSmokeDetectorReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_CO_DETECTOR:
    case Z2S_DEVICE_DESC_TUYA_GAS_DETECTOR:

      processTuyaCOGasDetectorReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_CO_GAS_DETECTOR:

      processTuyaCOGasDetector2Report(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_CO2_DETECTOR:

      processTuyaCO2DetectorReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_AIR_QUALITY_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_AIR_HOUSEKEEPER:

      processTuyaAirQualitySensorReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR: 
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_5:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_4IN1:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZX:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_RELAY:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO_PS10B2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_NEO:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205Z:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG205ZA:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM100S2:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZYM10024GV3:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZE:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG204ZK:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_ZG104PLV:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_MWPS3Z:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_WZM100:
    case Z2S_DEVICE_DESC_TUYA_PRESENCE_SENSOR_SZLR08T:

      processTuyaPresenceSensorDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_1X3:
    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_2X3:

      processTuyaEF00Switch2x3DataReport(
        short_addr, endpoint, payload_size, payload); 
    break;


    case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR:

      processTuyaRainSensorDataReport(
        short_addr, endpoint, payload_size, payload); 
    break;


    case Z2S_DEVICE_DESC_TUYA_RAIN_SENSOR_2:

      processTuyaRainSensor2DataReport(
        short_addr, endpoint, payload_size, payload); 
    break;


    case Z2S_DEVICE_DESC_TUYA_3PHASES_ELECTRICITY_METER:

      processTuya3PhasesElectricityMeterDataReport(
        short_addr, endpoint, payload_size, payload); 
    break;


    case Z2S_DEVICE_DESC_TUYA_3PHASES_V1_ELECTRICITY_METER:

      processTuya3PhasesV1ElectricityMeterDataReport(
        short_addr, endpoint, payload_size, payload);
    break;


    case Z2S_DEVICE_DESC_TUYA_1PHASE_ELECTRICITY_METER:
    case Z2S_DEVICE_DESC_TUYA_1PHASE_V1_ELECTRICITY_METER:

      processTuya1PhaseElectricityMeterDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;

    
    case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR:
    case Z2S_DEVICE_DESC_MOES_SHADES_DRIVE_MOTOR_L3:
    case Z2S_DEVICE_DESC_ZEMISMART_SHADES_DRIVE_MOTOR:
    case Z2S_DEVICE_DESC_MOES_COVER:
    case Z2S_DEVICE_DESC_CURRYSMARTER_COVER:
    case Z2S_DEVICE_DESC_TUYA_MB60L_SMART_BLINDS_MOTOR:

      processMoesShadesDriveMotorDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_MOES_ALARM:

      processMoesAlarmDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_LCD_3_RELAYS:

      processTuyaRelaysDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;

      
    case Z2S_DEVICE_DESC_TUYA_8_RELAYS_DP_CONTROLLER:

      processTuyaXRelaysDataReport(
        short_addr, endpoint, payload_size, payload, model_id, 8); 
    break;


    case Z2S_DEVICE_DESC_TUYA_6_RELAYS_DP_CONTROLLER:

      processTuyaXRelaysDataReport(
        short_addr, endpoint, payload_size, payload, model_id, 6); 
    break;


    case Z2S_DEVICE_DESC_TUYA_4_RELAYS_DP_CONTROLLER:

      processTuyaXRelaysDataReport(
        short_addr, endpoint, payload_size, payload, model_id, 4); 
    break;


    case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR:

      processTuyaVibrationSensorDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_VIBRATION_SENSOR_2:

      processTuyaVibrationSensor2DataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_PIR_ILLUMINANCE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_TS020C_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_SZLM04U_SENSOR:

      processTuyaPIRIlluminanceSensorDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_ON_OFF_VALVE_BATTERY:

      processTuyaOnOffValveBatteryDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_GIEX_SMART_VALVE:

      processGiexSmartValveDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_DUAL_WATER_VALVE:

      processTuyaDualWaterValveDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_FINGERBOT_PLUS:

      processFingerbotPlusDataReport(
        short_addr, endpoint, payload_size, payload, model_id); 
    break;


    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_TEMP_PROBE:
    case Z2S_DEVICE_DESC_TUYA_TH_SENSOR_NTC_PROBE:

      processTuyaTempHumidityTempProbeSensorDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_IAS_ZONE_SENSOR:
    case Z2S_DEVICE_DESC_TUYA_IAS_ZONE_1_B_SENSOR:

      processTuyaZM35HQBattery(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_RGBWCT_LED_EF00:

      processTuyaRGBWCTLedDataReport(
        short_addr, endpoint, payload_size, payload);
    break;


    case Z2S_DEVICE_DESC_TUYA_DIN_RCBO_EM_TEMP:

      processTuyaDINRCBOEMTemp(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_DP_RELAY:

      processTuyaDPRelayDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_RF_CLONER_8_SLOTS:

      processTuyaRFClonerDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_TS0603_GATE_CONTROLLER:

      processTuyaTS0603GateControllerDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_WATER_LEVEL_SENSOR:

      processTuyaWaterLevelSensorDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_SMART_POOL_SENSOR:

      processTuyaSmartPoolSensorDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_WATER_QUALITY_MONITOR:

      processTuyaWaterQualityMonitorDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    case Z2S_DEVICE_DESC_TUYA_HEAT_METER:

      processTuyaHeatMeterDataReport(
        short_addr, endpoint, payload_size, payload, model_id);
    break;


    default: 
      
      log_i("Unknown device model id 0x%x", model_id); 
    break;
  }
}

/*****************************************************************************/

volatile uint16_t tuya_mcu_version_short_addr = 0xFFFF;
volatile uint8_t  tuya_mcu_version_value      = 0;
volatile uint32_t tuya_mcu_version_ms         = 0;

/*****************************************************************************/

void processTuyaCustomCluster(
  uint8_t tsn, uint16_t short_addr, uint16_t endpoint, uint8_t command_id, 
  uint16_t payload_size, uint8_t *payload) {

  log_i(
    "processing Tuya custom cluster 0xEF00, command id 0x%x", command_id);

  switch (command_id) {
    

    case TUYA_DATA_REPORT_CMD:
    case 0x01:
    case 0x05:
    case 0x06:
      
      processTuyaDataReport(short_addr, endpoint, payload_size, payload); 
    break;


    case TUYA_MCU_SYNC_TIME: {

      uint8_t time_sync[10];
      struct tm *tptr;
      time_t secs, local_secs, gmt_secs;
      
      Z2S_Core* z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, 
        ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

      if (!z2s_core) {

        log_i(
          "TUYA_MCU_SYNC_TIME failed - no Supla channel for 0x%04X(EP#%02u)", 
          short_addr, endpoint);
        return;
      }

      if (payload) {

        z2s_core->setZbDeviceLastSeenMs(millis());

        time_sync[0] = *payload;
        time_sync[1] = *(payload + 1);
      } 
      else {

        time_sync[0] = 0x08;
        time_sync[1] = 0x00;
      }

      // Current time in GMT
      time( &secs);  
      // Remember that localtime/gmtime overwrite same location
      tptr = localtime( &secs);
      local_secs = mktime(tptr);
      tptr = gmtime(&secs);
      if (!tptr) 
        log_e("gmtime not supported\n\r");
      gmt_secs = mktime( tptr );
      long diff_secs = long(local_secs - gmt_secs);
      log_i(
        "local secs: %llu, gmt_secs: %llu, diff: %llu\n\r", local_secs, 
        gmt_secs, diff_secs);

      if (z2s_core->getChannelModelId() == 
          Z2S_DEVICE_DESC_TUYA_TEMPHUMIDITY_EF00_SENSOR_4) {

        gmt_secs -= (8 * 3600);
        local_secs -= (8 * 3600);
      }

      time_sync[2] = uint8_t(gmt_secs>>24); 
      time_sync[3] = uint8_t(gmt_secs>>16); 
      time_sync[4] = uint8_t(gmt_secs>>8);
      time_sync[5] = uint8_t(gmt_secs);
      
      time_sync[6] = uint8_t(local_secs>>24); 
      time_sync[7] = uint8_t(local_secs>>16); 
      time_sync[8] = uint8_t(local_secs>>8);
      time_sync[9] = uint8_t(local_secs);

      log_i(
        "TUYA_MCU_SYNC_TIME response payload: %X%X:%X%X%X%X:%X%X%X%X",
        time_sync[0], time_sync[1], time_sync[2],time_sync[3], time_sync[4], 
        time_sync[5], time_sync[6], time_sync[7], time_sync[8], time_sync[9]);

      zbGateway.sendAPSDEDataRequestCmd(
        short_addr, tsn, endpoint, TUYA_PRIVATE_CLUSTER_EF00, 
        TUYA_MCU_SYNC_TIME, 10, time_sync, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1,
        0, 0);
    } break;


    case TUYA_MCU_VERSION_RESPONSE: {

      // payload: seq (uint16, BE), version (uint8)
      if (payload && (payload_size >= 3)) {

        uint8_t v = payload[2];
        log_i("Tuya MCU version 0x%04X(EP#%02u): %u.%u.%u (0x%02X)",
              short_addr, endpoint, (v >> 6) & 0x03, (v >> 4) & 0x03,
              v & 0x0F, v);
        tuya_mcu_version_short_addr = short_addr;
        tuya_mcu_version_value      = v;
        tuya_mcu_version_ms         = millis(); // written last - GUI waits for it
      }

      // sent by the MCU on its own after a power-up (no Device Announce from
      // e.g. GL-SPI-206P) - a Tuya LED controller comes back with its own
      // state (often off), so ask for it; its answer updates Supla
      {
        Z2S_Core* z2s_core = Z2S_findZ2SCore(
          short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00,
          ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

        if (z2s_core && (z2s_core->getZ2SLocalChannelType() == 0) &&
            (z2s_core->getChannelModelId() ==
             Z2S_DEVICE_DESC_TUYA_RGBWCT_LED_EF00)) {

          log_i("Tuya LED controller 0x%04X: MCU power-up, status query in 2 s",
                short_addr);
          // a moment for the MCU to finish starting
          static_cast<Supla::Control::Z2S_RGBCCTInterface*>(
            z2s_core->getZ2SElementPtr())->scheduleTuyaStatusQuery(2000);
        }
      }

      return;

      uint8_t seq[2];
    
      Z2S_Device *z2s_device = Z2S_Device::getZ2SDeviceByShortAddress(
        short_addr);

      if (z2s_device->checkDeviceUserDataFlags(
        ZBD_USER_DATA_FLAG_TUYA_MCU_VERSION_REQUEST)) {
        
        log_i(
          "Ignoring TUYA_MCU_VERSION_RESPONSE message for 0x%04X(EP#%02u)",
          short_addr, endpoint);
        return;
      }

      Z2S_Core* z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, 
        ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

      if (!z2s_core) {

        log_i(
          "TUYA_MCU_VERSION_RESPONSE failed - no Supla channel for "
          "0x%04X(EP#%02u)", short_addr, endpoint);
        return;
      }

      z2s_core->setZbDeviceLastSeenMs(millis());

      seq[0] = 00;
      seq[1] = 02;

      log_i("Sending TUYA_MCU_VERSION_REQUEST");
      
      zbGateway.sendCustomClusterCmd(
        short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, 
        TUYA_MCU_VERSION_REQUEST, ESP_ZB_ZCL_ATTR_TYPE_SET, 2, seq, false);
    } break;
    

    case TUYA_MCU_GATEWAY_CONNECTION_STATUS_REQUEST: {
      
      uint8_t connection_status[3];
    
      Z2S_Core* z2s_core = Z2S_findZ2SCore(
        short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, 
        ALL_SUPLA_CHANNEL_TYPES, NO_CUSTOM_CMD_SID);

      if (!z2s_core) {

        log_i(
          "TUYA_MCU_GATEWAY_CONNECTION_STATUS_REQUEST failed - no Supla "
          "channel for 0x%04X(EP#%02u)", short_addr, endpoint);
        return;
      }

      z2s_core->setZbDeviceLastSeenMs(millis());

      connection_status[0] = 0x01;
      //UINT16 payload size = 1
      connection_status[1] = 0x00; 
      //1 = connected to internet
      connection_status[2] = 0x01; 
      
      log_i("Sending TUYA_MCU_GATEWAY_CONNECTION_STATUS_REQUEST");
      
      zbGateway.sendAPSDEDataRequestCmd(
        short_addr, tsn, endpoint, TUYA_PRIVATE_CLUSTER_EF00, 
        TUYA_MCU_GATEWAY_CONNECTION_STATUS_REQUEST, 3, connection_status, 
        ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 0, 0);
    } break;
    

    default: 
      
      log_i(
        "Tuya custom cluster 0xEF00 command id 0x%02X wasn't processed", 
        command_id); 
    break;
  }
}

/*****************************************************************************/

void processZosungCustomCluster(
  uint8_t tsn, uint16_t short_addr, uint16_t endpoint, uint8_t command_id, 
  uint16_t payload_size, uint8_t *payload) {
  
  log_i(
    "processing Zosung custom cluster 0xED00, command id 0x%x", command_id);
  
  uint8_t ir_code_data_1[17] = {0};
  uint8_t ir_code_data_2[7] = {0};
  uint8_t ir_code_data_4[5] = {0};
  uint8_t ir_code_data_5[4] = {0};

  Z2S_Core* z2s_core = Z2S_findZ2SCore(
    short_addr, endpoint, TUYA_PRIVATE_CLUSTER_EF00, ALL_SUPLA_CHANNEL_TYPES, 
    NO_CUSTOM_CMD_SID);

  if (!z2s_core) {
    log_e("core missing for 0x%04X(EP#%02u)!", short_addr, endpoint);
    return;
  }

  uint16_t cluster_id = ZOSUNG_IR_TRANSMIT_CUSTOM_CLUSTER;
  
  switch (command_id) {


    case 0: 

      if ((!ir_code_learning) && (payload_size == 16)) {
        ir_code_learning = true;
        ir_code_receiving = false;
        
        memset(learned_ir_code, 0, sizeof(learned_ir_code));
        ir_message_position = 0;
        ir_message_last_position = 0;
        ir_message_chunk_last_position = 0xFFFFFFFF;
        ir_message_chunk_last_size = 0xFFFFFFFF;
        
        ir_message_length = *(payload + 2) | (*(payload + 3) << 8) | 
          (*(payload + 4) << 16) | (*(payload + 5) << 24);
        ir_message_seq = *payload | (*(payload + 1) << 8);
        
        log_i("message seq 0x%x, length 0x%x", 
          ir_message_seq, ir_message_length);

        memcpy(ir_code_data_1 + 1, payload, payload_size);
        
        ir_code_data_2[0] = *payload;
        ir_code_data_2[1] = *(payload + 1);
        ir_code_data_2[6] = 0x38;

        esp_zb_lock_acquire(portMAX_DELAY);
        zbGateway.sendAPSDEDataRequestCmd(
          short_addr, tsn, endpoint, cluster_id, 0x01, 17, ir_code_data_1,  
          ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);
        zbGateway.sendAPSDEDataRequestCmd(
          short_addr, tsn, endpoint, cluster_id, 0x02, 7, ir_code_data_2,  
          ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);
        esp_zb_lock_release();
      } 
      break;


    case 1: {
      
      if (!ir_code_learning)
        break;
  
      ir_code_send_position = 0;
      ir_code_send_seq = *(payload + 1) | (*(payload + 2) << 8);
      log_i("IR Remote confirmed IR code receiving start, seq %u", 
        ir_code_send_seq);
      
      snprintf((char*)ir_code_to_send, sizeof(ir_code_to_send), "%s%s%s", 
        IR_JSON_PREAMBLE, learned_ir_code_base64, IR_JSON_POSTAMBLE);
               
      ir_code_send_length = strlen((char*)ir_code_to_send);
    } break;
    

    case 2: {

      if (payload_size < 7)
        break;

      uint16_t cur_seq = *(payload) | (*(payload + 1) << 8);

      // Some remotes (HOBEIAN ZG-IR01) confirm the start with our seq (cmd
      // 0x01) but then ask for the data with seq 0. While the gateway is
      // sending a code, answer the request anyway - the reply below copies
      // the device's own seq, so it gets its numbering back.
      bool send_in_progress = (!ir_code_learning) && (ir_code_send_length > 0);

      if ((ir_code_send_seq != cur_seq) && send_in_progress) {

        static uint16_t ir_seq_mismatch_logged = 0xFFFF;

        if (ir_seq_mismatch_logged != ir_code_send_seq) {
          ir_seq_mismatch_logged = ir_code_send_seq;
          log_i("IR send 0x%04X: device requested seq %u, sent %u - accepted",
                short_addr, cur_seq, ir_code_send_seq);
        }
      }

      if ((ir_code_send_seq == cur_seq) || send_in_progress) {
        ir_code_send_position = *(payload + 2) | (*(payload + 3) << 8) | 
          (*(payload + 4) << 16) | (*(payload + 5) << 24);
        uint32_t crc_sum = 0;
        uint16_t max_length = *(payload + 6);
        uint16_t calc_length = ir_code_send_length - ir_code_send_position;
        
        if (calc_length > max_length) {
          calc_length = max_length;
        }

        //calc_length = min(calc_length, (uint16_t)0x32);

        uint8_t ir_code_send_buffer[128];


        ir_code_send_buffer[0] = 0;
        ir_code_send_buffer[1] = *(payload);
        ir_code_send_buffer[2] = *(payload + 1);
        ir_code_send_buffer[3] = *(payload + 2);
        ir_code_send_buffer[4] = *(payload + 3);
        ir_code_send_buffer[5] = *(payload + 4);
        ir_code_send_buffer[6] = *(payload + 5);
        ir_code_send_buffer[7] = calc_length; 
        
        for (uint16_t i = 0; i < calc_length; i++) {
          crc_sum += ir_code_to_send[ir_code_send_position + i];
          ir_code_send_buffer[8 + i] = 
            ir_code_to_send[ir_code_send_position + i];
        }  
        ir_code_send_buffer[8 + calc_length] = crc_sum % 256;

        zbGateway.sendAPSDEDataRequestCmd(
          short_addr, tsn, endpoint, cluster_id, 0x03, 8 + calc_length + 1, 
          ir_code_send_buffer, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);
      }
    } break;
    

    case 3: {
      ir_code_receiving = true;
      uint32_t crc_sum = 0;
      uint16_t cur_seq = *(payload + 1) | (*(payload + 2) << 8);
      
      ir_message_position = *(payload + 3) | (*(payload + 4) << 8) | 
        (*(payload + 5) << 16) | (*(payload + 6) << 24);
      
      if (ir_message_position != ir_message_chunk_last_position) {
        ir_message_chunk_last_position = ir_message_position;
        ir_message_chunk_last_size = *(payload + 7);
        
        if (ir_message_position + ir_message_chunk_last_size <= 
            sizeof(learned_ir_code)) {
            for (int i = 0; i < ir_message_chunk_last_size; i++) {
              crc_sum += *(payload + 8 + i);
              learned_ir_code[ir_message_position + i] = 
                *(payload + 8 + i);
            }
        } else {
            log_e("IR Code exceeds buffer size!");
            return;
        }

        uint8_t expected_crc = *(payload + 8 + ir_message_chunk_last_size);
        if ((crc_sum % 256) != expected_crc) {
            log_e("CRC mismatch in chunk transfer!");
        }

        if ((ir_message_position + ir_message_chunk_last_size) < 
            ir_message_length) {
          uint32_t next_pos = ir_message_position + 
            ir_message_chunk_last_size;
          
          ir_code_data_2[0] = *(payload + 1);
          ir_code_data_2[1] = *(payload + 2);
          ir_code_data_2[2] = next_pos & 0xFF;
          ir_code_data_2[3] = (next_pos >> 8) & 0xFF;
          ir_code_data_2[4] = (next_pos >> 16) & 0xFF;
          ir_code_data_2[5] = (next_pos >> 24) & 0xFF;
          ir_code_data_2[6] = 0x38;

          zbGateway.sendAPSDEDataRequestCmd(
            short_addr, tsn, endpoint, cluster_id, 0x02, 7, ir_code_data_2, 
            ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);
        } else {
          ir_code_data_4[0] = 0;
          ir_code_data_4[1] = *(payload + 1);
          ir_code_data_4[2] = *(payload + 2);
          ir_code_data_4[3] = 0;
          ir_code_data_4[4] = 0;
          
          zbGateway.sendAPSDEDataRequestCmd(
            short_addr, tsn, endpoint, cluster_id, 0x04, 5, ir_code_data_4, 
            ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1); 
        }
      }
    } break;


    case 4: {
  
      if (!ir_code_learning) {
        log_i(
          "IR code transmission successfully acknowledged and completed by "
          "device 0x%04X", short_addr);

        ir_code_send_seq = 0;
        ir_code_send_position = 0;
        ir_code_send_length = 0;

        ir_message_seq = 0;
        ir_message_length = 0;

        ir_code_learning = false;
        ir_code_receiving = false;
        break;
      }

      ir_code_data_5[0] = *(payload + 1);
      ir_code_data_5[1] = *(payload + 2);
      ir_code_data_5[2] = 0;
      ir_code_data_5[3] = 0;

      zbGateway.sendAPSDEDataRequestCmd(
        short_addr, tsn, endpoint, cluster_id, 0x05, 4, ir_code_data_5,  
        ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1); 
    } break; 
    


    case 5: {
      ir_code_learning = false;
      ir_code_receiving = false;
      
      learned_ir_code_base64_length = 
        base64::encodeLength(ir_message_length);
      base64::encode(
        learned_ir_code, ir_message_length, learned_ir_code_base64); 
      log_i("IR code base64 encoded(size 0x%d) = %s", 
        learned_ir_code_base64_length, learned_ir_code_base64);
      
      const char* stop_payload = "{\"study\":1}";
      zbGateway.sendAPSDEDataRequestCmd(
        short_addr, tsn, endpoint, 0xE004, 0x00, strlen(stop_payload), 
        (uint8_t*)stop_payload, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);

      if (Z2S_isGUIStarted()) {
        
        GUI_onIrCodeLearned();
      }
    } break;
  }
}

/*****************************************************************************/

char *getLearnedIrCodeBase64() {

  return learned_ir_code_base64;
}

/*****************************************************************************/

void startLearnIRCode(uint16_t short_addr, uint8_t endpoint) {
  
  ir_code_learning = false;
  ir_code_receiving = false;
  ir_message_position = 0;

  const char *start_payload = "{\"study\":0}";
  
  esp_zb_lock_acquire(portMAX_DELAY);

  zbGateway.sendAPSDEDataRequestCmd(
    short_addr, 1, endpoint, ZOSUNG_IR_CONTROL_CUSTOM_CLUSTER, 0x00, 
    strlen(start_payload), (uint8_t *)start_payload, 
    ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);

  esp_zb_lock_release();
}

/*****************************************************************************/

void cancelLearnIRCode(uint16_t short_addr, uint8_t endpoint) {
  
  ir_code_learning = false;
  ir_code_receiving = false;
  ir_message_position = 0;
  ir_message_length = 0;

  const char *stop_payload = "{\"study\":1}";
  
  esp_zb_lock_acquire(portMAX_DELAY);

  zbGateway.sendAPSDEDataRequestCmd(
    short_addr, 1, endpoint, ZOSUNG_IR_CONTROL_CUSTOM_CLUSTER, 0x00, 
    strlen(stop_payload), (uint8_t *)stop_payload, 
    ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);

  esp_zb_lock_release();
}

/*****************************************************************************/

void stopLearnIRCode(uint16_t short_addr, uint8_t endpoint) {

  const char* stop_payload = "{\"study\":1}";
  ir_code_learning = false;
  ir_code_receiving = false;

  esp_zb_lock_acquire(portMAX_DELAY);
  zbGateway.sendAPSDEDataRequestCmd(
    short_addr, 1, endpoint, ZOSUNG_IR_CONTROL_CUSTOM_CLUSTER, 0x00, 
    strlen(stop_payload), (uint8_t*)stop_payload, 
    ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);
  esp_zb_lock_release();
}

/*****************************************************************************/

void sendLearnedIRCode(
  uint16_t short_addr, uint8_t endpoint, const char* base64_code) {

    ir_code_send_position = 0;
    ir_code_receiving = false;
    ir_code_learning = false;
    
    uint32_t full_json_length = strlen(IR_JSON_PREAMBLE) + 
      strlen(base64_code) + strlen(IR_JSON_POSTAMBLE);

    strncpy((char*)learned_ir_code_base64, base64_code, 
            sizeof(learned_ir_code_base64) - 1);
    learned_ir_code_base64[sizeof(learned_ir_code_base64) - 1] = '\0'; 

    snprintf((char*)ir_code_to_send, sizeof(ir_code_to_send), "%s%s%s", 
      IR_JSON_PREAMBLE, learned_ir_code_base64, IR_JSON_POSTAMBLE);
             
    ir_code_send_length = strlen((char*)ir_code_to_send);

    uint8_t trigger_payload[16] = {0};
    //static uint16_t tx_seq = 1; 

    ir_code_send_seq++; 
    if (ir_code_send_seq == 0) ir_code_send_seq = 1;

    trigger_payload[0] = ir_code_send_seq & 0xFF;
    trigger_payload[1] = (ir_code_send_seq >> 8) & 0xFF;
    
    //trigger_payload[0] = tx_seq & 0xFF;
    //trigger_payload[1] = (tx_seq >> 8) & 0xFF;
    
    trigger_payload[2] = full_json_length & 0xFF;
    trigger_payload[3] = (full_json_length >> 8) & 0xFF;
    trigger_payload[4] = (full_json_length >> 16) & 0xFF;
    trigger_payload[5] = (full_json_length >> 24) & 0xFF;
    
    trigger_payload[10] = 0x04; 
    trigger_payload[11] = 0xE0; 
    trigger_payload[12] = 0x01; 
    trigger_payload[13] = 0x02; 

    esp_zb_lock_acquire(portMAX_DELAY);
    zbGateway.sendAPSDEDataRequestCmd(
        short_addr, 1, endpoint, ZOSUNG_IR_TRANSMIT_CUSTOM_CLUSTER, 
        0x00, 16, trigger_payload, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);
    esp_zb_lock_release();
}

/*****************************************************************************/