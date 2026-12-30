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

#include <time.h>
#include <supla/clock/clock.h>

#include "Z2S_trv_interface.h"

/*****************************************************************************/

Supla::Control::Z2S_TRVInterface::Z2S_TRVInterface(
  uint8_t trv_commands_set, bool onOffOnly) 
  : RemoteOutputInterface(onOffOnly), Z2S_Core(this),
  _trv_commands_set(trv_commands_set) {


  if ((_trv_commands_set >= saswell_cmd_set) &&
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

    if (ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id == 
        _trv_commands_set) {
        
        _trv_temperature_hysteresis_enabled = 
          (ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_temperature_hysteresis_dp_id > 0);

        _trv_temperature_calibration_trigger /= 
          ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_temperature_calibration_factor;
            
        _init_sequence = TRV_INIT_START; //see runInitSequence()

        _init_temperature_setpoint = 
          ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_target_heatsetpoint_min;

        switch (_trv_commands_set) {


          case zwt198_cmd_set:
          case zwt100_cmd_set:
          case trv602z_cmd_set:

            _schedule_trv_temperature_setpoint_magic_number = 550;
          break;


          case botr9v_cmd_set:
          //case hy_cmd_set:

            //_schedule_trv_temperature_setpoint_magic_number = 550;
            _ready_to_send = false;
            _init_sequence = TRV_INIT_DONE;
#if defined(USE_GEMINI_PROTOCOL_HOST)
            if (_boot_ready_timer_enabled)
              _boot_ready_timer.arm();
#endif
          break;


			case hy_cmd_set:
				
			  _init_sequence = TRV_INIT_DONE;
			break;


          default:

            _schedule_trv_temperature_setpoint_magic_number = 0;
          break;          
        } 
  } else
    log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
          ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
          _trv_commands_set);  
  }

   
      
  switch (_trv_commands_set) {

    case TRVZB_CMD_SET:
    case TP_WGZBA_CMD_SET:
    case BOSCH_CMD_SET:
    case EUROTRONIC_CMD_SET:
    case LUMI_CMD_SET:
    case DANFOSS_CMD_SET:
    case LUMI_W500_CMD_SET:

      _trv_temperature_calibration_trigger = 10;
    break;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::setTRVHvac(
  Supla::Control::HvacBaseEE * trv_hvac) {

  _trv_hvac = trv_hvac;
}

/*****************************************************************************/

Supla::Control::HvacBaseEE *Supla::Control::Z2S_TRVInterface::getTRVHvac(){

  return _trv_hvac;
}

/*****************************************************************************/

bool Supla::Control::Z2S_TRVInterface::inInitSequence(){

  return (_init_sequence > 0);
}

/*****************************************************************************/

bool Supla::Control::Z2S_TRVInterface::inScheduleMode(){

  return (_in_schedule_mode > 0);
}

/*****************************************************************************/

bool Supla::Control::Z2S_TRVInterface::isHvacWindowOpened() {

  return _hvac_window_opened;
}

/*****************************************************************************/

bool Supla::Control::Z2S_TRVInterface::isTuyaCmdSet() const {

  return (_trv_commands_set >= saswell_cmd_set) &&
         (_trv_commands_set < ts0601_cmd_sets_number) &&
         (ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id ==
          _trv_commands_set);
}

/*****************************************************************************/

bool Supla::Control::Z2S_TRVInterface::hasTuyaRunningStateDp() const {

  return isTuyaCmdSet() &&
    (ts0601_command_sets_table[_trv_commands_set].\
      ts0601_cmd_set_running_state_dp_id > 0);
}

/*****************************************************************************/

//Returns the setpoint the TRV will really report after we send
//temperature_setpoint (same integer math as sendTRVTemperatureSetpoint()
//and as the Tuya report decoder). Used for all setpoint comparisons, so
//whole-degree TRVs (factor 1) don't cause endless resending.

int32_t Supla::Control::Z2S_TRVInterface::quantizeSetpoint(
  int32_t temperature_setpoint) const {

  if (isTuyaCmdSet()) {

    int32_t factor = ts0601_command_sets_table[_trv_commands_set].\
      ts0601_cmd_set_target_heatsetpoint_factor;

    if (factor > 0)
      return ((temperature_setpoint * factor) / 100) * 100 / factor;
  }
  return temperature_setpoint;
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::enterInitState(
  uint8_t init_state, uint32_t millis_ms) {

  log_i("TRV init sequence: state %u -> %u", _init_sequence, init_state);

  _init_sequence = init_state;
  _init_ticks = 0;
  _init_setpoint_confirmed = false;
  _init_state_entered_ms = millis_ms;
  _last_refresh_ms = millis_ms - _refresh_ms - 1; //first tick immediately

  if ((init_state == TRV_INIT_QUERY) || (init_state == TRV_INIT_DRIVE_MIN))
    _init_running_state_seen = false;
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::finishInitSequence(const char *reason) {

  log_i("TRV init sequence finished: %s", reason);

  _init_sequence = TRV_INIT_DONE;
  _init_ticks = 0;
}

/*****************************************************************************/

//Returns true while the init sequence must block normal processing.

bool Supla::Control::Z2S_TRVInterface::runInitSequence(uint32_t millis_ms) {

  if (_init_sequence == TRV_INIT_DONE)
    return false;

  if (!_trv_hvac)
    return true;

  //completion checks - every pass, not only on refresh ticks

  if ((_init_sequence == TRV_INIT_RESTORE) && _init_setpoint_confirmed) {

    finishInitSequence("setpoint confirmed");
    return false;
  }

  if ((_init_sequence == TRV_INIT_QUERY) && _init_setpoint_confirmed &&
      (_init_running_state_seen || !hasTuyaRunningStateDp())) {

    finishInitSequence("query answered");
    return false;
  }

  if (_init_sequence == TRV_INIT_START) {

    //HVAC off - nothing to restore yet, let normal processing run
    //(it mirrors OFF to the TRV); the sequence starts when HVAC goes on
    if (_trv_hvac->getMode() == SUPLA_HVAC_MODE_OFF)
      return false;

    _stored_temperature_setpoint = _trv_hvac->getTemperatureSetpointHeat();

    //query first only for TRVs marked as answering Tuya query
    //(per-device "Tuya query after rejoin" flag); others use the
    //proven minimum setpoint detour
    if (_z2s_device && _z2s_device->checkDeviceUserDataFlags(
          ZBD_USER_DATA_FLAG_TUYA_QUERY_AFTER_REJOIN))
      enterInitState(TRV_INIT_QUERY, millis_ms);
    else
      enterInitState(TRV_INIT_DRIVE_MIN, millis_ms);
  }

  //BOTR9V-like TRVs: nothing may be sent yet - don't burn attempts
  if (!_ready_to_send)
    return true;

  switch (_init_sequence) {


    case TRV_INIT_QUERY: {

      if (millis_ms - _last_refresh_ms <= _refresh_ms)
        return true;

      _last_refresh_ms = millis_ms;

      if (_init_ticks >= TRV_INIT_QUERY_MAX_TICKS) {

        log_i("TRV init: no answer to query - using minimum setpoint detour");
        enterInitState(TRV_INIT_DRIVE_MIN, millis_ms);
        return true;
      }

      if (_trv_system_mode == 0)
        sendTRVSystemMode(1);

      if ((_init_ticks == 0) || (_init_ticks == TRV_INIT_QUERY_RESEND_TICKS)) {

        _stored_temperature_setpoint = _trv_hvac->getTemperatureSetpointHeat();

        if (!_init_setpoint_confirmed)
          sendTRVTemperatureSetpoint(_stored_temperature_setpoint);
      }

      if ((_init_ticks == 1) || (_init_ticks == TRV_INIT_QUERY_RESEND_TICKS + 1))
        sendTuyaQueryCmd(_short_addr, _endpoint);

      _init_ticks++;
    } return true;


    case TRV_INIT_DRIVE_MIN: {

      if (millis_ms - _last_refresh_ms <= _refresh_ms)
        return true;

      _last_refresh_ms = millis_ms;

      if (_init_ticks >= TRV_INIT_DRIVE_MIN_MAX_TICKS) {

        log_i("TRV init: minimum setpoint not confirmed - restoring anyway");
        enterInitState(TRV_INIT_RESTORE, millis_ms);
        return true;
      }

      _stored_temperature_setpoint = _trv_hvac->getTemperatureSetpointHeat();

      if (_trv_system_mode == 1)
        sendTRVTemperatureSetpoint(_init_temperature_setpoint);
      else
        sendTRVSystemMode(1);

      _init_ticks++;
    } return true;


    case TRV_INIT_RESTORE: {

      //first send: as soon as the TRV reported its running state after the
      //minimum detour (or 3 x refresh); next sends every 3 x refresh

      bool first_send_due = (_init_ticks == 0) &&
        (_init_running_state_seen || !hasTuyaRunningStateDp());

      if (!first_send_due && (millis_ms - _last_refresh_ms <= 3 * _refresh_ms))
        return true;

      if (_init_ticks >= TRV_INIT_RESTORE_MAX_SENDS) {

        //assume accepted - stops endless resending from normal loop
        _trv_temperature_setpoint =
          quantizeSetpoint(_stored_temperature_setpoint);
        finishInitSequence("setpoint not confirmed - giving up");
        return false;
      }

      _last_refresh_ms = millis_ms;
      _stored_temperature_setpoint = _trv_hvac->getTemperatureSetpointHeat();
      sendTRVTemperatureSetpoint(_stored_temperature_setpoint);
      _init_ticks++;
    } return true;


    default:
      return true;
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::refreshTimeout() {

  _last_seen_ms = millis();
  _last_cmd_sent_ms = 0;
  _last_keep_alive_ms = millis();
  if (_trv_hvac)
    _trv_hvac->getChannel()->setStateOnline();
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::setFixedTemperatureCalibration(
    int32_t trv_fixed_temperature_calibration) {

    if (abs(trv_fixed_temperature_calibration - 
            _trv_temperature_calibration) <= 10) {

      _trv_fixed_temperature_calibration = _trv_temperature_calibration;
      return;
    }
    
    _trv_fixed_temperature_calibration = trv_fixed_temperature_calibration;
    _trv_fixed_temperature_calibration_updated = true;

    log_i(
      "_trv_fixed_temperature_calibration updated to %ld,"
      "_trv_temperature_calibration %ld", _trv_fixed_temperature_calibration,
      _trv_temperature_calibration);
  }

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::setCooperativeChildLock(
  bool cooperative_child_lock) {

    _cooperative_child_lock = cooperative_child_lock;
  }

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::setTRVTemperatureSensorType(
  uint8_t trv_temperature_sensor_type) {

    _trv_temperature_sensor_type = trv_temperature_sensor_type;
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::enableExternalSensorDetection(
    bool enable_external_sensor_detection, 
    uint8_t external_sensor_mode, 
    uint8_t internal_sensor_channel) {
  
  _trv_external_sensor_detection_enabled = enable_external_sensor_detection;
  _trv_internal_sensor_channel = internal_sensor_channel;
  _trv_external_sensor_mode = external_sensor_mode;
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVTemperatureSetpoint(
    int32_t temperature_setpoint) {

  if (Zigbee.started() && _ready_to_send) {

    log_i("Z2S_TRVInterface::sendTRVTemperatureSetpoint = %d", 
          temperature_setpoint);

    if ((_trv_commands_set >= saswell_cmd_set) &&
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      if (ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id == _trv_commands_set) {
        
        if (ts0601_command_sets_table[_trv_commands_set].
              ts0601_cmd_set_target_heatsetpoint_dp_type == TUYA_DP_TYPE_VALUE) {

          temperature_setpoint *= ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_target_heatsetpoint_factor;
          temperature_setpoint /= 100;

          sendTuyaRequestCmdValue32(
            _short_addr, _endpoint, ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_target_heatsetpoint_dp_id, temperature_setpoint);
        }
      } else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set); 
    } else

    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET) ||
        (_trv_commands_set == BOSCH_CMD_SET) ||
        (_trv_commands_set == LUMI_CMD_SET) ||
        (_trv_commands_set == DANFOSS_CMD_SET) ||
        (_trv_commands_set == LUMI_W500_CMD_SET)) {

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_OCCUPIED_HEATING_SETPOINT_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_S16, 2, &temperature_setpoint);

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_OCCUPIED_HEATING_SETPOINT_ID);
    }

    if (_trv_commands_set == EUROTRONIC_CMD_SET) {

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        EUROTRONIC_CURRENT_HEATING_SETPOINT_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_S16, 2, &temperature_setpoint,
        false, 1, EUROTRONIC_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == SALUS_IT600_CMD_SET) {
      sendSalusIt600Setpoint(_short_addr, _endpoint, temperature_setpoint);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::readTRVLocalTemperature(
    int32_t local_temperature) {

  if (Zigbee.started()) {

    //log_i(" = %d", 
     //     local_temperature);

    if ((_trv_commands_set >= saswell_cmd_set) &&
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      //sendTuyaQueryCmd(_short_addr, _endpoint, false);

      /*if (ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id == 
          _trv_commands_set) {
        
        if (ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_local_temperature_dp_type == 
            TUYA_DP_TYPE_VALUE) {

          local_temperature *= ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_local_temperature_factor;
          local_temperature /= 100;

          sendTuyaRequestCmdValue32(
            _short_addr, _endpoint, 
            ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_local_temperature_dp_id,
            local_temperature);
        }
      } else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set); */
    } else

    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET) ||
        (_trv_commands_set == BOSCH_CMD_SET) ||
        (_trv_commands_set == EUROTRONIC_CMD_SET) ||
        (_trv_commands_set == LUMI_CMD_SET) ||
        (_trv_commands_set == DANFOSS_CMD_SET) ||
        (_trv_commands_set == LUMI_W500_CMD_SET)) {

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVTemperatureCalibration(
  int32_t temperature_calibration) {

  if (Zigbee.started() && _ready_to_send) {

    log_i("Z2S_TRVInterface::sendTRVTemperatureCalibration = %d", 
          temperature_calibration);

    if ((_trv_commands_set >= saswell_cmd_set) && 
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      if (ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_id == _trv_commands_set) {
        
        if (ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_temperature_calibration_dp_type == 
            TUYA_DP_TYPE_VALUE) {

          int32_t factor = ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_temperature_calibration_factor;

          int32_t scaled = temperature_calibration * factor;
          int32_t dp_value = (scaled >= 0) ? ((scaled + 50) / 100)
            : ((scaled - 50) / 100);

          int32_t max_dp_abs = 10 * factor; // ±10.0 °C
          dp_value = constrain(dp_value, -max_dp_abs, max_dp_abs);

          sendTuyaRequestCmdValue32(
            _short_addr, _endpoint,
            ts0601_command_sets_table[_trv_commands_set].
              ts0601_cmd_set_temperature_calibration_dp_id, dp_value);
        }
      } 
      else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set);
    } else 

    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET) ||
        (_trv_commands_set == BOSCH_CMD_SET) ||
        (_trv_commands_set == EUROTRONIC_CMD_SET) ||
        (_trv_commands_set == LUMI_CMD_SET) ||
        (_trv_commands_set == DANFOSS_CMD_SET) ||
        (_trv_commands_set == LUMI_W500_CMD_SET)) {

      
      int8_t calibration_s8 = (int8_t)constrain(
        temperature_calibration / 10, -127, 127);

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint,
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_CALIBRATION_ID,
        ESP_ZB_ZCL_ATTR_TYPE_S8, 1, &calibration_s8);

      //read back - the calibration ACK logic waits for both values
      uint16_t attributes[2] = {
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_CALIBRATION_ID,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID };

      zbGateway.sendAttributesRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 2,
        &attributes[0]);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void buildLumiFFF2CmdHeader(uint8_t* fff2_cmd_data_buffer,
                            uint8_t counter,
                            uint8_t action,
                            uint8_t params_size) {

  uint8_t fff2_header_size = sizeof(lumi_fff2_cmd_header_t);

  memset(fff2_cmd_data_buffer, 0, fff2_header_size + params_size);

  memcpy(fff2_cmd_data_buffer,
         &lumi_fff2_cmd_header_template,
         fff2_header_size);

  lumi_fff2_cmd_header_t *lumi_fff2_cmd_header =
    (lumi_fff2_cmd_header_t *)fff2_cmd_data_buffer;

  lumi_fff2_cmd_header->cmd_size = params_size + 3;
  lumi_fff2_cmd_header->counter = counter;
  lumi_fff2_cmd_header->cmd_action = action;
  lumi_fff2_cmd_header->params_size = params_size;

  uint16_t integrity = lumi_fff2_cmd_header->cmd_start +
                       lumi_fff2_cmd_header->cmd_category +
                       lumi_fff2_cmd_header->cmd_size +
                       lumi_fff2_cmd_header->cmd_type +
                       lumi_fff2_cmd_header->counter;
  integrity = 512 - integrity;
  lumi_fff2_cmd_header->integrity = static_cast<uint8_t>(integrity);
}

uint8_t buildLumiFFF2CmdLinkParams1(
  uint8_t* fff2_cmd_data_buffer, uint8_t counter, time_t timestamp,
  esp_zb_ieee_addr_t ieee_addr) {

  uint8_t fff2_header_size = sizeof(lumi_fff2_cmd_header_t);
  uint8_t lumi_sensor_link_params_1_size =
    sizeof(lumi_sensor_link_params_1_t);

  *fff2_cmd_data_buffer = fff2_header_size + lumi_sensor_link_params_1_size;

  buildLumiFFF2CmdHeader(
    fff2_cmd_data_buffer + 1, counter, LUMI_FFF2_CMD_ACTION_LINK_SENSOR,
    lumi_sensor_link_params_1_size);

  memcpy(
    fff2_cmd_data_buffer + fff2_header_size + 1,
    &lumi_sensor_link_params_1_template, lumi_sensor_link_params_1_size);

  lumi_sensor_link_params_1_t *lumi_sensor_link_params_1 =
    (lumi_sensor_link_params_1_t*)(fff2_cmd_data_buffer + fff2_header_size + 1);

  lumi_sensor_link_params_1->timestamp =
    __builtin_bswap32(static_cast<uint32_t>(timestamp));

  for (uint8_t i = 0; i < sizeof(esp_zb_ieee_addr_t); i++)
    lumi_sensor_link_params_1->device_address[i] = ieee_addr[7 - i];

  return fff2_header_size + lumi_sensor_link_params_1_size + 1;
}

uint8_t buildLumiFFF2CmdLinkParams2(
  uint8_t* fff2_cmd_data_buffer, uint8_t counter, time_t timestamp,
  esp_zb_ieee_addr_t ieee_addr) {

  uint8_t fff2_header_size = sizeof(lumi_fff2_cmd_header_t);
  uint8_t lumi_sensor_link_params_2_size =
    sizeof(lumi_sensor_link_params_2_t);

  *fff2_cmd_data_buffer = fff2_header_size + lumi_sensor_link_params_2_size;

  buildLumiFFF2CmdHeader(
    fff2_cmd_data_buffer + 1, counter, LUMI_FFF2_CMD_ACTION_LINK_SENSOR,
    lumi_sensor_link_params_2_size);

  memcpy(
    fff2_cmd_data_buffer + fff2_header_size + 1,
    &lumi_sensor_link_params_2_template, lumi_sensor_link_params_2_size);

  lumi_sensor_link_params_2_t *lumi_sensor_link_params_2 =
    (lumi_sensor_link_params_2_t*)(fff2_cmd_data_buffer + fff2_header_size + 1);

  lumi_sensor_link_params_2->timestamp =
    __builtin_bswap32(static_cast<uint32_t>(timestamp));

  for (uint8_t i = 0; i < sizeof(esp_zb_ieee_addr_t); i++)
    lumi_sensor_link_params_2->device_address[i] = ieee_addr[7 - i];

  return fff2_header_size + lumi_sensor_link_params_2_size + 1;
}

uint8_t buildLumiFFF2CmdUnlinkParams(
  uint8_t* fff2_cmd_data_buffer, uint8_t counter, time_t timestamp,
  uint8_t link_id, esp_zb_ieee_addr_t ieee_addr) {

  uint8_t fff2_header_size = sizeof(lumi_fff2_cmd_header_t);
  uint8_t lumi_sensor_unlink_params_size = sizeof(
    lumi_sensor_unlink_params_t);

  *fff2_cmd_data_buffer = fff2_header_size + lumi_sensor_unlink_params_size;

  buildLumiFFF2CmdHeader(
    fff2_cmd_data_buffer + 1, counter, LUMI_FFF2_CMD_ACTION_UNLINK_SENSOR,
    lumi_sensor_unlink_params_size);

  memcpy(
    fff2_cmd_data_buffer + fff2_header_size + 1,
    &lumi_sensor_unlink_params_template, lumi_sensor_unlink_params_size);

  lumi_sensor_unlink_params_t *lumi_sensor_unlink_params =
    (lumi_sensor_unlink_params_t*)(fff2_cmd_data_buffer +
      fff2_header_size + 1);

  lumi_sensor_unlink_params->timestamp =
    __builtin_bswap32(static_cast<uint32_t>(timestamp));
  lumi_sensor_unlink_params->link_id = link_id;

  for (uint8_t i = 0; i < sizeof(esp_zb_ieee_addr_t); i++)
    lumi_sensor_unlink_params->device_address[i] = ieee_addr[7 - i];

  return fff2_header_size + lumi_sensor_unlink_params_size + 1;
}

float ReverseFloat(const float inFloat) {
  float retVal;
  const char *floatToConvert = (const char *)&inFloat;
  char *returnFloat = (char *)&retVal;

  returnFloat[0] = floatToConvert[3];
  returnFloat[1] = floatToConvert[2];
  returnFloat[2] = floatToConvert[1];
  returnFloat[3] = floatToConvert[0];

  return retVal;
}

uint8_t buildLumiFFF2CmdSendTemperatureParams(
  uint8_t* fff2_cmd_data_buffer, float temperature_100) {

  uint8_t fff2_header_size = sizeof(lumi_fff2_cmd_header_t);
  uint8_t lumi_sensor_send_temperature_params_size = sizeof(
    lumi_sensor_send_temperature_params_t);

  *fff2_cmd_data_buffer = fff2_header_size +
    lumi_sensor_send_temperature_params_size;

  buildLumiFFF2CmdHeader(
    fff2_cmd_data_buffer + 1, 0x12, LUMI_FFF2_CMD_ACTION_SEND_TEMPERATURE,
    lumi_sensor_send_temperature_params_size);

  memcpy(
    fff2_cmd_data_buffer + fff2_header_size + 1,
    &lumi_sensor_send_temperature_params_template,
    lumi_sensor_send_temperature_params_size);

  lumi_sensor_send_temperature_params_t *lumi_sensor_send_temperature_params =
    (lumi_sensor_send_temperature_params_t*)(fff2_cmd_data_buffer +
      fff2_header_size + 1);

  lumi_sensor_send_temperature_params->temperature_100 = ReverseFloat(
    temperature_100);

  return fff2_header_size + lumi_sensor_send_temperature_params_size + 1;
}

/*****************************************************************************/

//TP-WGZBA remote temperature, 0xFC11/0x601E ARRAY of U8 (as z2m
//buildSonoffTpWgzbaRemoteAttributeLinkage, no manufacturer code):
//01 01 00 01 03 <status> <temperature x100 S16 LE>
//status: 0 local sensor, 1 remote sensor

void Supla::Control::Z2S_TRVInterface::sendTPWGZBARemoteTemperature(
  uint8_t sensor_status, int32_t temperature) {

  temperature = constrain(temperature, 0, TP_WGZBA_EXTERNAL_TEMPERATURE_MAX);

  int16_t temperature_s16 = (int16_t)temperature;

  uint8_t array_buffer[11] = {
    (uint8_t)ESP_ZB_ZCL_ATTR_TYPE_U8, //array element type
    0x08, 0x00,                     //elements count (LE)
    0x01, 0x01, 0x00, 0x01, 0x03,
    sensor_status,
    (uint8_t)(temperature_s16 & 0xFF),
    (uint8_t)((temperature_s16 >> 8) & 0xFF) };

  log_i(
    "TP-WGZBA remote temperature: status %u, temperature %d", 
    sensor_status, temperature_s16);

  zbGateway.sendAttributeWriteExt(
    _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
    SONOFF_CUSTOM_CLUSTER_REMOTE_SENSOR_DATA, ESP_ZB_ZCL_ATTR_TYPE_ARRAY,
    sizeof(array_buffer), array_buffer);
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVExternalSensorTemperature(
  int32_t external_sensor_temperature) {

  if (Zigbee.started()) {

    log_i("external_sensor_temperature = %d", 
          external_sensor_temperature);
 
    if (_trv_commands_set == TRVZB_CMD_SET) {
      
      uint8_t temperature_selector = 1;

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
        TRVZB_CMD_SET_TEMPERATURE_SENSOR_SELECT, 
        ESP_ZB_ZCL_ATTR_TYPE_U8, 1, &temperature_selector);

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
        TRVZB_CMD_SET_EXTERNAL_TEMPERATURE_INPUT, 
        ESP_ZB_ZCL_ATTR_TYPE_S16, 2, &external_sensor_temperature);
    }

    if (_trv_commands_set == TP_WGZBA_CMD_SET) 
      sendTPWGZBARemoteTemperature(
        TP_WGZBA_REMOTE_SENSOR_REMOTE, external_sensor_temperature);

    if (_trv_commands_set == BOSCH_CMD_SET) {
      
    
      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        BOSCH_TRV_EXTERNAL_TEMPERATURE_INPUT_ID, ESP_ZB_ZCL_ATTR_TYPE_S16, 
        2, &external_sensor_temperature, true, 1, BOSCH_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == DANFOSS_CMD_SET) {
      
    
      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        DANFOSS_EXTERNAL_TEMPERATURE_INPUT_ID, ESP_ZB_ZCL_ATTR_TYPE_S16, 
        2, &external_sensor_temperature, true, 1, DANFOSS_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == LUMI_CMD_SET) {

      uint8_t fff2_cmd_data_buffer[0xAA];

      if ((_trv_temperature_sensor_type == 0) ||
          (_trv_temperature_sensor_type == 0xFF))
        sendTRVExternalSensorInput(true);

      uint8_t buffer_size = buildLumiFFF2CmdSendTemperatureParams(
          fff2_cmd_data_buffer, external_sensor_temperature);

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
        LUMI_CUSTOM_CLUSTER_FFF2_CMD_ID, ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING,
        buffer_size, fff2_cmd_data_buffer, true, 1, LUMI_MANUFACTURER_CODE);

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID, false);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVExternalSensorInput(
  bool trv_external_sensor_present) {

  if (Zigbee.started()) {

    log_i("trv_external_sensor_present = %d", 
          trv_external_sensor_present);
 
    if (_trv_commands_set == TRVZB_CMD_SET) {

      uint8_t temperature_selector = trv_external_sensor_present ? 1 : 0;

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, 
        TRVZB_CMD_SET_TEMPERATURE_SENSOR_SELECT, ESP_ZB_ZCL_ATTR_TYPE_U8, 1, 
        &temperature_selector);
    }

    //z2m: switching to local sends status 0 with temperature 0
    if ((_trv_commands_set == TP_WGZBA_CMD_SET) && 
        (!trv_external_sensor_present))
      sendTPWGZBARemoteTemperature(TP_WGZBA_REMOTE_SENSOR_LOCAL, 0);

    if (_trv_commands_set == LUMI_CMD_SET) {

      uint8_t fff2_cmd_data_buffer[0xAA];

      time_t timestamp = time(nullptr);

      if (trv_external_sensor_present) {

        uint8_t buffer_size = buildLumiFFF2CmdLinkParams1(
          fff2_cmd_data_buffer, 0x12, timestamp, getChannelIeeeAddress());

        bool ok1 = zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
          LUMI_CUSTOM_CLUSTER_FFF2_CMD_ID, ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING,
          buffer_size, fff2_cmd_data_buffer, true, 1, LUMI_MANUFACTURER_CODE);

        buffer_size = buildLumiFFF2CmdLinkParams2(
          fff2_cmd_data_buffer, 0x13, timestamp, getChannelIeeeAddress());

        bool ok2 = zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
          LUMI_CUSTOM_CLUSTER_FFF2_CMD_ID, ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING,
          buffer_size, fff2_cmd_data_buffer, true, 1, LUMI_MANUFACTURER_CODE);

        if (ok1 && ok2) {
          _trv_temperature_sensor_type = 1;
        }

        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
          LUMI_CUSTOM_CLUSTER_TRV_SENSOR_TYPE_ID, false,
          ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);

        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
          ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID, false);

      } else {

        uint8_t buffer_size = buildLumiFFF2CmdUnlinkParams(
          fff2_cmd_data_buffer, 0x12, timestamp, 0x05, getChannelIeeeAddress());

        bool ok1 = zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
          LUMI_CUSTOM_CLUSTER_FFF2_CMD_ID, ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING,
          buffer_size, fff2_cmd_data_buffer, true, 1, LUMI_MANUFACTURER_CODE);

        buffer_size = buildLumiFFF2CmdUnlinkParams(
          fff2_cmd_data_buffer, 0x13, timestamp, 0x04, getChannelIeeeAddress());

        bool ok2 = zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
          LUMI_CUSTOM_CLUSTER_FFF2_CMD_ID, ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING,
          buffer_size, fff2_cmd_data_buffer, true, 1, LUMI_MANUFACTURER_CODE);

        if (ok1 && ok2) {
          _trv_temperature_sensor_type = 0;
        }

        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
          ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID, false);
      }
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

