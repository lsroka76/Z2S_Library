/*
 Copyright (C) AC SOFTWARE SP. Z O.O.

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 Moved from the lsroka76 supla-device fork (src/supla/sensor/DS18B20.h)
 into Z2S_Library. Classes renamed (Z2S_DS18B20, Z2S_OneWireBus) so this
 file can coexist with SuplaDevice's own DS18B20.h.

 Dependencies: OneWire (PaulStoffregen), DallasTemperature (milesburton).
*/

#ifndef SRC_Z2S_SENSOR_Z2S_DS18B20_H_
#define SRC_Z2S_SENSOR_Z2S_DS18B20_H_

#include <Arduino.h>
#include <DallasTemperature.h>
#include <OneWire.h>

#include <supla/log_wrapper.h>

#include <supla/sensor/thermometer.h>

namespace Supla {
namespace Sensor {

class Z2S_OneWireBus {
 public:
  explicit Z2S_OneWireBus(uint8_t pinNumber)
      : pin(pinNumber), nextBus(nullptr), lastReadTime(0), oneWire(pinNumber) {
    SUPLA_LOG_DEBUG("Initializing OneWire bus at pin %d", pinNumber);
    sensors.setOneWire(&oneWire);
    scanBus();
  }

  // Re-scans the bus to detect newly connected sensors
  void scanBus() {
    sensors.begin();
    if (sensors.isParasitePowerMode()) {
      SUPLA_LOG_DEBUG("OneWire(pin %d) Parasite power is ON", pin);
    } else {
      SUPLA_LOG_DEBUG("OneWire(pin %d) Parasite power is OFF", pin);
    }

    uint8_t count = sensors.getDeviceCount();
    SUPLA_LOG_DEBUG("OneWire(pin %d) Found %d devices", pin, count);

    DeviceAddress address;
    char strAddr[64];
    for (int i = 0; i < count; i++) {
      if (sensors.getAddress(address, i)) {
        snprintf(
            strAddr, sizeof(strAddr),
            "{0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X, 0x%02X}",
            address[0], address[1], address[2], address[3],
            address[4], address[5], address[6], address[7]);
        SUPLA_LOG_DEBUG("Index %d - address %s", i, strAddr);
        sensors.setResolution(address, 12);
      }
    }
    sensors.setWaitForConversion(false);
  }

  int8_t getIndex(uint8_t *deviceAddress) {
    DeviceAddress address;
    for (int i = 0; i < sensors.getDeviceCount(); i++) {
      if (sensors.getAddress(address, i)) {
        bool found = true;
        for (int j = 0; j < 8; j++) {
          if (deviceAddress[j] != address[j]) {
            found = false;
            break;
          }
        }
        if (found) {
          return i;
        }
      }
    }
    return -1;
  }

  uint8_t pin;
  Z2S_OneWireBus *nextBus;
  uint32_t lastReadTime;
  DallasTemperature sensors;

 protected:
  OneWire oneWire;
};

class Z2S_DS18B20 : public Thermometer {
 public:
  explicit Z2S_DS18B20(uint8_t pin = 255, uint8_t *deviceAddress = nullptr) {
    myBus = nullptr;
    lastReadTime = 0;
    if (pin != 255) {
      initDS18B20(pin, deviceAddress);
    }
  }

  void initDS18B20(uint8_t pin, uint8_t *deviceAddress = nullptr) {
    Z2S_OneWireBus *bus = oneWireBus;
    Z2S_OneWireBus *prevBus = nullptr;
    address[0] = 0;
    lastValidValue = TEMPERATURE_NOT_AVAILABLE;
    retryCounter = 0;

    while (bus) {
      if (bus->pin == pin) {
        myBus = bus;
        myBus->scanBus();
        break;
      }
      prevBus = bus;
      bus = bus->nextBus;
    }

    // Create a new OneWire bus if one doesn't exist for this pin yet
    if (!bus) {
      SUPLA_LOG_DEBUG("Creating OneWire bus for pin: %d", pin);
      myBus = new Z2S_OneWireBus(pin);
      if (prevBus) {
        prevBus->nextBus = myBus;
      } else {
        oneWireBus = myBus;
      }
    }

    if (deviceAddress == nullptr) {
      SUPLA_LOG_DEBUG("Device address not provided. Using device from index 0");
    } else {
      memcpy(address, deviceAddress, 8);
    }
  }

  void iterateAlways() override {
    if (!myBus) return;

    if (millis() - myBus->lastReadTime > 10000) {
      // If no devices were found previously, attempt to re-scan the bus
      if (myBus->sensors.getDeviceCount() == 0) {
        myBus->scanBus();
      }
      myBus->sensors.requestTemperatures();
      myBus->lastReadTime = millis();
    }

    if (millis() - myBus->lastReadTime > 5000 &&
        (lastReadTime != myBus->lastReadTime)) {
      channel.setNewValue(getValue());
      lastReadTime = myBus->lastReadTime;
    }
  }

  double getValue() override {
    if (!myBus) return TEMPERATURE_NOT_AVAILABLE;

    double value = TEMPERATURE_NOT_AVAILABLE;

    if (address[0] == 0) {
      value = myBus->sensors.getTempCByIndex(0);
    } else {
      value = myBus->sensors.getTempC(address);
    }

    if (value == DEVICE_DISCONNECTED_C || value == 85.0) {
      value = TEMPERATURE_NOT_AVAILABLE;
    }

    if (value == TEMPERATURE_NOT_AVAILABLE) {
      retryCounter++;
      if (retryCounter > 3) {
        // Force a bus re-scan if reads keep failing
        if (myBus->sensors.getDeviceCount() == 0) {
          myBus->scanBus();
        }
        retryCounter = 0;
      } else {
        value = lastValidValue;
      }
    } else {
      retryCounter = 0;
    }
    lastValidValue = value;

    return value;
  }

  DallasTemperature &getHwSensors() {
    return myBus->sensors;
  }

  // The bus already running on this pin, or nullptr. Used by the GUI's
  // 1-Wire scan so it never opens a second OneWire object on a live pin.
  static Z2S_OneWireBus *findBus(uint8_t pin) {
    for (Z2S_OneWireBus *bus = oneWireBus; bus; bus = bus->nextBus) {
      if (bus->pin == pin) return bus;
    }
    return nullptr;
  }

 protected:
  static Z2S_OneWireBus *oneWireBus;
  Z2S_OneWireBus *myBus;
  DeviceAddress address;
  int8_t retryCounter;
  double lastValidValue;
};

inline Z2S_OneWireBus *Z2S_DS18B20::oneWireBus = nullptr;

};  // namespace Sensor
};  // namespace Supla

#endif  // SRC_Z2S_SENSOR_Z2S_DS18B20_H_
