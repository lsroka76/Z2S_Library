/*
 Z2S local multi-channel I2C sensors (local sensor groups)

 Drivers for sensors that give several values from one read:
   BME280 / BMP280 - own Wire driver (no library)
   BME680 / BME688 - Bosch BME68x Sensor library
                     https://github.com/boschsensortec/Bosch-BME68x-Library
   SCD40 / SCD41   - Sensirion I2C SCD4x library (+ Sensirion Core)
                     https://github.com/Sensirion/arduino-i2c-scd4x
                     https://github.com/Sensirion/arduino-core

 Engine runs a driver without blocking: init -> start measurement ->
 wait -> read -> wait for the next interval. All drivers use the global
 Wire object; the caller switches its pins (ensureLocalI2C) before
 every step that needs the bus.
*/

#ifndef SRC_Z2S_SENSOR_Z2S_I2C_GROUP_DRIVERS_H_
#define SRC_Z2S_SENSOR_Z2S_I2C_GROUP_DRIVERS_H_

#include <Arduino.h>
#include <math.h>

class Bme68x;
class SensirionI2cScd4x;

namespace Z2S_I2CGroup {

/*****************************************************************************/

struct Values {
  float temperature = NAN;  // degC
  float humidity    = NAN;  // %RH
  float pressure    = NAN;  // Pa, station pressure (as measured)
  float extra       = NAN;  // BME680: gas resistance [Ohm], SCD4x: CO2 [ppm]
};

/*****************************************************************************/

class Driver {

 public:

  static constexpr int32_t kFailed = -1;

  virtual ~Driver() = default;

  // Initialization in steps. Called with step 0, 1, 2... until it returns
  // 0 (ready). A value > 0 means: call again with the next step after that
  // many milliseconds. kFailed - sensor not found or not responding.
  virtual int32_t init(uint8_t step, uint8_t address, int16_t altitude_m) = 0;

  // Starts one measurement. Returns milliseconds to wait before read(),
  // kFailed on error.
  virtual int32_t start() = 0;

  // 0 - values filled, > 0 - not ready yet, try again after that many ms,
  // kFailed - error.
  virtual int32_t read(Values &values) = 0;

  virtual const char *name() const = 0;

  // default I2C address used when the configured one is not valid
  virtual uint8_t validAddress(uint8_t address) const = 0;
};

/*****************************************************************************/

class BMx280Driver : public Driver {

 public:

  explicit BMx280Driver(bool want_humidity) : _want_humidity(want_humidity) {}

  int32_t init(uint8_t step, uint8_t address, int16_t altitude_m) override;
  int32_t start() override;
  int32_t read(Values &values) override;
  const char *name() const override {
    return _want_humidity ? "BME280" : "BMP280";
  }
  uint8_t validAddress(uint8_t address) const override {
    return (address == 0x76 || address == 0x77) ? address : 0x76;
  }

 private:

  bool readCalibration();

  bool    _want_humidity;
  bool    _has_humidity = false;
  uint8_t _address = 0x76;

  uint16_t _T1 = 0;
  int16_t  _T2 = 0, _T3 = 0;
  uint16_t _P1 = 0;
  int16_t  _P2 = 0, _P3 = 0, _P4 = 0, _P5 = 0, _P6 = 0, _P7 = 0, _P8 = 0,
           _P9 = 0;
  uint8_t  _H1 = 0, _H3 = 0;
  int16_t  _H2 = 0, _H4 = 0, _H5 = 0;
  int8_t   _H6 = 0;
};

/*****************************************************************************/

class BME68xDriver : public Driver {

 public:

  ~BME68xDriver() override;

  int32_t init(uint8_t step, uint8_t address, int16_t altitude_m) override;
  int32_t start() override;
  int32_t read(Values &values) override;
  const char *name() const override { return "BME680"; }
  uint8_t validAddress(uint8_t address) const override {
    return (address == 0x76 || address == 0x77) ? address : 0x77;
  }

 private:

  static constexpr uint16_t kHeaterTempC  = 320;
  static constexpr uint16_t kHeaterTimeMs = 150;

  Bme68x *_bme = nullptr;
};

/*****************************************************************************/

class SCD4xDriver : public Driver {

 public:

  ~SCD4xDriver() override;

  int32_t init(uint8_t step, uint8_t address, int16_t altitude_m) override;
  int32_t start() override;
  int32_t read(Values &values) override;
  const char *name() const override { return "SCD4x"; }
  uint8_t validAddress(uint8_t address) const override {
    (void)address;
    return 0x62;
  }

