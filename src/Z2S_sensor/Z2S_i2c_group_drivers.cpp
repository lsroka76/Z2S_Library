/*
 Z2S local multi-channel I2C sensors - drivers and read engine.
 See Z2S_i2c_group_drivers.h.
*/

#include "Z2S_i2c_group_drivers.h"
#include "Z2S_log.h"

#include <Wire.h>
#include <bme68xLibrary.h>
#include <SensirionI2cScd4x.h>

namespace Z2S_I2CGroup {

/*****************************************************************************/

namespace {

bool writeReg(uint8_t address, uint8_t reg, uint8_t value) {

  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool readRegs(uint8_t address, uint8_t reg, uint8_t *buffer, uint8_t len) {

  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {   // repeated start
    return false;
  }
  if (Wire.requestFrom(address, len) != len) {
    return false;
  }
  for (uint8_t i = 0; i < len; i++) {
    buffer[i] = Wire.read();
  }
  return true;
}

inline uint16_t le16(const uint8_t *b) {
  return static_cast<uint16_t>(b[0]) | (static_cast<uint16_t>(b[1]) << 8);
}

}  // namespace

/*****************************************************************************/
/* BME280 / BMP280                                                           */
/*****************************************************************************/

namespace {

constexpr uint8_t kBmxRegChipId    = 0xD0;
constexpr uint8_t kBmxRegReset     = 0xE0;
constexpr uint8_t kBmxRegCalib00   = 0x88;   // 0x88..0xA1, 26 bytes
constexpr uint8_t kBmxRegCalib26   = 0xE1;   // 0xE1..0xE7, 7 bytes
constexpr uint8_t kBmxRegCtrlHum   = 0xF2;
constexpr uint8_t kBmxRegStatus    = 0xF3;
constexpr uint8_t kBmxRegCtrlMeas   = 0xF4;
constexpr uint8_t kBmxRegConfig    = 0xF5;
constexpr uint8_t kBmxRegData      = 0xF7;   // press[3], temp[3], hum[2]

constexpr uint8_t kBmxChipIdBME280 = 0x60;

constexpr uint8_t kBmxSoftReset    = 0xB6;
constexpr uint8_t kBmxStatusMeasuring = 0x08;
constexpr uint8_t kBmxStatusImUpdate  = 0x01;

// humidity x1
constexpr uint8_t kBmxCtrlHum      = 0x01;
// temperature x2, pressure x16, forced mode
constexpr uint8_t kBmxCtrlMeasForced = (0x02 << 5) | (0x05 << 2) | 0x01;
// max. measurement time for the oversampling above: 1.25 + 2.3 * 2 +
// (2.3 * 16 + 0.575) + (2.3 * 1 + 0.575) = 46.1 ms
constexpr int32_t kBmxMeasureMs    = 48;

}  // namespace

int32_t BMx280Driver::init(uint8_t step, uint8_t address, int16_t altitude_m) {

  (void)altitude_m;

  if (step == 0) {

    _address = validAddress(address);

    uint8_t chip_id = 0;
    if (!readRegs(_address, kBmxRegChipId, &chip_id, 1)) {
      return kFailed;
    }

    switch (chip_id) {
      case kBmxChipIdBME280:
        _has_humidity = true;
        break;
      case 0x56:
      case 0x57:
      case 0x58:   // BMP280 (0x56/0x57 - samples)
        _has_humidity = false;
        break;
      default:
        log_e("%s: unknown chip id 0x%02X at 0x%02X", name(), chip_id,
              _address);
        return kFailed;
    }

    if (_want_humidity && !_has_humidity) {
      log_w("%s: BMP280 found at 0x%02X - no humidity", name(), _address);
    }
    if (!_want_humidity) {
      _has_humidity = false;   // BMP280 channel: ignore BME280 humidity
    }

    if (!writeReg(_address, kBmxRegReset, kBmxSoftReset)) {
      return kFailed;
    }
    return 5;   // start-up time after reset: 2 ms
  }

  // step 1..: wait until the calibration data are copied from NVM
  uint8_t status = 0;
  if (!readRegs(_address, kBmxRegStatus, &status, 1)) {
    return kFailed;
  }
  if (status & kBmxStatusImUpdate) {
    return (step < 20) ? 2 : kFailed;
  }

  if (!readCalibration()) {
    return kFailed;
  }

  // filter off, standby time not used in forced mode
  if (!writeReg(_address, kBmxRegConfig, 0x00)) {
    return kFailed;
  }
  return 0;
}

bool BMx280Driver::readCalibration() {

  uint8_t c[26];
  if (!readRegs(_address, kBmxRegCalib00, c, sizeof(c))) {
    return false;
  }

  _T1 = le16(&c[0]);
  _T2 = static_cast<int16_t>(le16(&c[2]));
  _T3 = static_cast<int16_t>(le16(&c[4]));
  _P1 = le16(&c[6]);
  _P2 = static_cast<int16_t>(le16(&c[8]));
  _P3 = static_cast<int16_t>(le16(&c[10]));
  _P4 = static_cast<int16_t>(le16(&c[12]));
  _P5 = static_cast<int16_t>(le16(&c[14]));
  _P6 = static_cast<int16_t>(le16(&c[16]));
  _P7 = static_cast<int16_t>(le16(&c[18]));
  _P8 = static_cast<int16_t>(le16(&c[20]));
  _P9 = static_cast<int16_t>(le16(&c[22]));
  // c[24] (0xA0) is not used
  _H1 = c[25];   // 0xA1

  if (_T1 == 0 || _P1 == 0) {
    log_e("%s: invalid calibration data", name());
    return false;
  }

  if (_has_humidity) {

    uint8_t h[7];
    if (!readRegs(_address, kBmxRegCalib26, h, sizeof(h))) {
      return false;
    }
    _H2 = static_cast<int16_t>(le16(&h[0]));             // 0xE1/0xE2
    _H3 = h[2];                                           // 0xE3
    _H4 = static_cast<int16_t>(
      (static_cast<int16_t>(static_cast<int8_t>(h[3])) << 4) |
      (h[4] & 0x0F));                                     // 0xE4/0xE5[3:0]
    _H5 = static_cast<int16_t>(
      (static_cast<int16_t>(static_cast<int8_t>(h[5])) << 4) |
      (h[4] >> 4));                                       // 0xE6/0xE5[7:4]
    _H6 = static_cast<int8_t>(h[6]);                      // 0xE7
  }
  return true;
}

int32_t BMx280Driver::start() {

  // ctrl_hum takes effect only after a write to ctrl_meas
  if (_has_humidity && !writeReg(_address, kBmxRegCtrlHum, kBmxCtrlHum)) {
    return kFailed;
  }
  if (!writeReg(_address, kBmxRegCtrlMeas, kBmxCtrlMeasForced)) {
    return kFailed;
  }
  return kBmxMeasureMs;
}

int32_t BMx280Driver::read(Values &values) {

  uint8_t status = 0;
  if (!readRegs(_address, kBmxRegStatus, &status, 1)) {
    return kFailed;
  }
  if (status & kBmxStatusMeasuring) {
    return 5;
  }

  uint8_t d[8];
  uint8_t len = _has_humidity ? 8 : 6;
  if (!readRegs(_address, kBmxRegData, d, len)) {
    return kFailed;
  }

  int32_t adc_P = (static_cast<int32_t>(d[0]) << 12) |
                  (static_cast<int32_t>(d[1]) << 4) | (d[2] >> 4);
  int32_t adc_T = (static_cast<int32_t>(d[3]) << 12) |
                  (static_cast<int32_t>(d[4]) << 4) | (d[5] >> 4);

  if (adc_T == 0x80000) {   // temperature measurement skipped / not done
    return kFailed;
  }

  // temperature - Bosch BME280 datasheet, 32 bit integer compensation
  int32_t var1 = ((((adc_T >> 3) - (static_cast<int32_t>(_T1) << 1))) *
                  static_cast<int32_t>(_T2)) >> 11;
  int32_t var2 = (((((adc_T >> 4) - static_cast<int32_t>(_T1)) *
                    ((adc_T >> 4) - static_cast<int32_t>(_T1))) >> 12) *
                  static_cast<int32_t>(_T3)) >> 14;
  int32_t t_fine = var1 + var2;
  int32_t t_centi = (t_fine * 5 + 128) >> 8;

  values.temperature = t_centi / 100.0f;

  // pressure - 64 bit integer compensation, result in Pa * 256
  values.pressure = NAN;
  if (adc_P != 0x80000) {

    int64_t p1 = static_cast<int64_t>(t_fine) - 128000;
    int64_t p2 = p1 * p1 * static_cast<int64_t>(_P6);
    p2 = p2 + ((p1 * static_cast<int64_t>(_P5)) << 17);
    p2 = p2 + (static_cast<int64_t>(_P4) << 35);
    p1 = ((p1 * p1 * static_cast<int64_t>(_P3)) >> 8) +
         ((p1 * static_cast<int64_t>(_P2)) << 12);
    p1 = (((static_cast<int64_t>(1) << 47) + p1) *
          static_cast<int64_t>(_P1)) >> 33;

    if (p1 != 0) {
      int64_t p = 1048576 - adc_P;
      p = (((p << 31) - p2) * 3125) / p1;
      p1 = (static_cast<int64_t>(_P9) * (p >> 13) * (p >> 13)) >> 25;
      p2 = (static_cast<int64_t>(_P8) * p) >> 19;
      p = ((p + p1 + p2) >> 8) + (static_cast<int64_t>(_P7) << 4);
      values.pressure = static_cast<float>(p) / 256.0f;
    }
  }

  // humidity - 32 bit integer compensation, result in %RH * 1024
  values.humidity = NAN;
  if (_has_humidity) {

    int32_t adc_H = (static_cast<int32_t>(d[6]) << 8) | d[7];

    if (adc_H != 0x8000) {

      int32_t v = t_fine - 76800;
      v = (((((adc_H << 14) - (static_cast<int32_t>(_H4) << 20) -
              (static_cast<int32_t>(_H5) * v)) + 16384) >> 15) *
           (((((((v * static_cast<int32_t>(_H6)) >> 10) *
                (((v * static_cast<int32_t>(_H3)) >> 11) + 32768)) >> 10) +
              2097152) * static_cast<int32_t>(_H2) + 8192) >> 14));
      v = v - (((((v >> 15) * (v >> 15)) >> 7) *
                static_cast<int32_t>(_H1)) >> 4);
      v = (v < 0) ? 0 : v;
      v = (v > 419430400) ? 419430400 : v;
      values.humidity = static_cast<float>(v >> 12) / 1024.0f;
    }
  }

  values.extra = NAN;
  return 0;
}

/*****************************************************************************/
/* BME680 / BME688 - Bosch BME68x Sensor library                             */
/*****************************************************************************/

BME68xDriver::~BME68xDriver() {
  delete _bme;
}

int32_t BME68xDriver::init(uint8_t step, uint8_t address, int16_t altitude_m) {

  (void)step;
  (void)altitude_m;

  if (!_bme) {
    _bme = new Bme68x();
  }

  // bme68x_init: chip id check, soft reset, calibration data
  _bme->begin(validAddress(address), Wire);
  if (_bme->checkStatus() == BME68X_ERROR) {
    return kFailed;
  }

  _bme->setTPH(BME68X_OS_2X, BME68X_OS_16X, BME68X_OS_1X);
  _bme->setFilter(BME68X_FILTER_OFF);
  _bme->setHeaterProf(kHeaterTempC, kHeaterTimeMs);

  return (_bme->checkStatus() == BME68X_ERROR) ? kFailed : 0;
}

int32_t BME68xDriver::start() {

  if (!_bme) {
    return kFailed;
  }

  _bme->setOpMode(BME68X_FORCED_MODE);
  if (_bme->checkStatus() == BME68X_ERROR) {
    return kFailed;
  }
  // TPH measurement [us] + gas heater time
  return static_cast<int32_t>(_bme->getMeasDur(BME68X_FORCED_MODE) / 1000) +
         kHeaterTimeMs + 5;
}

int32_t BME68xDriver::read(Values &values) {

  if (!_bme) {
    return kFailed;
  }

  uint8_t fields = _bme->fetchData();
  if (_bme->checkStatus() == BME68X_ERROR) {
    return kFailed;
  }
  if (fields == 0) {
    return 10;   // new data not ready yet
  }

  bme68xData data = {};
  _bme->getData(data);

  if (!(data.status & BME68X_NEW_DATA_MSK)) {
    return 10;
  }

  values.temperature = data.temperature;
  values.humidity = data.humidity;
  values.pressure = data.pressure;   // Pa
  values.extra = ((data.status & BME68X_GASM_VALID_MSK) &&
                  (data.status & BME68X_HEAT_STAB_MSK))
                 ? data.gas_resistance : NAN;   // Ohm
  return 0;
}

/*****************************************************************************/
/* SCD40 / SCD41 - Sensirion I2C SCD4x library                               */
/*****************************************************************************/

SCD4xDriver::~SCD4xDriver() {
  delete _scd;
}

int32_t SCD4xDriver::init(uint8_t step, uint8_t address, int16_t altitude_m) {

  if (!_scd) {
    _scd = new SensirionI2cScd4x();
  }

  if (step == 0) {

    _scd->begin(Wire, validAddress(address));
    _scd->wakeUp();   // no ACK expected from a sleeping sensor
    // stops periodic measurement if it runs (library waits 500 ms here)
    if (_scd->stopPeriodicMeasurement() != 0) {
      return kFailed;
    }
    if (_scd->reinit() != 0) {
      return kFailed;
    }
    return 1;
  }

  // altitude can be written only while the sensor is idle
  uint16_t altitude = (altitude_m > 0) ? static_cast<uint16_t>(altitude_m) : 0;
  if (_scd->setSensorAltitude(altitude) != 0) {
    return kFailed;
  }
  // one measurement every 30 s
  if (_scd->startLowPowerPeriodicMeasurement() != 0) {
    return kFailed;
  }
  return 0;
}

int32_t SCD4xDriver::start() {

  // periodic measurement - nothing to start, read() waits for data ready
  return _scd ? 0 : kFailed;
}

int32_t SCD4xDriver::read(Values &values) {

  if (!_scd) {
    return kFailed;
  }

  bool ready = false;
  if (_scd->getDataReadyStatus(ready) != 0) {
    return kFailed;
  }
  if (!ready) {
    return 1000;
  }

  uint16_t co2 = 0;
  float temperature = NAN;
  float humidity = NAN;
  if (_scd->readMeasurement(co2, temperature, humidity) != 0) {
    return kFailed;
  }
  if (co2 == 0) {   // first readout after start can be invalid
    return 1000;
  }

  values.temperature = temperature;
  values.humidity = humidity;
  values.pressure = NAN;
  values.extra = co2;
  return 0;
}

/*****************************************************************************/
/* AHT10 / AHT20 / AHT21 / AHT25                                             */
/*****************************************************************************/

namespace {

constexpr uint8_t kAhtCmdSoftReset    = 0xBA;
constexpr uint8_t kAhtCmdMeasure[]    = { 0xAC, 0x33, 0x00 };
constexpr uint8_t kAhtCmdInitAHT20[]  = { 0xBE, 0x08, 0x00 };
constexpr uint8_t kAhtCmdInitAHT10[]  = { 0xE1, 0x08, 0x00 };
constexpr uint8_t kAhtStatusBusy       = 0x80;
constexpr uint8_t kAhtStatusCalibrated = 0x08;
constexpr int32_t kAhtMeasureMs       = 80;

bool ahtWrite(uint8_t address, const uint8_t *data, uint8_t len) {

  Wire.beginTransmission(address);
  Wire.write(data, len);
  return Wire.endTransmission() == 0;
}

bool ahtReadBytes(uint8_t address, uint8_t *buffer, uint8_t len) {

  if (Wire.requestFrom(address, len) != len) {
    return false;
  }
  for (uint8_t i = 0; i < len; i++) {
    buffer[i] = Wire.read();
  }
  return true;
}

// CRC-8, polynomial 0x31, init 0xFF (AHT20 datasheet)
uint8_t ahtCrc8(const uint8_t *data, uint8_t len) {

  uint8_t crc = 0xFF;
  for (uint8_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x31)
                         : static_cast<uint8_t>(crc << 1);
    }
  }
  return crc;
}

}  // namespace

