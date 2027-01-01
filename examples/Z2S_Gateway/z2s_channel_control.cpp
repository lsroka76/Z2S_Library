#include "z2s_channel_control.h"

#include <Arduino.h>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/control/hvac_base.h>
#include <supla/control/roller_shutter_interface.h>

#include <Z2S_common.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_rgbcct_interface.h>

#include "z2s_channel_snapshot.h"
#include "z2s_devices_table.h"

bool Z2S_channelToggle(uint8_t ch) {
  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Supla::ActionHandler* handler = getActionHandlerPtr(ch);
  if (!el || !handler) {
    log_w("toggle ignored: ch %u has no action handler", ch);
    return false;
  }
  Supla::Channel* sch = el->getChannel();
  if (sch && sch->getChannelType() == SUPLA_CHANNELTYPE_VALVE_OPENCLOSE) {
    const bool open = !sch->getValueBool();
    handler->handleAction(0, open ? Supla::CLOSE : Supla::OPEN);
    return true;
  }
  if (sch && sch->getChannelType() == SUPLA_CHANNELTYPE_HVAC) {
    auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
    if (hvac->isMasterThermostatSet()) return false;
    return hvac->applyNewRuntimeSettings(hvac->getMode() == SUPLA_HVAC_MODE_OFF
                                           ? SUPLA_HVAC_MODE_CMD_TURN_ON
                                           : SUPLA_HVAC_MODE_OFF);
  }
  handler->handleAction(0, Supla::TOGGLE);
  return true;
}

bool Z2S_channelTurn(uint8_t ch, bool on) {
  TftChSnap s;
  Supla::ActionHandler* handler = getActionHandlerPtr(ch);
  if (!handler || !Z2S_readChannelSnap(ch, s)) return false;
  switch (s.kind) {
    case TFT_CK_VALVE:
      handler->handleAction(0, on ? Supla::OPEN : Supla::CLOSE);
      return true;
    case TFT_CK_RELAY:
    case TFT_CK_DIMMER:
    case TFT_CK_RGB:
    case TFT_CK_DIMMER_RGB:
      handler->handleAction(0, on ? Supla::TURN_ON : Supla::TURN_OFF);
      return true;
    default:
      return false;
  }
}

bool Z2S_channelSetValue(uint8_t ch, int32_t value, bool colour) {
  const uint8_t pct = static_cast<uint8_t>(value < 0 ? 0 : (value > 100 ? 100 : value));

  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel()) return false;
  Supla::Channel* sch = el->getChannel();

  if (sch->getChannelType() == SUPLA_CHANNELTYPE_RELAY &&
      sch->isRollerShutterRelayType()) {
    static_cast<Supla::Control::RollerShutterInterface*>(el)->setTargetPosition(pct);
    return true;
  }

  if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
    static_cast<Supla::Control::LocalPWM*>(el)->setBrightness(pct);
    return true;
  }

  // Zigbee lights are Z2S_RGBCCTInterface (local channel type 0 only)
  if (!core || core->getZ2SLocalChannelType() != 0) return false;
  auto* light = static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el);

  switch (sch->getChannelType()) {
    case SUPLA_CHANNELTYPE_DIMMER:
      light->setDimmerBrightness(pct);
      return true;
    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
      light->setColorBrightness(pct);
      return true;
    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      if (colour) light->setColorBrightness(pct);
      else        light->setDimmerBrightness(pct);
      return true;
    default:
      return false;
  }
}

// nullptr = not a Zigbee light (every one is a Z2S_RGBCCTInterface)
static Supla::Control::Z2S_RGBCCTInterface* zigbeeLight(uint8_t ch) {
  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel() || !core || core->getZ2SLocalChannelType() != 0) return nullptr;
  switch (el->getChannel()->getChannelType()) {
    case SUPLA_CHANNELTYPE_DIMMER:
    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      return static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el);
    default:
      return nullptr;
  }
}