//EUROTRONIC SPZB0001: mode and child lock live in manufacturer specific
//host flags attribute 0x4008 (U24). Bits as in Z2M: 0x01 always set,
//0x04 heat (manual), 0x10 auto (schedule), 0x20 off, 0x80 child lock.
//Like Z2M the whole value is rebuilt (mirror display bit is not kept).

void Supla::Control::Z2S_TRVInterface::sendEurotronicHostFlags(
  uint8_t mode_flag, uint8_t child_lock) {

  esp_zb_uint24_t eurotronic_host_flags = {};

  eurotronic_host_flags.low = EUROTRONIC_HOST_FLAG_ALWAYS_1 | mode_flag |
    (child_lock ? EUROTRONIC_HOST_FLAG_CHILD_LOCK : 0);
  eurotronic_host_flags.high = 0;

  log_i("EUROTRONIC host flags = 0x%06X", eurotronic_host_flags.low);

  zbGateway.sendAttributeWrite(
    _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
    EUROTRONIC_HOST_FLAGS_ID, ESP_ZB_ZCL_ATTR_TYPE_U24, 3, 
    &eurotronic_host_flags, false, 1, EUROTRONIC_MANUFACTURER_CODE);

  zbGateway.sendAttributeRead(
    _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
    EUROTRONIC_HOST_FLAGS_ID, false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 
    1, 1, EUROTRONIC_MANUFACTURER_CODE);
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVSystemMode(
  uint8_t trv_system_mode) {

  if (Zigbee.started() && _ready_to_send) {

    log_i("Z2S_TRVInterface::sendTRVMode = %d", 
          trv_system_mode);

    if ((_trv_commands_set >= saswell_cmd_set) && 
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      if (ts0601_command_sets_table[_trv_commands_set].
        ts0601_cmd_set_id == _trv_commands_set) {

        uint8_t system_mode_dp_id;
        uint8_t system_mode_dp_type;
        uint8_t system_mode_value;

        if (trv_system_mode > 1) {

          log_e("invalid TRV system mode %u", trv_system_mode);
          return;
        }

        switch (trv_system_mode) {

          case 1: {

            system_mode_dp_id = 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_on_dp_id;

            system_mode_dp_type = 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_on_dp_type;

            system_mode_value = 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_on_dp_value_on;
          } break;

          case 0: {

            system_mode_dp_id = 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_off_dp_id;
              
            system_mode_dp_type = 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_off_dp_type;

            system_mode_value = 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_off_dp_value_off;
          } break;
        }
        
        if (_trv_commands_set == trv602z_cmd_set) {

          if ((_trv_system_mode == 0) && (trv_system_mode == 1))
            system_mode_value = 0x05;
        }

        sendTuyaRequestCmdData(
          _short_addr, _endpoint, system_mode_dp_id, system_mode_dp_type, 
          system_mode_value, false, TUYA_REQUEST_CMD); 

        //if (_trv_commands_set == botr9v_cmd_set)
        //  setTRVSystemMode(1);

      } else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set);
    } else 
    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET) ||
        (_trv_commands_set == LUMI_W500_CMD_SET)) {
      
      trv_system_mode = (trv_system_mode == 0) ? 0 : 4; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &trv_system_mode);

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID);
    }

    if (_trv_commands_set == DANFOSS_CMD_SET) {
      
      trv_system_mode = (trv_system_mode == 0) ? 0 : 4; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &trv_system_mode);
    }

    if (_trv_commands_set == BOSCH_CMD_SET) {
      
      trv_system_mode = (trv_system_mode == 0) ? 5 : 1; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, 
        ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        BOSCH_TRV_OPERATING_MODE_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &trv_system_mode,
        false, 1, BOSCH_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == EUROTRONIC_CMD_SET) {

      sendEurotronicHostFlags(
        (trv_system_mode == 0) ? EUROTRONIC_HOST_FLAG_OFF : 
          EUROTRONIC_HOST_FLAG_HEAT, (_trv_child_lock == 1) ? 1 : 0);
    }

    if (_trv_commands_set == LUMI_CMD_SET) {
      
      trv_system_mode = (trv_system_mode == 0) ? 0 : 1; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, 
        LUMI_CUSTOM_CLUSTER, 
        LUMI_CUSTOM_CLUSTER_TRV_SYSTEM_MODE_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_U8, 1, &trv_system_mode,
        false, 1, LUMI_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == SALUS_IT600_CMD_SET) {
      sendSalusIt600SystemMode(_short_addr, _endpoint, trv_system_mode);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVScheduleMode(
  uint8_t trv_schedule_mode) {

  if (Zigbee.started() && _ready_to_send) {

    log_i("Z2S_TRVInterface::sendTRVScheduleMode = %d", 
          trv_schedule_mode);

    if ((_trv_commands_set >= saswell_cmd_set) && 
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      if (ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_id == _trv_commands_set) {

        uint8_t schedule_mode_dp_id = 
          ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_schedule_mode_dp_id;

        uint8_t schedule_mode_dp_type = 
          ts0601_command_sets_table[_trv_commands_set].\
            ts0601_cmd_set_schedule_mode_dp_type;

        uint8_t schedule_mode_value;

        if (trv_schedule_mode > 1) {

          log_e("invalid TRV schedule mode %u", trv_schedule_mode);
          return;
        }

        switch (trv_schedule_mode) {

          case 1: {

            schedule_mode_value = ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_schedule_mode_dp_value_on;
          } break;

          case 0: {

            schedule_mode_value = ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_schedule_mode_dp_value_off;

            if (schedule_mode_value == 0xFF) {

              schedule_mode_dp_id = 
                ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_on_dp_id;  //when on_off_dp == schedule_dp

              schedule_mode_dp_type = 
                ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_on_dp_type;


              schedule_mode_value = ts0601_command_sets_table[_trv_commands_set].
                ts0601_cmd_on_dp_value_on;              
            }
          } break;
        }
        
        sendTuyaRequestCmdData(
          _short_addr, _endpoint, schedule_mode_dp_id, schedule_mode_dp_type, 
          schedule_mode_value);

            
      } else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set);
    } else 
    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET) ||
        (_trv_commands_set == DANFOSS_CMD_SET)) {

      trv_schedule_mode = (trv_schedule_mode == 0) ? 4 : 1; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID, 
        ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &trv_schedule_mode);
    }

    if (_trv_commands_set == BOSCH_CMD_SET) {
      
      trv_schedule_mode = (trv_schedule_mode == 0) ? 1 : 0; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 
        BOSCH_TRV_OPERATING_MODE_ID, ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, 
        &trv_schedule_mode, false, 1, BOSCH_MANUFACTURER_CODE);
    }


    if (_trv_commands_set == EUROTRONIC_CMD_SET) {

      sendEurotronicHostFlags(
        (trv_schedule_mode == 0) ? EUROTRONIC_HOST_FLAG_HEAT : 
          EUROTRONIC_HOST_FLAG_AUTO, (_trv_child_lock == 1) ? 1 : 0);
    }

    if (_trv_commands_set == LUMI_CMD_SET) {

      uint8_t lumi_mode = (trv_schedule_mode == 0) ? 0 : 1;

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
        LUMI_CUSTOM_CLUSTER_TRV_PRESET_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 1,
        &lumi_mode, false, 1, LUMI_MANUFACTURER_CODE);

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
        LUMI_CUSTOM_CLUSTER_TRV_SCHEDULE_MODE_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 1,
        &lumi_mode, false, 1, LUMI_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == LUMI_W500_CMD_SET) {
      
      trv_schedule_mode = (trv_schedule_mode == 0) ? 8 : 1; //

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER, 
        LUMI_CUSTOM_CLUSTER_W500_PRESET_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 1, 
        &trv_schedule_mode,false, 1, LUMI_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == SALUS_IT600_CMD_SET) {
      sendSalusIt600ScheduleMode(_short_addr, _endpoint, trv_schedule_mode);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVChildLock(
  uint8_t trv_child_lock, bool send_value) {

  if (Zigbee.started() && _ready_to_send) {

    log_i("Z2S_TRVInterface::sendTRVChildLock = %d", 
          trv_child_lock);

    if ((_trv_commands_set >= saswell_cmd_set) && 
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      if (ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_id == _trv_commands_set) {

        if (!send_value) {

          //keep-alive: plain ZCL Basic read is answered by the Zigbee
          //module itself - no Tuya MCU write, no beep, no display wake-up
          zbGateway.sendAttributeRead(
            _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_BASIC,
            ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID);
        } else
        if ((trv_child_lock == 0) || (trv_child_lock == 1)) {

          uint8_t child_lock_dp_id = 
            ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_child_lock_dp_id;

          uint8_t child_lock_dp_type = 
            ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_child_lock_dp_type;

          uint8_t child_lock_value = (trv_child_lock == 1) ?
            ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_child_lock_dp_value_on :
            ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_child_lock_dp_value_off;

          sendTuyaRequestCmdData(
            _short_addr, _endpoint, child_lock_dp_id, child_lock_dp_type, 
            child_lock_value);
        }
   
      } else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set);
    } else 

    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET)) {

      if (send_value) {

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID, 
          ESP_ZB_ZCL_ATTR_TYPE_BOOL, 1, &trv_child_lock);
        delay(200);
      }

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER, SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID, 
        false);
    }

    if ((_trv_commands_set == BOSCH_CMD_SET) ||
        (_trv_commands_set == DANFOSS_CMD_SET)) {

      if (send_value) {

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT_UI_CONFIG, 
          ESP_ZB_ZCL_ATTR_THERMOSTAT_UI_CONFIG_KEYPAD_LOCKOUT_ID, 
          ESP_ZB_ZCL_ATTR_TYPE_8BIT_ENUM, 1, &trv_child_lock);
        delay(200);
      }

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT_UI_CONFIG, 
        ESP_ZB_ZCL_ATTR_THERMOSTAT_UI_CONFIG_KEYPAD_LOCKOUT_ID, 
        false);
    }

    if (_trv_commands_set == EUROTRONIC_CMD_SET) {

      if (send_value)
        sendEurotronicHostFlags(
          (_trv_system_mode == 0) ? EUROTRONIC_HOST_FLAG_OFF : 
            EUROTRONIC_HOST_FLAG_HEAT, (trv_child_lock == 1) ? 1 : 0);
      else
        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
          EUROTRONIC_HOST_FLAGS_ID, false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 
          1, 1, EUROTRONIC_MANUFACTURER_CODE);
    }

    if ((_trv_commands_set == LUMI_CMD_SET) ||
        (_trv_commands_set == LUMI_W500_CMD_SET)) {

      if (send_value) {

        zbGateway.sendAttributeWrite(
          _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
          LUMI_CUSTOM_CLUSTER_TRV_CHILD_LOCK_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 1,
          &trv_child_lock, false, 1, LUMI_MANUFACTURER_CODE);
        delay(200);
      }

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
        LUMI_CUSTOM_CLUSTER_TRV_CHILD_LOCK_ID, false,
        ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == SALUS_IT600_CMD_SET) {
      if (send_value) {
        sendSalusIt600ChildLock(_short_addr, _endpoint, trv_child_lock);
      } 
      else {
        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_BASIC,
          ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID);
      }
    }
    
    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVTemperatureHysteresis(
  int32_t temperature_hysteresis) {

  if (Zigbee.started() && _ready_to_send) {

    log_i("temperature hysteresis = %d", 
          temperature_hysteresis);

    if ((_trv_commands_set >= saswell_cmd_set) &&
        (_trv_commands_set < ts0601_cmd_sets_number)) { 

      if (ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_id == _trv_commands_set) {

        if ((ts0601_command_sets_table[_trv_commands_set].
               ts0601_cmd_set_temperature_hysteresis_dp_id > 0) &&
            (ts0601_command_sets_table[_trv_commands_set].
               ts0601_cmd_set_temperature_hysteresis_dp_type == TUYA_DP_TYPE_VALUE)) {

          temperature_hysteresis *= ts0601_command_sets_table[_trv_commands_set].
            ts0601_cmd_set_temperature_hysteresis_factor;

          temperature_hysteresis /= 100;
          
          sendTuyaRequestCmdValue32(
            _short_addr, _endpoint, 
            ts0601_command_sets_table[_trv_commands_set].\
              ts0601_cmd_set_temperature_hysteresis_dp_id,
            temperature_hysteresis);
        }
      } else
        log_e("ts0601_command_sets_table internal mismatch! %02x <> %02x", 
              ts0601_command_sets_table[_trv_commands_set].ts0601_cmd_set_id,
              _trv_commands_set);
    } else 

    if (_trv_commands_set == TRVZB_CMD_SET) {

      /*zbGateway.sendAttributeWrite(_short_addr, _endpoint, 
                                   SONOFF_CUSTOM_CLUSTER, 
                                   SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID, 
                                   ESP_ZB_ZCL_ATTR_TYPE_BOOL, 
                                   1, 
                                   &trv_child_lock);
      delay(200);
      zbGateway.sendAttributeRead(_short_addr, _endpoint, 
                                  SONOFF_CUSTOM_CLUSTER, 
                                  SONOFF_CUSTOM_CLUSTER_CHILD_LOCK_ID, 
                                  false);*/
    }

    if (_trv_commands_set == LUMI_W500_CMD_SET) {
      
      temperature_hysteresis /= 10;

      zbGateway.sendAttributeWrite(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER, 
        LUMI_CUSTOM_CLUSTER_W500_HYSTERESIS_ID, ESP_ZB_ZCL_ATTR_TYPE_U8, 1, 
        &temperature_hysteresis, false, 1, LUMI_MANUFACTURER_CODE);
    }

    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}


/*****************************************************************************/

//Reads the attribute that tells whether the TRV is heating - the same one
//its reports use. Returns false for TRVs without such a read (Tuya, Salus,
//Lumi E1).

bool Supla::Control::Z2S_TRVInterface::readTRVRunningState() {

  switch (_trv_commands_set) {


    case TRVZB_CMD_SET:
    case TP_WGZBA_CMD_SET:
    case LUMI_W500_CMD_SET:

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_THERMOSTAT_RUNNING_STATE_ID);

      //older firmware answers "unsupported attribute", which is dropped
      if (isSonoffTRVZBT()) {

        log_i("TRV 0x%04X: valve opening requested", _short_addr);
        zbGateway.sendAttributeRead(
          _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER,
          SONOFF_CUSTOM_CLUSTER_VALVE_OPENING_RATIO_ID);
      }
    return true;


    case EUROTRONIC_CMD_SET:
    case DANFOSS_CMD_SET:

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_PI_HEATING_DEMAND_ID);
    return true;


    case BOSCH_CMD_SET:

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT,
        BOSCH_HEATING_DEMAND_ID, false, ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV,
        1, 1, BOSCH_MANUFACTURER_CODE);
    return true;


    default:
    return false;
  }
}

