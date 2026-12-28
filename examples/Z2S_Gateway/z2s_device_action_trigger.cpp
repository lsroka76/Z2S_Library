#include "z2s_device_action_trigger.h"
#include <Z2S_new_element.h>

extern uint8_t _use_new_at_model;

/*****************************************************************************/

void initZ2SDeviceActionTrigger(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel) {
  
  if (_z2s_channel->user_data_flags & 
      USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0) {
    
    initZ2SDeviceActionTriggerV2(channel_index, _z2s_channel);
    return;
  }
  
  uint32_t debounce_time_ms = 100;

  if (_z2s_channel->model_id == Z2S_DEVICE_DESC_TUYA_SWITCH_4X3)
    debounce_time_ms = 1500;
  
  if (_z2s_channel->refresh_secs > 0)
    debounce_time_ms = _z2s_channel->refresh_secs;

  auto Supla_Z2S_ActionTrigger = new Supla::Control::VirtualRelaySceneSwitch(
    0xFF ^ SUPLA_BIT_FUNC_CONTROLLINGTHEROLLERSHUTTER, debounce_time_ms);

  Supla_Z2S_ActionTrigger->setZ2SChannel(channel_index, _z2s_channel);
  
  Supla_Z2S_ActionTrigger->getChannel()->setChannelNumber(
    _z2s_channel->Supla_channel);

  if (strlen(_z2s_channel->Supla_channel_name) > 0) 
    Supla_Z2S_ActionTrigger->setInitialCaption(
      _z2s_channel->Supla_channel_name);
  
  if (_z2s_channel->Supla_channel_func !=0) 
    Supla_Z2S_ActionTrigger->setDefaultFunction(
      _z2s_channel->Supla_channel_func);

  Supla_Z2S_ActionTrigger->setDefaultStateRestore();
}

/*****************************************************************************/

void initZ2SDeviceActionTriggerV2(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel, 
  Supla::Element *element) {

  uint32_t debounce_time_ms = 100;

  if (_z2s_channel->model_id == Z2S_DEVICE_DESC_TUYA_SWITCH_4X3)
    debounce_time_ms = 1500;
  
  if (_z2s_channel->debounce_ms > 0)
    debounce_time_ms = _z2s_channel->debounce_ms;
  else
    _z2s_channel->debounce_ms = debounce_time_ms;

  _z2s_channel->virtual_button_data.button_last_seen_ms = 0;
  _z2s_channel->virtual_button_data.button_last_value = -1;

  Supla::Control::LocalActionTrigger *Supla_Z2S_ActionTrigger = nullptr;

  if (element) {

    Supla_Z2S_ActionTrigger = static_cast<
      Supla::Control::LocalActionTrigger *>(element);
  }
  else {

    Supla_Z2S_ActionTrigger = new Supla::Control::LocalActionTrigger();

    Supla_Z2S_ActionTrigger->setZ2SChannel(channel_index, _z2s_channel);
  
    Supla_Z2S_ActionTrigger->getChannel()->setChannelNumber(
      _z2s_channel->Supla_channel);

    Supla_Z2S_ActionTrigger->setInitialCaption(_z2s_channel->Supla_channel_name);
  
    Supla_Z2S_ActionTrigger->getChannel()->setActionTriggerCaps(
      _z2s_channel->virtual_button_data.button_flags);
  }
}

/*****************************************************************************/

void addZ2SDeviceActionTrigger(
  zbg_device_params_t *device, uint8_t free_slot, int8_t sub_id, 
  const char *name, uint32_t func) {

  if (_use_new_at_model) {
  
    log_i("Z2S_USE_NEW_AT_MODEL ACTIVE - adding button(s) as AT!");
    
    addZ2SDeviceActionTriggerV2(device, free_slot, sub_id, name, func);
    return;
  }

  auto Supla_Z2S_ActionTrigger =
    Z2S_newElement<Supla::Control::VirtualRelaySceneSwitch>(
    0xFF ^ SUPLA_BIT_FUNC_CONTROLLINGTHEROLLERSHUTTER);

  if (name == nullptr)
    name = (char*)default_at_name;
  
  Supla_Z2S_ActionTrigger->setInitialCaption(name);
  
  if (func !=0) 
    Supla_Z2S_ActionTrigger->setDefaultFunction(func);
  
  Z2S_setChannelData(
      Supla_Z2S_ActionTrigger->getZ2SCorePtr(), device, free_slot,
      Supla_Z2S_ActionTrigger->getChannelNumber(),
      SUPLA_CHANNELTYPE_ACTIONTRIGGER, sub_id, name, func);

  Supla_Z2S_ActionTrigger->setDefaultStateRestore();

  Supla_Z2S_ActionTrigger->getChannel()->setSubDeviceId(
    device->zb_device_id + 1);
  Supla_Z2S_ActionTrigger->getChannel()->setFlag(
    SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);

  Supla_Z2S_ActionTrigger->onLoadConfig(&SuplaDevice);
  Supla_Z2S_ActionTrigger->onInit();

  if (!Supla::Storage::IsStateStorageValid())
    Supla::Storage::WriteStateStorage();

  Supla::Storage::ConfigInstance()->commit();
}