bool AHTxDriver::readStatus(uint8_t &status) {

  return ahtReadBytes(_address, &status, 1);
}

int32_t AHTxDriver::init(uint8_t step, uint8_t address, int16_t altitude_m) {

  (void)altitude_m;
  uint8_t status = 0;

  switch (step) {

    case 0: {
      _address = validAddress(address);
      _crc_seen = false;
      uint8_t cmd = kAhtCmdSoftReset;
      if (!ahtWrite(_address, &cmd, 1)) {
        return kFailed;
      }
      return 20;   // soft reset takes up to 20 ms
    }

    case 1:   // calibrated after power-on? AHT20 otherwise wants 0xBE
      if (!readStatus(status)) {
        return kFailed;
      }
      if (status & kAhtStatusCalibrated) {
        return 0;
      }
      return ahtWrite(_address, kAhtCmdInitAHT20, 3) ? 10 : kFailed;

    case 2:   // still not calibrated: AHT10 init command
      if (!readStatus(status)) {
        return kFailed;
      }
      if (status & kAhtStatusCalibrated) {
        return 0;
      }
      return ahtWrite(_address, kAhtCmdInitAHT10, 3) ? 10 : kFailed;

    default:
      if (!readStatus(status)) {
        return kFailed;
      }
      if (!(status & kAhtStatusCalibrated)) {
        // some modules never set the bit but measure correctly
        log_w("%s (0x%02X): calibration bit not set - continuing", name(),
              _address);
      }
      return 0;
  }
}

