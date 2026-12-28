#include "z2s_device_hvac.h"
#include <Z2S_new_element.h>

/*****************************************************************************/

uint8_t getZ2SDeviceHvacCmdSet(uint32_t model_id, uint8_t Zb_device_id) {

  Z2S_Device *device = Z2S_Device::getZ2SDeviceByDeviceIndex(Zb_device_id);

  if (device == nullptr) {

    log_e(
      "Fatal error - no ZigBee device for id: %u", Zb_device_id);

    return 0xFF;
  }
  
  switch (model_id) {


    case Z2S_DEVICE_DESC_TS0601_TRV_SASWELL: {  
      
      return saswell_cmd_set; 
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_ME167: {

      if (device->hasManufacturerName("_TZE200_9xfjixap") ||
          device->hasManufacturerName("_TZE200_hvaxb2tc") ||
          device->hasManufacturerName("_TZE200_rxq4iti9") ||
          device->hasManufacturerName("_TZE200_p3dbf6qs")) 
        return me167_no_pi_cmd_set;
      else
        return me167_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_ME168: {

      return me167_no_pi_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_BECA: {
      
      return beca_cmd_set; 
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_MOES: {

      return moes_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_TRV601: {

      return trv601_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_TRV603: {

      return trv603_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_GTZ10: {

      return gtz10_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_TRV602Z: {

      return trv602z_cmd_set;
    } break;  


    case Z2S_DEVICE_DESC_TS0601_TRV_TV02: {

      return tv02_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_SITERWELL: {

      return siterwell_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_TRV_TRV16: {

      return trv16_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT198: {

      return zwt198_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_ZWT_ZWT100: {

      return zwt100_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_MOES_BHT002: {

      return bht002_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_MOES_ZHTSR: {

      return zhtsr_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_BOTR9V: {

      return botr9v_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_EONE_BATB:
    case  Z2S_DEVICE_DESC_TS0601_EONE_BATW: {

      return eonebatb_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_EONE_230W: {

      return eone230w_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_EONE_E40: {

      return e40_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_TS0601_HY08WE: {

      return hy_cmd_set;
    } break;
    

    case Z2S_DEVICE_DESC_TS0601_XGFENG: {

      return xgfeng_cmd_set;
    } break;


    case Z2S_DEVICE_DESC_SONOFF_TRVZB: {

      return TRVZB_CMD_SET;
    } break;


    case Z2S_DEVICE_DESC_SONOFF_TP_WGZBA: {

      return TP_WGZBA_CMD_SET;
    } break;


    case Z2S_DEVICE_DESC_BOSCH_BTHRA: {

      return BOSCH_CMD_SET;
    } break;


    case Z2S_DEVICE_DESC_EUROTRONIC_SPZB0001: {

      return EUROTRONIC_CMD_SET;
    } break;


    case Z2S_DEVICE_DESC_LUMI_TRV: {

      return LUMI_CMD_SET;
    } break;


    case Z2S_DEVICE_DESC_LUMI_W500: {

      return LUMI_W500_CMD_SET;
    } break;



    case Z2S_DEVICE_DESC_DANFOSS_ETRV0103: {

      return DANFOSS_CMD_SET;
    } break;


    case Z2S_DEVICE_DESC_SALUS_SQ610NH:
    case Z2S_DEVICE_DESC_SALUS_SQ610RFNH: {

      return SALUS_IT600_CMD_SET;
    } break;


    default:
      return 0xFF; break;
  }  
}
/*****************************************************************************/

uint8_t getZ2SDeviceHvacCmdSet(Supla::Element* element) {

  auto Supla_Z2S_TRVInterface = static_cast<
    Supla::Control::Z2S_TRVInterface *>(element);

  return Supla_Z2S_TRVInterface->getTRVCommandsSet();
}

/*****************************************************************************/

void initZ2SDeviceHvacExt(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel, 
  zbg_device_params_t *device, uint8_t trv_thermometer_channel) {

  uint8_t trv_commands_set;
  uint8_t trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_IGNORE;
  int16_t hvac_room_temperature_min = 500;
  int16_t hvac_room_temperature_max = 3000;
  bool onOffOnly = true;
  
  if (device)
    trv_commands_set = getZ2SDeviceHvacCmdSet(
      device->model_id, device->zb_device_id);
  else
    trv_commands_set = getZ2SDeviceHvacCmdSet(
      _z2s_channel->model_id, _z2s_channel->Zb_device_id);

  if ((trv_commands_set >= saswell_cmd_set) && 
      (trv_commands_set < ts0601_cmd_sets_number)) {

    auto& ts0601_command_set = ts0601_command_sets_table[trv_commands_set];

    if (ts0601_command_set.ts0601_cmd_set_id == trv_commands_set) {

      trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE; 
      
      hvac_room_temperature_min = 
        ts0601_command_set.ts0601_cmd_set_target_heatsetpoint_min;
      
      hvac_room_temperature_max = 
        ts0601_command_set.ts0601_cmd_set_target_heatsetpoint_max;
    } else {

      log_e(
        "ts0601_command_sets_table internal mismatch! %02x <> %02x", 
        ts0601_command_set.ts0601_cmd_set_id, trv_commands_set);
      return;
    }
  } else {

    switch (trv_commands_set) {


      case TRVZB_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT; 
        hvac_room_temperature_min = TRVZB_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = TRVZB_CMD_SET_HEATSETPOINT_MAX;
      } break;


      case TP_WGZBA_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT; 
        hvac_room_temperature_min = TP_WGZBA_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = TP_WGZBA_CMD_SET_HEATSETPOINT_MAX;
      } break;


      case BOSCH_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT; 
        hvac_room_temperature_min = BOSCH_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = BOSCH_CMD_SET_HEATSETPOINT_MAX;
        onOffOnly = false;
      } break;


      case EUROTRONIC_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE; 
        hvac_room_temperature_min = EUROTRONIC_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = EUROTRONIC_CMD_SET_HEATSETPOINT_MAX;
        onOffOnly = false;
      } break;


      case LUMI_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT; 
        hvac_room_temperature_min = LUMI_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = LUMI_CMD_SET_HEATSETPOINT_MAX;
        onOffOnly = true;
      } break;


      case LUMI_W500_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_CALIBRATE; 
        hvac_room_temperature_min = LUMI_W500_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = LUMI_W500_CMD_SET_HEATSETPOINT_MAX;
        onOffOnly = true;
      } break;


      case DANFOSS_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_USE_INPUT; 
        hvac_room_temperature_min = DANFOSS_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = DANFOSS_CMD_SET_HEATSETPOINT_MAX;
        onOffOnly = false;
      } break;


      case SALUS_IT600_CMD_SET: {

        trv_external_sensor_mode = EXTERNAL_TEMPERATURE_SENSOR_IGNORE;
        hvac_room_temperature_min = SALUS_IT600_CMD_SET_HEATSETPOINT_MIN;
        hvac_room_temperature_max = SALUS_IT600_CMD_SET_HEATSETPOINT_MAX;
        onOffOnly = true;
      } break;
    }
  }

  if ((trv_commands_set == moes_cmd_set) ||
      (trv_commands_set == me167_cmd_set) ||
      (trv_commands_set == trv602z_cmd_set))
    onOffOnly = false;

  Supla::Control::Z2S_TRVInterface *Supla_Z2S_TRVInterface = nullptr;
  Supla::Control::HvacBaseEE *Supla_Z2S_HvacBase = nullptr;

  if (device) {

    Supla_Z2S_TRVInterface = Z2S_newElement<Supla::Control::Z2S_TRVInterface>(
      trv_commands_set, onOffOnly);
    
    Supla_Z2S_HvacBase = Z2S_newElement<Supla::Control::HvacBaseEE>(
      Supla_Z2S_TRVInterface);

    Z2S_setChannelData(
      Supla_Z2S_TRVInterface->getZ2SCorePtr(), device, channel_index,
      Supla_Z2S_HvacBase->getChannel()->getChannelNumber(), 
      SUPLA_CHANNELTYPE_HVAC, NO_CUSTOM_CMD_SID, HVAC_DEFAULT_NAME, 
      SUPLA_CHANNELFNC_HVAC_THERMOSTAT, trv_thermometer_channel);

    Supla_Z2S_HvacBase->setInitialCaption(HVAC_DEFAULT_NAME);
    Supla_Z2S_HvacBase->setDefaultFunction(SUPLA_CHANNELFNC_HVAC_THERMOSTAT);

    Supla_Z2S_HvacBase->setMainThermometerChannelNo(trv_thermometer_channel);
    
    Supla_Z2S_HvacBase->setBinarySensorChannelNo(
      Supla_Z2S_HvacBase->getChannel()->getChannelNumber());
    
    Supla_Z2S_HvacBase->getChannel()->setSubDeviceId(device->zb_device_id + 1);
    Supla_Z2S_HvacBase->getChannel()->setFlag(
      SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);

  }
  else {

    Supla_Z2S_TRVInterface = new Supla::Control::Z2S_TRVInterface(
      trv_commands_set, onOffOnly);

    Supla_Z2S_TRVInterface->setZ2SChannel(channel_index, _z2s_channel);

    Supla_Z2S_HvacBase = new Supla::Control::HvacBaseEE(
      Supla_Z2S_TRVInterface, nullptr, _z2s_channel->Supla_channel);
    
    Supla_Z2S_HvacBase->setMainThermometerChannelNo(
      _z2s_channel->Supla_secondary_channel);

    Supla_Z2S_HvacBase->setBinarySensorChannelNo(_z2s_channel->Supla_channel);

    Supla_Z2S_HvacBase->setInitialCaption(_z2s_channel->Supla_channel_name);
    Supla_Z2S_HvacBase->setDefaultFunction(_z2s_channel->Supla_channel_func);
  }

  Supla_Z2S_HvacBase->allowWrapAroundTemperatureSetpoints();
  
  Supla_Z2S_TRVInterface->setTRVHvac(Supla_Z2S_HvacBase);

  Supla_Z2S_HvacBase->setDefaultTemperatureRoomMin(
    SUPLA_CHANNELFNC_HVAC_THERMOSTAT, hvac_room_temperature_min);

  Supla_Z2S_HvacBase->setDefaultTemperatureRoomMax(
    SUPLA_CHANNELFNC_HVAC_THERMOSTAT, hvac_room_temperature_max);

  Supla_Z2S_HvacBase->setButtonTemperatureStep(50);
  Supla_Z2S_HvacBase->addLocalUILockCapability(Supla::LocalUILock::Full);
  
  if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
        USER_DATA_FLAG_TRV_FIXED_CORRECTION)) {

    Supla_Z2S_TRVInterface->enableExternalSensorDetection(
      false, EXTERNAL_TEMPERATURE_SENSOR_USE_FIXED, 
      Supla_Z2S_TRVInterface->getZ2SSecondaryChannelNumber());  

    Supla_Z2S_TRVInterface->setFixedTemperatureCalibration(
      Supla_Z2S_TRVInterface->getHvacFixedTemperatureCorrection());
  } 
  else {

    Supla_Z2S_TRVInterface->enableExternalSensorDetection(
      true, trv_external_sensor_mode, 
      Supla_Z2S_TRVInterface->getZ2SSecondaryChannelNumber()); 
  }

  if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
        USER_DATA_FLAG_TRV_COOPERATIVE_CHILDLOCK))
    Supla_Z2S_TRVInterface->setCooperativeChildLock(true);

  Supla_Z2S_TRVInterface->clearChannelUserDataFlags(
    USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG, false);

  Supla_Z2S_TRVInterface->setChannelUserData2(0, false);

  if (device) {

    Supla_Z2S_HvacBase->onLoadConfig(&SuplaDevice);
    Supla_Z2S_HvacBase->onInit();

    if (!Supla::Storage::IsStateStorageValid()) 
      Supla::Storage::WriteStateStorage();
          
    Supla::Storage::ConfigInstance()->commit();    
  }
}

/*****************************************************************************/

void addZ2SDeviceHvac(
  ZigbeeGateway *gateway, zbg_device_params_t *device, uint8_t free_slot, 
  uint8_t trv_thermometer_channel) {
  
  initZ2SDeviceHvacExt(free_slot, nullptr, device, trv_thermometer_channel);
}

/*****************************************************************************/

void msgZ2SDeviceHvac(
  Supla::Element* element, uint8_t msg_id, int32_t msg_value) {

  auto Supla_Z2S_TRVInterface = static_cast<
    Supla::Control::Z2S_TRVInterface *>(element);

  auto Supla_Z2S_HvacBase = Supla_Z2S_TRVInterface->getTRVHvac();
  
  Supla_Z2S_TRVInterface->setZbDeviceLastSeenMs(millis());

  //Danfoss reports both on/off (0/1) and the valve opening (0..100 %) - once
  //the opening is known, an on/off report must not turn e.g. 45 % into 1 %
  if (msg_id == TRV_RUNNING_ON_OFF_MSG) {

    if (Supla_Z2S_TRVInterface->isTRVPercentageKnown()) {

      log_i("TRV on/off report %d ignored - valve opening is known", 
            msg_value);
      return;
    }
    msg_id = TRV_RUNNING_STATE_MSG;
  } else if (msg_id == TRV_RUNNING_STATE_MSG)
    Supla_Z2S_TRVInterface->setTRVPercentageKnown();

  if (Supla_Z2S_HvacBase->isHvacFlagForcedOffBySensor()) {

    log_i(
      "HvacFlagForcedOffBySensor set - ignoring message id: 0x%x, value 0x%x",
       msg_id, msg_value);
       
    if (msg_id == TRV_SYSTEM_MODE_MSG) 
      Supla_Z2S_TRVInterface->setTRVSystemMode(msg_value);

    if (msg_id == TRV_HEATING_SETPOINT_MSG) 
      Supla_Z2S_TRVInterface->setTRVTemperatureSetpoint(msg_value);  

    if (msg_id == TRV_RUNNING_STATE_MSG) {

      Supla_Z2S_TRVInterface->setTRVRunningState(msg_value);
      
      if (Supla_Z2S_TRVInterface->isOnOffOnly())
        Supla_Z2S_TRVInterface->setTRVOutput(msg_value * 100);
      else 
        Supla_Z2S_TRVInterface->setTRVOutput(msg_value);
    }
    
    return; //? 
  }

  switch (msg_id) {
    
    
    case TRV_HEATING_SETPOINT_MSG: {   //degrees*100

      if (Supla_Z2S_TRVInterface->inInitSequence()) {

        log_i("TRV_HEATING_SETPOINT_MSG(inInitSequence) %04d", msg_value);

        Supla_Z2S_TRVInterface->setTRVTemperatureSetpoint(msg_value);  

        return;      
      }

      if (Supla_Z2S_TRVInterface->inScheduleMode()) {

        log_i("TRV_HEATING_SETPOINT_MSG(inScheduleMode) %04d", msg_value);

        Supla_Z2S_TRVInterface->setTRVTemperatureSetpoint(msg_value);  

        return;      
      }

      if (Supla_Z2S_TRVInterface->isHvacWindowOpened()) {

        log_i("TRV_HEATING_SETPOINT_MSG(HvacWindowOpened) %04d", msg_value);

        Supla_Z2S_TRVInterface->setTRVTemperatureSetpoint(msg_value);
        return;
      }

      if (Supla_Z2S_HvacBase->isThermostatDisabled()) {

        log_i("TRV_HEATING_SETPOINT_MSG(HVAC_OFF_MODE) %04d", msg_value);

        Supla_Z2S_TRVInterface->setTRVTemperatureSetpoint(msg_value);
        return;
      }

      log_i("msgZ2SDeviceHvac - TRV_HEATING_SETPOINT_MSG: %04d", msg_value);
      log_i(
        "HVAC flags: 0x%x", Supla_Z2S_HvacBase->getChannel()->getHvacFlags());

      if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
            USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG)) {

        log_i(
          "Flag set - ignoring TRV_HEATING_SETPOINT_MSG: %04d\n\r"
            "Supla_Z2S_HvacBase->getTemperatureSetpointHeat %04d", 
            msg_value, Supla_Z2S_HvacBase->getTemperatureSetpointHeat());
        
        if (Supla_Z2S_TRVInterface->getChannelUserData2() == 0)
          Supla_Z2S_TRVInterface->clearChannelUserDataFlags(
            USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG, false);

        Supla_Z2S_TRVInterface->setTRVTemperatureSetpoint(msg_value);
        break;
      }
      Supla_Z2S_TRVInterface->setHvacTemperatureSetpoint(msg_value);
    } break;


    //0:off, 1:on
    case TRV_SYSTEM_MODE_MSG: { 

      log_i(
        "msgZ2SDeviceHvac - TRV_SYSTEM_MODE_MSG: 0x%x", msg_value);

      log_i(
        "HVAC flags: 0x%x", Supla_Z2S_HvacBase->getChannel()->getHvacFlags());

      switch (msg_value) {


        case 1: 
        
          if (Supla_Z2S_HvacBase->isThermostatDisabled()) 
            Supla_Z2S_HvacBase->setTargetMode(SUPLA_HVAC_MODE_CMD_TURN_ON);

          if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
                USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG))
            Supla_Z2S_TRVInterface->setChannelUserData2(0, false);  
        break;


        case 0: 
        
          if (!Supla_Z2S_HvacBase->isThermostatDisabled())
            Supla_Z2S_HvacBase->setTargetMode(SUPLA_HVAC_MODE_OFF, false); 
          
          Supla_Z2S_TRVInterface->clearRestoredTRVOutput();
          Supla_Z2S_TRVInterface->setOutputValueFromRemote(0);
          
          Supla_Z2S_TRVInterface->clearChannelUserDataFlags(
            USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG, false);
          Supla_Z2S_TRVInterface->setChannelUserData2(0, false);
        break;
      }
      
      Supla_Z2S_TRVInterface->setTRVSystemMode(msg_value);

    } break;


    //0:off, 1:on
    case TRV_SCHEDULE_MODE_ALT_MSG:
    case TRV_SCHEDULE_MODE_MSG: { 
    

      log_i(
        "msgZ2SDeviceHvac - TRV_SCHEDULE_MODE_MSG: 0x%x::0x%x", msg_id, 
        msg_value);

      switch (msg_value) {
   
        
        case 0: {

          if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
                USER_DATA_FLAG_TRV_IGNORE_NEXT_MSG))
            Supla_Z2S_TRVInterface->setChannelUserData2(0, false);  
        } break;
        
        
        //case 1:
        case 2:
        case 3:
        case 4: {

          if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
                USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE)) {
            
            if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
                USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL)) {
          
              log_i(
                "USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE & "
                "USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE_MANUAL");

              Supla_Z2S_HvacBase->handleAction(
                0, Supla::TOGGLE_MANUAL_WEEKLY_SCHEDULE_MODES);
            } 
            else {
              
              log_i("USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE");
              
              Supla_Z2S_HvacBase->setTargetMode(
                SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE, true); 
            }              
            Supla_Z2S_TRVInterface->turnOffTRVScheduleMode();
          } 
          else {

            Supla_Z2S_HvacBase->setTargetMode(SUPLA_HVAC_MODE_OFF, false); 
            Supla_Z2S_TRVInterface->setTRVSystemMode(0);
          }
        } break;


        case 1:
        case 5:
          Supla_Z2S_TRVInterface->turnOffTRVScheduleMode();
        break;
      }        
    } break;


    //0:idle, 1:heat
    case TRV_RUNNING_STATE_MSG: { 

      log_i("msgZ2SDeviceHvac - TRV_RUNNING_STATE_MSG: %02u", msg_value);
      
      Supla_Z2S_TRVInterface->setTRVRunningState(msg_value);
      
      if (Supla_Z2S_TRVInterface->isOnOffOnly())
        Supla_Z2S_TRVInterface->setTRVOutput(msg_value * 100);
      else 
        Supla_Z2S_TRVInterface->setTRVOutput(msg_value);
    } break;

    //degrees*100
    case TRV_LOCAL_TEMPERATURE_MSG: { 

      log_i(
        "msgZ2SDeviceHvac - TRV_LOCAL_TEMPERATURE_MSG: %04d", msg_value);
      
      Supla_Z2S_TRVInterface->setTRVLocalTemperature(msg_value);
    } break;


    //degrees*100
    case TRV_TEMPERATURE_CALIBRATION_MSG: { 

      log_i(
        "msgZ2SDeviceHvac - TRV_TEMPERATURE_CALIBRATION_MSG: %04d", msg_value);

      Supla_Z2S_TRVInterface->setTRVTemperatureCalibration(msg_value);

      
      if (Supla_Z2S_TRVInterface->checkChannelUserDataFlags(
            USER_DATA_FLAG_TRV_FIXED_CORRECTION)) {
          
        updateHvacFixedCalibrationTemperature(
          Supla_Z2S_TRVInterface->getZ2SChannelIndex(), msg_value, false);

        Supla_Z2S_TRVInterface->setFixedTemperatureCalibration(msg_value);
      }  
    } break; 


    //O == OK, 1 - low battery
    case TRV_LOW_BATTERY_MSG: { 

      log_i("msgZ2SDeviceHvac - TRV_LOW_BATTERY_MSG: 0x%x", msg_value);
    } break;


    case TRV_BATTERY_LEVEL_MSG: { 

      log_i("msgZ2SDeviceHvac - TRV_BATTERY_LEVEL_MSG: %02u", msg_value);
    } break;


    case TRV_CHILD_LOCK_MSG: { 

      log_i("msgZ2SDeviceHvac - TRV_CHILD_LOCK_MSG: 0x%x", msg_value);

      Supla_Z2S_TRVInterface->setTRVChildLock(msg_value);
    } break;


    case TRV_WINDOW_DETECT_MSG: { 

      log_i("msgZ2SDeviceHvac - WINDOW_DETECT_MSG: 0x%x", msg_value);
    } break;


    case TRV_ANTI_FREEZE_MSG: { 

      log_i("msgZ2SDeviceHvac - ANTI_FREEZE_MSG: 0x%x", msg_value);
    } break;


    case TRV_LIMESCALE_PROTECT_MSG: { 
      
      log_i("msgZ2SDeviceHvac - LIMESCALE_PROTECT_MSG: 0x%x", msg_value);
    } break;


    case TRV_TEMPERATURE_HYSTERESIS_MSG: { 
      
      log_i(
        "msgZ2SDeviceHvac - TRV_TEMPERATURE_HYSTERESIS_MSG: %04d", msg_value);

      Supla_Z2S_TRVInterface->setTRVTemperatureHysteresis(msg_value);
    } break;


    case TRV_SENSOR_TYPE_MSG: {

      log_i(
        "msgZ2SDeviceHvac - TRV_SENSOR_TYPE_MSG: 0x%x", msg_value);

      Supla_Z2S_TRVInterface->setTRVTemperatureSensorType(msg_value);
    } break;


    case TRV_SUNDAY_SCHEDULE_MSG: {

      log_i(
        "msgZ2SDeviceHvac - TRV_SUNDAY_SCHEDULE_MSG: 0x%x", msg_value);

      Supla_Z2S_TRVInterface->setReadyToSend(true);
    } break;


    default: 

      log_i("unknown message id: 0x%x, value 0x%x", msg_id, msg_value); 
    break;
  }
}