/*****************************************************************************/

bool updateExistingZ2SDeviceActionTriggerV2(
  zbg_device_params_t *device, int8_t sub_id) {

  if (!_use_new_at_model) {
    return false;
  }

  virtual_button_data_t virtual_button_data = {};
  if (!getVirtualButtonNumber(
        virtual_button_data, device->endpoint, device->cluster_id,
        device->model_id, sub_id)) {
    return false;
  }

  Supla::Element *element = Z2S_findZ2SElementV2(
    device->short_addr, device->endpoint, device->cluster_id,
    SUPLA_CHANNELTYPE_ACTIONTRIGGER, 0x40 + virtual_button_data.button_id,
    USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0);

  if (element == nullptr) {
    return false;
  }

  auto Supla_Z2S_ActionTrigger =
    static_cast<Supla::Control::LocalActionTrigger *>(element);

  uint32_t button_flags = Supla_Z2S_ActionTrigger->getButtonFlags();

  log_i(
    "AT channel found at slot %02u, virtual button flags %08x",
    Supla_Z2S_ActionTrigger->getZ2SChannelIndex(), button_flags);

  uint32_t new_flags =
    button_flags | virtual_button_data.button_action_trigger_flag;

  if (new_flags != button_flags) {
    Supla_Z2S_ActionTrigger->getChannel()->setActionTriggerCaps(new_flags);
    Supla_Z2S_ActionTrigger->setButtonFlags(new_flags);
  }
  return true;
}

/*****************************************************************************/

void addZ2SDeviceActionTriggerV2(
  zbg_device_params_t *device, uint8_t free_slot, int8_t sub_id,
  const char *name, uint32_t func) {

  if (updateExistingZ2SDeviceActionTriggerV2(device, sub_id)) {
    return;
  }

  log_i("no AT channel found - registering new one!");

  virtual_button_data_t virtual_button_data = {};
  auto Supla_Z2S_ActionTrigger =
    Z2S_newElement<Supla::Control::LocalActionTrigger>();

  if (getVirtualButtonNumber(
        virtual_button_data, device->endpoint, device->cluster_id,
        device->model_id, sub_id)) {

    Supla_Z2S_ActionTrigger->getChannel()->setActionTriggerCaps(
      virtual_button_data.button_action_trigger_flag);

    Supla_Z2S_ActionTrigger->setInitialCaption(
      virtual_button_data.button_action_trigger_name);
  }

  Z2S_setChannelData(
    Supla_Z2S_ActionTrigger->getZ2SCorePtr(), device, free_slot,
    Supla_Z2S_ActionTrigger->getChannelNumber(),
    SUPLA_CHANNELTYPE_ACTIONTRIGGER, 0x40 + virtual_button_data.button_id,
    virtual_button_data.button_action_trigger_name, func);

  Supla_Z2S_ActionTrigger->setButtonFlags(
    virtual_button_data.button_action_trigger_flag);
  Supla_Z2S_ActionTrigger->setChannelUserDataFlags(
    USER_DATA_FLAG_ACTION_TRIGGER_VERSION_2_0, true);

  initZ2SDeviceActionTriggerV2(
    free_slot, Supla_Z2S_ActionTrigger->getZ2SChannel(),
    Supla_Z2S_ActionTrigger->getZ2SElementPtr());

  Supla_Z2S_ActionTrigger->getChannel()->setSubDeviceId(
    device->zb_device_id + 1);
  Supla_Z2S_ActionTrigger->getChannel()->setFlag(
    SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);

  Supla_Z2S_ActionTrigger->onLoadConfig(&SuplaDevice);
  Supla_Z2S_ActionTrigger->onInit();

  if (!Supla::Storage::IsStateStorageValid())
    Supla::Storage::WriteStateStorage();

  Supla::Storage::ConfigInstance()->commit();
}

