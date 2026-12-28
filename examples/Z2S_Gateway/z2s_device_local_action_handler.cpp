#include "z2s_device_local_action_handler.h"
#include <Z2S_new_element.h>
#include <utility>

/*****************************************************************************/

NetworkClient Z2S_NetworkClient;
IPAddress Z2S_IPAddress;

/*****************************************************************************/

namespace {

struct LocalChannelDescriptor {
  uint8_t type;
  const char* type_name;
  const char* default_caption;
  uint32_t default_func;
  bool disconnect_on_add;
  void (*init_fn)(uint16_t idx, z2s_device_params_t* ch, Supla::Element* el);
  void (*add_fn)(uint8_t slot, const LocalChannelDescriptor& desc,
                 uint32_t func, uint8_t logic_op);
  // channel table slots used by one "Add": more than 1 for a local sensor
  // group (reading channel + GPM channels)
  uint8_t channels_count = 1;
};

const LocalChannelDescriptor* findLocalChannelDescriptor(uint8_t type);

/*****************************************************************************/

template <typename T, typename... Args>
T* initOrCastLocalElement(
    uint16_t channel_index, z2s_device_params_t* z2s_channel,
    Supla::Element* element, bool set_channel_num, Args&&... args) {

  if (element) {
    return static_cast<T*>(element);
  }
  T* obj = new T(std::forward<Args>(args)...);
  obj->setZ2SChannel(channel_index, z2s_channel);
  if (set_channel_num && obj->getChannel()) {
    obj->getChannel()->setChannelNumber(z2s_channel->Supla_channel);
  }
  return obj;
}

/*****************************************************************************/
// 1. Overload without post-setup (saves immediately, e.g., virtual channels)
template <typename T>
void registerNewLocalChannel(
    T* obj, uint8_t slot, const LocalChannelDescriptor& desc,
    uint32_t channel_func, const char* custom_caption = nullptr) {

  const char* caption = custom_caption ? custom_caption : desc.default_caption;

  Z2S_setLocalChannelData(
      obj->getZ2SCorePtr(), slot, obj->getChannelNumber(),
      NO_CUSTOM_CMD_SID, caption, desc.default_func, 0xFF,
      desc.type, channel_func, 0xFF, true);

  if (caption) {
    obj->setInitialCaption(caption);
  }
  if (desc.default_func != SUPLA_CHANNELFNC_NONE) {
    obj->setDefaultFunction(desc.default_func);
  }

  if (desc.init_fn) {
    desc.init_fn(slot, obj->getZ2SChannel(), obj->getZ2SElementPtr());
  }

  if (auto* ch = obj->getChannel()) {
    ch->setFlag(SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);
  }

  obj->onLoadConfig(&SuplaDevice);
  obj->onInit();
}

/*****************************************************************************/
// 2. Overload with post-setup lambda (defers save until after configuration)
template <typename T, typename PostSetupFn>
void registerNewLocalChannel(
    T* obj, uint8_t slot, const LocalChannelDescriptor& desc,
    uint32_t channel_func, const char* custom_caption,
    PostSetupFn post_setup) {

  const char* caption = custom_caption ? custom_caption : desc.default_caption;

  Z2S_setLocalChannelData(
      obj->getZ2SCorePtr(), slot, obj->getChannelNumber(),
      NO_CUSTOM_CMD_SID, caption, desc.default_func, 0xFF,
      desc.type, channel_func, 0xFF, false);

  if (caption) {
    obj->setInitialCaption(caption);
  }
  if (desc.default_func != SUPLA_CHANNELFNC_NONE) {
    obj->setDefaultFunction(desc.default_func);
  }

  post_setup(obj);
  obj->saveChannelData();

  if (desc.init_fn) {
    desc.init_fn(slot, obj->getZ2SChannel(), obj->getZ2SElementPtr());
  }

  if (auto* ch = obj->getChannel()) {
    ch->setFlag(SUPLA_CHANNEL_FLAG_ALWAYS_ALLOW_CHANNEL_DELETION);
  }

  obj->onLoadConfig(&SuplaDevice);
  obj->onInit();
}

/*****************************************************************************/

template <typename T>
void defaultInitFn(uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
  initOrCastLocalElement<T>(idx, ch, el, true);
}

template <typename T>
void defaultAddFn(uint8_t slot, const LocalChannelDescriptor& desc,
                  uint32_t func, uint8_t) {
  registerNewLocalChannel(Z2S_newElement<T>(), slot, desc, func);
}

/*****************************************************************************/
// local sensor group: the reading channel (sub_id 0) and its GPM channels,
// all with the same local group id = Supla subdevice id

struct LocalI2CGroupChannelDesc {
  int8_t      sub_id;
  const char* caption;
};

template <typename MainT, size_t N>
void addLocalI2CGroup(
    uint8_t slot, const LocalChannelDescriptor& desc, uint32_t func,
    uint8_t default_address, const LocalI2CGroupChannelDesc (&gpms)[N]) {

  // free slots and a free group id are checked by
  // addZ2SDeviceLocalActionHandler() before anything is created
  uint8_t group_id = Z2S_Core::findFreeLocalGroupId();
  uint8_t sensor_type = desc.type;

  auto* main_el = Z2S_newElement<MainT>();
  registerNewLocalChannel(main_el, slot, desc, func, nullptr,
    [group_id, sensor_type, default_address](auto* m) {
      m->setChannelSubId(LOCAL_I2C_GROUP_SID_MAIN);
      m->setLocalGroupId(group_id);
      m->setLocalI2CGroupSensorType(sensor_type);
      m->setLocalI2CGroupSdaPin(0);
      m->setLocalI2CGroupSclPin(0);
      m->setLocalI2CGroupAddress(default_address);
      m->setLocalI2CGroupAltitude(0);
      m->setRefreshValue(30);
    });
  if (auto* ch = main_el->getChannel()) {
    ch->setSubDeviceId(group_id);
  }

  const auto* gpm_desc = 
    findLocalChannelDescriptor(LOCAL_CHANNEL_TYPE_I2C_GROUP_GPM);

  for (const auto& gpm_ch : gpms) {

    uint8_t gpm_slot = Z2S_findFirstFreeChannelsTableSlot();
    if (gpm_slot == 0xFF || !gpm_desc) {
      log_e("local group 0x%02X: no free slot for channel %d", group_id, 
            gpm_ch.sub_id);
      break;
    }

    auto* gpm = Z2S_newElement<Supla::Sensor::LocalI2CGroupGPM>();
    int8_t sub_id = gpm_ch.sub_id;
    registerNewLocalChannel(gpm, gpm_slot, *gpm_desc, 0, gpm_ch.caption,
      [group_id, sensor_type, sub_id](auto* g) {
        g->setChannelSubId(sub_id);
        g->setLocalGroupId(group_id);
        g->setLocalI2CGroupSensorType(sensor_type);
      });
    if (auto* ch = gpm->getChannel()) {
      ch->setSubDeviceId(group_id);
    }
  }
}

constexpr LocalI2CGroupChannelDesc BMX280_GROUP_GPMS[] = {
  { LOCAL_I2C_GROUP_SID_PRESSURE, "PRESSURE" } };

constexpr LocalI2CGroupChannelDesc BME680_GROUP_GPMS[] = {
  { LOCAL_I2C_GROUP_SID_PRESSURE, "PRESSURE" },
  { LOCAL_I2C_GROUP_SID_GAS, "GAS RESISTANCE" } };

constexpr LocalI2CGroupChannelDesc SCD4X_GROUP_GPMS[] = {
  { LOCAL_I2C_GROUP_SID_CO2, "CO2" } };

constexpr LocalI2CGroupChannelDesc AHT20_BMP280_GROUP_GPMS[] = {
  { LOCAL_I2C_GROUP_SID_PRESSURE, "PRESSURE" } };

/*****************************************************************************/
// AHT10/AHT20/AHT21/AHT25 alone: one T/H channel, not a local group

void addLocalAHTx0(uint8_t slot, const LocalChannelDescriptor& desc,
                   uint32_t func) {

  uint8_t sensor_type = desc.type;

  registerNewLocalChannel(Z2S_newElement<Supla::Sensor::LocalI2CGroupTH>(),
  slot, desc,
    func, nullptr, [sensor_type](auto* m) {
      m->setChannelSubId(LOCAL_I2C_GROUP_SID_MAIN);
      m->setLocalI2CGroupSensorType(sensor_type);
      m->setLocalI2CGroupSdaPin(0);
      m->setLocalI2CGroupSclPin(0);
      m->setLocalI2CGroupAddress(0x38);
      m->setLocalI2CGroupAltitude(0);
      m->setRefreshValue(30);
    });
}

/*****************************************************************************/

constexpr LocalChannelDescriptor LOCAL_CHANNEL_REGISTRY[] = {

  {
    LOCAL_CHANNEL_TYPE_ACTION_HANDLER,
    "Local logic gate",
    "LOGIC GATE",
    SUPLA_CHANNELFNC_NONE,
    false,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      initOrCastLocalElement<Supla::LocalActionHandlerWithTrigger>(
          idx, ch, el, false, ch->local_action_handler_data.logic_operator);
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, 
       uint8_t op) {
      uint8_t free_id = Z2S_findFirstFreeLocalActionHandlerId();
      auto* lah = Z2S_newElement<Supla::LocalActionHandlerWithTrigger>(op);
      Z2S_setLocalChannelData(
        lah->getZ2SCorePtr(), slot, free_id, NO_CUSTOM_CMD_SID,
        "LOGIC GATE", SUPLA_CHANNELFNC_NONE,
        0xFF, d.type, func, op, true);
      d.init_fn(slot, lah->getZ2SChannel(), lah->getZ2SElementPtr());
      lah->onInit();
    }
  },
  {
    LOCAL_CHANNEL_TYPE_VIRTUAL_RELAY,
    "Local virtual relay",
    LOCAL_VIRTUAL_RELAY_NAME,
    SUPLA_CHANNELFNC_POWERSWITCH,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      if (ch->local_channel_func == 0) {
        ch->local_channel_func = LOCAL_VIRTUAL_RELAY_FUNC_SWITCH_RESTORE;
      }
      auto* r = initOrCastLocalElement<Supla::Control::LocalVirtualRelay>(
        idx, ch, el, true, RELAY_FLAGS);
      r->configureRelayFunction();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      uint32_t init_func = (func == 0)
        ? LOCAL_VIRTUAL_RELAY_FUNC_SWITCH_RESTORE : func;
      registerNewLocalChannel(
        Z2S_newElement<Supla::Control::LocalVirtualRelay>(RELAY_FLAGS),
        slot, d, init_func);
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_RELAY,
    "Local relay (GPIO)",
    LOCAL_GPIO_RELAY_NAME,
    SUPLA_CHANNELFNC_POWERSWITCH,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      int8_t pin = ch->local_relay_data.gpio_pin;
      bool highIsOn = ch->local_relay_data.high_is_on;

      auto* r = initOrCastLocalElement<Supla::Control::LocalRelay>(
        idx, ch, el, true, pin, highIsOn, RELAY_FLAGS);
      r->setDefaultStateRestore();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* r =
        Z2S_newElement<Supla::Control::LocalRelay>(-1, true, RELAY_FLAGS);
      registerNewLocalChannel(r, slot, d, func, nullptr, [](auto* r) {
        r->setLocalRelayGpioPin(-1);
        r->setLocalRelayHighIsOn(true);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_BINARY,
    "Local binary (GPIO)",
    LOCAL_GPIO_BINARY_NAME,
    SUPLA_CHANNELFNC_BINARY_SENSOR,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* b = initOrCastLocalElement<Supla::Sensor::LocalBinary>(
        idx, ch, el, true);
      b->updateLocalBinaryParams();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* b = Z2S_newElement<Supla::Sensor::LocalBinary>();
      registerNewLocalChannel(b, slot, d, func, nullptr, [](auto* b) {
        b->setLocalBinaryGpioPin(-1);
        b->setLocalBinaryInvertLogic(false);
        b->setLocalBinaryPullUp(false);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_HVAC,
    "Local hvac (GPIO)",
    LOCAL_GPIO_HVAC_NAME,
    SUPLA_CHANNELFNC_HVAC_THERMOSTAT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      int8_t pin = ch->local_hvac_data.gpio_pin;
      bool highIsOn = ch->local_hvac_data.high_is_on;

      auto* h = initOrCastLocalElement<Supla::Control::LocalHvac>(
        idx, ch, el, false, pin, highIsOn, ch->Supla_channel);
      h->enableDomesticHotWaterFunctionSupport();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* h = Z2S_newElement<Supla::Control::LocalHvac>(-1, true);
      registerNewLocalChannel(h, slot, d, func, nullptr, [](auto* h) {
        h->setLocalHvacGpioPin(-1);
        h->setLocalHvacHighIsOn(true);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_DS18B20,
    "Local DS18B20 (GPIO)",
    LOCAL_GPIO_DS18B20_NAME,
    SUPLA_CHANNELFNC_THERMOMETER,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      initOrCastLocalElement<Supla::Sensor::LocalDS18B20>(
          idx, ch, el, true, ch->local_ds18b20_data.gpio_pin,
          ch->local_ds18b20_data.sensor_address);
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* ds = Z2S_newElement<Supla::Sensor::LocalDS18B20>(4, nullptr);
      registerNewLocalChannel(ds, slot, d, func, nullptr, [](auto* ds) {
        ds->setLocalDS18B20GpioPin(4);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_HCSR04,
    "Local HC-SR04 (GPIO)",
    LOCAL_GPIO_HCSR04_NAME,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* hc = initOrCastLocalElement<Supla::Sensor::LocalHCSR04>(
          idx, ch, el, true);
      hc->updateLocalHcsr04Params();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* hc = Z2S_newElement<Supla::Sensor::LocalHCSR04>();
      registerNewLocalChannel(hc, slot, d, func, nullptr, [](auto* hc) {
        hc->setLocalHCSR04TrigPin(5);
        hc->setLocalHCSR04EchoPin(6);
        hc->setLocalHCSR04MinIn(0);
        hc->setLocalHCSR04MaxIn(500);
        hc->setLocalHCSR04MinOut(0);
        hc->setLocalHCSR04MaxOut(500);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_SHT3X,
    "Local SHT3x (I2C)",
    LOCAL_GPIO_SHT3X_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* sht = initOrCastLocalElement<Supla::Sensor::LocalSHT3x>(
          idx, ch, el, true);
      sht->updateLocalSHT3xParams();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* sht = Z2S_newElement<Supla::Sensor::LocalSHT3x>();
      registerNewLocalChannel(sht, slot, d, func, nullptr, [](auto* sht) {
        sht->setLocalSHT3xSdaPin(0);
        sht->setLocalSHT3xSclPin(0);
        sht->setLocalSHT3xAddress(0x44);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_SHT4X,
    "Local SHT4x (I2C)",
    LOCAL_GPIO_SHT4X_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* sht4 = initOrCastLocalElement<Supla::Sensor::LocalSHT4x>(
          idx, ch, el, true);
      sht4->updateLocalSHT4xParams();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* sht4 = Z2S_newElement<Supla::Sensor::LocalSHT4x>();
      registerNewLocalChannel(sht4, slot, d, func, nullptr, [](auto* sht4) {
        sht4->setLocalSHT4xSdaPin(0);
        sht4->setLocalSHT4xSclPin(0);
        sht4->setLocalSHT4xAddress(0x44);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_BH1750,
    "Local BH1750 (I2C)",
    LOCAL_GPIO_BH1750_NAME,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* bh = initOrCastLocalElement<Supla::Sensor::LocalBH1750>(
          idx, ch, el, true);
      bh->updateLocalBH1750Params();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* bh = Z2S_newElement<Supla::Sensor::LocalBH1750>();
      registerNewLocalChannel(bh, slot, d, func, nullptr, [](auto* bh) {
        bh->setLocalBH1750SdaPin(0);
        bh->setLocalBH1750SclPin(0);
        bh->setLocalBH1750Address(0x23);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_MAX44009,
    "Local MAX44009 (I2C)",
    LOCAL_GPIO_MAX44009_NAME,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* mx = initOrCastLocalElement<Supla::Sensor::LocalMAX44009>(
          idx, ch, el, true);
      mx->updateLocalMAX44009Params();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* mx = Z2S_newElement<Supla::Sensor::LocalMAX44009>();
      registerNewLocalChannel(mx, slot, d, func, nullptr, [](auto* mx) {
        mx->setLocalMAX44009SdaPin(0);
        mx->setLocalMAX44009SclPin(0);
        mx->setLocalMAX44009Address(0x4A);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_BME280,
    "Local BME280 (I2C)",
    LOCAL_I2C_BME280_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    &defaultInitFn<Supla::Sensor::LocalI2CGroupTH>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      addLocalI2CGroup<Supla::Sensor::LocalI2CGroupTH>(
        slot, d, func, 0x76, BMX280_GROUP_GPMS);
    },
    1 + 1
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_BMP280,
    "Local BMP280 (I2C)",
    LOCAL_I2C_BMP280_NAME,
    SUPLA_CHANNELFNC_THERMOMETER,
    true,
    &defaultInitFn<Supla::Sensor::LocalI2CGroupThermometer>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      addLocalI2CGroup<Supla::Sensor::LocalI2CGroupThermometer>(
        slot, d, func, 0x76, BMX280_GROUP_GPMS);
    },
    1 + 1
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_BME680,
    "Local BME680 (I2C)",
    LOCAL_I2C_BME680_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    &defaultInitFn<Supla::Sensor::LocalI2CGroupTH>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      addLocalI2CGroup<Supla::Sensor::LocalI2CGroupTH>(
        slot, d, func, 0x77, BME680_GROUP_GPMS);
    },
    1 + 2
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_SCD4X,
    "Local SCD4x (I2C)",
    LOCAL_I2C_SCD4X_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    &defaultInitFn<Supla::Sensor::LocalI2CGroupTH>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      addLocalI2CGroup<Supla::Sensor::LocalI2CGroupTH>(
        slot, d, func, 0x62, SCD4X_GROUP_GPMS);
    },
    1 + 1
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_AHTX0,
    "Local AHT10/AHT20 (I2C)",
    LOCAL_I2C_AHTX0_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    &defaultInitFn<Supla::Sensor::LocalI2CGroupTH>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      addLocalAHTx0(slot, d, func);
    }
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280,
    "Local AHT20+BMP280 (I2C)",
    LOCAL_I2C_AHT20_BMP280_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    &defaultInitFn<Supla::Sensor::LocalI2CGroupTH>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      addLocalI2CGroup<Supla::Sensor::LocalI2CGroupTH>(
        slot, d, func, 0x77, AHT20_BMP280_GROUP_GPMS);
    },
    1 + 1
  },
  {
    LOCAL_CHANNEL_TYPE_I2C_GROUP_GPM,
    "Local sensor group GPM (I2C)",
    nullptr,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* gpm = initOrCastLocalElement<Supla::Sensor::LocalI2CGroupGPM>(
          idx, ch, el, true);
      gpm->applyDefaults();
    },
    nullptr   // created only together with its group's reading channel
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_ADC,
    "Local ADC (GPIO)",
    LOCAL_GPIO_ADC_NAME,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* adc = initOrCastLocalElement<Supla::Sensor::LocalADC>(
          idx, ch, el, true);
      adc->updateLocalAdcParams();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* adc = Z2S_newElement<Supla::Sensor::LocalADC>();
      registerNewLocalChannel(adc, slot, d, func, nullptr, [](auto* adc) {
        adc->setLocalAdcPin(34);
        adc->setLocalAdcAttenuation(3);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_GPIO_PWM,
    "Local PWM (GPIO)",
    LOCAL_GPIO_PWM_NAME,
    SUPLA_CHANNELFNC_DIMMER,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* pwm = initOrCastLocalElement<Supla::Control::LocalPWM>(
          idx, ch, el, true);
      pwm->updateLocalPwmParams();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* pwm = Z2S_newElement<Supla::Control::LocalPWM>();
      registerNewLocalChannel(pwm, slot, d, func, nullptr, [](auto* pwm) {
        pwm->setLocalPwmGpioPin(-1);
        pwm->setLocalPwmFreqHz(5000);
        pwm->setLocalPwmMinDuty(0);
        pwm->setLocalPwmMaxDuty(100);
        pwm->setLocalPwmInvertLogic(false);
        pwm->setLocalPwmResolutionBits(10);
      });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_SWITCHBOT,
    "Switchbot object",
    nullptr,
    SUPLA_CHANNELFNC_POWERSWITCH,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* sb = initOrCastLocalElement<Supla::Control::SwitchBotRelay>(
          idx, ch, el, true, ch->local_channel_func);
      sb->setDefaultFunction(SUPLA_CHANNELFNC_POWERSWITCH);
      sb->setDefaultStateRestore();

      channel_extended_data_sb_t sb_data = {};
      if (sb->loadChannelExtendedData(
            CHANNEL_EXTENDED_DATA_TYPE_SB, (uint8_t*)&sb_data)) {
        log_i("SwitchBot device BLE address: %s", sb_data.ble_mac_address);
        log_i(
          "SwitchBot device token: %s (%u)", sb_data.token, 
          sb_data.token_size);
        log_i("SwitchBot device json payload: %s (%u)",
              sb_data.json_payload, sb_data.json_payload_size);
        sb->updateSwitchBotData(sb_data, SB_UPDATE_DATA_LOAD_DIR);
      }
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* sb = Z2S_newElement<Supla::Control::SwitchBotRelay>(func);
      registerNewLocalChannel(
          sb, slot, d, func,
          Supla::Control::SwitchBotRelay::getSwitchBotChannelName(func));
    }
  },
  {
    LOCAL_CHANNEL_TYPE_VIRTUAL_HVAC,
    "Local virtual hvac",
    LOCAL_VIRTUAL_HVAC_NAME,
    SUPLA_CHANNELFNC_HVAC_THERMOSTAT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      Supla::Control::LocalVirtualHvac* vh = nullptr;
      if (el) {
        vh = static_cast<Supla::Control::LocalVirtualHvac*>(el);
      } else {
        auto* voi = new Supla::Control::VirtualOutputInterface();
        vh = new Supla::Control::LocalVirtualHvac(
          voi, nullptr, ch->Supla_channel);
        vh->setZ2SChannel(idx, ch);
        vh->setInitialCaption(LOCAL_VIRTUAL_HVAC_NAME);
        vh->setDefaultFunction(SUPLA_CHANNELFNC_HVAC_THERMOSTAT);
      }
      vh->enableDomesticHotWaterFunctionSupport();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* voi = new Supla::Control::VirtualOutputInterface();
      auto* vh = Z2S_newElement<Supla::Control::LocalVirtualHvac>(voi);
      registerNewLocalChannel(vh, slot, d, func);
    }
  },
  {
    LOCAL_CHANNEL_TYPE_VIRTUAL_BINARY,
    "Local virtual binary",
    LOCAL_VIRTUAL_BINARY_NAME,
    SUPLA_CHANNELFNC_BINARY_SENSOR,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* vb = initOrCastLocalElement<Supla::Sensor::LocalVirtualBinary>(
          idx, ch, el, true, true);
      vb->setDefaultFunction(SUPLA_CHANNELFNC_BINARY_SENSOR);
      //log_i("registering notification");
      if (Supla::Notification::RegisterNotification(
            vb->getZ2SChannelNumber(), false, true)) {
        vb->registerNotification();
      }
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      registerNewLocalChannel(
          Z2S_newElement<Supla::Sensor::LocalVirtualBinary>(true),
          slot, d, func);
    }
  },
  {
    LOCAL_CHANNEL_TYPE_REMOTE_THERMOMETER,
    "Local remote thermometer",
    LOCAL_REMOTE_THERMOMETER_NAME,
    SUPLA_CHANNELFNC_THERMOMETER,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* rt = initOrCastLocalElement<Supla::Sensor::Z2S_RemoteThermometer>(
          idx, ch, el, true);
      if (!rt->getConnectedThermometerTimeoutMs()) {
        rt->setConnectedThermometerTimeoutValue(30);
      }
    },
    &defaultAddFn<Supla::Sensor::Z2S_RemoteThermometer>
  },
  {
    LOCAL_CHANNEL_TYPE_REMOTE_RELAY,
    "Local remote relay",
    LOCAL_REMOTE_RELAY_NAME,
    SUPLA_CHANNELFNC_POWERSWITCH,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* rr = initOrCastLocalElement<Supla::Control::Z2S_RemoteRelay>(
          idx, ch, el, true, &Z2S_NetworkClient, 0xFF);
      rr->setDefaultFunction(SUPLA_CHANNELFNC_POWERSWITCH);
      rr->setDefaultStateRestore();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* rr =
        Z2S_newElement<Supla::Control::Z2S_RemoteRelay>(&Z2S_NetworkClient, 0xFF);
      rr->setDefaultStateRestore();
      registerNewLocalChannel(rr, slot, d, func);
    }
  },
  {
    LOCAL_CHANNEL_TYPE_CALC_THERMOMETER,
    "Local calculated thermometer",
    LOCAL_CALCULATED_THERMOMETER_NAME,
    SUPLA_CHANNELFNC_THERMOMETER,
    true,
    &defaultInitFn<Supla::Sensor::CalculatedThermometer>,
    &defaultAddFn<Supla::Sensor::CalculatedThermometer>
  },
  {
    LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER,
    "Local virtual thermhygrometer",
    LOCAL_VIRTUAL_THERM_HYGRO_METER_NAME,
    SUPLA_CHANNELFNC_HUMIDITYANDTEMPERATURE,
    true,
    &defaultInitFn<Supla::Sensor::LocalVirtualThermHygroMeter>,
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      // No source until the user enters one: the zeroed channel record
      // would otherwise copy channel 0 if that is a T/H channel. Without a
      // source the values come from Lua (z2s.set_temperature/set_humidity).
      registerNewLocalChannel(
        Z2S_newElement<Supla::Sensor::LocalVirtualThermHygroMeter>(),
        slot, d, func,
        nullptr, [](auto* vth) { vth->setSourceChannel(0xFF); });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_VIRTUAL_GPM,
    "Local virtual GPM",
    LOCAL_VIRTUAL_GPM_NAME,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    &defaultInitFn<Supla::Sensor::LocalVirtualGPM>,
    &defaultAddFn<Supla::Sensor::LocalVirtualGPM>
  },
  {
    LOCAL_CHANNEL_TYPE_CALC_GPM,
    "Local calculated GPM",
    LOCAL_CALCULATED_GPM_NAME,
    SUPLA_CHANNELFNC_GENERAL_PURPOSE_MEASUREMENT,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* cgpm = initOrCastLocalElement<Supla::Sensor::CalculatedGPM>(
          idx, ch, el, true);
      cgpm->configureFunctionDefaults();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      // No destination until the user enters one: the zeroed channel record
      // would otherwise point a controller function at channel 0
      registerNewLocalChannel(
        Z2S_newElement<Supla::Sensor::CalculatedGPM>(), slot, d, func, nullptr,
        [](auto* cgpm) { cgpm->setDestinationChannel(0xFF); });
    }
  },
  {
    LOCAL_CHANNEL_TYPE_HTTP_BINARY,
    "Http binary",
    LOCAL_HTTP_BINARY_NAME,
    SUPLA_CHANNELFNC_BINARY_SENSOR,
    true,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      auto* hb = initOrCastLocalElement<Supla::Sensor::HttpBinary>(
          idx, ch, el, true, true);
      hb->setDefaultFunction(SUPLA_CHANNELFNC_BINARY_SENSOR);
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      auto* hb = Z2S_newElement<Supla::Sensor::HttpBinary>(true);
      registerNewLocalChannel(hb, slot, d, func, nullptr, [slot](auto* hb) {
        hb->setRefreshValue(30);
        hb->setExtendedDataType(CHANNEL_EXTENDED_DATA_TYPE_HTTP_BINARY);
        hb->setChannelUserDataFlags(USER_DATA_FLAG_HAS_EXTENDED_DATA, false);

        channel_extended_data_http_binary_t hb_data = {};
        hb->saveChannelExtendedData(
          CHANNEL_EXTENDED_DATA_TYPE_HTTP_BINARY, (uint8_t*)&hb_data);
      });
    }
  },
#if Z2S_SDK_HAS_SUPLAN
  {
    LOCAL_CHANNEL_TYPE_SUPLAN_REMOTE,
    "Remote SUPLA channel",
    "REMOTE SUPLA CHANNEL",
    SUPLA_CHANNELFNC_NONE,
    false,
    [](uint16_t idx, z2s_device_params_t* ch, Supla::Element* el) {
      initOrCastLocalElement<Supla::Z2S_SupLanRemote>(
        idx, ch, el, false)->applySettings();
    },
    [](uint8_t slot, const LocalChannelDescriptor& d, uint32_t func, uint8_t) {
      // no Supla channel: a number above them, like a logic gate
      uint8_t free_id = Z2S_findFirstFreeLocalActionHandlerId();
      auto* remote = Z2S_newElement<Supla::Z2S_SupLanRemote>();
      Z2S_setLocalChannelData(
        remote->getZ2SCorePtr(), slot, free_id, NO_CUSTOM_CMD_SID,
        d.default_caption, SUPLA_CHANNELFNC_NONE, 0xFF, d.type,
        func ? func : Supla::Z2S_SupLanRemote::SOURCE_LAN, 0xFF, true);
      remote->applySettings();
    }
  },
#endif
  {
    LOCAL_CHANNEL_TYPE_GATEWAY_EVENTS,
    "Gateway events",
    nullptr,
    SUPLA_CHANNELFNC_NONE,
    false,
    nullptr,
    nullptr
  }
};

const LocalChannelDescriptor* findLocalChannelDescriptor(uint8_t type) {
  for (const auto& desc : LOCAL_CHANNEL_REGISTRY) {
    if (desc.type == type) {
      return &desc;
    }
  }
  return nullptr;
}

}  // namespace

/*****************************************************************************/

const char* getZ2SDeviceLocalActionHandlerTypeName(
    z2s_device_params_t* _z2s_channel) {

  if (const auto* desc = findLocalChannelDescriptor(
      _z2s_channel->local_channel_type)) {
    
    return desc->type_name;
  }
  return "Unknown local object!";
}

/*****************************************************************************/

void initZ2SDeviceLocalActionHandler(
    uint16_t channel_index, z2s_device_params_t* _z2s_channel,
    Supla::Element* element) {

  const auto* desc = findLocalChannelDescriptor(
    _z2s_channel->local_channel_type);
  
  if (desc && desc->init_fn) {
    
    desc->init_fn(channel_index, _z2s_channel, element);
  }
}

/*****************************************************************************/

int16_t addZ2SDeviceLocalActionHandler(
    uint8_t local_channel_type, uint32_t local_channel_func,
    uint8_t logic_operator) {

  uint8_t first_free_slot = Z2S_findFirstFreeChannelsTableSlot();
  if (first_free_slot == 0xFF) {
    return -1;
  }

  const auto* desc = findLocalChannelDescriptor(local_channel_type);
  if (!desc || !desc->add_fn) {
    log_i("unknown local action handler channel type 0%u", local_channel_type);
    return -1;
  }

  if (desc->channels_count > 1) {

    // a local sensor group is created completely or not at all
    uint8_t free_slots = 0;
    for (uint16_t i = 0; i < Z2S_CHANNELS_MAX_NUMBER; i++) {
      if (!elementsStorage.checkPosition(i))
        free_slots++;
    }
    if (free_slots < desc->channels_count) {
      log_e("%s: %u free channel slots needed, %u available", 
            desc->type_name, desc->channels_count, free_slots);
      return -1;
    }
    if (Z2S_Core::findFreeLocalGroupId() == 0) {
      log_e("%s: all %u local sensor groups are used", desc->type_name,
            LOCAL_GROUP_IDS_NUMBER);
      return -1;
    }
  }

  desc->add_fn(first_free_slot, *desc, local_channel_func, logic_operator);

  if (!Supla::Storage::IsStateStorageValid()) {
    Supla::Storage::WriteStateStorage();
  }
  Supla::Storage::ConfigInstance()->commit();

  if (desc->disconnect_on_add) {
    Supla::Network::DisconnectProtocols();
  }

  return first_free_slot;
}

/*****************************************************************************/

bool Z2S_getNextLocalGroupSubdeviceDetails(
    uint16_t& sent_mask, TDS_SubdeviceDetails& details) {

  for (Z2S_Core* core : Z2S_Cores) {

    if (!core || (core->getChannelSubId() != LOCAL_I2C_GROUP_SID_MAIN) ||
        !core->isLocalI2CGroupType())
      continue;

    uint8_t group_id = core->getLocalGroupId();
    if (!group_id)
      continue;

    uint16_t group_bit = 1 << (group_id - LOCAL_GROUP_ID_FIRST);
    if (sent_mask & group_bit)
      continue;

    const char* product = "?";
    switch (core->getZ2SLocalChannelType()) {
      case LOCAL_CHANNEL_TYPE_I2C_BME280: product = "BME280"; break;
      case LOCAL_CHANNEL_TYPE_I2C_BMP280: product = "BMP280"; break;
      case LOCAL_CHANNEL_TYPE_I2C_BME680: product = "BME680"; break;
      case LOCAL_CHANNEL_TYPE_I2C_SCD4X:  product = "SCD4x";  break;
      case LOCAL_CHANNEL_TYPE_I2C_AHT20_BMP280:
        product = "AHT20+BMP280"; break;
    }

    details = {};
    details.SubDeviceId = group_id;

    snprintf(details.Name, SUPLA_DEVICE_NAME_MAXSIZE, "%s (Local::%s)",
             core->getZ2SChannelName(), product);
    snprintf(details.ProductCode, SUPLA_SUBDEVICE_PRODUCT_CODE_MAXSIZE, "%s",
             product);
    snprintf(details.SerialNumber, SUPLA_SUBDEVICE_SERIAL_NUMBER_MAXSIZE,
             "LOCAL-I2C-SDA%u-SCL%u-0x%02X", core->getLocalI2CGroupSdaPin(),
             core->getLocalI2CGroupSclPin(),
             static_cast<uint8_t>(core->getLocalI2CGroupAddress()));

    sent_mask |= group_bit;
    return true;
  }
  return false;
}

/*****************************************************************************/