int32_t AHTxDriver::start() {

  return ahtWrite(_address, kAhtCmdMeasure, 3) ? kAhtMeasureMs : kFailed;
}

int32_t AHTxDriver::read(Values &values) {

  // status, humidity[20 bit], temperature[20 bit], CRC (not on AHT10)
  uint8_t d[7];
  if (!ahtReadBytes(_address, d, sizeof(d))) {
    return kFailed;
  }
  if (d[0] & kAhtStatusBusy) {
    return 10;
  }

  if (ahtCrc8(d, 6) == d[6]) {
    _crc_seen = true;
  } else if (_crc_seen) {
    // this sensor sends a CRC, so the data are damaged
    return kFailed;
  }
  // no valid CRC ever seen: AHT10, which sends only 6 bytes

  uint32_t raw_h = (static_cast<uint32_t>(d[1]) << 12) |
                   (static_cast<uint32_t>(d[2]) << 4) | (d[3] >> 4);
  uint32_t raw_t = (static_cast<uint32_t>(d[3] & 0x0F) << 16) |
                   (static_cast<uint32_t>(d[4]) << 8) | d[5];

  values.humidity = raw_h * 100.0f / 1048576.0f;
  values.temperature = raw_t * 200.0f / 1048576.0f - 50.0f;
  values.pressure = NAN;
  values.extra = NAN;
  return 0;
}