/*****************************************************************************/

void msgZ2SDeviceActionTrigger(Supla::Element *element) {
    
  auto Supla_Z2S_ActionTrigger = static_cast<
    Supla::Control::VirtualRelaySceneSwitch *>(element);

  Supla_Z2S_ActionTrigger->setZbDeviceLastSeenMs(millis());
    
  Supla_Z2S_ActionTrigger->toggle();
}

/*****************************************************************************/

void msgZ2SDeviceActionTriggerV2(
  Supla::Element* element, bool isActionTriggerV2, int8_t sub_id, 
  uint8_t hold_start) {

  
  if (!isActionTriggerV2) {

    msgZ2SDeviceActionTrigger(element);
    return;
  }
  
  auto Supla_Z2S_ActionTrigger = static_cast<
    Supla::Control::LocalActionTrigger *>(element);

  Supla_Z2S_ActionTrigger->setZbDeviceLastSeenMs(millis());

  virtual_button_data_t virtual_button_data = {};

  uint32_t millis_ms = millis();

  if ((millis_ms - Supla_Z2S_ActionTrigger->getButtonLastSeenMs()) < 
      Supla_Z2S_ActionTrigger->getDebounceMs()) 
    return;
  else
    Supla_Z2S_ActionTrigger->setButtonLastSeenMs(millis_ms);

  if (getVirtualButtonNumber(
        virtual_button_data, Supla_Z2S_ActionTrigger->getChannelEndpoint(), 
        Supla_Z2S_ActionTrigger->getChannelClusterId(), 
        Supla_Z2S_ActionTrigger->getChannelModelId(), sub_id)) {

    if (hold_start < 2)
      Supla_Z2S_ActionTrigger->setAction(virtual_button_data.button_action_id);
      
    if (hold_start == 1) {

      uint32_t action_trigger_hold_ms = 
        Supla_Z2S_ActionTrigger->getActionTriggerHoldMs() ?
        Supla_Z2S_ActionTrigger->getActionTriggerHoldMs() : 400;

      Supla_Z2S_ActionTrigger->setHoldMs(action_trigger_hold_ms);
    }
    if ((hold_start % 2) == 0)
      Supla_Z2S_ActionTrigger->setHoldMs(0);
  }
}

/*****************************************************************************/

