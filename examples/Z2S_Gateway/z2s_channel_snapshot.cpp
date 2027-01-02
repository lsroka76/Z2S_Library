#include "z2s_channel_snapshot.h"

#include <Arduino.h>
#include <cmath>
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
#include <Z2S_control/Z2S_rgbcct_interface.h>
#include <Z2S_control/Z2S_suplan_remote.h>

#include "z2s_channel_value.h"
#include "z2s_devices_table.h"

static constexpr uint8_t NO_CHANNEL = 0xFF;

void Z2S_copyUtf8(char* dst, size_t dst_size, const char* src) {
  if (!dst || dst_size == 0) return;
  dst[0] = '\0';
  if (!src) return;
  size_t n = strnlen(src, dst_size - 1);
  // never cut a UTF-8 sequence in half
  while (n > 0 && (static_cast<uint8_t>(src[n]) & 0xC0) == 0x80) n--;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

static inline void setV(TftChSnap& s, uint8_t i, double v) {
  if (std::isnan(v) || std::isinf(v)) return;
  s.v[i] = static_cast<float>(v);
  s.v_valid |= (1U << i);
}

// What a light can do, and its colour
static void readLight(TftChSnap& s, Supla::Element* el, uint8_t local_type) {
  Supla::Channel* ch = el->getChannel();
  switch (ch->getDefaultFunction()) {
    case SUPLA_CHANNELFNC_RGBLIGHTING:
      s.can_color = true;
      break;
    case SUPLA_CHANNELFNC_DIMMERANDRGBLIGHTING:
    case SUPLA_CHANNELFNC_DIMMER_CCT_AND_RGB:
      s.can_color = s.can_white = true;
      break;
    default:
      s.can_white = true;
  }
  if (local_type != 0) return;                  // Local PWM
  auto* light = static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el);
  if (light->hasColorTemperature() && !light->isLegacyCCT()) s.cct = light->getColorTemperaturePct();
  if (s.can_color) {
    s.rgb = static_cast<uint32_t>(ch->getValueRed()) << 16 | static_cast<uint32_t>(ch->getValueGreen()) << 8 |
            ch->getValueBlue();
  }
}

static uint8_t styleFromFunction(uint32_t fnc) {
  switch (fnc) {
    case SUPLA_CHANNELFNC_LIGHTSWITCH:
    case SUPLA_CHANNELFNC_STAIRCASETIMER:
      return TFT_STYLE_LIGHT;
    case SUPLA_CHANNELFNC_POWERSWITCH:
      return TFT_STYLE_POWER;
    case SUPLA_CHANNELFNC_OPENINGSENSOR_GATEWAY:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_GATE:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_GARAGEDOOR:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_ROLLERSHUTTER:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_ROOFWINDOW:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_WINDOW:
      return TFT_STYLE_OPENING;
    case SUPLA_CHANNELFNC_FLOOD_SENSOR:
      return TFT_STYLE_FLOOD;
    case SUPLA_CHANNELFNC_MOTION_SENSOR:
      return TFT_STYLE_MOTION;
    default:
      return TFT_STYLE_GENERIC;
  }
}

static bool isGate(uint32_t fnc) {
  switch (fnc) {
    case SUPLA_CHANNELFNC_CONTROLLINGTHEGATEWAYLOCK:
    case SUPLA_CHANNELFNC_CONTROLLINGTHEGATE:
    case SUPLA_CHANNELFNC_CONTROLLINGTHEGARAGEDOOR:
    case SUPLA_CHANNELFNC_CONTROLLINGTHEDOORLOCK:
    case SUPLA_CHANNELFNC_ROLLER_GARAGE_DOOR:
      return true;
    default:
      return false;
  }
}

