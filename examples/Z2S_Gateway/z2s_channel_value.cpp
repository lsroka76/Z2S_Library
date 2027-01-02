#include "z2s_channel_value.h"

#include <cstring>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/control/hvac_base.h>
#include <supla/control/roller_shutter_interface.h>
#include <supla/sensor/electricity_meter.h>
#include <supla/sensor/general_purpose_channel_base.h>

#include <Z2S_common.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_suplan_remote.h>
#include <Z2S_control/Z2S_trv_interface.h>

#include "z2s_devices_table.h"
#include <Z2S_control/rgbhsv.h>
#include <cmath>

static bool fieldEq(const char* field, const char* literal) {
  return field && (strcmp(field, literal) == 0);
}

// hue 0..359 / saturation 0..100 of a colour (black: 0)
static Z2S_ValSnapshot hueSat(uint8_t r, uint8_t g, uint8_t b, bool hue) {
  ColorRGB rgb = { r / 255.0f, g / 255.0f, b / 255.0f };
  ColorHSV hsv = rgbToHsv(rgb);
  if (hue) {
    return Z2S_ValSnapshot::makeInt(
      hsv.m_s > 0.0f ? (static_cast<int32_t>(lroundf(hsv.m_h * 360)) % 360) : 0);
  }
  return Z2S_ValSnapshot::makeInt(static_cast<int32_t>(lroundf(hsv.m_s * 100)));
}

static Z2S_ValSnapshot lightHueSat(const Supla::Channel* ch, bool hue) {
  return hueSat(ch->getValueRed(), ch->getValueGreen(), ch->getValueBlue(), hue);
}

// After a restart the channel says "not heating" until the real state is
// known: a Zigbee thermostat has to report it (or its state from before a
// planned restart is restored), a local one first waits up to
// 30 s for its thermometer (startup delay of HvacBase).
static bool hvacOutputKnown(Supla::Control::HvacBase* hvac, Z2S_Core* core) {
  if (core && core->isHvacChannel()) {
    auto* trv = static_cast<Supla::Control::Z2S_TRVInterface*>(
      core->getZ2SElementPtr());
    return hvac->isThermostatDisabled() ||
           (trv && trv->isTRVRunningStateKnown());
  }
  return !hvac->isWeeklyScheduleStartupDelay();
}

int Z2S_valveOpening(Supla::Control::HvacBase* hvac, Z2S_Core* core) {
  if (!hvac || !core || !core->isHvacChannel()) return -1;
  auto* trv = static_cast<Supla::Control::Z2S_TRVInterface*>(
    core->getZ2SElementPtr());
  if (!trv || trv->isOnOffOnly()) return -1;
  // off: closed, whatever was reported before
  if (!hvac->isThermostatDisabled() && !trv->isTRVValveOpeningKnown()) return -2;
  return trv->getOutputValue();
}

// Setpoint of a PI / PID controller; a thermostat as its source decides. Only
// reads: getEffectiveSetpoint() is for the main loop.
static Z2S_ValSnapshot controllerSetpoint(Supla::Sensor::CalculatedGPM* c) {
  if (c->getZ2SLocalChannelFunc() == CALCULATED_GPM_FUNC_LINEAR_MAP) return Z2S_ValSnapshot::makeNil();
  Supla::Element* src = Z2S_Core::getSuplaElementByChannelNumber(c->getSourceChannel());
  if (!src || !src->getChannel() || src->getChannel()->getChannelType() != SUPLA_CHANNELTYPE_HVAC) {
    return Z2S_ValSnapshot::makeNum(c->getCalculatedGpmParam1());
  }
  auto* hvac = static_cast<Supla::Control::HvacBase*>(src);
  const int mode = hvac->getMode();
  const bool cool = mode == SUPLA_HVAC_MODE_COOL ||
                    (mode == SUPLA_HVAC_MODE_HEAT_COOL && c->getCalculatedGpmParam2() < 0.0f) ||
                    (mode != SUPLA_HVAC_MODE_HEAT && mode != SUPLA_HVAC_MODE_HEAT_COOL && hvac->isCoolingSubfunction());
  const int sp = cool ? hvac->getTemperatureSetpointCool() : hvac->getTemperatureSetpointHeat();
  return sp == INT16_MIN ? Z2S_ValSnapshot::makeNil() : Z2S_ValSnapshot::makeNum(sp * 0.01);
}