bool Z2S_channelSetColour(uint8_t ch, uint32_t rgb, int32_t pct) {
  auto* light = zigbeeLight(ch);
  if (!light) return false;
  if (pct > 100) pct = 100;
  light->setRGBColor((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, pct);   // the same as z2s.set_rgb()
  return true;
}

bool Z2S_channelSetWhite(uint8_t ch, int32_t value, int cct, bool always) {
  uint8_t pct = static_cast<uint8_t>(value < 1 ? 1 : (value > 100 ? 100 : value));
  auto* light = zigbeeLight(ch);
  if (!light || light->isLegacyCCT()) return Z2S_channelSetValue(ch, pct, false);
  Supla::Channel* sch = light->getChannel();
  // only what changes: some lights take one command at a time
  if (cct >= 0 && light->hasColorTemperature() && light->getColorTemperaturePct() != cct) {
    light->setColorTemperaturePct(cct);
    if (sch->getValueBrightness() > 0) always = false;   // the light got that one
  }
  // switched on with 100 %, a light goes to its last brightness
  if (pct == 100 && sch->getValueBrightness() == 0) pct = 99;
  if (always || sch->getValueBrightness() != pct) light->setDimmerBrightness(pct);
  return true;
}

bool Z2S_channelStop(uint8_t ch) {
  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Supla::ActionHandler* handler = getActionHandlerPtr(ch);
  if (!el || !el->getChannel() || !handler ||
      el->getChannel()->getChannelType() != SUPLA_CHANNELTYPE_RELAY ||
      !el->getChannel()->isRollerShutterRelayType()) return false;
  handler->handleAction(0, Supla::STOP);       // the same as z2s.action(ch, "stop")
  return true;
}

// nullptr = not a thermostat, or it follows a master thermostat
static Supla::Control::HvacBase* freeHvac(uint8_t ch) {
  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  if (!el || !el->getChannel() ||
      el->getChannel()->getChannelType() != SUPLA_CHANNELTYPE_HVAC) return nullptr;
  auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
  return hvac->isMasterThermostatSet() ? nullptr : hvac;
}

#if Z2S_SDK_HAS_SUPLAN
// Thermostat of another SUPLA device, the same path as the local actions and
// Lua. Without a present value the type isn't known: nothing is sent.
static bool sendRemoteHvac(Supla::Z2S_SupLanRemote* remote, Z2S_Remote::Op op,
                           int32_t temp = 0) {
  const Z2S_Remote::Snapshot& now = remote->snapshot();
  return now.usable() && now.type == Z2S_Remote::T_HVAC &&
         remote->send(op, temp, Z2S_Remote::NO_TEMP);
}
#endif

bool Z2S_channelSetHvacTemp(uint8_t ch, int32_t temp) {
  if (temp <= INT16_MIN || temp > INT16_MAX) return false;
#if Z2S_SDK_HAS_SUPLAN
  if (auto* remote = getSupLanRemotePtr(ch))
    return sendRemoteHvac(remote, Z2S_Remote::OP_SETPOINT, temp);
#endif
  auto* hvac = freeHvac(ch);
  if (!hvac) return false;
  const int16_t heat = static_cast<int16_t>(temp);
  // Same path as the Supla app and z2s.set_setpoint()
  if (hvac->applyNewRuntimeSettings(SUPLA_HVAC_MODE_NOT_SET, heat, INT16_MIN, 0)) return true;
  log_w("setpoint %d rejected by ch %u", heat, ch);
  return false;
}

bool Z2S_channelSetHvacMode(uint8_t ch, int32_t mode) {
#if Z2S_SDK_HAS_SUPLAN
  if (auto* remote = getSupLanRemotePtr(ch)) {
    switch (mode) {
      case SUPLA_HVAC_MODE_OFF:
        return sendRemoteHvac(remote, Z2S_Remote::OP_OFF);
      case SUPLA_HVAC_MODE_CMD_TURN_ON:
        return sendRemoteHvac(remote, Z2S_Remote::OP_ON);
      case SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE:
        return sendRemoteHvac(remote, Z2S_Remote::OP_SCHEDULE);
      case SUPLA_HVAC_MODE_CMD_SWITCH_TO_MANUAL:
        return sendRemoteHvac(remote, Z2S_Remote::OP_MANUAL);
      default:
        return false;
    }
  }
#endif
  auto* hvac = freeHvac(ch);
  if (!hvac) return false;
  switch (mode) {
    case SUPLA_HVAC_MODE_OFF:
    case SUPLA_HVAC_MODE_CMD_TURN_ON:
    case SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE:
    case SUPLA_HVAC_MODE_CMD_SWITCH_TO_MANUAL:
      return hvac->applyNewRuntimeSettings(mode);
    default:
      log_w("HVAC mode %ld not allowed from a display", (long)mode);
      return false;
  }
}

// nullptr = not a controller
static Supla::Sensor::CalculatedGPM* controller(uint8_t ch) {
  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !core || core->getZ2SLocalChannelType() != LOCAL_CHANNEL_TYPE_CALC_GPM) return nullptr;
  auto* cgpm = static_cast<Supla::Sensor::CalculatedGPM*>(el);
  return cgpm->isControlAlgorithmFunc() ? cgpm : nullptr;
}

bool Z2S_isController(uint8_t ch) { return controller(ch) != nullptr; }

bool Z2S_controllerAuto(uint8_t ch) {
  auto* c = controller(ch);
  if (c) c->setControllerEnabled(true);
  return c != nullptr;
}

bool Z2S_controllerManual(uint8_t ch, uint16_t minutes) {
  auto* c = controller(ch);
  if (c) c->setManual(minutes);
  return c != nullptr;
}

bool Z2S_controllerSetpoint(uint8_t ch, int32_t temp) {
  auto* c = controller(ch);
  if (c && c->setSetpoint(temp * 0.01f)) return true;
  log_w("setpoint %ld not possible for ch %u", (long)temp, ch);
  return false;
}
