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
#ifndef SRC_SUPLA_CONTROL_Z2S_VIRTUAL_RELAY_H_
#define SRC_SUPLA_CONTROL_Z2S_VIRTUAL_RELAY_H_

/*****************************************************************************/

#include <supla/control/relay.h>

#include "ZigbeeGateway.h"

#include "Z2S_common.h"
#include "Z2S_custom_actions_events.h"

/*****************************************************************************/

#define MAX_COMMAND_DATA_SIZE                                   0x0B 

#define Z2S_VIRTUAL_RELAY_FNC_NONE                              0x00

#define Z2S_VIRTUAL_RELAY_FNC_SONOFF_VALVE                      0x10
#define Z2S_VIRTUAL_RELAY_FNC_SONOFF_VALVE_PROGRAM              0x11
#define Z2S_VIRTUAL_RELAY_FNC_SONOFF_VALVE_PROGRAM_T            0x12
#define Z2S_VIRTUAL_RELAY_FNC_SONOFF_VALVE_PROGRAM_V            0x13

#define Z2S_VIRTUAL_RELAY_FNC_SONOFF_DUAL_VALVE_PROGRAM         0x18

#define Z2S_VIRTUAL_RELAY_FNC_SONOFF_SIREN                      0x19

#define Z2S_VIRTUAL_RELAY_FNC_IAS_WD_SILENT_ALARM               0x20
#define Z2S_VIRTUAL_RELAY_FNC_IAS_WD_LOUD_ALARM                 0x21

#define Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_SWITCH                 0x30
#define Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_MELODY                 0x31
#define Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_VOLUME                 0x32
#define Z2S_VIRTUAL_RELAY_FNC_MOES_ALARM_DURATION               0x33

#define Z2S_VIRTUAL_RELAY_FNC_GIEX_VALVE_MANUAL                 0x40
#define Z2S_VIRTUAL_RELAY_FNC_GIEX_VALVE_PROGRAM                0x41

#define Z2S_VIRTUAL_RELAY_FNC_PRESENCE_RELAY_STATE              0x50
#define Z2S_VIRTUAL_RELAY_FNC_PRESENCE_RELAY_MODE               0x51
#define Z2S_VIRTUAL_RELAY_FNC_PRESENCE_SENSOR_STATE_MODE        0x52

#define Z2S_VIRTUAL_RELAY_FNC_TUYA_DP_RELAY                     0x60
#define Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_SLOT                      0x61
#define Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_LEARNING_MODE             0x62

#define Z2S_VIRTUAL_RELAY_FNC_LUMI_ATTRIBUTE_U8                 0x70
#define Z2S_VIRTUAL_RELAY_FNC_LUMI_ATTRIBUTE_BOOL               0x71
#define Z2S_VIRTUAL_RELAY_FNC_LUMI_BUZZER_1_2                   0x72

#define Z2S_VIRTUAL_RELAY_FNC_IR_REMOTE_CONTROL                 0x80

/*****************************************************************************/

inline const uint32_t RELAY_FLAGS = 
  SUPLA_BIT_FUNC_CONTROLLINGTHEGATEWAYLOCK |
  SUPLA_BIT_FUNC_CONTROLLINGTHEGATE |
  SUPLA_BIT_FUNC_CONTROLLINGTHEGARAGEDOOR |
  SUPLA_BIT_FUNC_CONTROLLINGTHEDOORLOCK |
  SUPLA_BIT_FUNC_POWERSWITCH |
  SUPLA_BIT_FUNC_LIGHTSWITCH |
  SUPLA_BIT_FUNC_STAIRCASETIMER |
  SUPLA_BIT_FUNC_PUMPSWITCH |
  SUPLA_BIT_FUNC_HEATORCOLDSOURCESWITCH;

/*****************************************************************************/

void startLearnIRCode(uint16_t short_addr, uint8_t endpoint);

/*****************************************************************************/

void stopLearnIRCode(uint16_t short_addr, uint8_t endpoint);

/*****************************************************************************/

void sendLearnedIRCode(
  uint16_t short_addr, uint8_t endpoint, const char* base64_code);

/*****************************************************************************/

namespace Supla {
namespace Control {
class Z2S_VirtualRelay : public Relay, public Z2S_Core {

public:
  
  Z2S_VirtualRelay(uint8_t z2s_function = Z2S_VIRTUAL_RELAY_FNC_NONE);

  void  setZ2SFunction(uint8_t z2s_function);
  uint8_t getZ2SFunction();

  void onInit() override;
  void turnOn(_supla_int_t duration = 0) override;
  void turnOff(_supla_int_t duration = 0) override;
  void iterateAlways() override;
  bool iterateConnected() override;

  void startTimer(uint32_t timer_ms) {

    _timer_ms = timer_ms;
  }
  void stopTimer() {

    _timer_ms = 0;
  }
  void updateTimer(uint32_t timer_ms) {

    _timer_ms = timer_ms;
  }

  void handleAction(int event, int action) override;

  void Z2S_setOnOff(bool on_off_state);

  // Tuya RF cloner slot channel (Z2S_VIRTUAL_RELAY_FNC_TUYA_RF_SLOT)
  void Z2S_setRFLearningMode(bool learning_mode);
  bool Z2S_updateRFSlotState(uint8_t slot_state);

  void Z2S_setFunctionValueS8(int32_t z2s_function_value_S8);
  void Z2S_setFunctionValueU8(int32_t z2s_function_value_U8);
  void Z2S_setFunctionValueS32(int32_t z2s_function_value_S32);
  void Z2S_setFunctionValueU32(int32_t z2s_function_value_U32);

  void setAction(int32_t action) {
      
    _action = action; 
  }

  bool isOn() override;

  void ping();

 protected:

  uint8_t Z2S_decValueU8(uint8_t lower_limit, uint8_t upper_limit, uint8_t step = 1);
  uint8_t Z2S_incValueU8(uint8_t lower_limit, uint8_t upper_limit, uint8_t step = 1);

  uint32_t Z2S_decValueU32(uint32_t lower_limit, uint32_t upper_limit, uint32_t step);
  uint32_t Z2S_incValueU32(uint32_t lower_limit, uint32_t upper_limit, uint32_t step);


  bool state = false;

  uint8_t _z2s_function = Z2S_VIRTUAL_RELAY_FNC_NONE;
  
  int8_t  _z2s_function_value_S8 = INT8_MAX; //0x7F
  int32_t _z2s_function_value_S32 = INT32_MAX;
  uint8_t  _z2s_function_value_U8 = UINT8_MAX; //0xFF
  uint32_t _z2s_function_value_U32 = UINT32_MAX;

  bool _fresh_start = true;

  uint8_t _rf_flags = 0; // Tuya RF cloner: learning mode, saved, learn pending

  uint32_t _timer_ms = 0;
  int32_t _action = -1;

  uint32_t _last_ping_ms  = 0;
  uint32_t _last_seen_ms  = 0;
 
};

};  // namespace Control
};  // namespace Supla

/*****************************************************************************/

#endif  // SRC_SUPLA_CONTROL_Z2S_VIRTUAL_RELAY_H_