/*****************************************************************************/
/* AHT20 + BMP280 board                                                      */
/*****************************************************************************/

bool AHT20BMP280Driver::initNow(Driver &driver, uint8_t address) {

  for (uint8_t step = 0; step < 25; step++) {
    int32_t result = driver.init(step, address, 0);
    if (result < 0) {
      return false;
    }
    if (result == 0) {
      return true;
    }
    delay(result);
  }
  return false;
}

int32_t AHT20BMP280Driver::init(uint8_t step, uint8_t address,
                                int16_t altitude_m) {

  (void)altitude_m;

  if (step == 0) {
    _bmp_address = validAddress(address);
    _phase = 0;
    _phase_step = 0;
    _aht_ok = false;
    _bmp_ok = false;
    _cycles_since_fail = 0;
  }

  if (_phase == 0) {

    int32_t result = _aht.init(_phase_step, kAhtAddress, 0);
    if (result > 0) {
      _phase_step++;
      return result;
    }
    _aht_ok = (result == 0);
    if (!_aht_ok) {
      log_w("%s: AHT20 not found at 0x%02X", name(), kAhtAddress);
    }
    _phase = 1;
    _phase_step = 0;
  }

  int32_t result = _bmp.init(_phase_step, _bmp_address, 0);
  if (result > 0) {
    _phase_step++;
    return result;
  }
  _bmp_ok = (result == 0);
  if (!_bmp_ok) {
    log_w("%s: BMP280 not found at 0x%02X", name(), _bmp_address);
  }

  // one working chip is enough to go on
  return (_aht_ok || _bmp_ok) ? 0 : kFailed;
}

