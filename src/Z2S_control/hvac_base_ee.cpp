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

#include <supla/clock/clock.h>
#include <Z2S_custom_actions_events.h>
#include "hvac_base_ee.h"
#include "Z2S_trv_interface.h"

using Supla::Control::HvacBaseEE;

HvacBaseEE::HvacBaseEE(
  Supla::Control::OutputInterface *primaryOutput,
  Supla::Control::OutputInterface *secondaryOutput,
  int channelNumber) 
    : HvacBase(primaryOutput, secondaryOutput, channelNumber), 
      primaryOutputEE(primaryOutput) {}

HvacBaseEE::~HvacBaseEE() {}

int32_t HvacBaseEE::handleNewValueFromServer(
  TSD_SuplaChannelNewValue *newValue)
{
  
  int32_t handleNewValueFromServer_result = 
    HvacBase::handleNewValueFromServer(newValue);
  
  return handleNewValueFromServer_result; 
}

Supla::Control::OutputInterface *HvacBaseEE::getPrimaryOutputEE() {

  return primaryOutputEE;
}

void HvacBaseEE::setPrimaryOutputEE(Supla::Control::OutputInterface *output) {

  primaryOutputEE = output;
}

// Without a clock the SDK runs program 1 from 30 s after the start, whatever the
// schedule says (and turns the thermostat off when program 1 is empty). Keep
// the last setpoint until the clock is set. The window sensor still works.
void HvacBaseEE::iterateAlways() {

  if (isWeeklyScheduleEnabled() && !Supla::Clock::IsReady()) {

    updateChannelState();  // heating state

    // The window sensor works without a clock. The flag is also saved with the
    // channel state, so it can be out of date after a restart.
    bool window_open = false;
    int16_t sensor_channel = getBinarySensorChannelNo();
    if ((sensor_channel >= 0) && (sensor_channel != getChannelNumber())) {

      auto sensor =
        Supla::Element::getElementByChannelNumber(sensor_channel);
      window_open = sensor && sensor->getChannel() &&
                    sensor->getChannel()->isStateOnline() &&
                    !sensor->getChannel()->getValueBool();
    }
    getChannel()->setHvacFlagForcedOffBySensor(window_open);

    if (millis() > 30000)
      setWeeklyScheduleClockError(true);
    return;
  }

  HvacBase::iterateAlways();
}

void HvacBaseEE::handleAction(int event, int action) {
  (void)(event);
  switch (action) {
  

    case Z2S_SUPLA_ACTION_TURN_ON_MAX_TEMPERATURE:

      applyNewRuntimeSettings(
        SUPLA_HVAC_MODE_HEAT, getDefaultTemperatureRoomMax(), 0, 0);
    break;


    case Z2S_SUPLA_ACTION_TURN_ON_MIN_TEMPERATURE:

      applyNewRuntimeSettings(
        SUPLA_HVAC_MODE_HEAT, getDefaultTemperatureRoomMin(), 0, 0);
    break;


    case Z2S_SUPLA_ACTION_TURN_OFF_BACKLIGHT: {

      auto Supla_Z2S_TRVInterface = static_cast<
        Supla::Control::Z2S_TRVInterface *>(primaryOutputEE);
      
      Supla_Z2S_TRVInterface->sendTRVBacklight(0);
    } break;

    case Z2S_SUPLA_ACTION_TURN_ON_BACKLIGHT: {

      auto Supla_Z2S_TRVInterface = static_cast<
        Supla::Control::Z2S_TRVInterface *>(primaryOutputEE);
      
      Supla_Z2S_TRVInterface->sendTRVBacklight(3);
    } break;


    case Z2S_SUPLA_ACTION_TURN_ON_CHILD_LOCK: {

      setLocalUILock((LocalUILock)1);
      
      auto Supla_Z2S_TRVInterface = static_cast<
        Supla::Control::Z2S_TRVInterface *>(primaryOutputEE);
      
      Supla_Z2S_TRVInterface->sendTRVChildLock(1);
    } break;


    case Z2S_SUPLA_ACTION_TURN_OFF_CHILD_LOCK: {

      setLocalUILock((LocalUILock)0);
      
      auto Supla_Z2S_TRVInterface = static_cast<
        Supla::Control::Z2S_TRVInterface *>(primaryOutputEE);
      
      Supla_Z2S_TRVInterface->sendTRVChildLock(0);
    } break;


    default:

      HvacBase::handleAction(event, action);
    break;
  }
}