#if Z2S_SDK_HAS_SUPLAN
static Z2S_ValSnapshot remoteValue(const Z2S_Remote::Snapshot& s,
                                   const char* field) {
  if (fieldEq(field, "online")) return Z2S_ValSnapshot::makeBool(s.available);
  if (fieldEq(field, "battery") || fieldEq(field, "rssi")) return Z2S_ValSnapshot::makeNil();

  using Value = Z2S_Remote::Value;
  if (fieldEq(field, "hue") || fieldEq(field, "sat")) {
    const Value r = read(s, "r"), g = read(s, "g"), b = read(s, "b");
    if (!r || (s.type != Z2S_Remote::T_RGB && s.type != Z2S_Remote::T_DIMMER_RGB)) {
      return Z2S_ValSnapshot::makeNil();
    }
    return hueSat(r.v, g.v, b.v, fieldEq(field, "hue"));
  }

  const Value value = read(s, field);
  switch (value.kind) {
    case Value::BOOL:   return Z2S_ValSnapshot::makeBool(value.v != 0);
    case Value::INT:    return Z2S_ValSnapshot::makeInt(static_cast<int32_t>(value.v));
    case Value::NUMBER: return Z2S_ValSnapshot::makeNum(value.v);
    default:            return Z2S_ValSnapshot::makeNil();
  }
}
#endif

Z2S_ValSnapshot Z2S_readChannelValue(
    uint8_t ch_num, const char* field, int32_t phase_arg) {

  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());

  if (ch_num == GATEWAY_EVENTS_CHANNEL_NUMBER) {
    return fieldEq(field, "online") ? Z2S_ValSnapshot::makeBool(true)
                                    : Z2S_ValSnapshot::makeNil();
  }

  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch_num);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch_num);
  if (!el) {
    return Z2S_ValSnapshot::makeNil();
  }

#if Z2S_SDK_HAS_SUPLAN
  if (auto* remote = getSupLanRemotePtr(ch_num)) {
    return remoteValue(remote->snapshot(), field);
  }
