#include "Z2S_suplan_remote.h"

#if Z2S_SDK_HAS_SUPLAN

#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/condition.h>

namespace {

#define CHECK_TYPE(ours, sdk) \
  static_assert(Z2S_Remote::ours == SUPLA_CHANNELTYPE_##sdk, #sdk)

CHECK_TYPE(T_BINARY, BINARYSENSOR);
CHECK_TYPE(T_DISTANCE, DISTANCESENSOR);
CHECK_TYPE(T_RELAY, RELAY);
CHECK_TYPE(T_THERMOMETER, THERMOMETER);
CHECK_TYPE(T_HUMIDITY, HUMIDITYSENSOR);
CHECK_TYPE(T_TEMP_HUMI, HUMIDITYANDTEMPSENSOR);
CHECK_TYPE(T_WIND, WINDSENSOR);
CHECK_TYPE(T_PRESSURE, PRESSURESENSOR);
CHECK_TYPE(T_RAIN, RAINSENSOR);
CHECK_TYPE(T_WEIGHT, WEIGHTSENSOR);
CHECK_TYPE(T_CONTAINER, CONTAINER);
CHECK_TYPE(T_DIMMER, DIMMER);
CHECK_TYPE(T_RGB, RGBLEDCONTROLLER);
CHECK_TYPE(T_DIMMER_RGB, DIMMERANDRGBLED);
CHECK_TYPE(T_EM, ELECTRICITY_METER);
CHECK_TYPE(T_COUNTER, IMPULSE_COUNTER);
CHECK_TYPE(T_HVAC, HVAC);
CHECK_TYPE(T_VALVE, VALVE_OPENCLOSE);
CHECK_TYPE(T_GPM, GENERAL_PURPOSE_MEASUREMENT);
CHECK_TYPE(T_GP_METER, GENERAL_PURPOSE_METER);

#undef CHECK_TYPE

#define CHECK_ACTION(ours, sdk) \
  static_assert(Z2S_Remote::A_##ours == ACTION_##sdk, #sdk)

CHECK_ACTION(OPEN, OPEN);
CHECK_ACTION(CLOSE, CLOSE);
CHECK_ACTION(SHUT, SHUT);
CHECK_ACTION(REVEAL, REVEAL);
CHECK_ACTION(SHUT_PARTIALLY, SHUT_PARTIALLY);
CHECK_ACTION(TURN_ON, TURN_ON);
CHECK_ACTION(TURN_OFF, TURN_OFF);
CHECK_ACTION(SET_RGBW, SET_RGBW_PARAMETERS);
CHECK_ACTION(OPEN_CLOSE, OPEN_CLOSE);
CHECK_ACTION(STOP, STOP);
CHECK_ACTION(TOGGLE, TOGGLE);
CHECK_ACTION(UP_OR_STOP, UP_OR_STOP);
CHECK_ACTION(DOWN_OR_STOP, DOWN_OR_STOP);
CHECK_ACTION(STEP_BY_STEP, STEP_BY_STEP);
CHECK_ACTION(UP, UP);
CHECK_ACTION(DOWN, DOWN);
CHECK_ACTION(HVAC_SET, HVAC_SET_PARAMETERS);

#undef CHECK_ACTION

static_assert(Z2S_Remote::M_NOT_SET == SUPLA_HVAC_MODE_NOT_SET &&
              Z2S_Remote::M_OFF == SUPLA_HVAC_MODE_OFF &&
              Z2S_Remote::M_CMD_TURN_ON == SUPLA_HVAC_MODE_CMD_TURN_ON &&
              Z2S_Remote::M_CMD_SCHEDULE ==
                SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE &&
              Z2S_Remote::M_CMD_MANUAL ==
                SUPLA_HVAC_MODE_CMD_SWITCH_TO_MANUAL,
              "hvac modes");

static_assert(Z2S_Remote::RGBW_CMD_CCT ==
              RGBW_COMMAND_SET_WHITE_TEMPERATURE_WITHOUT_TURN_ON, "cct");

static_assert(sizeof(TAction_ShadingSystem_Parameters) == 16 &&
              offsetof(TAction_ShadingSystem_Parameters, Tilt) == 2 &&
              sizeof(TAction_RGBW_Parameters) == 16 &&
              offsetof(TAction_RGBW_Parameters, Color) == 2 &&
              offsetof(TAction_RGBW_Parameters, OnOff) == 7 &&
              offsetof(TAction_RGBW_Parameters, WhiteTemperature) == 9 &&
              sizeof(TAction_HVAC_Parameters) == 11 &&
              offsetof(TAction_HVAC_Parameters, Mode) == 4 &&
              offsetof(TAction_HVAC_Parameters, SetpointTemperatureHeat) == 5 &&
              offsetof(TAction_HVAC_Parameters, Flags) == 9,
              "action parameters");

static_assert(
  SUPLA_CHANNELFNC_CONTROLLINGTHEROLLERSHUTTER == 110 &&
  SUPLA_CHANNELFNC_CONTROLLINGTHEROOFWINDOW == 115 &&
  SUPLA_CHANNELFNC_CONTROLLINGTHEFACADEBLIND == 900 &&
  SUPLA_CHANNELFNC_TERRACE_AWNING == 910 &&
  SUPLA_CHANNELFNC_PROJECTOR_SCREEN == 920 &&
  SUPLA_CHANNELFNC_CURTAIN == 930 && SUPLA_CHANNELFNC_VERTICAL_BLIND == 940 &&
  SUPLA_CHANNELFNC_ROLLER_GARAGE_DOOR == 950, "shutter functions");

static_assert(
  Z2S_Remote::HVAC_HEAT_SET == SUPLA_HVAC_VALUE_FLAG_SETPOINT_TEMP_HEAT_SET &&
  Z2S_Remote::HVAC_COOL_SET == SUPLA_HVAC_VALUE_FLAG_SETPOINT_TEMP_COOL_SET &&
  Z2S_Remote::HVAC_HEATING == SUPLA_HVAC_VALUE_FLAG_HEATING &&
  Z2S_Remote::HVAC_COOLING == SUPLA_HVAC_VALUE_FLAG_COOLING &&
  Z2S_Remote::HVAC_SCHEDULE == SUPLA_HVAC_VALUE_FLAG_WEEKLY_SCHEDULE,
  "hvac flags");

static_assert(offsetof(THVACValue, SetpointTemperatureHeat) == 2 &&
              offsetof(THVACValue, SetpointTemperatureCool) == 4 &&
              offsetof(THVACValue, Flags) == 6 &&
              offsetof(TRGBW_Value, R) == 4 &&
              offsetof(TRGBW_Value, whiteTemperature) == 7 &&
              offsetof(TElectricityMeter_Value,
                       total_forward_active_energy) == 1, "value layout");

// Channel that shows the values of other sensors
bool isDisplay(Z2S_Core *core) {
  const uint32_t model = core ? core->getZbDeviceModelId() : 0;
  return (model == Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT) ||
         (model == Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT2);
}

bool hasTwoSources(Z2S_Core *core) {
  return core && (core->getZbDeviceModelId() ==
                  Z2S_DEVICE_DESC_TEMPHUMIDITY_SENSOR_POLL_EXT);
}

portMUX_TYPE s_queue_lock = portMUX_INITIALIZER_UNLOCKED;

// a = the number that comes with the action
Z2S_Remote::Op opFromAction(int action, int32_t &a) {
  using namespace Z2S_Remote;

  static const struct {
    uint16_t first;
    Op       op;
    int8_t   sign;
  } WITH_NUMBER[] = {       // 101 subactions each
    {Z2S_SUPLA_ACTION_BRIGHTEN_W_WITH_STEP_FIRST_ACTION, OP_BRIGHTNESS_BY, 1},
    {Z2S_SUPLA_ACTION_DIM_W_WITH_STEP_FIRST_ACTION, OP_BRIGHTNESS_BY, -1},
    {Z2S_SUPLA_ACTION_BRIGHTEN_RGB_WITH_STEP_FIRST_ACTION,
      OP_COLOR_BRIGHTNESS_BY, 1},
    {Z2S_SUPLA_ACTION_DIM_RGB_WITH_STEP_FIRST_ACTION,
      OP_COLOR_BRIGHTNESS_BY, -1},
    {Z2S_SUPLA_ACTION_BRIGHTEN_ACTIVE_WITH_STEP_FIRST_ACTION,
      OP_ACTIVE_BRIGHTNESS_BY, 1},
    {Z2S_SUPLA_ACTION_DIM_ACTIVE_WITH_STEP_FIRST_ACTION,
      OP_ACTIVE_BRIGHTNESS_BY, -1},
    {Z2S_SUPLA_ACTION_WARMER_WITH_STEP_FIRST_ACTION, OP_CCT_BY, -1},
    {Z2S_SUPLA_ACTION_COOLER_WITH_STEP_FIRST_ACTION, OP_CCT_BY, 1},
    {Z2S_SUPLA_ACTION_SET_COLOR_TEMPERATURE_FIRST_ACTION, OP_CCT, 1},
    {Z2S_SUPLA_ACTION_SET_BRIGHTNESS_FIRST_ACTION, OP_BRIGHTNESS, 1},
    {Z2S_SUPLA_ACTION_SET_POSITION_FIRST_ACTION, OP_POSITION, 1},
  };
  for (const auto &entry : WITH_NUMBER) {
    if ((action >= entry.first) && (action <= entry.first + 100)) {
      a = entry.sign * (action - entry.first);
      return entry.op;
    }
  }

  switch (action) {
    case Supla::TURN_ON:           return OP_ON;
    case Supla::TURN_OFF:          return OP_OFF;
    case Supla::TOGGLE:            return OP_TOGGLE;
    case Supla::OPEN:              return OP_OPEN;
    case Supla::CLOSE:             return OP_CLOSE;
    case Supla::MOVE_UP:           return OP_UP;
    case Supla::MOVE_DOWN:         return OP_DOWN;
    case Supla::STOP:              return OP_STOP;
    case Supla::MOVE_UP_OR_STOP:
    case Supla::OPEN_OR_STOP:      return OP_OPEN_OR_STOP;
    case Supla::MOVE_DOWN_OR_STOP:
    case Supla::CLOSE_OR_STOP:     return OP_CLOSE_OR_STOP;
    case Supla::STEP_BY_STEP:      return OP_STEP;
    case Supla::BRIGHTEN_W:        a = 10;  return OP_BRIGHTNESS_BY;
    case Supla::DIM_W:             a = -10; return OP_BRIGHTNESS_BY;
    case Supla::BRIGHTEN_RGB:      a = 10;  return OP_COLOR_BRIGHTNESS_BY;
    case Supla::DIM_RGB:           a = -10; return OP_COLOR_BRIGHTNESS_BY;
    case Supla::BRIGHTEN_ALL:      a = 10;  return OP_ACTIVE_BRIGHTNESS_BY;
    case Supla::DIM_ALL:           a = -10; return OP_ACTIVE_BRIGHTNESS_BY;
    // 0.5 °C, as a thermostat of the SDK
    case Supla::INCREASE_TEMPERATURE: a = 50;  return OP_SETPOINT_BY;
    case Supla::DECREASE_TEMPERATURE: a = -50; return OP_SETPOINT_BY;
    case Supla::SWITCH_TO_MANUAL_MODE:          return OP_MANUAL;
    case Supla::SWITCH_TO_WEEKLY_SCHEDULE_MODE: return OP_SCHEDULE;
    case Supla::TOGGLE_MANUAL_WEEKLY_SCHEDULE_MODES: return OP_TOGGLE_SCHEDULE;
    default:                       return OP_NONE;
  }
}

}  // namespace

/*****************************************************************************/

Supla::Z2S_SupLanRemote::Z2S_SupLanRemote() : Z2S_Core(this) {}

/*****************************************************************************/

Supla::Z2S_SupLanRemote::~Z2S_SupLanRemote() {

  stopForward();
  delete _handle;   // with its actions
}

/*****************************************************************************/

Supla::ChannelHandle *Supla::Z2S_SupLanRemote::getHandle() {

  if (!_handle) applySettings();
  return _handle;
}

/*****************************************************************************/

bool Supla::Z2S_SupLanRemote::setCloudId(uint32_t cloud_id) {

  if (cloud_id > INT32_MAX) return false;

  setSupLanRemoteCloudId(cloud_id, true);
  applySettings();
  return true;
}

/*****************************************************************************/

void Supla::Z2S_SupLanRemote::applySettings() {

  const uint32_t cloud_id = getCloudId();
  const RemoteDelivery delivery = isServerSource() ?
    RemoteDelivery::ServerStream : RemoteDelivery::SupLanPeer;

  // CONTROL includes reading. A button has no value, only events.
  const uint8_t permissions =
    canControl() ? CONTROL : isButton() ? ACTION_TRIGGER : READ;

  // the SDK fixes the source when the handle is made
  if (!_handle || (_handle->delivery() != delivery)) {
    if (isServerSource())
      replaceHandle(new ServerRemoteChannel(cloud_id));
    else
      replaceHandle(new RemoteChannel(cloud_id, permissions));
  }

  if (!cloud_id || !_handle->configure(cloud_id, permissions))
    _handle->deactivate();

  _status_ms = 0;
  _expected_ms = 0;
}

/*****************************************************************************/

// Moves the actions to the new handle
void Supla::Z2S_SupLanRemote::replaceHandle(ChannelHandle *handle) {

  ChannelHandle *old = _handle;

  if (old) {

    AutoLock lock(SuplaDevice.getTimerAccessMutex());

    for (auto *entry = LocalAction::getClientListPtr(); entry;
         entry = entry->next) {

      if (entry->trigger != old || !entry->client || entry->deletePending)
        continue;
      entry->trigger = handle;
      // only conditions have a client of their own
      if (entry->client->getRealClient() != entry->client)
        static_cast<Condition *>(entry->client)->setStateSource(handle);
    }
  }
  _handle = handle;
  delete old;
}

/*****************************************************************************/

void Supla::Z2S_SupLanRemote::iterateAlways() {

  if (!_handle) return;

  // On every pass: the SDK sends the events of a new value right after this,
  // and scripts and notifications started by them read the copy
  Z2S_Remote::Snapshot now;
  if (getCloudId()) {
    const ChannelState state = _handle->state();
    now.available = state.value(now.value);
    if (now.available) {
      now.type     = state.type();
      now.function = state.function();
    }
  }

  if ((now.available != _snapshot.available) ||
      (now.type != _snapshot.type) || (now.function != _snapshot.function) ||
      memcmp(now.value, _snapshot.value, sizeof(now.value))) {

    AutoLock lock(SuplaDevice.getTimerAccessMutex());
    _snapshot = now;
  }
  forwardValue();

  while (_queued) {
    portENTER_CRITICAL(&s_queue_lock);
    const Request request = _queue[0];
    _queued = _queued - 1;
    memmove(_queue, _queue + 1, sizeof(_queue) - sizeof(_queue[0]));
    portEXIT_CRITICAL(&s_queue_lock);
    sendCommand(request);
  }

  if (!_status_ms || (millis() - _status_ms >= 1000)) {

    const ChannelAccessStatus status = _handle->accessStatus();
    if (status != _status) {
      log_i("remote channel %u (Cloud ID %lu): %s", getZ2SChannelNumber(),
            (unsigned long)getCloudId(), channelAccessStatusName(status));
      _status = status;
    }
    _status_ms = millis() | 1;
  }
}

/*****************************************************************************/

Supla::Z2S_SupLanRemote::Forward Supla::Z2S_SupLanRemote::forwardStatus() {

  const int16_t channel = getSupLanRemoteForwardChannel();
  if (channel < 0) return Forward::OFF;

  Z2S_Core *target = Z2S_Core::getZ2SCoreByChannelNumber(channel);

  if (isDisplay(target))
    return target->getResentMs() ? Forward::ON : Forward::NO_REFRESH;

  return (target && (target->isRemoteThermometer() ||
                     target->isVirtualThermHygroMeter())) ?
    Forward::ON : Forward::WRONG_TARGET;
}

/*****************************************************************************/

void Supla::Z2S_SupLanRemote::forwardValue() {

  // looked up each time: the target can be changed or removed at any time
  int16_t target = getSupLanRemoteForwardChannel();
  Z2S_Core *core =
    (target < 0) ? nullptr : Z2S_Core::getZ2SCoreByChannelNumber(target);

  if (!core)
    target = -1;
  else if (getSupLanRemoteForwardSecondSource() && hasTwoSources(core))
    target += 0x80;

  if (target != _forward_target) {
    stopForward();
    _forward_target = target;
  }
  if (target < 0) return;

  const Z2S_Remote::Climate now = Z2S_Remote::readClimate(_snapshot);
  const bool changed = !(now == _forwarded);
  if (!changed && now.empty()) return;

  const bool display = isDisplay(core);
  const uint32_t wait_ms =
    (display && !changed) ? FORWARD_DISPLAY_MS : FORWARD_MS;
  if (_forward_ms && (millis() - _forward_ms < wait_ms)) return;

  sendForward(now, display);
  _forward_ms = millis() | 1;
}

/*****************************************************************************/

// A lost value is cleared on a display only. A remote thermometer drops it
// after its own timeout, and a virtual T/H keeps it, as with T/H resend.
void Supla::Z2S_SupLanRemote::sendForward(
  const Z2S_Remote::Climate &climate, bool display) {

  using Z2S_Remote::Climate;

  // Not a real address, and a number below 0x7F: a remote thermometer tells
  // its sources apart by both and skips the numbers above
  const uint32_t source_ip = IPAddress(127, 0, 0, 1);
  const uint8_t  source    = getZ2SChannelNumber() & 0x7F;

  if ((climate.temperature != Climate::NO_TEMPERATURE) ||
      (display && (_forwarded.temperature != Climate::NO_TEMPERATURE)))
    updateRemoteThermometer(_forward_target, source_ip, source,
                            RTH_VALUE_TYPE_TEMPERATURE, climate.temperature);

  if ((climate.humidity != Climate::NO_HUMIDITY) ||
      (display && (_forwarded.humidity != Climate::NO_HUMIDITY)))
    updateRemoteThermometer(_forward_target, source_ip, source,
                            RTH_VALUE_TYPE_HUMIDITY, climate.humidity);

  _forwarded = climate;
}

/*****************************************************************************/

void Supla::Z2S_SupLanRemote::stopForward() {

  if ((_forward_target >= 0) && isDisplay(
        Z2S_Core::getZ2SCoreByChannelNumber(_forward_target & 0x7F)))
    sendForward({}, true);

  _forwarded = {};
  _forward_target = -1;
  _forward_ms = 0;
}

/*****************************************************************************/

void Supla::Z2S_SupLanRemote::handleAction(int event, int action) {

  int32_t a = 0;
  const Z2S_Remote::Op op = opFromAction(action, a);

  if (!send(op, a))
    log_w("remote channel %u: action %d not possible", getZ2SChannelNumber(),
          action);
}

/*****************************************************************************/

bool Supla::Z2S_SupLanRemote::send(Z2S_Remote::Op op, int32_t a, int16_t b) {

  if (!canControl() || (op == Z2S_Remote::OP_NONE)) return false;

  // Zigbee events come in their own task, and the SDK wants its commands in
  // the loop task
  portENTER_CRITICAL(&s_queue_lock);
  const bool full = _queued >= QUEUE_SIZE;
  if (!full) {
    _queue[_queued] = {op, b, a};
    _queued = _queued + 1;
  }
  portEXIT_CRITICAL(&s_queue_lock);
  return !full;
}

/*****************************************************************************/

void Supla::Z2S_SupLanRemote::sendCommand(const Request &request) {

  // several steps in a row, e.g. from a knob: the other device hasn't
  // reported the first one yet
  const bool expected = Z2S_Remote::isRelative(request.op) && _expected_ms &&
    _snapshot.usable() && (millis() - _expected_ms < EXPECTED_MS);
  Z2S_Remote::Snapshot base = expected ? _expected : _snapshot;

  const Z2S_Remote::Command command = Z2S_Remote::makeCommand(
    base, request.op, Channel::isImpulseFunction(base.function), request.a,
    request.b);

  // true = sent, not done: the new value tells that
  const bool sent = canControl() && command.id && _handle->executeAction(
    command.id, command.length ? command.params : nullptr, command.length);

  if (!sent) {
    log_w("remote channel %u: command %u/%u not sent", getZ2SChannelNumber(),
          request.op, command.id);
    return;
  }
  Z2S_Remote::applyCommand(base, command);
  _expected = base;
  _expected_ms = millis() | 1;
}

#endif  // Z2S_SDK_HAS_SUPLAN