#if Z2S_SDK_HAS_SUPLAN
// Channel of another SUPLA device: shown, and with the source "LAN: read and
// control" relays, valves and thermostats can be controlled
static void readRemote(TftChSnap& s, const Z2S_Remote::Snapshot& r,
                       bool can_control) {
  using namespace Z2S_Remote;

  s.kind     = TFT_CK_OTHER;   // no value yet: the type is not known
  s.readonly = true;
  s.online   = r.usable();
  if (!s.online) return;

  s.style = styleFromFunction(r.function);
  s.gate  = isGate(r.function);
  s.readonly = !(can_control && !isShutter(r) &&
                 (r.type == T_RELAY || r.type == T_VALVE || r.type == T_HVAC));
  s.view_only = s.readonly;
  auto set = [&](uint8_t i, const char* field) {
    const Value v = read(r, field);
    if (v) setV(s, i, v.v);
    return v && v.v > 0;
  };

  switch (r.type) {
    case T_RELAY:
      s.kind = isShutter(r) ? TFT_CK_SHUTTER : TFT_CK_RELAY;
      if (s.kind == TFT_CK_SHUTTER) {
        set(0, nullptr);
        s.on = (s.v_valid & 1) && s.v[0] < 100;   // "on" = not fully closed
      } else {
        s.on = r.value[0] != 0;
      }
      break;
    case T_VALVE:       s.kind = TFT_CK_VALVE;  s.on = r.value[0] == 0; break;
    case T_BINARY:      s.kind = TFT_CK_BINARY; s.on = r.value[0] != 0; break;
    case T_THERMOMETER: s.kind = TFT_CK_THERMOMETER; set(0, nullptr);   break;
    case T_TEMP_HUMI:
      s.kind = TFT_CK_TEMP_HUMI;
      set(0, nullptr);
      set(1, "humi");
      break;
    case T_PRESSURE:    s.kind = TFT_CK_PRESSURE; set(0, nullptr); break;
    case T_DIMMER:      s.kind = TFT_CK_DIMMER; s.on = set(0, nullptr); break;
    case T_RGB:         s.kind = TFT_CK_RGB;    s.on = set(0, nullptr); break;
    case T_DIMMER_RGB:
      s.kind = TFT_CK_DIMMER_RGB;
      s.on   = set(0, nullptr);
      s.on   = set(1, "color") || s.on;
      break;
    case T_HVAC:
      s.kind = TFT_CK_HVAC;
      set(1, nullptr);
      set(2, "cool");
      s.hvac_mode     = r.value[1];
      s.on            = s.hvac_mode != SUPLA_HVAC_MODE_OFF &&
                        s.hvac_mode != SUPLA_HVAC_MODE_NOT_SET;
      s.hvac_heating  = read(r, "heating").v != 0;
      s.hvac_cooling  = read(r, "cooling").v != 0;
      s.hvac_schedule = load<uint16_t>(r, 6) & HVAC_SCHEDULE;
      // The range of the other device isn't known here; it limits what it
      // gets. Hot water needs more than a room.
      if (r.function == SUPLA_CHANNELFNC_HVAC_DOMESTIC_HOT_WATER ||
          (s.has(1) && s.v[1] * 100.0f > s.hvac_max)) s.hvac_max = 10000;
      if (s.has(1) && s.v[1] * 100.0f < s.hvac_min) s.hvac_min = 0;
      break;
    default: {
      // the rest as a plain number; its unit is only in Cloud
      const bool energy = r.type == T_EM;
      const Value v = read(r, energy ? "energy" : nullptr);
      if (!v) break;
      s.kind = TFT_CK_GPM;
      setV(s, 0, v.v);
      s.precision = v.kind == Value::INT || r.type == T_COUNTER ? 0 : 2;
      if (energy) strlcpy(s.unit_after, "kWh", sizeof(s.unit_after));
      if (r.type == T_HUMIDITY || r.type == T_CONTAINER) {
        strlcpy(s.unit_after, "%", sizeof(s.unit_after));
      }
    }
  }
}
#endif

// ----------------------------------------------------------------------------
// channel snapshot (caller holds the TimerAccessMutex)
// ----------------------------------------------------------------------------

static bool readChannelLocked(uint8_t ch_num, TftChSnap& s) {
  s = TftChSnap();
  s.ch = ch_num;

  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch_num);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch_num);
  if (!el && !core) return false;

  if (core) {
    uint8_t bat = core->getZbDeviceLastBatteryLevelPercentage();
    s.battery   = (bat <= 100) ? bat : 0xFF;
    s.rssi      = core->getZbDeviceLastRSSI();
  }

  Supla::Channel* ch = el ? el->getChannel() : nullptr;

#if Z2S_SDK_HAS_SUPLAN
  if (auto* remote = getSupLanRemotePtr(ch_num)) {
    readRemote(s, remote->snapshot(), remote->canControl());
    return true;
  }
