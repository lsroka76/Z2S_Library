#ifndef Z2S_DEVICE_LOCAL_ACTION_HANDLERS_H_
#define Z2S_DEVICE_LOCAL_ACTION_HANDLERS_H_

/*****************************************************************************/

#include <SuplaDevice.h>
#include <supla/storage/eeprom.h>
#include <supla/storage/littlefs_config.h>
#include <supla/control/virtual_relay.h>
#include <supla/control/hvac_base.h>
#include <supla/sensor/virtual_binary.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_remote_relay.h>
#include <Z2S_control/Z2S_suplan_remote.h>
#include <Z2S_control/Z2S_virtual_relay.h>
#include <Z2S_control/virtual_output_interface.h>
#include <Z2S_sensor/Z2S_remote_thermometer.h>

#include "z2s_devices_table.h"

/*****************************************************************************/

inline constexpr char *CONNECTED_THERMOMETERS_FUNCTION_NAMES[] PROGMEM = {
  "CONNECTED_THERMOMETERS_FNC_MINIMUM", "CONNECTED_THERMOMETERS_FNC_AVERAGE",
  "CONNECTED_THERMOMETERS_FNC_MAXIMUM" };

inline constexpr char *LOCAL_VIRTUAL_RELAY_NAME = "LOCAL VIRTUAL RELAY";
inline constexpr char *LOCAL_VIRTUAL_HVAC_NAME = "LOCAL VIRTUAL HVAC";
inline constexpr char *LOCAL_VIRTUAL_BINARY_NAME = "LOCAL VIRTUAL BINARY";
inline constexpr char *LOCAL_HTTP_BINARY_NAME = "HTTP BINARY";
inline constexpr char *LOCAL_REMOTE_RELAY_NAME = "LOCAL REMOTE RELAY";
inline constexpr char *LOCAL_REMOTE_THERMOMETER_NAME = 
  "LOCAL REMOTE THERMOMETER";
inline constexpr char *LOCAL_CALCULATED_THERMOMETER_NAME = 
  "CALCULATED THERMOMETER";
inline constexpr char *LOCAL_VIRTUAL_THERM_HYGRO_METER_NAME = 
  "LOCAL VIRTUAL THERMHYGROMETER";
inline constexpr char *LOCAL_VIRTUAL_GPM_NAME = "LOCAL VIRTUAL GPM";
inline constexpr char *LOCAL_CALCULATED_GPM_NAME = "CALCULATED GPM";

inline constexpr char *LOCAL_GPIO_RELAY_NAME = "LOCAL RELAY (GPIO)";
inline constexpr char *LOCAL_GPIO_HVAC_NAME = "LOCAL HVAC (GPIO)";
inline constexpr char *LOCAL_GPIO_HCSR04_NAME = "LOCAL HC-SR04 (GPIO)";
inline constexpr char *LOCAL_GPIO_DS18B20_NAME = "LOCAL DS18B20 (GPIO)";
inline constexpr char *LOCAL_GPIO_BINARY_NAME = "LOCAL BINARY (GPIO)";
inline constexpr char *LOCAL_GPIO_SHT3X_NAME = "LOCAL SHT3X (I2C)";
inline constexpr char *LOCAL_GPIO_SHT4X_NAME = "LOCAL SHT4X (I2C)";
inline constexpr char *LOCAL_GPIO_BH1750_NAME = "LOCAL BH1750 (I2C)";
inline constexpr char *LOCAL_GPIO_MAX44009_NAME = "LOCAL MAX44009 (I2C)";
inline constexpr char *LOCAL_GPIO_ADC_NAME = "LOCAL ADC (GPIO)";
inline constexpr char *LOCAL_GPIO_PWM_NAME = "LOCAL PWM (GPIO)";
inline constexpr char *LOCAL_I2C_BME280_NAME = "LOCAL BME280 (I2C)";
inline constexpr char *LOCAL_I2C_BMP280_NAME = "LOCAL BMP280 (I2C)";
inline constexpr char *LOCAL_I2C_BME680_NAME = "LOCAL BME680 (I2C)";
inline constexpr char *LOCAL_I2C_SCD4X_NAME = "LOCAL SCD4X (I2C)";
inline constexpr char *LOCAL_I2C_AHTX0_NAME = "LOCAL AHT20 (I2C)";
inline constexpr char *LOCAL_I2C_AHT20_BMP280_NAME = "LOCAL AHT20+BMP280 (I2C)";

/*****************************************************************************/

const char* getZ2SDeviceLocalActionHandlerTypeName(
  int16_t channel_number_slot);

const char* getZ2SDeviceLocalActionHandlerTypeName(
  z2s_device_params_t* _z2s_channel);

/*****************************************************************************/

void initZ2SDeviceLocalActionHandler(
  uint16_t channel_index, z2s_device_params_t* _z2s_channel, 
  Supla::Element *element = nullptr);
  
/*****************************************************************************/


int16_t addZ2SDeviceLocalActionHandler(
  uint8_t local_channel_type = LOCAL_CHANNEL_TYPE_ACTION_HANDLER, 
  uint32_t local_channel_func = SUPLA_CHANNELFNC_NONE,
  uint8_t logic_operator = PIN_LOGIC_OPERATOR_NONE);


#endif //Z2S_DEVICE_LOCAL_ACTION_HANDLERS_H_