bool getVirtualButtonNumber(
  virtual_button_data_t &virtual_button_data, uint8_t endpoint_id, 
  uint16_t cluster_id, uint32_t model_id, int8_t sub_id) {

  virtual_button_data = {};

  switch (endpoint_id) {


    case 1:
      virtual_button_data.button_action_trigger_name = "BUTTON 1";
    break;


  case 2:
      virtual_button_data.button_action_trigger_name = "BUTTON 2";
    break;


  case 3:
      virtual_button_data.button_action_trigger_name = "BUTTON 3";
    break;


  case 4:
      virtual_button_data.button_action_trigger_name = "BUTTON 4";
    break;


  case 5:
      virtual_button_data.button_action_trigger_name = "BUTTON 5";
    break;


  case 6:
      virtual_button_data.button_action_trigger_name = "BUTTON 6";
    break;


  default:
      virtual_button_data.button_action_trigger_name = "BUTTON";
    break;
  }

  switch (model_id) {


    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_5F:
    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_3F:
    case Z2S_DEVICE_DESC_TUYA_SMART_BUTTON_2F: 
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;

        
        case TUYA_CUSTOM_CMD_BUTTON_ROTATE_RIGHT_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_ROTATE_LEFT_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x5;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x5;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return false;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB20:
    case Z2S_DEVICE_DESC_LIVARNO_DIMMER_SWITCH_FB21:
    
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case LIVARNO_DIMMER_SWITCH_ON_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER ON";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_OFF_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER OFF";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_DIM_UP_PRESSED_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_DIM_UP_HOLD_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_DIM_UP_LONG_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_DIM_DOWN_PRESSED_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_DIM_DOWN_HOLD_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        case LIVARNO_DIMMER_SWITCH_DIM_DOWN_LONG_PRESSED_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;



    case Z2S_DEVICE_DESC_TUYA_SWITCH_4X3:
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_HELD_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_TUYA_EF00_SWITCH_2X3:

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case TUYA_CUSTOM_CMD_BUTTON_1_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "BUTTON 1";
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_1_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "BUTTON 1";
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_1_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "BUTTON 1";
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_2_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "BUTTON 2";
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_2_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "BUTTON 2";
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_2_HELD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "BUTTON 2";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      }
    break;


    case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON:
    
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_BUTTON_1_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_2_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_3_PRESSED_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "LEFT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_3_HELD_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "LEFT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_4_PRESSED_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "RIGHT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_4_HELD_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "RIGHT";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_IKEA_SMART_BUTTON_2F:  

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_BUTTON_1_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_1_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_2_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BUTTON_2_HELD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2489:  

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_BILRESA_ON_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_ON_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_ON_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "ON";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_OFF_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_OFF_HELD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_OFF_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "OFF";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_IKEA_BILRESA_BUTTON_E2490:  

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_BILRESA_WHEEL_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "WHEEL";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_WHEEL_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "WHEEL";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_WHEEL_TRIPLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "WHEEL";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_RIGHT_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          virtual_button_data.button_action_trigger_name = "WHEEL";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_BILRESA_WHEEL_ROTATE_LEFT_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x5;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x5;
          virtual_button_data.button_action_trigger_name = "WHEEL";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_TRADFRI_REMOTE: {

      int8_t eff_sid = (sub_id == NO_CUSTOM_CMD_SID)
        ? IKEA_CUSTOM_CMD_TRADFRI_REMOTE_TOGGLE_PRESSED_SID
        : sub_id;

      if (eff_sid < 0 || 
          eff_sid > IKEA_CUSTOM_CMD_TRADFRI_REMOTE_RIGHT_HELD_SID) {
        
        log_e(
          "unknown combination: model id = 0x%04X, sub id = 0x%02X",
          model_id, sub_id);
        return false;
      }

      static constexpr const char *tradfri_btns[5] = {
        "TOGGLE", "UP", "DOWN", "LEFT", "RIGHT"
      };

      virtual_button_data.button_id = (eff_sid / 2) + 1;
      virtual_button_data.button_action_trigger_name =
        tradfri_btns[eff_sid / 2];

      if ((eff_sid & 1) == 0) {
        virtual_button_data.button_action_trigger_flag =
          SUPLA_ACTION_CAP_SHORT_PRESS_x1;
        virtual_button_data.button_action_id =
          Supla::SEND_AT_SHORT_PRESS_x1;
      } else {
        virtual_button_data.button_action_trigger_flag =
          SUPLA_ACTION_CAP_HOLD;
        virtual_button_data.button_action_id =
          Supla::SEND_AT_HOLD;
      }
      return true;
    } break;


    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_1:        
    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_1: 

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_PLAY_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "PLAY";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_UP_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "VOLUME UP";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_VOLUME_DOWN_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "VOLUME DOWN";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_NEXT_TRACK_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "NEXT TRACK";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_PREV_TRACK_SID: {

          virtual_button_data.button_id = 5;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "PREV TRACK";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_2:   
    
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_PRESSED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_SHORT_RELEASED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_HELD_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_LONG_RELEASED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


       
    case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_1:              

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;

        //case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_SHORT_RELEASED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_LONG_RELEASED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOT_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DOT";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;
          

    case Z2S_DEVICE_DESC_IKEA_SYMFONISK_GEN_2_3:                   

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_PRESSED_SID: {

          virtual_button_data.button_id = 7;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_SHORT_RELEASED_SID: {

          virtual_button_data.button_id = 7;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_HELD_SID: {

          virtual_button_data.button_id = 7;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_LONG_RELEASED_SID: {

          virtual_button_data.button_id = 7;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 7;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_IKEA_SOMRIG_BUTTON_2:         

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;

        //case NO_CUSTOM_CMD_SID:
        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_SHORT_RELEASED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_HELD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_LONG_RELEASED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        case IKEA_CUSTOM_CMD_SYMFONISK_DOTS_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DOTS";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;
   

    case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_3F:       
    
      switch (sub_id) {

        
        case NO_CUSTOM_CMD_SID:
        case TUYA_CUSTOM_CMD_BUTTON_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case TUYA_CUSTOM_CMD_BUTTON_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_SONOFF_SMART_BUTTON_4X4F:            

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case CUSTOM_CMD_BUTTON_PRESSED_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case CUSTOM_CMD_BUTTON_HELD_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;


        case CUSTOM_CMD_BUTTON_TRIPLE_PRESSED_SID: {

          virtual_button_data.button_id = endpoint_id;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_ADEO_IAS_ACE_SMART_BUTTON_4F:
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case IAS_ACE_ARM_CMD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "ARM";
          return true;
        } break;


        case IAS_ACE_PANIC_CMD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "PANIC";
          return true;
        } break;


        case IAS_ACE_2_CMD_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "2";
          return true;
        } break;


        case IAS_ACE_3_CMD_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "3";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;
  

    case Z2S_DEVICE_DESC_ADEO_SMART_BUTTON_3F: 
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case ADEO_CUSTOM_CMD_BUTTON_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case ADEO_CUSTOM_CMD_BUTTON_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case ADEO_CUSTOM_CMD_BUTTON_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;
     

    //case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH:        
    //case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_1:         
    case Z2S_DEVICE_DESC_PHILIPS_HUE_DIMMER_SWITCH_2: 
    
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case PHILIPS_HUE_DIMMER_SWITCH_ON_PRESS_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER ON";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_ON_PRESS_RELEASE_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DIMMER ON";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_ON_HOLD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DIMMER ON";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_ON_HOLD_RELEASE_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DIMMER ON";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_UP_PRESS_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_UP_PRESS_RELEASE_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_UP_HOLD_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_UP_HOLD_RELEASE_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DIMMER UP";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_DOWN_PRESS_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_DOWN_PRESS_RELEASE_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_DOWN_HOLD_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_DOWN_HOLD_RELEASE_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DIMMER DOWN";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_OFF_PRESS_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER OFF";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_OFF_PRESS_RELEASE_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DIMMER OFF";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_OFF_HOLD_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          virtual_button_data.button_action_trigger_name = "DIMMER OFF";
          return true;
        } break;


        case PHILIPS_HUE_DIMMER_SWITCH_OFF_HOLD_RELEASE_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "DIMMER OFF";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_ADEO_ENKI_REMOTE_CONTROL: 
    
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case ADEO_ENKI_REMOTE_CONTROL_ON_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "REMOTE ON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_OFF_PRESSED_SID: {

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "REMOTE OFF";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_UP_PRESSED_SID: {

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "REMOTE UP";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_DOWN_PRESSED_SID: {

          virtual_button_data.button_id = 4;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "REMOTE DOWN";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_ROUND_WUP_PRESSED_SID: {

          virtual_button_data.button_id = 5;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "DIMMER BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_ROUND_WDOWN_PRESSED_SID: {

          virtual_button_data.button_id = 5;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "DIMMER BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_ROUND_CUP_PRESSED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "COLOR BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_ROUND_CDOWN_PRESSED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          virtual_button_data.button_action_trigger_name = "COLOR BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_ROUND_CLEFT_PRESSED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          virtual_button_data.button_action_trigger_name = "COLOR BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_ROUND_CRIGHT_PRESSED_SID: {

          virtual_button_data.button_id = 6;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          virtual_button_data.button_action_trigger_name = "COLOR BUTTON";
          return true;
        } break;

        case ADEO_ENKI_REMOTE_CONTROL_SCENE_1_PRESSED_SID: {

          virtual_button_data.button_id = 7;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "SCENE 1 BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_SCENE_2_PRESSED_SID: {

          virtual_button_data.button_id = 8;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "SCENE 2 BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_SCENE_3_PRESSED_SID: {

          virtual_button_data.button_id = 9;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "SCENE 3 BUTTON";
          return true;
        } break;


        case ADEO_ENKI_REMOTE_CONTROL_SCENE_4_PRESSED_SID: {

          virtual_button_data.button_id = 10;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          virtual_button_data.button_action_trigger_name = "SCENE 4 BUTTON";
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return 0;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_1F: 
    case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_2F: 
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return false;
        } break;
      }
    break;


    // one action trigger per rocker (left, right, both), x1 and x2 each
    case Z2S_DEVICE_DESC_LUMI_DOUBLE_SWITCH: {

      bool is_double = false;

      switch (sub_id) {


        case LUMI_DOUBLE_SWITCH_LEFT_DOUBLE_PRESSED_SID:
          is_double = true;
          [[fallthrough]];
        case LUMI_DOUBLE_SWITCH_LEFT_PRESSED_SID:

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_name = "LEFT BUTTON";
        break;


        case LUMI_DOUBLE_SWITCH_RIGHT_DOUBLE_PRESSED_SID:
          is_double = true;
          [[fallthrough]];
        case LUMI_DOUBLE_SWITCH_RIGHT_PRESSED_SID:

          virtual_button_data.button_id = 2;
          virtual_button_data.button_action_trigger_name = "RIGHT BUTTON";
        break;


        case LUMI_DOUBLE_SWITCH_BOTH_DOUBLE_PRESSED_SID:
          is_double = true;
          [[fallthrough]];
        case LUMI_DOUBLE_SWITCH_BOTH_PRESSED_SID:

          virtual_button_data.button_id = 3;
          virtual_button_data.button_action_trigger_name = "BOTH BUTTONS";
        break;


        default: // relay sub ids also come here at pairing
          return false;
      }

      virtual_button_data.button_action_trigger_flag = is_double ?
        SUPLA_ACTION_CAP_SHORT_PRESS_x2 : SUPLA_ACTION_CAP_SHORT_PRESS_x1;
      virtual_button_data.button_action_id = is_double ?
        Supla::SEND_AT_SHORT_PRESS_x2 : Supla::SEND_AT_SHORT_PRESS_x1;
      return true;
    } break;


    case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_5F_WXKG12LM: 
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case LUMI_SMART_BUTTON_5F_WXKG12LM_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case LUMI_SMART_BUTTON_5F_WXKG12LM_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case LUMI_SMART_BUTTON_5F_WXKG12LM_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;

        
        case LUMI_SMART_BUTTON_5F_WXKG12LM_RELEASED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          return true;
        } break;


        case LUMI_SMART_BUTTON_5F_WXKG12LM_SHAKED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x5;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x5;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return false;
        } break;
      } 
    break;


    // one action trigger per endpoint: left, right, both
    case Z2S_DEVICE_DESC_LUMI_REMOTE_2G_WXKG17LM: {

      virtual_button_data.button_id = 1;
      virtual_button_data.button_action_trigger_name =
        (endpoint_id == 1) ? "LEFT BUTTON" :
        (endpoint_id == 2) ? "RIGHT BUTTON" : "BOTH BUTTONS";

      switch (sub_id) {


        case NO_CUSTOM_CMD_SID: // battery and report lookups
        case LUMI_REMOTE_2G_WXKG17LM_PRESSED_SID: {

          virtual_button_data.button_action_trigger_flag =
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id =
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case LUMI_REMOTE_2G_WXKG17LM_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_action_trigger_flag =
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id =
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case LUMI_REMOTE_2G_WXKG17LM_HELD_SID: {

          virtual_button_data.button_action_trigger_flag =
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id =
            Supla::SEND_AT_HOLD;
          return true;
        } break;


        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X",
            model_id, sub_id);
          return false;
        } break;
      }
    } break;


    case Z2S_DEVICE_DESC_LUMI_SMART_BUTTON_6F_WXKG11LM: 
        
      switch (sub_id) {


        case NO_CUSTOM_CMD_SID:
        case LUMI_SMART_BUTTON_6F_WXKG11LM_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x1;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x1;
          return true;
        } break;


        case LUMI_SMART_BUTTON_6F_WXKG11LM_DOUBLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x2;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x2;
          return true;
        } break;


        case LUMI_SMART_BUTTON_6F_WXKG11LM_TRIPLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x3;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x3;
          return true;
        } break;


        case LUMI_SMART_BUTTON_6F_WXKG11LM_QUADRUPLE_PRESSED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x4;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x4;
          return true;
        } break;


        case LUMI_SMART_BUTTON_6F_WXKG11LM_HELD_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_HOLD;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_HOLD;
          return true;
        } break;

        
        case LUMI_SMART_BUTTON_6F_WXKG11LM_RELEASED_SID: {

          virtual_button_data.button_id = 1;
          virtual_button_data.button_action_trigger_flag = 
            SUPLA_ACTION_CAP_SHORT_PRESS_x5;
          virtual_button_data.button_action_id = 
            Supla::SEND_AT_SHORT_PRESS_x5;
          return true;
        } break;
        

        default: {

          log_e(
            "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
            model_id, sub_id);
          return false;
        } break;
      } 
    break;


    case Z2S_DEVICE_DESC_EGLO_99099: {

      uint8_t eff_sid = (sub_id == NO_CUSTOM_CMD_SID) ? 0x00 : sub_id;

      if (eff_sid > 0x38) {
        
        log_e(
          "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
          model_id, sub_id);
        
        return false;
      }

      struct EgloBtnGroupDesc {
        uint8_t start_sid;
        uint8_t count;      // 3 = PRESSED only (G1..G3), 6 = PRESSED + HELD (G1..G3)
        uint8_t button_id;
        const char *name;
      };

      static const EgloBtnGroupDesc eglo_btns[] = {
        { 0x00, 3,  1, "ON" },
        { 0x03, 3,  2, "OFF" },
        { 0x06, 6,  3, "COLOR RED" },
        { 0x0C, 6,  4, "COLOR GREEN" },
        { 0x12, 6,  5, "COLOR BLUE" },
        { 0x18, 3,  6, "COLOR CHANGE" },
        { 0x1B, 6,  7, "CANDLE MODE" },
        { 0x21, 3,  8, "BRIGHTNESS UP" },
        { 0x24, 3,  9, "BRIGHTNESS DOWN" },
        { 0x27, 3, 10, "COLOR TEMP UP" },
        { 0x2A, 3, 11, "COLOR TEMP DOWN" },
        { 0x2D, 6, 12, "FAVOURITE 1" },
        { 0x33, 6, 13, "FAVOURITE 2" }
      };

      for (const auto &b : eglo_btns) {
    
        if (eff_sid >= b.start_sid && eff_sid < (b.start_sid + b.count)) {

          uint8_t offset = eff_sid - b.start_sid;
          uint8_t group  = (b.count == 6) ? (offset / 2) : offset;
          bool is_held   = (b.count == 6) && ((offset % 2) == 1);

          virtual_button_data.button_id = b.button_id;
          virtual_button_data.button_action_trigger_name = b.name;
      
          if (!is_held) {
            
            if (group == 0) {
            
              virtual_button_data.button_action_trigger_flag = 
                SUPLA_ACTION_CAP_SHORT_PRESS_x1;
              virtual_button_data.button_action_id = 
                Supla::SEND_AT_SHORT_PRESS_x1;
            } 
            else if (group == 1) {
            
              virtual_button_data.button_action_trigger_flag = 
                SUPLA_ACTION_CAP_SHORT_PRESS_x2;
              virtual_button_data.button_action_id  = 
                Supla::SEND_AT_SHORT_PRESS_x2;
            } 
            else {
          
              virtual_button_data.button_action_trigger_flag = 
                SUPLA_ACTION_CAP_SHORT_PRESS_x3;
              virtual_button_data.button_action_id = 
                Supla::SEND_AT_SHORT_PRESS_x3;
            }
          } 
          else {
            
            if (group == 0) {
              
              virtual_button_data.button_action_trigger_flag = 
                SUPLA_ACTION_CAP_TOGGLE_x1;
              virtual_button_data.button_action_id =  
                Supla::SEND_AT_TOGGLE_x1;
            } 
            else if (group == 1) {
            
              virtual_button_data.button_action_trigger_flag = 
                SUPLA_ACTION_CAP_TOGGLE_x2;
              virtual_button_data.button_action_id = 
                Supla::SEND_AT_TOGGLE_x2;
            } 
            else {
          
              virtual_button_data.button_action_trigger_flag = 
                SUPLA_ACTION_CAP_TOGGLE_x3;
              virtual_button_data.button_action_id = 
                Supla::SEND_AT_TOGGLE_x3;
            }
          }
          return true;
        }
      }
      return false;
    } break;


    default: {

      log_e(
        "unknown combination: model id = 0x%04X, sub id = 0x%02X", 
        model_id, sub_id);
      
      return false;
    } break;
  }
}