/*****************************************************************************/

//The same command set as TRVZB, which has no valve opening attribute

bool Supla::Control::Z2S_TRVInterface::isSonoffTRVZBT() {

  if (_trv_commands_set != TRVZB_CMD_SET)
    return false;

  const char *model_name = getZbDeviceModelName();
  return model_name && (strcmp(model_name, "TRV-ZBT") == 0);
}

/*****************************************************************************/

//After a restart the heating state is unknown until the TRV reports it.
//Ask once, as soon as the TRV has been heard (a battery one is then usually
//still awake). At least 1 s between requests of all TRVs: on S3 hosts the
//last-seen times can survive the restart and all TRVs would ask at once.

void Supla::Control::Z2S_TRVInterface::requestRunningStateOnce(
  uint32_t millis_ms) {

  static uint32_t last_request_ms = 0;

  if (_trv_running_state_requested)
    return;

  //an on/off report doesn't tell the valve opening of a TRV-ZBT
  if (_trv_running_state_updated && 
      (_trv_percentage_known || !isSonoffTRVZBT()))
    return;

  if (!Zigbee.started() || (millis_ms - last_request_ms < 1000))
    return;

  _trv_running_state_requested = true;

  if (readTRVRunningState()) {

    last_request_ms = millis_ms;
    log_i("TRV 0x%04X: heating state requested", _short_addr);
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVPing() {

  if (Zigbee.started()) {

    log_i("sending ping");
 
    if ((_trv_commands_set == TRVZB_CMD_SET) ||
        (_trv_commands_set == TP_WGZBA_CMD_SET) ||
        (_trv_commands_set == BOSCH_CMD_SET) ||
        (_trv_commands_set == EUROTRONIC_CMD_SET) ||
        (_trv_commands_set == DANFOSS_CMD_SET) ||
        (_trv_commands_set == LUMI_W500_CMD_SET)) {

      uint16_t attributes[4] = {
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_OCCUPIED_HEATING_SETPOINT_ID,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_CALIBRATION_ID,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_SYSTEM_MODE_ID };

      zbGateway.sendAttributesRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 4, 
        &attributes[0]);

      readTRVRunningState();
    }

    if (_trv_commands_set == TP_WGZBA_CMD_SET)
      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, SONOFF_CUSTOM_CLUSTER,
        SONOFF_CUSTOM_CLUSTER_TP_NTC_TEMPERATURE_ID, false);

    if (_trv_commands_set == LUMI_CMD_SET) {

      uint16_t attributes[2] = {
        ESP_ZB_ZCL_ATTR_THERMOSTAT_LOCAL_TEMPERATURE_ID,
        ESP_ZB_ZCL_ATTR_THERMOSTAT_OCCUPIED_HEATING_SETPOINT_ID };

      zbGateway.sendAttributesRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_THERMOSTAT, 2, 
        &attributes[0]);

      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, LUMI_CUSTOM_CLUSTER,
        LUMI_CUSTOM_CLUSTER_TRV_SYSTEM_MODE_ID, false,
        ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, 1, 1, LUMI_MANUFACTURER_CODE);
    }

    if (_trv_commands_set == SALUS_IT600_CMD_SET) {
      zbGateway.sendAttributeRead(
        _short_addr, _endpoint, ESP_ZB_ZCL_CLUSTER_ID_BASIC,
        ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID);
    }

    bool _trv_state_updated = _trv_system_mode_updated && 
      _trv_running_state_updated && _trv_temperature_setpoint_updated;  
      //&& _trv_local_temperature_updated;

    if ((!_trv_state_updated) && (_trv_commands_set >= saswell_cmd_set) &&
        (_trv_commands_set < ts0601_cmd_sets_number)) { 
      
      //sendTuyaQueryCmd(_short_addr, _endpoint, false);
    }
      
    if (_last_cmd_sent_ms == 0)
      _last_cmd_sent_ms = millis();
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendTRVBacklight(uint8_t backlight) {

  if (Zigbee.started()) {

    switch (_trv_commands_set) {


      case zwt198_cmd_set:
      case zwt100_cmd_set: {

        sendTuyaRequestCmdData(
          _short_addr, _endpoint, TUYA_ZWT_ZWT198_BACKLIGHT_MODE_DP, 
          TUYA_DP_TYPE_ENUM, backlight);

      } break;
    }
  }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::sendHvacTemperatureSetpoint(
  int32_t temperature_setpoint) {

  //log_i("temperature_setpoint = %d", temperature_setpoint);

  if (!_trv_hvac)
    return;

  if (_trv_hvac->isWeeklyScheduleEnabled()) {

    if (!_program_guard.synced) {

      log_i(
        "TRV setpoint %d ignored - no match with the program since the restart",
        temperature_setpoint);
      return;
    }

    if ((abs(_trv_hvac->getTemperatureSetpointHeat() - 
        temperature_setpoint) > 40) &&
        (_trv_hvac->getCurrentProgramId() != 0)) {

      _trv_hvac->applyNewRuntimeSettings(
        SUPLA_HVAC_MODE_NOT_SET, temperature_setpoint, 0, 0);
        
      //setTRVTemperatureSetpoint(temperature_setpoint);

      log_i(
        "\n\rChanging weekly schedule program temperature: \n\rprogram id "
        "%u\n\rhvac getTemperatureSetpointHeat %d\n\r"
        "temperature_setpoint %d", _trv_hvac->getCurrentProgramId(),
        _trv_hvac->getTemperatureSetpointHeat(), temperature_setpoint);
    }
  } else {

    //_trv_hvac->setTemperatureSetpointHeat(temperature_setpoint);
    _trv_hvac->applyNewRuntimeSettings(
        SUPLA_HVAC_MODE_HEAT, temperature_setpoint, 0, 0);
        
    //setTRVTemperatureSetpoint(temperature_setpoint);
  }
}

void Supla::Control::Z2S_TRVInterface::updateProgramGuard(
  uint32_t millis_ms) {

  if (!_trv_hvac || !_ready_to_send)
    return;

  int32_t hvac_setpoint = _trv_hvac->getTemperatureSetpointHeat();

  //only a setpoint reported by the TRV and already handled counts
  bool matches =
    _trv_temperature_setpoint_updated &&
    (_hvac_temperature_setpoint_pending_ms == 0) &&
    ((abs(hvac_setpoint - _trv_temperature_setpoint) <= 40) ||
     (quantizeSetpoint(hvac_setpoint) ==
       quantizeSetpoint(_trv_temperature_setpoint)));

  _program_guard.update(millis_ms, Supla::Clock::IsReady(), matches);
}

void Supla::Control::Z2S_TRVInterface::setTRVTemperatureSetpoint(
    int32_t trv_temperature_setpoint) {

  if (_init_sequence) {

    //TRV setpoint reports never reach HVAC here - they only confirm steps

    log_i(
      "\n\rin init sequence (state %u):\n\rtrv_temperature_setpoint = %04d, "
      "_init_temperature_setpoint = %04d, _stored_temperature_setpoint = %04d",
      _init_sequence, trv_temperature_setpoint, _init_temperature_setpoint,
      _stored_temperature_setpoint);

    int32_t reported_setpoint = quantizeSetpoint(trv_temperature_setpoint);

    switch (_init_sequence) {


      case TRV_INIT_START:

        _trv_temperature_setpoint = trv_temperature_setpoint;
      break;


      case TRV_INIT_DRIVE_MIN:

        if (reported_setpoint ==
              quantizeSetpoint((int32_t)_init_temperature_setpoint))
          enterInitState(TRV_INIT_RESTORE, millis());
      break;


      case TRV_INIT_QUERY:
      case TRV_INIT_RESTORE:

        if ((_stored_temperature_setpoint != INT32_MIN) &&
            (reported_setpoint ==
              quantizeSetpoint(_stored_temperature_setpoint))) {

          _init_setpoint_confirmed = true;
          _trv_temperature_setpoint = trv_temperature_setpoint;
          _trv_temperature_setpoint_updated = true;
        }
      break;
    }

    refreshTimeout();
    return;
  }

  if (_in_schedule_mode) {

    log_i(
      "\n\rin schedule mode:\n\rtrv_temperature_setpoint = %04d <-> "
      "_schedule_stored_temperature_setpoint = %04d", trv_temperature_setpoint,
      _schedule_stored_temperature_setpoint);

    if (_schedule_stored_temperature_setpoint == trv_temperature_setpoint) {

      //_in_schedule_mode = 0;
      _trv_temperature_setpoint = trv_temperature_setpoint;
      _trv_temperature_setpoint_updated = true;
    }    

    return;
  }

  _trv_temperature_setpoint = trv_temperature_setpoint;
  _trv_temperature_setpoint_updated = true;

  refreshTimeout();
}

void Supla::Control::Z2S_TRVInterface::setTRVSystemMode(
    uint8_t trv_system_mode) {

  if ((trv_system_mode == 1) && (_trv_system_mode == 0))
    _trv_turn_on = true;
  else
    _trv_turn_on = false;

  _trv_system_mode = trv_system_mode;
  _trv_system_mode_updated = true;
  refreshTimeout();
}

void Supla::Control::Z2S_TRVInterface::setTRVRunningState(
    uint8_t trv_running_state) {

  _trv_running_state = trv_running_state;
  _trv_running_state_updated = true;

  if (_init_sequence)
    _init_running_state_seen = true;
  refreshTimeout();
}

//Heating state / valve opening kept over a planned restart, see
//Z2S_trv_restored_output.h. Nothing is sent to the TRV here.

Z2S_TRVRestoredOutput::Phase
Supla::Control::Z2S_TRVInterface::getRestoredOutputPhase() const {

  switch (_init_sequence) {

    case TRV_INIT_START:
    case TRV_INIT_QUERY:
    return Z2S_TRVRestoredOutput::BEFORE;

    case TRV_INIT_DRIVE_MIN:
    return Z2S_TRVRestoredOutput::MINIMUM;

    case TRV_INIT_RESTORE: //_init_ticks > 0: the setpoint has been sent back
    return (_init_ticks > 0) ? Z2S_TRVRestoredOutput::AFTER :
                               Z2S_TRVRestoredOutput::MINIMUM;

    default:
    return Z2S_TRVRestoredOutput::NONE;
  }
}

void Supla::Control::Z2S_TRVInterface::setTRVOutput(int32_t value) {

  uint8_t output = (value < 0) ? 0 : ((value > 100) ? 100 : value);

  //closed because of an open window - a real change
  if (_trv_hvac && _trv_hvac->isHvacFlagForcedOffBySensor())
    _restored_output.clear();

  if (_restored_output.onReport(output, getRestoredOutputPhase()))
    setOutputValueFromRemote(output);
  else
    log_i("TRV 0x%04X: %u%% reported during the setpoint sequence - "
          "%d%% stays for now", _short_addr, output, getOutputValue());
}

void Supla::Control::Z2S_TRVInterface::restoreTRVOutput(
    uint8_t value, uint32_t age_ms) {

  //only a percentage can be between 0 and 100
  if ((value > 0) && (value < 100))
    setTRVPercentageReported();

  setOutputValueFromRemote(value);
  _restored_output.restore(millis(), age_ms);
}

void Supla::Control::Z2S_TRVInterface::updateRestoredOutput(
    uint32_t millis_ms) {

  if (!_restored_output.active)
    return;

  if (_trv_hvac && _trv_hvac->isThermostatDisabled()) {

    _restored_output.clear();
    setOutputValueFromRemote(0);
    return;
  }

  uint8_t output = 0;

  if (_restored_output.update(millis_ms, getRestoredOutputPhase(), output)) {

    log_i("TRV 0x%04X: restored state replaced with %u%%", 
          _short_addr, output);
    setOutputValueFromRemote(output);
  }
}

void Supla::Control::Z2S_TRVInterface::setTRVLocalTemperature(
    int32_t trv_local_temperature) {
  
  _trv_last_local_temperature = _trv_local_temperature;
  _trv_local_temperature = trv_local_temperature;
  _trv_local_temperature_updated = true;
  refreshTimeout();
}

void Supla::Control::Z2S_TRVInterface::setTRVTemperatureCalibration(
    int32_t trv_temperature_calibration) {

  bool cal_changed =
    (trv_temperature_calibration != _trv_temperature_calibration);

  _trv_last_temperature_calibration = _trv_temperature_calibration;
  _trv_temperature_calibration = trv_temperature_calibration;
  _trv_temperature_calibration_updated = true;

  if (cal_changed) {
    _trv_local_temperature_updated = false;
  }

  refreshTimeout();
}

void Supla::Control::Z2S_TRVInterface::setTRVChildLock(
    uint8_t trv_child_lock) {
  
  if (_trv_child_lock != trv_child_lock)
    _trv_child_lock_changed = true;
  _trv_child_lock = trv_child_lock;
  refreshTimeout();
}

void Supla::Control::Z2S_TRVInterface::setTRVTemperatureHysteresis(
    int32_t trv_temperature_hysteresis) {

    _trv_temperature_hysteresis = trv_temperature_hysteresis;
    _trv_temperature_hysteresis_updated = true;
    refreshTimeout();
}

void Supla::Control::Z2S_TRVInterface::turnOffTRVScheduleMode() {

  _hvac_temperature_setpoint_pending_ms = 0; //clear last TEMP_SETPOINT

  _in_schedule_mode = 1;
  _in_schedule_mode_timer = millis();

  _schedule_stored_temperature_setpoint = _trv_hvac->\
    getTemperatureSetpointHeat();
  
  log_i("in schedule mode begin: _schedule_stored_temperature_setpoint %d",
  _schedule_stored_temperature_setpoint);

  _trv_switch_schedule_off = true;
}

void Supla::Control::Z2S_TRVInterface::setHvacTemperatureSetpoint(
  int32_t hvac_temperature_setpoint) {
    
    setTRVTemperatureSetpoint(hvac_temperature_setpoint);

    /*if (_hvac_temperature_setpoint_pending_ms)
      if (_hvac_temperature_setpoint == hvac_temperature_setpoint)
        return;*/

    _hvac_temperature_setpoint = hvac_temperature_setpoint;
    _hvac_temperature_setpoint_pending_ms = millis();

    /*log_i(
      "_hvac_temperature_setpoint = %d, "
      "_hvac_temperature_setpoint_pending_ms = %lu", 
      _hvac_temperature_setpoint, _hvac_temperature_setpoint_pending_ms);*/

    /* magic number implementation
    if (_schedule_trv_temperature_setpoint_magic_number &&
        hvac_temperature_setpoint == 
          _schedule_trv_temperature_setpoint_magic_number)
      return;
    else
      sendHvacTemperatureSetpoint(hvac_temperature_setpoint);
    */
  }

/*****************************************************************************/

bool Supla::Control::Z2S_TRVInterface::isForcedTemperatureSet() {

  auto element = 
    Supla::Element::getElementByChannelNumber(
      _trv_hvac->getMainThermometerChannelNo());

  bool is_forced_temperature_set = false;

  if (element &&
      (element->getChannel()->getChannelType() == 
        SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR)) {

    auto Supla_Z2S_VirtualThermHygroMeter = 
      reinterpret_cast<
        Supla::Sensor::Z2S_VirtualThermHygroMeter *>(element);
          
    return Supla_Z2S_VirtualThermHygroMeter->isForcedTemperature();
  }

  if (element &&
      (element->getChannel()->getChannelType() == 
        SUPLA_CHANNELTYPE_THERMOMETER)) {

    auto Supla_Z2S_VirtualThermometer = 
      reinterpret_cast<
        Supla::Sensor::Z2S_VirtualThermometer *>(element);

    return Supla_Z2S_VirtualThermometer->isForcedTemperature();
  }

  return is_forced_temperature_set;
}

void Supla::Control::Z2S_TRVInterface::forceTRVTemperature() {

  auto element = 
    Supla::Element::getElementByChannelNumber(
      _trv_hvac->getMainThermometerChannelNo());

  if (element &&
      (element->getChannel()->getChannelType() == 
        SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR)) {

    auto Supla_Z2S_VirtualThermHygroMeter = 
      reinterpret_cast\
        <Supla::Sensor::Z2S_VirtualThermHygroMeter *>(element);

    Supla_Z2S_VirtualThermHygroMeter->setForcedTemperature(
      (double)_trv_local_temperature / 100);
  } else
    if (element &&
        (element->getChannel()->getChannelType() == 
          SUPLA_CHANNELTYPE_THERMOMETER)) {

      auto Supla_Z2S_VirtualThermometer = 
        reinterpret_cast
          <Supla::Sensor::Z2S_VirtualThermometer *>(element);

      Supla_Z2S_VirtualThermometer->setForcedTemperature(
        (double)_trv_local_temperature / 100);
    }
}

/*****************************************************************************/

void Supla::Control::Z2S_TRVInterface::iterateAlways() {

  uint32_t millis_ms = millis();

  updateRestoredOutput(millis_ms);

  if (_ready_to_send_delay_ms && 
      ((millis_ms - _ready_to_send_delay_ms) > 60000)) {

    _ready_to_send_delay_ms = 0;
    _ready_to_send = true;
  }

#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (_boot_ready_timer.state != Z2S_BootReadyTimer::OFF) {

    //opened by its last report, or a rejoin seen by the S3 - its own timer
    if (_ready_to_send || _ready_to_send_delay_ms) {

      _boot_ready_timer.cancel();
    } else {

      //the C6 kept running: same C6 session as before this restart, or it
      //was already up for more than a minute when the S3 started
      bool link_up = Zigbee.started();
      bool c6_kept_running = link_up &&
        (!GeminiBridge::didNcpResetSinceLastHostBoot() ||
         ((int32_t)(GeminiBridge::getC6Millis() - millis_ms) > 60000));

      if (_boot_ready_timer.update(
            millis_ms, link_up, c6_kept_running, getZbDeviceLastSeenMs())) {

        log_i("BOTR9V: no rejoin after the S3 restart - sending enabled");
        _ready_to_send = true;
      }
    }
  }
#endif
  
  //uint32_t z2s_zb_device_last_seen_ms = getZbDeviceLastSeenMs();

  uint32_t last_seen_ms = _last_seen_ms;

  _last_seen_ms = getZbDeviceLastSeenMs();
  
  if (_last_seen_ms) {

    //signed differences - correct across millis() wrap (49.7 days)
    if ((int32_t)(_last_seen_ms - _last_keep_alive_ms) > 0)
      _last_keep_alive_ms = _last_seen_ms;

    if ((_last_cmd_sent_ms == 0) ||
        ((int32_t)(_last_seen_ms - _last_cmd_sent_ms) > 0)) {

      _last_keep_alive_ms = _last_seen_ms;
      
      _last_cmd_sent_ms = 0;
    }  
    
    if (_trv_hvac && (_last_seen_ms - last_seen_ms > 0)) {

      log_i(
          "RSSI %u, battery %u", getZbDeviceLastRSSIPercentage(), 
          getZbDeviceLastBatteryLevelPercentage());

        _trv_hvac->getChannel()->setStateOnline();
        _trv_hvac->getChannel()->setBridgeSignalStrength(
          getZbDeviceLastRSSIPercentage());
        _trv_hvac->getChannel()->setBatteryLevel(
          getZbDeviceLastBatteryLevelPercentage());
    }
  }

  if ((getKeepAliveMs()) && 
      ((millis_ms - _last_keep_alive_ms) > getKeepAliveMs())) {

    _last_keep_alive_ms = millis_ms;

    /*if (_trv_system_mode != 0xFF)
      sendTRVSystemMode(_trv_system_mode);*/
    if (_trv_child_lock != 0xFF)
      sendTRVChildLock(_trv_child_lock, false);
  }

  if (getTimeoutMs() && (_last_cmd_sent_ms > 0) && 
      (millis_ms - _last_cmd_sent_ms > getTimeoutMs())) {

    if (_trv_hvac)
      _trv_hvac->getChannel()->setStateOffline();
  }
  
  if (_last_seen_ms == 0)
    return;

  requestRunningStateOnce(millis_ms);

  int16_t hvacLastTemperature = INT16_MIN;

  //boot sequence - every state has an attempt limit, see runInitSequence()
  if (runInitSequence(millis_ms))
    return;

  updateProgramGuard(millis_ms);

  if (_hvac_temperature_setpoint_pending_ms && 
      ((millis_ms - _hvac_temperature_setpoint_pending_ms) > 350)) {

    /*log_i(
      "_hvac_temperature_setpoint_pending_ms %lu", 
      _hvac_temperature_setpoint_pending_ms);*/

    _hvac_temperature_setpoint_pending_ms = 0;
    sendHvacTemperatureSetpoint(_hvac_temperature_setpoint);
  }

  if (_trv_switch_schedule_off) {

    _trv_switch_schedule_off = false;   
    //_in_schedule_mode = 1;
    //_in_schedule_mode_timer = millis_ms;
    sendTRVScheduleMode(0);
  }

  if (_in_schedule_mode && ((millis_ms - _in_schedule_mode_timer) > 3000)) {

    log_i("clearing in schedule mode - timer expired");
    _in_schedule_mode = 0;
  }


  if (_in_schedule_mode && (!_trv_switch_schedule_off)) {
    
    if (_trv_hvac)
      sendTRVTemperatureSetpoint(_schedule_stored_temperature_setpoint); //_trv_hvac->getTemperatureSetpointHeat());   

    return;         
  }

  if (_trv_child_lock_changed) {

    if ((_trv_hvac) && 
        ((uint8_t)_trv_hvac->getLocalUILock() != _trv_child_lock)) {

      log_i(
        "TRV child lock difference detected hvac = %d, trv = %d", 
        (uint8_t)_trv_hvac->getLocalUILock(), _trv_child_lock);
            
      if (_cooperative_child_lock)
        _trv_hvac->setLocalUILock((LocalUILock)_trv_child_lock);
      else
        sendTRVChildLock((uint8_t)_trv_hvac->getLocalUILock()); 

      _trv_hvac->runAction(
        _trv_child_lock ? Z2S_SUPLA_EVENT_ON_CHILD_LOCK_ON :
          Z2S_SUPLA_EVENT_ON_CHILD_LOCK_OFF);

      _trv_child_lock_changed = false;
    }
  }

  if (_trv_temperature_hysteresis_updated) {

    if ((_trv_hvac) && 
        (_trv_hvac->getTemperatureHisteresis() != _trv_temperature_hysteresis)) {

      log_i("TRV temperature hysteresis difference detected hvac = %d, trv = %d", 
            _trv_hvac->getTemperatureHisteresis(),
            _trv_temperature_hysteresis);
      
      _trv_hvac->setTemperatureHisteresis(_trv_temperature_hysteresis);

      _trv_temperature_hysteresis_updated = false;
    }

  }

  if (_trv_hvac && (millis_ms - _last_refresh_ms > _refresh_ms)) {

    _last_refresh_ms = millis_ms;

    int32_t hvacTemperatureSetpointHeat =
      _trv_hvac->getTemperatureSetpointHeat();

    /**/if (_trv_hvac && _trv_hvac->isHvacFlagForcedOffBySensor()) {
      
      /*if (!_hvac_window_opened)
        _window_opened_hvac_temperature = hvacTemperatureSetpointHeat;*/

      _hvac_window_opened = true;
      if (_trv_system_mode)
        sendTRVSystemMode(0);

      return; //TODO timeout control
    }/**/

    if (_trv_hvac && 
        ((uint8_t)_trv_hvac->getLocalUILock() != _trv_child_lock)) {

      log_i("TRV child lock difference detected hvac = %d, trv = %d", 
            (uint8_t)_trv_hvac->getLocalUILock(), _trv_child_lock);

      sendTRVChildLock((uint8_t)_trv_hvac->getLocalUILock()); 
    }

    if (_trv_temperature_hysteresis_enabled &&
        _trv_hvac && 
        (_trv_hvac->getTemperatureHisteresis() != _trv_temperature_hysteresis)) {

      log_i("HVAC temperature hysteresis difference detected hvac = %d, trv = %d", 
            _trv_hvac->getTemperatureHisteresis(),
            _trv_temperature_hysteresis);
      
      sendTRVTemperatureHysteresis(_trv_hvac->getTemperatureHisteresis());
    }


    if ((_trv_hvac) && (_hvac_temperature_setpoint_pending_ms == 0) &&
        (_trv_hvac->getMode() != SUPLA_HVAC_MODE_OFF) && 
        (quantizeSetpoint(hvacTemperatureSetpointHeat) !=
          quantizeSetpoint(_trv_temperature_setpoint))) {
      
      log_i("setpoint difference detected: hvac = %d, trv = %d", 
            hvacTemperatureSetpointHeat, _trv_temperature_setpoint);

      sendTRVTemperatureSetpoint(hvacTemperatureSetpointHeat);   
    }

    if (_hvac_window_opened && (_trv_system_mode == 1) &&
        (abs(
          hvacTemperatureSetpointHeat - _trv_temperature_setpoint) < 50))
      _hvac_window_opened = false;
    
    if (_trv_hvac && 
        (((_trv_hvac->getMode() == SUPLA_HVAC_MODE_OFF) ? 0 : 1)  != 
          _trv_system_mode)) {
      
      log_i(
        "trv mode difference detected: hvac=%d, trv=%d", 
        ((_trv_hvac->getMode() == SUPLA_HVAC_MODE_OFF) ? 0 : 1), 
        _trv_system_mode);
      
      sendTRVSystemMode((_trv_hvac->getMode() == SUPLA_HVAC_MODE_OFF) ? 0 : 1);        
    }

    bool external_sensor_last_state = _trv_external_sensor_present;

    if (_trv_hvac && 
        _trv_external_sensor_detection_enabled) {
      
      if (_trv_hvac->getMainThermometerChannelNo() != 
          _trv_internal_sensor_channel)
        _trv_external_sensor_present = true;
      else
        _trv_external_sensor_present = false;

      if (_trv_external_sensor_present != external_sensor_last_state)
        _trv_external_sensor_changed = true;
      else
        _trv_external_sensor_changed = false;
    }

    if (_trv_hvac)
        hvacLastTemperature = _trv_hvac->getPrimaryTemp();

    // A temperature restored after a restart is not a reading: don't send it
    // to the valve or calibrate with it. Wait for the sensor's first report.
    if (_trv_hvac && _trv_external_sensor_present) {

      int16_t sensor_channel = _trv_hvac->getMainThermometerChannelNo();
      Z2S_Core *sensor_core = (sensor_channel < 0) ? nullptr :
        Z2S_Core::getZ2SCoreByChannelNumber(sensor_channel);
      if (sensor_core && sensor_core->isValueRestored())
        hvacLastTemperature = INT16_MIN;
    }

    log_i("_trv_external_sensor_detection_enabled = %u\n\r"
          "_trv_external_sensor_present = %u\n\r",
          _trv_external_sensor_detection_enabled,
          _trv_external_sensor_present);

    if (_trv_external_sensor_present) { 
        
      switch (_trv_external_sensor_mode) {

      
        case EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE: {

          if ((_trv_local_temperature == INT32_MIN) ||
              (hvacLastTemperature == INT16_MIN) ||
              isForcedTemperatureSet()) {
            break;
          }

          int32_t cal_step = 10;
          if ((_trv_commands_set >= saswell_cmd_set) &&
              (_trv_commands_set < ts0601_cmd_sets_number)) {
            cal_step = 100 / ts0601_command_sets_table[_trv_commands_set].
              ts0601_cmd_set_temperature_calibration_factor;
          }

          int32_t effective_trigger = (cal_step >= 100)
            ? 60
            : _trv_temperature_calibration_trigger;

          if (_trv_last_temperature_calibration == INT32_MIN) {
            log_i("EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE init - resetting calibration to 0");
            _trv_last_temperature_calibration = 0;
            _temperature_calibration_offset = 0;
            _trv_local_temperature_updated = false;
            _trv_temperature_calibration_updated = false;
            _calibration_write_pending = true;
            _calibration_resent = false;
            _last_calibration_sent_ms = millis_ms;
            _temperature_calibration_update_attempt = 0;
            sendTRVTemperatureCalibration(0);
            break;
          }

          if (_calibration_write_pending) {

            bool synced = _trv_temperature_calibration_updated &&
                          _trv_local_temperature_updated;

            bool boot_zero_no_echo = (_temperature_calibration_offset == 0) &&
                                    (_trv_temperature_calibration == 0) &&
                                    _trv_local_temperature_updated &&
                                    ((millis_ms - _last_calibration_sent_ms) >= 15000);

            if (synced || boot_zero_no_echo) {
              _calibration_write_pending = false;
              _temperature_calibration_update_attempt = 0;

              if (synced && 
                  (_trv_temperature_calibration != 
                    _temperature_calibration_offset)) {

                //TRV clamped or rounded our value - don't send it again
                log_i("Calibration target %ld not accepted (TRV reports %ld)",
                      _temperature_calibration_offset,
                      _trv_temperature_calibration);
                _calibration_not_accepted_target = 
                  _temperature_calibration_offset;
              }
            } else {
              _temperature_calibration_update_attempt++;
              if (_temperature_calibration_update_attempt < 60) // 300 s
                break;

              _temperature_calibration_update_attempt = 0;

              if (_trv_temperature_calibration_updated) {

                //calibration echoed, local temperature not - accept
                _calibration_write_pending = false;
              } else if (!_calibration_resent) {

                log_i("Calibration ACK timeout - resending target %ld",
                      _temperature_calibration_offset);
                _calibration_resent = true;
                _last_calibration_sent_ms = millis_ms;
                sendTRVTemperatureCalibration(_temperature_calibration_offset);
                break;
              } else {

                //no echo twice - TRV rejects this value (out of its range?)
                log_i("Calibration target %ld rejected - not sending it again",
                      _temperature_calibration_offset);
                _calibration_not_accepted_target = 
                  _temperature_calibration_offset;
                _calibration_write_pending = false;
                break;
              }
            }
          }

          if (abs(hvacLastTemperature - _trv_local_temperature) < effective_trigger) {
            break;
          }

          int32_t raw_offset =
            hvacLastTemperature - (_trv_local_temperature - _trv_temperature_calibration);

          int32_t quantized_offset =
            ((raw_offset >= 0) ? (raw_offset + cal_step / 2)
                              : (raw_offset - cal_step / 2)) / cal_step * cal_step;

          quantized_offset = constrain(quantized_offset, -1000, 1000);

          if ((quantized_offset != _trv_temperature_calibration) &&
              (quantized_offset != _calibration_not_accepted_target)) {

            //limit write rate while the radiator heats up / cools down
            if (_last_calibration_change_ms &&
                ((millis_ms - _last_calibration_change_ms) < 
                  _calibration_min_interval_ms))
              break;

            _last_calibration_change_ms = millis_ms;
            if (_last_calibration_change_ms == 0)
              _last_calibration_change_ms = 1;

            _last_temperature_calibration_offset = _temperature_calibration_offset;
            _temperature_calibration_offset = quantized_offset;

            _trv_local_temperature_updated = false;
            _trv_temperature_calibration_updated = false;
            _calibration_write_pending = true;
            _calibration_resent = false;
            _last_calibration_sent_ms = millis_ms;
            _temperature_calibration_update_attempt = 0;

            sendTRVTemperatureCalibration(quantized_offset);
          }
        } break;

        case EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT: {

          //compare with the value last SENT, not with TRV local temperature
          //(some TRVs keep reporting their own sensor - that caused a write
          //every refresh); periodic refresh keeps the TRV from dropping
          //back to its internal sensor

          if (_trv_external_sensor_changed)
            _trv_last_external_sent = INT32_MIN;

          //sensor on another device (SupLAN): no channel number here
          switch (_remote_sensor.update(
                    millis_ms, _trv_hvac->getMainThermometerChannelNo() < 0,
                    hvacLastTemperature != INT16_MIN)) {

            case Z2S_TRVRemoteSensor::INPUT_OFF:

              log_w("TRV 0x%04X: no value from the remote sensor - "
                    "the valve uses its own", _short_addr);
              sendTRVExternalSensorInput(false);
            break;

            case Z2S_TRVRemoteSensor::INPUT_ON:

              log_i("TRV 0x%04X: external sensor is back", _short_addr);
              sendTRVExternalSensorInput(true);
              _trv_last_external_sent = INT32_MIN;
            break;

            default: break;
          }

          if ((hvacLastTemperature != INT16_MIN) &&
              ((_trv_last_external_sent == INT32_MIN) ||
               (abs(hvacLastTemperature - _trv_last_external_sent) >= 10) ||
               ((millis_ms - _last_external_temperature_ping_ms) >
                _external_temperature_ping_ms))) {

            log_i(
              "external temperature update %d (last sent %d, TRV local %d)",
              hvacLastTemperature, _trv_last_external_sent,
              _trv_local_temperature);

            _last_external_temperature_ping_ms = millis_ms;
            _trv_last_external_sent = hvacLastTemperature;
            sendTRVExternalSensorTemperature(hvacLastTemperature);
          }
        } break;
      }
    } else {
      
      _remote_sensor.clear();

      log_i("\n\r_trv_fixed_temperature_calibration %ld"
            "\n\r_trv_temperature_calibration %ld"
            "\n\r_trv_fixed_temperature_calibration_updated %u",
             _trv_fixed_temperature_calibration,
             _trv_temperature_calibration,
             _trv_fixed_temperature_calibration_updated);

      if ((_trv_external_sensor_mode ==
            EXTERNAL_TEMPERATURE_SENSOR_USE_FIXED) &&
          /*((abs(_trv_fixed_temperature_calibration - 
                _trv_temperature_calibration) > 10) ||
          */_trv_fixed_temperature_calibration_updated) { //}) {

        sendTRVTemperatureCalibration(_trv_fixed_temperature_calibration);
        _trv_fixed_temperature_calibration_updated = false;
      }
    }

    if (_trv_external_sensor_changed && 
        //(!_trv_external_sensor_present) && 
        (_trv_external_sensor_mode == EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT)) {

      log_i("Switching external sensor temperature input: %s", 
            _trv_external_sensor_present ? "ON" : "OFF");

      sendTRVExternalSensorInput(_trv_external_sensor_present);
    }

    if (_trv_external_sensor_changed && 
        (!_trv_external_sensor_present) && 
        (_trv_external_sensor_mode == EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE)) {

      log_i("External sensor switched off - clearing calibration");

      _calibration_not_accepted_target = INT32_MIN;
      _last_calibration_change_ms = 0;
      sendTRVTemperatureCalibration(0);
    }
  }

  if (millis_ms - _last_temperature_ping_ms > _temperature_ping_ms) {

    _last_temperature_ping_ms = millis_ms;


    /*if ((_trv_last_temperature_calibration == INT32_MIN) {

      log_i("No TRV temperature calibration data - sending TemperatureCalibration with %ld value",
            _trv_fixed_temperature_calibration);
            
      sendTRVTemperatureCalibration(_trv_fixed_temperature_calibration);
    }*/
        
    
    if(_trv_hvac && 
       _trv_external_sensor_present && 
       ((_trv_hvac->getPrimaryTemp() == INT16_MIN) ||
        isForcedTemperatureSet()) && 
       (_trv_local_temperature > INT32_MIN) &&
       (_trv_external_sensor_mode == 
          EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT)) {

        forceTRVTemperature();
      }      

    if(_trv_hvac && 
       _trv_external_sensor_present && 
       ((_trv_hvac->getPrimaryTemp() == INT16_MIN) ||
        isForcedTemperatureSet()) && 
       (_trv_local_temperature > INT32_MIN) &&
       (_trv_external_sensor_mode == 
          EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE)) {
      
      if (_trv_temperature_calibration != 0) {

        log_i("No external sensor temperature data available - "
              "clearing TRV calibration");

        sendTRVTemperatureCalibration(0);
      }


      if (_trv_temperature_calibration_updated &&
          _trv_local_temperature_updated &&
          (_trv_temperature_calibration == 0)) {

        log_i(
          "No external sensor temperature data available - "
          "temporarily using TRV local temperature value %d", 
          _trv_local_temperature);

        forceTRVTemperature();
      }
    }
  }

  if (millis_ms - _last_thermostat_ping_ms > _thermostat_ping_ms) {

    _last_thermostat_ping_ms = millis_ms;

    //log_i("sendTRVPing");
    sendTRVPing();
  }

  
}

/*****************************************************************************/

/*void Supla::Control::Z2S_TRVInterface::handleAction(int event, int action) {

  (void)(event);

  log_i("Z2S_TRVInterface::handleAction 0x%x 0x%x", event, action);
  
  switch (action) {
    case TURN_ON: {
	  } break;
    
    case TURN_OFF: {
    } break;   
  }
}*/