int32_t AHT20BMP280Driver::start() {

  // every few cycles try to bring back a chip that failed
  if ((!_aht_ok || !_bmp_ok) && (++_cycles_since_fail >= kRetryEveryCycles)) {
    _cycles_since_fail = 0;
    if (!_aht_ok) {
      _aht_ok = initNow(_aht, kAhtAddress);
    }
    if (!_bmp_ok) {
      _bmp_ok = initNow(_bmp, _bmp_address);
    }
  }

  int32_t wait_ms = -1;
  _aht_pending = false;
  _bmp_pending = false;

  if (_aht_ok) {
    int32_t result = _aht.start();
    if (result < 0) {
      _aht_ok = false;
    } else {
      _aht_pending = true;
      wait_ms = result;
    }
  }
  if (_bmp_ok) {
    int32_t result = _bmp.start();
    if (result < 0) {
      _bmp_ok = false;
    } else {
      _bmp_pending = true;
      wait_ms = (result > wait_ms) ? result : wait_ms;
    }
  }
  return (wait_ms < 0) ? kFailed : wait_ms;
}

int32_t AHT20BMP280Driver::read(Values &values) {

  Values aht_values;
  Values bmp_values;

  if (_aht_pending) {
    int32_t result = _aht.read(aht_values);
    if (result > 0) {
      return result;   // AHT20 still measuring
    }
    if (result < 0) {
      _aht_ok = false;
    }
  }
  if (_bmp_pending) {
    int32_t result = _bmp.read(bmp_values);
    if (result > 0) {
      return result;
    }
    if (result < 0) {
      _bmp_ok = false;
    }
  }
  _aht_pending = false;
  _bmp_pending = false;

  if (!_aht_ok && !_bmp_ok) {
    return kFailed;
  }

  // a chip that failed gives no values (NAN), the other one still does
  values.temperature = _aht_ok ? aht_values.temperature : NAN;
  values.humidity = _aht_ok ? aht_values.humidity : NAN;
  values.pressure = _bmp_ok ? bmp_values.pressure : NAN;
  values.extra = NAN;
  return 0;
}

