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

#ifndef Z2S_VIRTUAL_THERMOMETER_H_
#define Z2S_VIRTUAL_THERMOMETER_H_

#include <NetworkClient.h>
#include <ESPmDNS.h>

#include "virtual_thermometer_with_actions.h"

#include "Z2S_common.h"
#include "Z2S_value_restore.h"

#define MSINHOUR (60*60*1000)


namespace Supla {
namespace Sensor {
class Z2S_VirtualThermometer :
  public Supla::Sensor::VirtualThermometerWithActions, public Z2S_Core {
  
public:
    
  Z2S_VirtualThermometer(bool rwns_flag = false) 
    : Z2S_Core(this), _rwns_flag(rwns_flag) {}

  void setRWNSFlag(bool rwns_flag) {

    _rwns_flag = rwns_flag;
  }

  void Refresh() {
    
    _last_timeout_ms = millis();
    _restored_age.clear();
    clearValueRestored();
    channel.setStateOnline();
  }

  // Planned-restart snapshot (z2s_values_snapshot.cpp): the value and its
  // age. Sets the value only - no Refresh(), no ON_CHANGE listeners exist yet.
  void restoreValue(double val, uint32_t age_ms, bool online) {

    temperature = val;
    _last_timeout_ms = millis();
    _restored_age.set(age_ms);
    if (online)
      channel.setStateOnline();
    channel.setNewValue(getTemp());
  }

  // Age of the shown value: false = no value from the device yet
  bool getValueAgeMs(uint32_t &age_ms) {

    if (_restored_age.active) {
      age_ms = _restored_age.ageNow();
      return true;
    }
    uint32_t last_seen_ms = getZbDeviceLastSeenMs();
    if (last_seen_ms == 0)
      return false;
    age_ms = millis() - last_seen_ms;
    return true;
  }

  Z2S_RestoredAge *getRestoredAge() {

    return &_restored_age;
  }

  // The restored value turned out too old (clock checked later)
  void dropRestoredValue() {

    if (!_restored_age.active)
      return;
    temperature = TEMPERATURE_NOT_AVAILABLE;
    channel.setNewValue(getTemp());
    _restored_age.restored_age_ms = getTimeoutMs();  // offline at next check
    clearValueRestored();
  }

  void setTemperature(double val) {
    
    log_i("temperature = %f4.2", val);
    _forced_temperature = false;
    temperature = val;

    // channel.setNewValue(temperature);
    lastReadTime = 0;
    Refresh();
  }

  void setForcedTemperature(double val) {
    
    log_i("temperature = %f4.2", val);
    _forced_temperature = true;
    temperature = val;

    Refresh();
  }

  bool isForcedTemperature() {

    return _forced_temperature;
  }

  void iterateAlways() override {
    
    uint32_t millis_ms = millis();

    if (millis_ms - lastReadTime > refreshIntervalMs) {
      
      lastReadTime = millis_ms;
      channel.setNewValue(getTemp());

      if (checkChannelUserDataFlags(
            USER_DATA_FLAG_ENABLE_RESEND_TEMPERATURE))
        resendTemperatureHumidityValue(
          RTH_VALUE_TYPE_TEMPERATURE, channel.getValueDouble() * 100);
    }

    if (getTimeoutMs()) {
      
      uint32_t _zb_device_last_seen_ms = getZbDeviceLastSeenMs();
      
      if (_zb_device_last_seen_ms > _last_timeout_ms) {

        _last_timeout_ms = _zb_device_last_seen_ms;
        _restored_age.clear();
        channel.setStateOnline();
      }

      if ((millis_ms - _last_timeout_ms) > 
            _restored_age.remainingTimeout(getTimeoutMs())) {
      
        _last_timeout_ms = millis_ms;
        _restored_age.clear();
        clearValueRestored();

        if (_rwns_flag) 
          channel.setStateOfflineRemoteWakeupNotSupported();
        else
          channel.setStateOffline();
      }
    }
  }
    
 protected:

  bool     _rwns_flag;
  bool     _forced_temperature = false;

  uint32_t _last_timeout_ms = 0;

  Z2S_RestoredAge _restored_age;
};
};  // namespace Sensor
};  // namespace Supla

#endif  // Z2S_VIRTUAL_THERMOMETER_H_
