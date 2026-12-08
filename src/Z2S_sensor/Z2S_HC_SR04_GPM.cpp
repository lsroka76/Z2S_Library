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

#include "Z2S_HC_SR04_GPM.h"

#include <math.h>
#include <supla/io.h>
#include <supla/time.h>
#include <supla/tools.h>

namespace Supla {
namespace Sensor {

Z2S_HC_SR04_GPM::Z2S_HC_SR04_GPM(
  int8_t trigPin,
  int8_t echoPin,
  int16_t minIn,
  int16_t maxIn,
  int16_t minOut,
  int16_t maxOut)
: GeneralPurposeMeasurement(nullptr, false),
  failCount(0), readouts{}, index(0) {
  _trigPin = trigPin;
  _echoPin = echoPin;
  _minIn = minIn;
  _maxIn = maxIn;
  _minOut = minOut;
  _maxOut = maxOut;
}

bool Z2S_HC_SR04_GPM::pinsValid() const {
  return _trigPin >= 0 && _echoPin >= 0 && _trigPin != _echoPin;
}

void Z2S_HC_SR04_GPM::resetReadouts() {
  for (uint8_t i = 0; i < READOUTS_COUNT; i++) {
    readouts[i] = 0;
  }
  index = 0;
  failCount = 0;
}

void Z2S_HC_SR04_GPM::onInit() {
  // also called again after a trig/echo pin change: old readouts are invalid
  resetReadouts();

  if (pinsValid()) {
    Supla::Io::pinMode(_trigPin, OUTPUT);
    Supla::Io::pinMode(_echoPin, INPUT);
    Supla::Io::digitalWrite(_trigPin, LOW);
    delayMicroseconds(2);
    // prime the averaging buffer with one extra readout
    getValue();
  }

  // sets initDone and publishes the first value
  GeneralPurposeMeasurement::onInit();
}

double Z2S_HC_SR04_GPM::getValue() {
  if (!pinsValid()) {
    return NAN;
  }

  Supla::Io::digitalWrite(_trigPin, HIGH);
  // increased delay from 10 to 30 to make it work also for JSN-SR20-Y1 sensor
  delayMicroseconds(30);
  Supla::Io::digitalWrite(_trigPin, LOW);
  uint64_t duration = Supla::Io::pulseIn(_echoPin, HIGH, 60000);

  if (duration > 50) {
    index++;
    if (index >= READOUTS_COUNT) index = 0;
    readouts[index] = duration;
    failCount = 0;
  } else if (failCount <= MAX_FAIL_COUNT) {
    // saturating counter: never wraps around back to 0
    failCount++;
  }

  if (failCount > MAX_FAIL_COUNT) {
    // sensor lost: drop old readouts so they are not reported again
    // and the average starts fresh when the sensor comes back
    for (uint8_t i = 0; i < READOUTS_COUNT; i++) {
      readouts[i] = 0;
    }
    return NAN;
  }

  uint64_t min = 0;
  uint64_t max = 0;
  uint64_t sum = 0;
  int count = 0;
  for (uint8_t i = 0; i < READOUTS_COUNT; i++) {
    if (readouts[i] > 0) {
      count++;
      if (min > readouts[i] || min == 0) min = readouts[i];
      if (max < readouts[i]) max = readouts[i];
      sum += readouts[i];
    }
  }

  if (count == 0) {
    // no valid readout yet
    return NAN;
  }

  if (count == READOUTS_COUNT) {
    sum -= min;
    sum -= max;
    count -= 2;
  }
  duration = sum / count;

  int64_t distance = (duration / 2.0) / 29.1;
  int64_t value = adjustRange(distance, _minIn, _maxIn, _minOut, _maxOut);
  if (_minOut < _maxOut) {
    if (value < _minOut) {
      value = _minOut;
    } else if (value > _maxOut) {
      value = _maxOut;
    }
  } else {
    if (value < _maxOut) {
      value = _maxOut;
    } else if (value > _minOut) {
      value = _minOut;
    }
  }
  return static_cast<double>(value) / 100.0;
}

void Z2S_HC_SR04_GPM::setMinMaxIn(int16_t minIn, int16_t maxIn) {
  _minIn = minIn;
  _maxIn = maxIn;
}

void Z2S_HC_SR04_GPM::setMinMaxOut(int16_t minOut, int16_t maxOut) {
  _minOut = minOut;
  _maxOut = maxOut;
}

};  // namespace Sensor
};  // namespace Supla