/*****************************************************************************/

Driver *createDriver(SensorKind kind) {

  switch (kind) {
    case SensorKind::BME280: return new BMx280Driver(true);
    case SensorKind::BMP280: return new BMx280Driver(false);
    case SensorKind::BME680: return new BME68xDriver();
    case SensorKind::SCD4x:  return new SCD4xDriver();
    case SensorKind::AHTx0:  return new AHTxDriver();
    case SensorKind::AHT20_BMP280: return new AHT20BMP280Driver();
  }
  return nullptr;
}

/*****************************************************************************/
/* Engine                                                                    */
/*****************************************************************************/

void Engine::configure(uint8_t address, int16_t altitude_m,
                       uint32_t interval_ms, bool sea_level_pressure) {

  _address = address;
  _altitude_m = altitude_m;
  _sea_level_pressure = sea_level_pressure;
  _interval_ms = (interval_ms < kMinIntervalMs) ? kMinIntervalMs : interval_ms;
}

void Engine::requestReinit() {

  _state = State::Init;
  _init_step = 0;
  _next_ms = millis();
}

bool Engine::isFresh(uint32_t now) const {

  return _has_values && ((now - _last_good_ms) <= 3 * _interval_ms + 5000);
}

void Engine::fail(uint32_t now, const char *what) {

  if (!_error_logged) {
    log_e("%s (0x%02X): %s failed - retrying every %u s",
          _driver ? _driver->name() : "?", _address, what,
          static_cast<unsigned>(kRetryAfterMs / 1000));
    _error_logged = true;
  }
  _state = State::Backoff;
  _init_step = 0;
  _next_ms = now + kRetryAfterMs;
}

bool Engine::iterate(uint32_t now, bool bus_ok) {

  if (!isDue(now)) {
    return false;
  }

  if (!bus_ok) {
    fail(now, "I2C bus setup");
    return false;
  }

  switch (_state) {

    case State::Backoff:
      _state = State::Init;
      _init_step = 0;
      [[fallthrough]];

    case State::Init: {

      int32_t result = _driver->init(_init_step, _address, _altitude_m);
      if (result < 0) {
        fail(now, "init");
      } else if (result > 0) {
        _init_step++;
        _next_ms = now + result;
      } else {
        log_i("%s (0x%02X): initialized", _driver->name(), _address);
        _state = State::Idle;
        _next_ms = now;
      }
    } break;

    case State::Idle: {

      int32_t result = _driver->start();
      if (result < 0) {
        fail(now, "measurement start");
      } else {
        _state = State::Wait;
        _cycle_start_ms = now;
        _next_ms = now + result;
      }
    } break;

    case State::Wait: {

      Values values;
      int32_t result = _driver->read(values);

      if (result < 0) {
        fail(now, "measurement read");
      } else if (result > 0) {
        if (now - _cycle_start_ms > kMaxWaitMs) {
          fail(now, "waiting for data");
        } else {
          _next_ms = now + result;
        }
      } else {
        if (_sea_level_pressure && !isnan(values.pressure) &&
            (_altitude_m != 0)) {
          // barometric formula, standard atmosphere
          values.pressure /= powf(1.0f - _altitude_m / 44330.0f, 5.255f);
        }
        _values = values;
        _has_values = true;
        _error_logged = false;
        _last_good_ms = now;
        _state = State::Idle;
        _next_ms = _cycle_start_ms + _interval_ms;
        return true;
      }
    } break;
  }
  return false;
}

}  // namespace Z2S_I2CGroup