 private:

  SensirionI2cScd4x *_scd = nullptr;
};

/*****************************************************************************/

// AHT10, AHT20, AHT21, AHT25 - temperature and humidity, own driver
class AHTxDriver : public Driver {

 public:

  int32_t init(uint8_t step, uint8_t address, int16_t altitude_m) override;
  int32_t start() override;
  int32_t read(Values &values) override;
  const char *name() const override { return "AHTx0"; }
  uint8_t validAddress(uint8_t address) const override {
    // AHT10 can also be at 0x39 (ADR pin high)
    return (address == 0x38 || address == 0x39) ? address : 0x38;
  }

 private:

  bool readStatus(uint8_t &status);

  uint8_t _address = 0x38;
  bool    _crc_seen = false;   // AHT20/21/25 send a CRC, AHT10 does not
};

/*****************************************************************************/

// combined AHT20 + BMP280 board: temperature and humidity from the AHT20,
// pressure from the BMP280 (its own temperature is used only internally).
// If one chip fails, the other one keeps working.
class AHT20BMP280Driver : public Driver {

 public:

  int32_t init(uint8_t step, uint8_t address, int16_t altitude_m) override;
  int32_t start() override;
  int32_t read(Values &values) override;
  const char *name() const override { return "AHT20+BMP280"; }
  // the address setting is the BMP280's; the AHT20 is always at 0x38
  uint8_t validAddress(uint8_t address) const override {
    return (address == 0x76 || address == 0x77) ? address : 0x77;
  }

 private:

  static constexpr uint8_t kAhtAddress = 0x38;
  static constexpr uint8_t kRetryEveryCycles = 10;

  // blocking init of one chip (short delays only), used to bring back a
  // chip that failed while the other one keeps working
  static bool initNow(Driver &driver, uint8_t address);

  AHTxDriver   _aht;
  BMx280Driver _bmp{false};
  uint8_t _bmp_address = 0x77;
  uint8_t _phase = 0;          // init: 0 - AHT20, 1 - BMP280
  uint8_t _phase_step = 0;
  bool    _aht_ok = false;
  bool    _bmp_ok = false;
  bool    _aht_pending = false;
  bool    _bmp_pending = false;
  uint8_t _cycles_since_fail = 0;
};

/*****************************************************************************/

enum class SensorKind : uint8_t {
  BME280, BMP280, BME680, SCD4x, AHTx0, AHT20_BMP280 };

Driver *createDriver(SensorKind kind);

/*****************************************************************************/

class Engine {

 public:

  // longest time read() may keep answering "not ready" before it is
  // treated as an error (SCD4x low power mode measures every 30 s)
  static constexpr uint32_t kMaxWaitMs     = 40000;
  static constexpr uint32_t kRetryAfterMs  = 10000;
  static constexpr uint32_t kMinIntervalMs = 5000;

  ~Engine() { delete _driver; }

  void setDriver(Driver *driver) {
    delete _driver;
    _driver = driver;
    requestReinit();
  }

  Driver *getDriver() { return _driver; }

  void configure(uint8_t address, int16_t altitude_m, uint32_t interval_ms,
                 bool sea_level_pressure);

  void requestReinit();

  // true when the next iterate() call needs the I2C bus
  bool isDue(uint32_t now) const {
    return _driver && (static_cast<int32_t>(now - _next_ms) >= 0);
  }

  // bus_ok: the I2C bus is set up on the sensor's pins.
  // Returns true when new values have just been read.
  bool iterate(uint32_t now, bool bus_ok);

  // values not older than 3 intervals
  bool isFresh(uint32_t now) const;

  const Values &getValues() const { return _values; }

 private:

  enum class State : uint8_t { Init, Idle, Wait, Backoff };

  void fail(uint32_t now, const char *what);

  Driver   *_driver = nullptr;
  State     _state = State::Init;
  uint8_t   _init_step = 0;
  uint8_t   _address = 0;
  int16_t   _altitude_m = 0;
  bool      _sea_level_pressure = false;
  bool      _has_values = false;
  bool      _error_logged = false;
  uint32_t  _interval_ms = 30000;
  uint32_t  _next_ms = 0;
  uint32_t  _cycle_start_ms = 0;
  uint32_t  _last_good_ms = 0;
  Values    _values;
};

}  // namespace Z2S_I2CGroup

#endif  // SRC_Z2S_SENSOR_Z2S_I2C_GROUP_DRIVERS_H_