#endif

  // Logic gate: local element without a Supla channel
  if (!ch) {
    if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {
      s.kind     = TFT_CK_LOGIC;
      s.online   = true;
      s.readonly = true;
      uint8_t res = core->getLastLogicResult();
      s.on = (res == 1);
      return true;
    }
    s.kind = TFT_CK_OTHER;
    return true;
  }

  s.online = ch->isStateOnline();
  s.style  = styleFromFunction(ch->getDefaultFunction());
  s.gate   = isGate(ch->getDefaultFunction());
  if (s.battery == 0xFF) {
    uint8_t b = ch->getBatteryLevel();
    if (b <= 100) s.battery = b;
  }

  const uint8_t local_type = core ? core->getZ2SLocalChannelType() : 0;

  switch (ch->getChannelType()) {
    case SUPLA_CHANNELTYPE_RELAY:
      if (ch->isRollerShutterRelayType()) {
        s.kind = TFT_CK_SHUTTER;
        auto* rs = static_cast<Supla::Control::RollerShutterInterface*>(el);
        int pos = rs->getCurrentPosition();
        if (pos >= 0 && pos <= 100) {
          setV(s, 0, pos);
          s.on = pos < 100;   // "on" = not fully closed
        }
      } else {
        s.kind = TFT_CK_RELAY;
        s.on   = ch->getValueBool();
      }
      break;

    case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE:
      s.kind = TFT_CK_VALVE;
      s.on   = !ch->getValueBool();   // byte 0: 0 = open
      break;

    case SUPLA_CHANNELTYPE_BINARYSENSOR:
      s.kind     = TFT_CK_BINARY;
      s.readonly = true;
      s.on       = ch->getValueBool();
      break;

    case SUPLA_CHANNELTYPE_THERMOMETER: {
      s.kind     = TFT_CK_THERMOMETER;
      s.readonly = true;
      double t = ch->getValueDouble();
      if (t > -272.0) setV(s, 0, t);
    } break;

    case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR: {
      s.kind     = TFT_CK_TEMP_HUMI;
      s.readonly = true;
      double t = ch->getValueDoubleFirst();
      double h = ch->getValueDoubleSecond();
      if (t > -272.0) setV(s, 0, t);
      if (h >= 0.0)   setV(s, 1, h);
    } break;

    case SUPLA_CHANNELTYPE_PRESSURESENSOR: {
      s.kind     = TFT_CK_PRESSURE;
      s.readonly = true;
      double p = ch->getValueDouble();
      if (p >= 0.0) setV(s, 0, p);
    } break;

    case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
    case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER: {
      s.kind     = TFT_CK_GPM;
      s.readonly = true;
      auto* gpm = static_cast<Supla::Sensor::GeneralPurposeChannelBase*>(el);
      setV(s, 0, gpm->getCalculatedValue());
      s.precision = gpm->getValuePrecision();
      char unit[SUPLA_GENERAL_PURPOSE_UNIT_SIZE] = {};
      gpm->getUnitBeforeValue(unit);
      Z2S_copyUtf8(s.unit_before, sizeof(s.unit_before), unit);
      memset(unit, 0, sizeof(unit));
      gpm->getUnitAfterValue(unit);
      Z2S_copyUtf8(s.unit_after, sizeof(s.unit_after), unit);
      if (local_type == LOCAL_CHANNEL_TYPE_CALC_GPM) {
        auto* c = static_cast<Supla::Sensor::CalculatedGPM*>(el);
        if (c->isControlAlgorithmFunc()) {
          s.ctl      = c->getZ2SLocalChannelFunc() == CALCULATED_GPM_FUNC_LINEAR_MAP
                         ? TFT_CTL_LINEAR : TFT_CTL_PID;
          s.ctl_on   = c->isControllerEnabled();
          s.ctl_cool = c->getCalculatedGpmParam2() < 0.0f;
          s.ctl_src  = c->getSourceChannel();
          s.ctl_dst  = c->getDestinationChannel();
          s.ctl_left = c->manualMinutesLeft();
          s.ctl_set  = c->getCalculatedGpmParam1();
        }
      }
    } break;

    case SUPLA_CHANNELTYPE_DIMMER:
      s.kind = TFT_CK_DIMMER;
      if (local_type == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
        setV(s, 0, static_cast<Supla::Control::LocalPWM*>(el)->getPWM());
      } else {
        setV(s, 0, ch->getValueBrightness());
      }
      s.on = s.v[0] > 0.0f;
      readLight(s, el, local_type);
      break;

    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
      s.kind = TFT_CK_RGB;
      setV(s, 0, ch->getValueColorBrightness());
      s.on = s.v[0] > 0.0f;
      readLight(s, el, local_type);
      break;

    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      s.kind = TFT_CK_DIMMER_RGB;
      setV(s, 0, ch->getValueBrightness());
      setV(s, 1, ch->getValueColorBrightness());
      s.on = (s.v[0] > 0.0f) || (s.v[1] > 0.0f);
      readLight(s, el, local_type);
      break;

    case SUPLA_CHANNELTYPE_HVAC: {
      s.kind = TFT_CK_HVAC;
      auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
      int16_t room = hvac->getPrimaryTemp();
      if (room > -27300 && room != INT16_MIN) setV(s, 0, room * 0.01);
      int heat = hvac->getTemperatureSetpointHeat();
      int cool = hvac->getTemperatureSetpointCool();
      if (heat != INT16_MIN) setV(s, 1, heat * 0.01);
      if (cool != INT16_MIN) setV(s, 2, cool * 0.01);
      const int valve = Z2S_valveOpening(hvac, core);
      if (valve >= 0) setV(s, 3, valve);
      s.valve_wait = valve == -2;
      s.hvac_mode     = static_cast<uint8_t>(hvac->getMode());
      s.on            = s.hvac_mode != SUPLA_HVAC_MODE_OFF &&
                        s.hvac_mode != SUPLA_HVAC_MODE_NOT_SET;
      s.hvac_heating  = ch->isHvacFlagHeating();
      s.hvac_cooling  = ch->isHvacFlagCooling();
      s.hvac_schedule = ch->isHvacFlagWeeklySchedule();
      s.readonly      = hvac->isMasterThermostatSet();
      int16_t mn = hvac->getTemperatureRoomMin();
      int16_t mx = hvac->getTemperatureRoomMax();
      if (mn != INT16_MIN && mx != INT16_MIN && mx > mn) {
        s.hvac_min = mn;
        s.hvac_max = mx;
      }
    } break;

    case SUPLA_CHANNELTYPE_ELECTRICITY_METER: {
      s.kind     = TFT_CK_EM;
      s.readonly = true;
      auto* em = static_cast<Supla::Sensor::ElectricityMeter*>(el);
      int64_t p = static_cast<int64_t>(em->getPowerActive(0)) +
                  em->getPowerActive(1) + em->getPowerActive(2);
      setV(s, 0, static_cast<double>(p) * 0.00001);
      setV(s, 1, em->getCurrent(0) * 0.001);
      setV(s, 2, em->getVoltage(0) * 0.01);
      uint64_t e = em->getFwdActEnergy(0) + em->getFwdActEnergy(1) +
                   em->getFwdActEnergy(2);
      setV(s, 3, static_cast<double>(e) * 0.00001);
    } break;

    default:
      s.kind     = TFT_CK_OTHER;
      s.readonly = true;
      break;
  }
  return true;
}