#endif

  Supla::Channel* ch = el->getChannel();

  // Universal diagnostic fields
  if (fieldEq(field, "online")) {
    return Z2S_ValSnapshot::makeBool(ch ? ch->isStateOnline() : true);
  }
  if (fieldEq(field, "battery")) {
    uint8_t bat = core ? core->getZbDeviceLastBatteryLevelPercentage() : 0xFF;
    if (bat > 100 && ch) bat = ch->getBatteryLevel();
    return (bat <= 100) ? Z2S_ValSnapshot::makeInt(bat) : Z2S_ValSnapshot::makeNil();
  }
  if (fieldEq(field, "rssi")) {
    return core ? Z2S_ValSnapshot::makeInt(core->getZbDeviceLastRSSI())
                : Z2S_ValSnapshot::makeNil();
  }

  // Non-Supla-channel local element (Logic Gate)
  if (!ch) {
    if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {
      if (fieldEq(field, "mask") || fieldEq(field, "value")) {
        return Z2S_ValSnapshot::makeInt(
            static_cast<int32_t>(core->getLogicValue() & core->getLogicMask()));
      }
      if (fieldEq(field, "pins")) {
        return Z2S_ValSnapshot::makeInt(core->getLogicPinsNumber());
      }
      uint8_t res = core->getLastLogicResult();
      return (res == 0xFF) ? Z2S_ValSnapshot::makeNil()
                           : Z2S_ValSnapshot::makeBool(res == 1);
    }
    return Z2S_ValSnapshot::makeNil();
  }

  switch (ch->getChannelType()) {
    case SUPLA_CHANNELTYPE_BINARYSENSOR:
      return Z2S_ValSnapshot::makeBool(ch->getValueBool());

    case SUPLA_CHANNELTYPE_RELAY:
      if (ch->isRollerShutterRelayType()) {
        auto* rs = static_cast<Supla::Control::RollerShutterInterface*>(el);
        int pos = rs->getCurrentPosition();
        return (pos >= 0 && pos <= 100) ? Z2S_ValSnapshot::makeInt(pos)
                                        : Z2S_ValSnapshot::makeNil();
      }
      return Z2S_ValSnapshot::makeBool(ch->getValueBool());

    case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE: {
      // TValve_Value byte 0: 0 = open, non-zero = closed (same byte read by getValueBool)
      bool closed = ch->getValueBool();
      return Z2S_ValSnapshot::makeBool(fieldEq(field, "closed") ? closed : !closed);
    }

    case SUPLA_CHANNELTYPE_THERMOMETER: {
      double t = ch->getValueDouble();
      return (t <= -272.0) ? Z2S_ValSnapshot::makeNil() : Z2S_ValSnapshot::makeNum(t);
    }

    case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR: {
      if (fieldEq(field, "humi") || fieldEq(field, "humidity")) {
        double h = ch->getValueDoubleSecond();
        return (h < 0.0) ? Z2S_ValSnapshot::makeNil() : Z2S_ValSnapshot::makeNum(h);
      }
      double t = ch->getValueDoubleFirst();
      return (t <= -272.0) ? Z2S_ValSnapshot::makeNil() : Z2S_ValSnapshot::makeNum(t);
    }

    case SUPLA_CHANNELTYPE_PRESSURESENSOR: {
      double p = ch->getValueDouble();
      return (p < 0.0) ? Z2S_ValSnapshot::makeNil() : Z2S_ValSnapshot::makeNum(p);
    }

    case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
    case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER: {
      if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_CALC_GPM) {
        auto* c = static_cast<Supla::Sensor::CalculatedGPM*>(el);
        if (c->isControlAlgorithmFunc()) {
          if (fieldEq(field, "enabled"))  return Z2S_ValSnapshot::makeBool(c->isControllerEnabled());
          if (fieldEq(field, "setpoint")) return controllerSetpoint(c);
        }
      }
      auto* gpm = static_cast<Supla::Sensor::GeneralPurposeChannelBase*>(el);
      return Z2S_ValSnapshot::makeNum(gpm->getCalculatedValue());
    }

    case SUPLA_CHANNELTYPE_DIMMER: {
      if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
        auto* pwm = static_cast<Supla::Control::LocalPWM*>(el);
        return Z2S_ValSnapshot::makeInt(pwm->getPWM());
      }
      if (fieldEq(field, "cct")) {
        return Z2S_ValSnapshot::makeInt(ch->getValueWhiteTemperature());
      }
      return Z2S_ValSnapshot::makeInt(ch->getValueBrightness());
    }

    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER: {
      if (fieldEq(field, "hue") || fieldEq(field, "sat")) {
        return lightHueSat(ch, fieldEq(field, "hue"));
      }
      if (fieldEq(field, "mode")) {
        return Z2S_ValSnapshot::makeInt(ch->getValueColorBrightness() > 0 ? 2 : 0);
      }
      if (fieldEq(field, "r")) return Z2S_ValSnapshot::makeInt(ch->getValueRed());
      if (fieldEq(field, "g")) return Z2S_ValSnapshot::makeInt(ch->getValueGreen());
      if (fieldEq(field, "b")) return Z2S_ValSnapshot::makeInt(ch->getValueBlue());
      return Z2S_ValSnapshot::makeInt(ch->getValueColorBrightness());
    }

    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED: {
      if (fieldEq(field, "hue") || fieldEq(field, "sat")) {
        return lightHueSat(ch, fieldEq(field, "hue"));
      }
      if (fieldEq(field, "mode")) {
        // white and colour are never on together
        return Z2S_ValSnapshot::makeInt(
          ch->getValueColorBrightness() > 0 ? 2 : (ch->getValueBrightness() > 0 ? 1 : 0));
      }
      if (fieldEq(field, "color")) return Z2S_ValSnapshot::makeInt(ch->getValueColorBrightness());
      if (fieldEq(field, "cct"))   return Z2S_ValSnapshot::makeInt(ch->getValueWhiteTemperature());
      if (fieldEq(field, "r"))     return Z2S_ValSnapshot::makeInt(ch->getValueRed());
      if (fieldEq(field, "g"))     return Z2S_ValSnapshot::makeInt(ch->getValueGreen());
      if (fieldEq(field, "b"))     return Z2S_ValSnapshot::makeInt(ch->getValueBlue());
      return Z2S_ValSnapshot::makeInt(ch->getValueBrightness());
    }

    case SUPLA_CHANNELTYPE_HVAC: {
      auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
      if (fieldEq(field, "mode")) {
        return Z2S_ValSnapshot::makeInt(hvac->getMode());
      }
      if (fieldEq(field, "heating") || fieldEq(field, "cooling")) {
        if (!hvacOutputKnown(hvac, core)) {
          return Z2S_ValSnapshot::makeNil();
        }
        return Z2S_ValSnapshot::makeBool(fieldEq(field, "heating")
                                           ? ch->isHvacFlagHeating()
                                           : ch->isHvacFlagCooling());
      }
      if (fieldEq(field, "valve")) {
        const int valve = Z2S_valveOpening(hvac, core);
        return valve < 0 ? Z2S_ValSnapshot::makeNil()
                         : Z2S_ValSnapshot::makeInt(valve);
      }
      if (fieldEq(field, "cool")) {
        int sp = hvac->getTemperatureSetpointCool();
        return (sp == INT16_MIN) ? Z2S_ValSnapshot::makeNil()
                                 : Z2S_ValSnapshot::makeNum(sp * 0.01);
      }
      // what it measures, or gets from its thermometer
      if (fieldEq(field, "temperature") || fieldEq(field, "temp")) {
        const int16_t room = hvac->getPrimaryTemp();
        return (room <= -27300) ? Z2S_ValSnapshot::makeNil()   // INT16_MIN too
                                : Z2S_ValSnapshot::makeNum(room * 0.01);
      }
      int sp = hvac->getTemperatureSetpointHeat();
      return (sp == INT16_MIN) ? Z2S_ValSnapshot::makeNil()
                               : Z2S_ValSnapshot::makeNum(sp * 0.01);
    }

    case SUPLA_CHANNELTYPE_ELECTRICITY_METER: {
      auto* em = static_cast<Supla::Sensor::ElectricityMeter*>(el);
      int p = (phase_arg >= 1 && phase_arg <= MAX_PHASES) ? (phase_arg - 1) : 0;

      if (fieldEq(field, "voltage")) {
        return Z2S_ValSnapshot::makeNum(em->getVoltage(p) * 0.01);
      }
      if (fieldEq(field, "current")) {
        return Z2S_ValSnapshot::makeNum(em->getCurrent(p) * 0.001);
      }
      if (fieldEq(field, "freq")) {
        return Z2S_ValSnapshot::makeNum(em->getFreq() * 0.01);
      }
      if (fieldEq(field, "energy") || fieldEq(field, "fwd_energy")) {
        if (phase_arg == 0) {
          uint64_t sum = em->getFwdActEnergy(0) + em->getFwdActEnergy(1) + em->getFwdActEnergy(2);
          return Z2S_ValSnapshot::makeNum(static_cast<double>(sum) * 0.00001);
        }
        return Z2S_ValSnapshot::makeNum(static_cast<double>(em->getFwdActEnergy(p)) * 0.00001);
      }
      if (fieldEq(field, "rvr_energy")) {
        if (phase_arg == 0) {
          uint64_t sum = em->getRvrActEnergy(0) + em->getRvrActEnergy(1) + em->getRvrActEnergy(2);
          return Z2S_ValSnapshot::makeNum(static_cast<double>(sum) * 0.00001);
        }
        return Z2S_ValSnapshot::makeNum(static_cast<double>(em->getRvrActEnergy(p)) * 0.00001);
      }
      // Default / "power": active power in Watts (3-phase sum if phase == 0)
      if (phase_arg == 0) {
        int64_t sum = em->getPowerActive(0) + em->getPowerActive(1) + em->getPowerActive(2);
        return Z2S_ValSnapshot::makeNum(static_cast<double>(sum) * 0.00001);
      }
      return Z2S_ValSnapshot::makeNum(static_cast<double>(em->getPowerActive(p)) * 0.00001);
    }

    default:
      return Z2S_ValSnapshot::makeNil();
  }
}

Z2S_ValSnapshot Z2S_readGatePinValue(uint8_t gate_ch, uint8_t pin) {
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());

  Z2S_Core* core = Z2S_Core::getZ2SCoreByChannelNumber(gate_ch);
  if (!core || core->getZ2SLocalChannelType() != LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {
    return Z2S_ValSnapshot::makeNil();
  }
  uint32_t bit = (1UL << pin);
  if ((core->getLogicMask() & bit) == 0) {
    return Z2S_ValSnapshot::makeNil();
  }
  return Z2S_ValSnapshot::makeBool((core->getLogicValue() & bit) != 0);
}
