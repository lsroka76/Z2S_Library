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

#include "Z2S_virtual_relay.h"
#include "TuyaDatapoints.h"

#include <supla/log_wrapper.h>
#include <supla/storage/storage.h>
#include <supla/network/network.h>
#include <supla/protocol/protocol_layer.h>

#include <supla/time.h>

#include <Z2S_custom_actions_events.h>
#include <supla/events.h>

/*****************************************************************************/

#define RF_FLAG_LEARNING_MODE   (1 << 0)
// (1 << 1) was RF_FLAG_SAVED - now tuya_rf_cloner_data.slot_saved (flash)
#define RF_FLAG_LEARN_PENDING   (1 << 2)

#define RF_SLOT_BUTTON_DP(start_dp) \
  ((start_dp) - TUYA_RF_CLONER_START_1_DP + TUYA_RF_CLONER_BUTTON_1_DP)

/*****************************************************************************/

Supla::Control::Z2S_VirtualRelay::Z2S_VirtualRelay(uint8_t z2s_function)
  : Relay(-1, true, RELAY_FLAGS ), Z2S_Core(this), 
  _z2s_function(z2s_function) {

}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::setZ2SFunction(uint8_t z2s_function) {

  _z2s_function = z2s_function;
}

/*****************************************************************************/

uint8_t Supla::Control::Z2S_VirtualRelay::getZ2SFunction() {

  return _z2s_function;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::onInit() {
  
  if (getTimeoutMs())
    channel.setStateOffline();
  
  runtimeFlags.initDone = true;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::turnOn(_supla_int_t duration) {
  
  SUPLA_LOG_INFO(
    "Relay[%d] turn ON (duration %d ms)", channel.getChannelNumber(), 
    duration);

  applyDuration(duration, true);

  if (Zigbee.started()) { 
    
    uint8_t _z2s_function_data[MAX_COMMAND_DATA_SIZE];

    switch (_z2s_function) {

      case Z2S_VIRTUAL_RELAY_FNC_NONE: {
        
        state = true;
        zbGateway.sendOnOffCmd(_short_addr, _endpoint, state);
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_LUMI_ATTRIBUTE_U8: {

        state = true;

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,_z2s_function_value_U32,
          ESP_ZB_ZCL_ATTR_TYPE_U8, 1, &_z2s_function_value_U8, false, 1,
          LUMI_MANUFACTURER_CODE);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_LUMI_ATTRIBUTE_BOOL: {

        state = true;
        
        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,_z2s_function_value_U32,
          ESP_ZB_ZCL_ATTR_TYPE_BOOL, 1, &state, false, 1, 
          LUMI_MANUFACTURER_CODE);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_LUMI_BUZZER_1_2: {

        state = true;
        
        _z2s_function_value_U32 = 0x3C01;

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER, 
          LUMI_CUSTOM_CLUSTER_BUZZER_1_ID, ESP_ZB_ZCL_ATTR_TYPE_U32, 4, 
          &_z2s_function_value_U32, false, 1, LUMI_MANUFACTURER_CODE);

        _z2s_function_value_U8 = 0;

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER, 
          LUMI_CUSTOM_CLUSTER_BUZZER_2_ID,ESP_ZB_ZCL_ATTR_TYPE_U8, 4, 
          &_z2s_function_value_U8, false, 1, LUMI_MANUFACTURER_CODE);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_IAS_WD_SILENT_ALARM:
      case Z2S_VIRTUAL_RELAY_FNC_IAS_WD_LOUD_ALARM: {

        state = true;
        
        if (_z2s_function == Z2S_VIRTUAL_RELAY_FNC_IAS_WD_SILENT_ALARM)
          _z2s_function_data[0] = 0x25; // emergency + strobe + no sound
        else
          _z2s_function_data[0] = 0x37; // emergency + strobe + very high level sound
        _z2s_function_data[1] = 0xFF;
        _z2s_function_data[2] = 0xFE; //max duration lenght
        _z2s_function_data[3] = 0x32; //strobe duty cycle 50/50
        _z2s_function_data[4] = 0x01; //strobe level field

        zbGateway.sendCustomClusterCmd(
          _short_addr, _endpoint, 0x0502, 0x00, ESP_ZB_ZCL_ATTR_TYPE_SET, 0x05, 
          _z2s_function_data);
        zbGateway.sendOnOffCmd(_short_addr, _endpoint, state);

        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_SWITCH: {

        state = true;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, MOES_ALARM_SWITCH_DP, state);
      
        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_DURATION: {

        state = false;

        sendTuyaRequestCmdValue32(
          _short_addr, _endpoint, MOES_ALARM_DURATION_DP, Z2S_incValueU32(
            MOES_ALARM_MELODY_MIN_DURATION, MOES_ALARM_MELODY_MAX_DURATION, 
            10));
        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_MELODY: {

        state = false;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, MOES_ALARM_MELODY_DP, Z2S_incValueU8(
            MOES_ALARM_MELODY_FIRST_MELODY, MOES_ALARM_MELODY_LAST_MELODY));

        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_VOLUME: {

        state = false;
        
        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, MOES_ALARM_VOLUME_DP, Z2S_incValueU8(
            MOES_ALARM_VOLUME_LOWEST, MOES_ALARM_VOLUME_HIGHEST));
        
        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_PRESENCE_RELAY_STATE: {

        state = true;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_STATE_DP, 
          state ? 1 : 0);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

case Z2S_VIRTUAL_RELAY_FNC_PRESENCE_RELAY_MODE: {

        state = true;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_MODE_DP, 
          state ? 1 : 0); //automatic = local mode = 1
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

case Z2S_VIRTUAL_RELAY_FNC_PRESENCE_SENSOR_STATE_MODE: {

        state = true;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, TUYA_PRESENCE_SENSOR_RELAY_SENSOR_STATE_DP, 
          state ? 0 : 1); //ON = 0
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_GIEX_VALVE_MANUAL: {

        state = true;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, GIEX_WATER_VALVE_STATE_DP, state);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_TUYA_DP_RELAY: {

        state = true;

        uint8_t realy_dp_id = _z2s_function_value_U8;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, realy_dp_id, state);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_SLOT: {

        if (_rf_flags & RF_FLAG_LEARNING_MODE) {

          // learning mode: ON = learn a new RF code into this slot
          _rf_flags |= RF_FLAG_LEARN_PENDING;
          state = true;

          sendTuyaRequestCmdEnum8(
            _short_addr, _endpoint, RF_SLOT_BUTTON_DP(_z2s_function_value_U8),
            TUYA_RF_CLONER_BUTTON_LEARN);
        } 
        else {

          // normal mode: momentary, send the saved RF code
          state = false;

          sendTuyaRequestCmdEnum8(
            _short_addr, _endpoint, _z2s_function_value_U8, 
            TUYA_RF_CLONER_START_TRANSMIT);
        }
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_LEARNING_MODE: {

        state = true;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, _z2s_function_value_U8, state);
        
        _z2s_function_value_U32 = millis();
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_SONOFF_VALVE_PROGRAM: {

        uint16_t attribute_id;

        switch (_z2s_function_value_S8) {
          
          
          case 1: 
            
            attribute_id = SONOFF_CUSTOM_CLUSTER_TIME_IRRIGATION_CYCLE_ID; 
          break;


          case 2: 
          
            attribute_id = SONOFF_CUSTOM_CLUSTER_VOLUME_IRRIGATION_CYCLE_ID; 
          break;


          default: 
            
            attribute_id = 0xFFFF; 
          break;
        }

        if (attribute_id < 0xFFFF) {

          _z2s_function_data[0] = 0x0A;
          _z2s_function_data[1] = 0x00;
          _z2s_function_data[2] = _z2s_function_value_U8;
          _z2s_function_data[3] = 0x00;
          _z2s_function_data[4] = (_z2s_function_value_S32 & 0xFF0000) >> 16;
          _z2s_function_data[5] = (_z2s_function_value_S32 & 0xFF00) >> 8;
          _z2s_function_data[6] = _z2s_function_value_S32 & 0xFF;
          _z2s_function_data[7] = 0x00;
          _z2s_function_data[8] = (_z2s_function_value_U32 & 0xFF0000) >> 16;
          _z2s_function_data[9] = (_z2s_function_value_U32 & 0xFF00) >> 8;
          _z2s_function_data[10] = _z2s_function_value_U32 & 0xFF;
		
          zbGateway.sendAttributeWrite(
            _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, attribute_id, 
            ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING, 11, _z2s_function_data, true);
        }
        state = false;
        runAction(ON_TURN_ON);
        channel.setNewValue(state);
      } break;


/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_SONOFF_SIREN: {

        state = true;

        _z2s_function_data[0] = SONOFF_CUSTOM_CLUSTER_ALERT_CMD_ON;

        zbGateway.sendCustomClusterCmd(
          _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
          SONOFF_CUSTOM_CLUSTER_ALERT_CMD, ESP_ZB_ZCL_ATTR_TYPE_SET, 1, 
          _z2s_function_data, false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);

        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_SONOFF_DUAL_VALVE_PROGRAM: {

        uint8_t dual_valve_cmd_payload[15] = {};

	      dual_valve_cmd_payload[0] = ESP_ZB_ZCL_ATTR_TYPE_U8;
	      dual_valve_cmd_payload[1] = 0x0C;

	      dual_valve_cmd_payload[3] = getSmartDualValveProgramId();

	      uint16_t value_16 = getSmartDualValveTotalDurationTime();

	      dual_valve_cmd_payload[4] = value_16 >> 8;
	      dual_valve_cmd_payload[5] = value_16;

	      value_16 = getSmartDualValveIrrigationDurationTime();

	      dual_valve_cmd_payload[6] = value_16 >> 8;
	      dual_valve_cmd_payload[7] = value_16;

	      value_16 = getSmartDualValveIrrigationPauseTime();

	      dual_valve_cmd_payload[8] = value_16 >> 8;
	      dual_valve_cmd_payload[9] = value_16;

	      dual_valve_cmd_payload[10] = 0x01; //liters

	      value_16 = getSmartDualValveIrrigationVolume();

	      dual_valve_cmd_payload[11] = value_16 >> 8;
	      dual_valve_cmd_payload[12] = value_16;

	      value_16 = getSmartDualValveFailSafeTime();

	      dual_valve_cmd_payload[13] = value_16 >> 8;
	      dual_valve_cmd_payload[14] = value_16;

	      if (zbGateway.sendAttributeWriteExt(
				      _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
				      SONOFF_CUSTOM_CLUSTER_MANUAL_DEFAULT_SETTINGS_ID, 
				      ESP_ZB_ZCL_ATTR_TYPE_ARRAY, sizeof(dual_valve_cmd_payload), 
				      dual_valve_cmd_payload, true))
          zbGateway.sendOnOffCmd(_short_addr, _endpoint, true);
        
        state = false;
        channel.setNewValue(state);

      } break;
    }  
  }
  // Schedule save in 5 s after state change
  Supla::Storage::ScheduleSave(5000);
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::turnOff(_supla_int_t duration) {
  
  SUPLA_LOG_INFO(
      "Relay[%d] turn OFF (duration %d ms)",
      channel.getChannelNumber(),
      duration);
  
  applyDuration(duration, false);

  if (Zigbee.started()) { 
    
    uint8_t _z2s_function_data[MAX_COMMAND_DATA_SIZE];
    
    switch (_z2s_function) {

      case Z2S_VIRTUAL_RELAY_FNC_NONE: {
        state = false;
        zbGateway.sendOnOffCmd(_short_addr, _endpoint, state);
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_LUMI_ATTRIBUTE_U8: {

        state = false;

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,_z2s_function_value_U32,
          ESP_ZB_ZCL_ATTR_TYPE_U8, 1, &_z2s_function_value_S8, false, 1,
          LUMI_MANUFACTURER_CODE);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_LUMI_ATTRIBUTE_BOOL: {

        state = false;
        
        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,_z2s_function_value_U32,
          ESP_ZB_ZCL_ATTR_TYPE_BOOL, 1, &state, false, 1, 
          LUMI_MANUFACTURER_CODE);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_LUMI_BUZZER_1_2: {

        state = true;
        
        _z2s_function_value_U32 = 0x3C00;

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER, 
          LUMI_CUSTOM_CLUSTER_BUZZER_1_ID, ESP_ZB_ZCL_ATTR_TYPE_U32, 4, 
          &_z2s_function_value_U32, false, 1, LUMI_MANUFACTURER_CODE);

        _z2s_function_value_U8 = 1;

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER, 
          LUMI_CUSTOM_CLUSTER_BUZZER_2_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 4, 
          &_z2s_function_value_U8, false, 1, LUMI_MANUFACTURER_CODE);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_IAS_WD_SILENT_ALARM:
      case Z2S_VIRTUAL_RELAY_FNC_IAS_WD_LOUD_ALARM: {

        state = false;
        
        _z2s_function_data[0] = 0x00; //no warning, no strobe, no siren
        _z2s_function_data[1] = 0x00;
        _z2s_function_data[2] = 0x00; //duration lenght
        _z2s_function_data[3] = 0x00; //strobe duty cycle
        _z2s_function_data[4] = 0x00; //strobe level field

        zbGateway.sendOnOffCmd(_short_addr, _endpoint, state);
        zbGateway.sendCustomClusterCmd(
          _short_addr, _endpoint, 0x0502, 0x00, ESP_ZB_ZCL_ATTR_TYPE_SET, 0x05, 
          _z2s_function_data);
        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_SWITCH: {

        state = false;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, MOES_ALARM_SWITCH_DP, state);

        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_DURATION: {

        state = false;

        sendTuyaRequestCmdValue32(
          _short_addr, _endpoint, MOES_ALARM_DURATION_DP, Z2S_decValueU32(
            MOES_ALARM_MELODY_MIN_DURATION, MOES_ALARM_MELODY_MAX_DURATION, 
            10));

        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_MELODY: {

        state = false;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, MOES_ALARM_MELODY_DP, Z2S_decValueU8(
            MOES_ALARM_MELODY_FIRST_MELODY, MOES_ALARM_MELODY_LAST_MELODY));

        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_VOLUME: {
        
        state = false;
        
        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, MOES_ALARM_VOLUME_DP, Z2S_decValueU8(
            MOES_ALARM_VOLUME_LOWEST, MOES_ALARM_VOLUME_HIGHEST));
        
        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_PRESENCE_RELAY_STATE: {

        state = false;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_STATE_DP, 
          state ? 1 : 0);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_PRESENCE_RELAY_MODE: {

        state = false;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, TUYA_PRESENCE_SENSOR_RELAY_SWITCH_MODE_DP, 
          state ? 1 : 0);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

case Z2S_VIRTUAL_RELAY_FNC_PRESENCE_SENSOR_STATE_MODE: {

        state = false;

        sendTuyaRequestCmdEnum8(
          _short_addr, _endpoint, TUYA_PRESENCE_SENSOR_RELAY_SENSOR_STATE_DP, 
          state ? 0 : 1); //ON = 0
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_GIEX_VALVE_MANUAL: {

        state = false;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, GIEX_WATER_VALVE_STATE_DP, state);
        
        channel.setNewValue(state);

      } break;

/*---------------------------------------------------------------------------*/
      
      case Z2S_VIRTUAL_RELAY_FNC_TUYA_DP_RELAY: {

        state = false;

        uint8_t realy_dp_id = _z2s_function_value_U8;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, realy_dp_id, state);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_SLOT: {

        if (_rf_flags & RF_FLAG_LEARNING_MODE) {

          // learning mode: OFF = delete the RF code of this slot
          _rf_flags &= ~RF_FLAG_LEARN_PENDING;

          sendTuyaRequestCmdEnum8(
            _short_addr, _endpoint, RF_SLOT_BUTTON_DP(_z2s_function_value_U8),
            TUYA_RF_CLONER_BUTTON_DELETE);
        }
        state = false;
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_LEARNING_MODE: {

        state = false;

        sendTuyaRequestCmdBool(
          _short_addr, _endpoint, _z2s_function_value_U8, state);
        
        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_SONOFF_SIREN: {

        state = false;

        _z2s_function_data[0] = SONOFF_CUSTOM_CLUSTER_ALERT_CMD_OFF;

        zbGateway.sendCustomClusterCmd(
          _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
          SONOFF_CUSTOM_CLUSTER_ALERT_CMD, ESP_ZB_ZCL_ATTR_TYPE_SET, 1, 
          _z2s_function_data, false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1);

        channel.setNewValue(state);
      } break;

/*---------------------------------------------------------------------------*/

      case Z2S_VIRTUAL_RELAY_FNC_SONOFF_DUAL_VALVE_PROGRAM: {

        state = false;
        zbGateway.sendOnOffCmd(_short_addr, _endpoint, state);
        channel.setNewValue(state);

      } break;
    }  
  }
  // Schedule save in 5 s after state change
  Supla::Storage::ScheduleSave(5000);
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::ping() {

  if (Zigbee.started()) {

    _fresh_start = false;

	switch (_z2s_function) {


      case Z2S_VIRTUAL_RELAY_FNC_TUYA_DP_RELAY:
      case Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_LEARNING_MODE: {

        uint8_t relay_dp_id = _z2s_function_value_U8;

        //sendTuyaRequestCmdBool(_short_addr, _endpoint, relay_dp_id, state);
        sendTuyaQueryCmd(_short_addr, _endpoint, false);
        
      } break;

      case Z2S_VIRTUAL_RELAY_FNC_IR_REMOTE_CONTROL:
      case Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_SLOT:

      break;


      case Z2S_VIRTUAL_RELAY_FNC_SONOFF_SIREN:

        //alarm status exists from fw 1.1.9; older fw answers "unsupported"
        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
          SONOFF_CUSTOM_CLUSTER_ALARM_STATUS_ID, false, 
          ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, SONOFF_MANUFACTURER_CODE);
      break;


      default:

        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF, 
          ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, false);
      break;
	}
  }
}

/*****************************************************************************/

bool Supla::Control::Z2S_VirtualRelay::iterateConnected() {

  if (_timer_ms > 0) {

    int32_t senderId = 0;

    for (auto proto = Supla::Protocol::ProtocolLayer::first();
         proto != nullptr; proto = proto->next()) {
      proto->sendRemainingTimeValue(
        getChannelNumber(), _timer_ms, state, senderId);
    }
    _timer_ms = 0;
  }

  return Supla::Control::Relay::iterateConnected();
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::iterateAlways() {

  Supla::Control::Relay::iterateAlways();

  if (_z2s_function == Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_LEARNING_MODE) {

    if (!state)
      _z2s_function_value_U32 = UINT32_MAX;
    else
    if (_z2s_function_value_U32 == UINT32_MAX) // turned on by the device
      _z2s_function_value_U32 = millis();
    else
    if ((millis() - _z2s_function_value_U32) > 
          TUYA_RF_CLONER_LEARNING_TIMEOUT_MS) {

      log_i("RF cloner learning mode timeout - turning off");
      _z2s_function_value_U32 = UINT32_MAX;
      turnOff();
    }
  }

  //uint32_t current_millis = millis();

  if (_fresh_start && ((millis() - _last_ping_ms) > 5000))
    ping();

  if (getKeepAliveMs() && ((millis() - _last_ping_ms) > getKeepAliveMs())) {
    if (true) {
      
      
      _last_seen_ms = getZbDeviceLastSeenMs();
    
      if ((millis() - _last_seen_ms) > getKeepAliveMs()) {
      	ping();
        _last_ping_ms = millis();
      } else {
        _last_ping_ms = _last_seen_ms;
        //if (!channel.isStateOnline()) 
	      channel.setStateOnline();
      }
    }
  }
  if (getTimeoutMs() && channel.isStateOnline() && 
      ((millis() - _last_seen_ms) > getTimeoutMs())) {
	  
    log_i("current_millis %u, _last_seen_ms %u", millis(), _last_seen_ms);
    
    
    _last_seen_ms = getZbDeviceLastSeenMs();
    
    log_i("current_millis %u, _last_seen_ms(updated) %u", millis(), 
          _last_seen_ms);
    
    if ((millis() - _last_seen_ms) > getTimeoutMs())
      channel.setStateOffline();
  }

  if (_action >= 0) {
    
    runAction(_action);
    _action = -1;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::handleAction(int event, int action) {

  Supla::Control::Relay::handleAction(event, action);

  switch (action) {


    // Power cycle: OFF now, back ON after 5 s by the Supla relay timer
    // (also when the relay was OFF - same as LocalRelay). Only for plain
    // switches and outlets: for sirens, valves, RF/IR and setting switches
    // "back ON after 5 s" would start an alarm, open a valve or send a code.
    case Z2S_SUPLA_ACTION_TURN_OFF_RELAY_5_SECONDS:

      if ((_z2s_function == Z2S_VIRTUAL_RELAY_FNC_NONE) ||
          (_z2s_function == Z2S_VIRTUAL_RELAY_FNC_TUYA_DP_RELAY))
        turnOff(5000);
      else
        log_w("Relay[%d]: TURN OFF RELAY FOR 5 SECONDS ignored for "
              "function 0x%02X", channel.getChannelNumber(), _z2s_function);
    break;


    case Z2S_SUPLA_ACTION_RESEND_RELAY_STATE:

      if (state) 
        runAction(Supla::ON_TURN_ON);
      else
        runAction(Supla::ON_TURN_OFF);
    break;


    case Z2S_SUPLA_ACTION_COPY_ON_STATE:

      if (state) 
        runAction(Z2S_SUPLA_EVENT_ON_COPY_ON_STATE);
    break;


    case Z2S_SUPLA_ACTION_COPY_OFF_STATE:

      if (!state) 
        runAction(Z2S_SUPLA_EVENT_ON_COPY_OFF_STATE);
    break;
  }

  switch (_z2s_function) {


    case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_MELODY: {

      if ((action >= Z2S_SUPLA_ACTION_PLAY_MELODY_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_PLAY_MELODY_LAST_ACTION)) {

        uint8_t melody_id = action - 
          Z2S_SUPLA_ACTION_PLAY_MELODY_FIRST_ACTION + 1;

        if ((melody_id >= MOES_ALARM_MELODY_FIRST_MELODY) &&
            (melody_id <= MOES_ALARM_MELODY_LAST_MELODY)) {

          //_z2s_function_value_U8 = melody_id;
          sendTuyaRequestCmdEnum8(
            _short_addr, _endpoint, MOES_ALARM_MELODY_DP, melody_id);
        }
      }
    } break;


    case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_VOLUME: {

      if ((action >= Z2S_SUPLA_ACTION_SET_VOLUME_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_SET_VOLUME_LAST_ACTION)) {

        uint8_t volume = action - 
          Z2S_SUPLA_ACTION_SET_VOLUME_FIRST_ACTION;

        if ((volume >= MOES_ALARM_VOLUME_LOWEST) &&
            (volume <= MOES_ALARM_VOLUME_HIGHEST)) {

          //_z2s_function_value_U8 = melody_id;
          sendTuyaRequestCmdEnum8(
            _short_addr, _endpoint, MOES_ALARM_VOLUME_DP, volume);
        }
      }
    } break;


    case Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_DURATION: {

      if ((action >= Z2S_SUPLA_ACTION_SET_DURATION_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_SET_DURATION_LAST_ACTION)) {

        static const uint16_t DURATION_INTERVALS[9] = 
          {1, 2, 3, 5, 10, 30, 60, 180, 300};

        uint32_t duration = action - 
          Z2S_SUPLA_ACTION_SET_DURATION_FIRST_ACTION;

        duration = (duration <= 8) ? DURATION_INTERVALS[duration] : 
          (duration * 30 + 60);

        if ((duration >= MOES_ALARM_MELODY_MIN_DURATION) &&
            (duration <= MOES_ALARM_MELODY_MAX_DURATION)) {

          //_z2s_function_value_U8 = melody_id;
          sendTuyaRequestCmdValue32(
            _short_addr, _endpoint, MOES_ALARM_DURATION_DP, duration);
        }
      }
    } break;


    case Z2S_VIRTUAL_RELAY_FNC_SONOFF_SIREN: {

      //SNZB-09P: settings only, start the siren with TURN ON afterwards
      if ((action >= Z2S_SUPLA_ACTION_PLAY_MELODY_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_PLAY_MELODY_LAST_ACTION)) {

        //subaction = sound type 0x00..0x0E (0x0A..0x0E chimes, fw >= 1.1.9)
        uint8_t sound_type = action - 
          Z2S_SUPLA_ACTION_PLAY_MELODY_FIRST_ACTION;

        if (sound_type <= SONOFF_SIREN_LAST_SOUND_TYPE)
          zbGateway.sendAttributeWrite(
            _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
            SONOFF_CUSTOM_CLUSTER_ALARM_SOUND_TYPE_ID, 
            ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &sound_type);
      } else

      if ((action >= Z2S_SUPLA_ACTION_SET_VOLUME_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_SET_VOLUME_LAST_ACTION)) {

        //0 low, 1 medium, 2 high, 3 max
        uint8_t volume = action - Z2S_SUPLA_ACTION_SET_VOLUME_FIRST_ACTION;

        if (volume <= SONOFF_SIREN_MAX_VOLUME)
          zbGateway.sendAttributeWrite(
            _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
            SONOFF_CUSTOM_CLUSTER_ALARM_VOLUME_LEVEL_ID, 
            ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &volume);
      } else

      if ((action >= Z2S_SUPLA_ACTION_SET_DURATION_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_SET_DURATION_LAST_ACTION)) {

        //same subaction scale as MOES ALARM
        static const uint16_t DURATION_INTERVALS[9] = 
          {1, 2, 3, 5, 10, 30, 60, 180, 300};

        uint32_t duration = action - 
          Z2S_SUPLA_ACTION_SET_DURATION_FIRST_ACTION;

        duration = (duration <= 8) ? DURATION_INTERVALS[duration] : 
          (duration * 30 + 60);

        if ((duration >= SONOFF_SIREN_MIN_DURATION) &&
            (duration <= SONOFF_SIREN_MAX_DURATION)) {

          uint16_t duration_u16 = duration;

          zbGateway.sendAttributeWrite(
            _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
            SONOFF_CUSTOM_CLUSTER_ALARM_DURATION_ID, 
            ESP_ZB_ZCL_ATTR_TYPE_U16, 2, &duration_u16);
        }
      }
    } break;


    case Z2S_VIRTUAL_RELAY_FNC_IR_REMOTE_CONTROL: {

      if (!Zigbee.started()) 
        break;

      if ((action >= Z2S_SUPLA_ACTION_SEND_IR_CODE_FIRST_ACTION) && 
          (action <= Z2S_SUPLA_ACTION_SEND_IR_CODE_LAST_ACTION)) {

        uint8_t ir_code_id = action - 
          Z2S_SUPLA_ACTION_SEND_IR_CODE_FIRST_ACTION;

        z2s_ir_code_t ir_code = {};

        if (irCodesStorage.load(ir_code_id, ir_code)) {
          log_i(
            "Sending IR code #%03u (%s) to 0x%04X", 
            ir_code_id, ir_code.ir_code_name, _short_addr);
          sendLearnedIRCode(_short_addr, _endpoint, ir_code.ir_code_base64);
        } else {
          log_e("IR code #%03u not found in storage!", ir_code_id);
        }
      }
    } break;


  }
}

/*****************************************************************************/

bool Supla::Control::Z2S_VirtualRelay::isOn() {
  
   return state;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::Z2S_setRFLearningMode(
  bool learning_mode) {

  if (learning_mode)
    _rf_flags |= RF_FLAG_LEARNING_MODE;
  else
    _rf_flags &= ~(RF_FLAG_LEARNING_MODE | RF_FLAG_LEARN_PENDING);

  // learning mode: channel shows if the slot holds a code; normal: momentary
  Z2S_setOnOff(learning_mode && getTuyaRFClonerSlotSaved());
}

/*****************************************************************************/

bool Supla::Control::Z2S_VirtualRelay::Z2S_updateRFSlotState(
  uint8_t slot_state) {

  bool learn_done = false;

  // slot state is kept in channel data (tuya_rf_cloner_data), so it survives
  // a gateway restart - the device reports a slot only when it changes
  if (slot_state == TUYA_RF_CLONER_BUTTON_SAVED) {

    if (!getTuyaRFClonerSlotSaved())
      setTuyaRFClonerSlotSaved(true);
    learn_done = _rf_flags & RF_FLAG_LEARN_PENDING;
  } 
  else
  if (slot_state == TUYA_RF_CLONER_BUTTON_DELETE) {

    if (getTuyaRFClonerSlotSaved())
      setTuyaRFClonerSlotSaved(false);
  }

  if (slot_state != TUYA_RF_CLONER_BUTTON_LEARN) // 0 = learning in progress
    _rf_flags &= ~RF_FLAG_LEARN_PENDING;

  if (_rf_flags & RF_FLAG_LEARNING_MODE)
    Z2S_setOnOff(slot_state != TUYA_RF_CLONER_BUTTON_DELETE);
  else
    Z2S_setOnOff(false);

  return learn_done;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::Z2S_setOnOff(bool on_off_state) {
  
  _last_ping_ms = millis();
  _last_seen_ms = _last_ping_ms;
  
  if (!channel.isStateOnline()) 
	  channel.setStateOnline();

  log_i("durationMs = %lu, storedTurnOnDurationMs = %lu, "
        "durationTimestamp = %lu, keepTurnOnDurationMs = %u",
        durationMs, storedTurnOnDurationMs, durationTimestamp, 
        runtimeFlags.keepTurnOnDurationMs);

  if (state != on_off_state) {

    if (on_off_state) {
      
      // Turned ON by the device itself (e.g. its button) while a timer was
      // waiting to turn it back ON (TURN OFF RELAY FOR 5 SECONDS, turnOff
      // with a duration): the timer is done - don't reuse its duration as an
      // ON duration, or the relay would switch OFF again when it runs out.
      if (durationMs && timerTargetOn)
        applyDuration(0, true);
      else
        applyDuration(durationMs, true);
    } 
    else {
      
      applyDuration(0, false);
    }
  }
  
  state = on_off_state;

  channel.setNewValue(state);
  // Schedule save in 5 s after state change
  Supla::Storage::ScheduleSave(5000);
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::Z2S_setFunctionValueS8(
  int32_t z2s_function_value_S8) {

  _z2s_function_value_S8 = z2s_function_value_S8;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::Z2S_setFunctionValueU8(
  int32_t z2s_function_value_U8) {

  _z2s_function_value_U8 = z2s_function_value_U8;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::Z2S_setFunctionValueS32(
  int32_t z2s_function_value_S32) { 

  _z2s_function_value_S32 = z2s_function_value_S32;
}

/*****************************************************************************/

void Supla::Control::Z2S_VirtualRelay::Z2S_setFunctionValueU32(
  int32_t z2s_function_value_U32) {

  _z2s_function_value_U32 = z2s_function_value_U32;
}

/*****************************************************************************/

uint8_t Supla::Control::Z2S_VirtualRelay::Z2S_decValueU8(
  uint8_t lower_limit, uint8_t upper_limit, uint8_t step) {

  if (_z2s_function_value_U8 < UINT8_MAX) {

    _z2s_function_value_U8 = (_z2s_function_value_U8 >= 
      (lower_limit + step)) ? (_z2s_function_value_U8 - step) : upper_limit;
    
    return  _z2s_function_value_U8;
  }
  return lower_limit;
}

/*****************************************************************************/

uint8_t Supla::Control::Z2S_VirtualRelay::Z2S_incValueU8(
  uint8_t lower_limit, uint8_t upper_limit, uint8_t step) {

  if (_z2s_function_value_U8 < UINT8_MAX) {

    _z2s_function_value_U8 = (_z2s_function_value_U8 <= 
      (upper_limit - step)) ? _z2s_function_value_U8 + step : lower_limit;
    
    return _z2s_function_value_U8;
  }
  return lower_limit; 
}

/*****************************************************************************/

uint32_t Supla::Control::Z2S_VirtualRelay::Z2S_decValueU32(
  uint32_t lower_limit, uint32_t upper_limit, uint32_t step) {

  if (_z2s_function_value_U32 < UINT32_MAX) {

    _z2s_function_value_U32 = (_z2s_function_value_U32 >= 
      (lower_limit + step)) ? (_z2s_function_value_U32 - step) : upper_limit;
    
    return  _z2s_function_value_U32;
  }
  return lower_limit;
}

/*****************************************************************************/

uint32_t Supla::Control::Z2S_VirtualRelay::Z2S_incValueU32(
  uint32_t lower_limit, uint32_t upper_limit, uint32_t step) {

  if (_z2s_function_value_U32 < UINT32_MAX) {

    _z2s_function_value_U32 = (_z2s_function_value_U32 <= 
      (upper_limit - step)) ? _z2s_function_value_U32 + step : lower_limit;
    
    return _z2s_function_value_U32;
  }
  return lower_limit; 
}

/*****************************************************************************/
//#endif