bool Z2S_readChannelSnap(uint8_t ch, TftChSnap& out) {
  if (ch == NO_CHANNEL) {
    out = TftChSnap();
    return false;
  }
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  return readChannelLocked(ch, out);
}

bool Z2S_channelSnapName(uint8_t ch, char* buf, size_t buf_size) {
  if (!buf || buf_size == 0) return false;
  buf[0] = '\0';
  if (ch == NO_CHANNEL) return false;
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  const char* name = Z2S_Core::getZ2SChannelNameByChannelNumber(ch);
  Z2S_copyUtf8(buf, buf_size, name);
  return buf[0] != '\0';
}

static bool coreMatches(Z2S_Core* c, int16_t device_index) {
  if (!c || !c->getZ2SElementPtr()) return false;
  if (device_index < 0) return true;
  // local channels carry Zb_device_id 0xFF and never match a device
  return c->getZbDeviceId() == static_cast<uint8_t>(device_index);
}

uint16_t Z2S_channelCount(int16_t device_index) {
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  uint16_t n = 0;
  for (Z2S_Core* c : Z2S_Cores) {
    if (coreMatches(c, device_index)) n++;
  }
  return n;
}

uint8_t Z2S_listChannels(int16_t device_index, uint16_t first,
                         uint8_t* out, uint8_t max) {
  if (!out || max == 0) return 0;
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  uint16_t pos = 0;
  uint8_t  n   = 0;
  for (Z2S_Core* c : Z2S_Cores) {
    if (!coreMatches(c, device_index)) continue;
    if (pos++ < first) continue;
    int ch = c->getZ2SElementPtr()->getChannelNumber();
    if (ch < 0 || ch >= NO_CHANNEL) {
      // logic gates have no Supla channel: use the Z2S channel number
      ch = c->getZ2SChannel()->Supla_channel;
    }
    out[n] = static_cast<uint8_t>(ch);
    if (++n >= max) break;
  }
  return n;
}
