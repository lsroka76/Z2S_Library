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

#ifndef Z2S_VIRTUAL_BINARY_H_
#define Z2S_VIRTUAL_BINARY_H_

#include <supla/sensor/virtual_binary.h>

namespace Supla {
namespace Sensor {
class Z2S_VirtualBinary : public Supla::Sensor::VirtualBinary, 
  public Z2S_Core {
  
public:
    
  Z2S_VirtualBinary(bool keepStateInStorage = false, bool rwns_flag = false) 
    : VirtualBinary(keepStateInStorage),  Z2S_Core(this), 
    _rwns_flag(rwns_flag) {

    }

  void setRWNSFlag(bool rwns_flag) {

    _rwns_flag = rwns_flag;    
  }
  
  void Refresh() {
    
    _last_timeout_ms = millis();
    channel.setStateOnline();
  }

  // Raw channel value. Prefer setActive() - it picks the polarity that
  // matches the channel function.
  void extSet() {

    state = true;
    _last_set_ms = millis();
    _last_clear_ms = 0;
  }

  void extClear() {

    state = false;
    _last_set_ms = 0;
    _last_clear_ms = millis();
  }

  // Supla functions added in protocol 27/29 (flood, motion, binary, smoke,
  // CO, gas) show value 1 as "active". The older binary functions (opening
  // sensors, no liquid, hotel card, alarm armament, mail) keep the original
  // gateway mapping: active (alarm / open) = 0, idle (closed) = 1.
  static bool isActiveHighFunction(uint32_t channel_function) {

    switch (channel_function) {

      case SUPLA_CHANNELFNC_FLOOD_SENSOR:
      case SUPLA_CHANNELFNC_MOTION_SENSOR:
      case SUPLA_CHANNELFNC_BINARY_SENSOR:
#ifdef SUPLA_CHANNELFNC_SMOKE_SENSOR
      case SUPLA_CHANNELFNC_SMOKE_SENSOR:
      case SUPLA_CHANNELFNC_CARBON_MONOXIDE_SENSOR:
      case SUPLA_CHANNELFNC_GAS_SENSOR:
#endif
        return true;

      default:
        return false;
    }
  }

  bool isActiveHigh() {

    return _fixed_active_high ||
           isActiveHighFunction(channel.getDefaultFunction());
  }

  // Channels whose value has always been 1 = active (Tuya gas / CO alarms),
  // whatever the Supla function - set before the first report.
  void setFixedActiveHigh(bool fixed_active_high) {

    _fixed_active_high = fixed_active_high;
  }

  // active = alarm / open / motion / occupancy - as reported by the device
  void setActive(bool active) {

    if (active == isActiveHigh())
      extSet();
    else
      extClear();

    _last_active_ms = active ? millis() : 0;
  }

  bool isActive() {

    return isActiveHigh() ? state : !state;
  }

  void onInit() override {

    Supla::Sensor::VirtualBinary::onInit();
    _function_tracking = true;
  }

  // The user changed the function in Supla Cloud. If that switches between
  // the two mappings, keep the meaning of the last report (an alarm stays an
  // alarm) instead of keeping the raw value. Ignored while the channel is
  // being set up - the function from the record is replaced by the one
  // from the config before the saved state is loaded.
  void onFunctionChange(
    uint32_t current_function, uint32_t new_function) override {

    Supla::Sensor::VirtualBinary::onFunctionChange(
      current_function, new_function);

    if (_function_tracking && !_fixed_active_high &&
        (isActiveHighFunction(current_function) !=
         isActiveHighFunction(new_function))) {

      state = !state;
      log_i("Binary[%d] function %lu -> %lu: value polarity changed, "
            "value now %d", getChannelNumber(),
            (unsigned long)current_function, (unsigned long)new_function,
            state);
    }
  }


  void iterateAlways() override {

    uint32_t millis_ms = millis();

    if (millis_ms - lastReadTime > readIntervalMs) {
      lastReadTime = millis_ms;
      channel.setNewValue(getValue());
    }
    
    if (getTimeoutMs()) {
      
      uint32_t _zb_device_last_seen_ms = getZbDeviceLastSeenMs();
      
      if (_zb_device_last_seen_ms > _last_timeout_ms) {

        _last_timeout_ms = _zb_device_last_seen_ms;
        channel.setStateOnline();
      }

      if ((millis_ms - _last_timeout_ms) > getTimeoutMs()) {
      
        _last_timeout_ms = millis_ms;

        if (_rwns_flag) 
          channel.setStateOfflineRemoteWakeupNotSupported();
        else
          channel.setStateOffline();
      }
    }
    // back to idle some time after the last "active" report (sensors that
    // never send the idle state)
    if (getAutoSetMs() && _last_active_ms &&
        (millis_ms - _last_active_ms > getAutoSetMs()))
	    setActive(false);
  }

  void handleAction(int event, int action) override {

    Supla::Sensor::VirtualBinary::handleAction(event, action);

    switch (action) {
  

      case Z2S_SUPLA_ACTION_COPY_ON_STATE:

        if (state) 
          runAction(Z2S_SUPLA_EVENT_ON_COPY_ON_STATE);
      break;


      case Z2S_SUPLA_ACTION_COPY_OFF_STATE:

        if (!state) 
          runAction(Z2S_SUPLA_EVENT_ON_COPY_OFF_STATE);
      break;
    }
  }  

    
 protected:
  bool     _rwns_flag;
  
  uint32_t _last_timeout_ms = 0;
   
  uint32_t _last_set_ms = 0;
  uint32_t _last_clear_ms = 0;
  uint32_t _last_active_ms = 0;
  bool     _function_tracking = false;
  bool     _fixed_active_high = false;
};
};  // namespace Sensor
};  // namespace Supla

#endif  // Z2S_VIRTUAL_BINARY_H_
