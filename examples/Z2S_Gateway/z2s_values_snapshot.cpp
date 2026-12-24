#include <Arduino.h>
#include <time.h>
#include <vector>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/element.h>

#include <Z2S_common.h>
#include <Z2S_sensor/Z2S_virtual_thermometer.h>
#include <Z2S_sensor/Z2S_virtual_therm_hygro_meter.h>
#include <Z2S_sensor/Z2S_general_purpose_measurement.h>
#include <Z2S_sensor/Z2S_general_purpose_meter.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_trv_interface.h>

#include "z2s_devices_table.h"
#include "z2s_little_fs.h"
#include "z2s_values_snapshot.h"

/*****************************************************************************/
/* File format                                                               */
/*****************************************************************************/

#define Z2S_VALUES_SNAPSHOT_FILE      "channel_values_snapshot.z2s"
#define Z2S_VALUES_SNAPSHOT_MAGIC     0x5653325AUL  // 'Z2SV'
#define Z2S_VALUES_SNAPSHOT_VERSION   1

// time(nullptr) below this = clock not set (2024-01-01)
#define Z2S_VALUES_SNAPSHOT_UTC_MIN   1704067200UL

// how long to wait for a valid clock before giving up the age check
#define Z2S_VALUES_SNAPSHOT_CLOCK_WAIT_MS   (3UL * 60UL * 1000UL)

#define REC_FLAG_ONLINE               0x01
#define REC_FLAG_HAS_V2               0x02
#define REC_FLAG_AGE_KNOWN            0x04

typedef struct {
  uint32_t magic;
  uint16_t version;
  uint8_t  reason;
  uint8_t  count;
  uint32_t saved_utc;       // time(nullptr) at save, 0 = clock not set
  uint32_t reserved;
} __attribute__((packed)) z2s_values_snapshot_hdr_t;

typedef struct {
  uint8_t  channel;
  int8_t   sub_id;
  uint8_t  endpoint;
  uint8_t  flags;           // REC_FLAG_*
  uint8_t  ieee_addr[8];
  uint16_t cluster_id;
  uint16_t channel_type;    // Supla channel type of the element's channel
  uint8_t  local_channel_type;
  uint8_t  local_channel_func;
  uint8_t  reserved[2];
  uint32_t age_ms;          // age of the value at save (REC_FLAG_AGE_KNOWN)
  double   v1;              // temperature / GPM value / valve opening
  double   v2;              // humidity
} __attribute__((packed)) z2s_values_snapshot_rec_t;

static_assert(sizeof(z2s_values_snapshot_hdr_t) == 16, "snapshot header size");
static_assert(sizeof(z2s_values_snapshot_rec_t) == 40, "snapshot record size");

#define Z2S_VALUES_SNAPSHOT_MAX_RECORDS   Z2S_CHANNELS_MAX_NUMBER

/*****************************************************************************/
/* Supported elements                                                        */
/*****************************************************************************/

enum class SnapshotKind : uint8_t {
  NONE = 0,
  ZB_THERMOMETER,       // Z2S_VirtualThermometer
  ZB_THERM_HYGRO,       // Z2S_VirtualThermHygroMeter (+ SNZB-02DR2)
  ZB_GPM,               // Z2S_GeneralPurposeMeasurement
  LOCAL_VIRTUAL_TH,     // LocalVirtualThermHygroMeter (0x50)
  LOCAL_CALC_THERMO,    // CalculatedThermometer (0x51), dew point / heat index
  LOCAL_VIRTUAL_GPM,    // LocalVirtualGPM (0x04)
  ZB_GP_METER,          // Z2S_GeneralPurposeMeter
  ZB_TRV                // Z2S_TRVInterface: heating state / valve opening
};

// Zigbee thermostats: switched off with TRV-RESTORE OFF. Firmware before
// 1.9.56 skips their records ("channel changed") and restores the others.
static bool s_trv_restore = true;

static void readTRVRestoreSetting() {

  uint8_t enabled = 1;
  auto *config = Supla::Storage::ConfigInstance();
  if (config)
    config->getUInt8(Z2S_TRV_RESTORE, &enabled);
  s_trv_restore = (enabled != 0);
}

static Supla::Control::Z2S_TRVInterface *getTRV(Z2S_Core *core) {

  return static_cast<Supla::Control::Z2S_TRVInterface *>(
    core->getZ2SElementPtr());
}

static bool isZigbeeTRV(Z2S_Core *core) {

  return (core->getZ2SLocalChannelType() == 0) && core->isHvacChannel() &&
         core->getZ2SElementPtr();
}

// The Supla channel of a core. A TRV's belongs to its HvacBase element.
static Supla::Channel *getSnapshotChannel(Z2S_Core *core) {

  if (isZigbeeTRV(core)) {
    auto *hvac = getTRV(core)->getTRVHvac();
    return hvac ? hvac->getChannel() : nullptr;
  }
  Supla::Element *element = core->getZ2SElementPtr();
  return element ? element->getChannel() : nullptr;
}

// Explicit allow-list. Everything else (headless elements, remote
// thermometers, calculated GPM, local hardware sensors...) is never saved.
static SnapshotKind getSnapshotKind(Z2S_Core *core) {

  if (!core)
    return SnapshotKind::NONE;

  if (isZigbeeTRV(core))
    return (s_trv_restore && getSnapshotChannel(core)) ?
      SnapshotKind::ZB_TRV : SnapshotKind::NONE;

  Supla::Element *element = core->getZ2SElementPtr();
  if (!element || !element->getChannel())
    return SnapshotKind::NONE;

  int32_t channel_type = element->getChannel()->getChannelType();

  switch (core->getZ2SLocalChannelType()) {

    case 0:   // Zigbee channel
      switch (channel_type) {
        case SUPLA_CHANNELTYPE_THERMOMETER:
          return SnapshotKind::ZB_THERMOMETER;
        case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR:
          return SnapshotKind::ZB_THERM_HYGRO;
        case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
          return SnapshotKind::ZB_GPM;
        case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER:
          return SnapshotKind::ZB_GP_METER;
        default:
          return SnapshotKind::NONE;
      }

    case LOCAL_CHANNEL_TYPE_VIRTUAL_THERM_HYGRO_METER:
      return (channel_type == SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR) ?
        SnapshotKind::LOCAL_VIRTUAL_TH : SnapshotKind::NONE;

    case LOCAL_CHANNEL_TYPE_CALC_THERMOMETER:
      if (channel_type != SUPLA_CHANNELTYPE_THERMOMETER)
        return SnapshotKind::NONE;
      return static_cast<Supla::Sensor::CalculatedThermometer *>(element)->
        isMeasurementFunc() ? SnapshotKind::LOCAL_CALC_THERMO :
                              SnapshotKind::NONE;

    case LOCAL_CHANNEL_TYPE_VIRTUAL_GPM:
      return (channel_type == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT) ?
        SnapshotKind::LOCAL_VIRTUAL_GPM : SnapshotKind::NONE;

    default:
      return SnapshotKind::NONE;
  }
}

// Age of a Zigbee channel's value. false = no value yet.
static bool getZigbeeValueAgeMs(
  Z2S_Core *core, SnapshotKind kind, uint32_t &age_ms) {

  Supla::Element *element = core->getZ2SElementPtr();

  switch (kind) {
    case SnapshotKind::ZB_THERMOMETER:
      return static_cast<Supla::Sensor::Z2S_VirtualThermometer *>(element)->
        getValueAgeMs(age_ms);
    case SnapshotKind::ZB_THERM_HYGRO:
      return static_cast<Supla::Sensor::Z2S_VirtualThermHygroMeter *>(
        element)->getValueAgeMs(age_ms);
    case SnapshotKind::ZB_GPM:
      return static_cast<Supla::Sensor::Z2S_GeneralPurposeMeasurement *>(
        element)->getValueAgeMs(age_ms);
    case SnapshotKind::ZB_GP_METER:
      return static_cast<Supla::Sensor::Z2S_GeneralPurposeMeter *>(
        element)->getValueAgeMs(age_ms);
    default:
      return false;
  }
}

static bool isTemperatureValid(double t) {

  return !isnan(t) && (t > -273.0);
}

/*****************************************************************************/
/* Save                                                                      */
/*****************************************************************************/

// Fills one record. false = nothing worth saving for this core.
static bool fillRecord(Z2S_Core *core, z2s_values_snapshot_rec_t &rec) {

  SnapshotKind kind = getSnapshotKind(core);
  if (kind == SnapshotKind::NONE)
    return false;

  Supla::Element *element = core->getZ2SElementPtr();
  Supla::Channel *channel = getSnapshotChannel(core);
  z2s_device_params_t *params = core->getZ2SChannel();

  int channel_number = channel->getChannelNumber();
  if ((channel_number < 0) || (channel_number > 0xFF))
    return false;

  memset(&rec, 0, sizeof(rec));
  rec.channel            = (uint8_t)channel_number;
  rec.sub_id             = params->sub_id;
  rec.endpoint           = params->endpoint;
  memcpy(rec.ieee_addr, params->ieee_addr, sizeof(rec.ieee_addr));
  rec.cluster_id         = params->cluster_id;
  rec.channel_type       = (uint16_t)channel->getChannelType();
  rec.local_channel_type = params->local_channel_type;
  rec.local_channel_func = params->local_channel_func;

  uint32_t age_ms = 0;

  switch (kind) {

    case SnapshotKind::ZB_THERMOMETER:
    case SnapshotKind::ZB_THERM_HYGRO:
    case SnapshotKind::ZB_GPM:
    case SnapshotKind::ZB_GP_METER: {

      if (!channel->isStateOnline())
        return false;               // offline before the restart: not restored
      if (!getZigbeeValueAgeMs(core, kind, age_ms))
        return false;               // no value from the device yet
      rec.flags |= REC_FLAG_ONLINE | REC_FLAG_AGE_KNOWN;
    } break;

    case SnapshotKind::LOCAL_VIRTUAL_TH:
    case SnapshotKind::LOCAL_CALC_THERMO: {

      // no source: values set only from Lua, age = downtime only
      if ((kind == SnapshotKind::LOCAL_VIRTUAL_TH) &&
          !static_cast<Supla::Sensor::LocalVirtualThermHygroMeter *>(
            element)->hasSourceChannel()) {
        rec.flags |= REC_FLAG_ONLINE;
        break;
      }

      // a derived value is as old as its (Zigbee) source
      Z2S_Core *source_core =
        Z2S_Core::getZ2SCoreByChannelNumber(core->getSourceChannel());
      SnapshotKind source_kind = getSnapshotKind(source_core);
      if ((source_kind != SnapshotKind::ZB_THERM_HYGRO) ||
          !source_core->getZ2SElementPtr()->getChannel()->isStateOnline() ||
          !getZigbeeValueAgeMs(source_core, source_kind, age_ms))
        return false;
      rec.flags |= REC_FLAG_ONLINE | REC_FLAG_AGE_KNOWN;
    } break;

    case SnapshotKind::LOCAL_VIRTUAL_GPM:

      rec.flags |= REC_FLAG_ONLINE;  // no source, age = downtime only
      break;

    case SnapshotKind::ZB_TRV: {

      auto *trv = getTRV(core);
      if (!channel->isStateOnline() || !trv->isTRVRunningStateKnown() ||
          trv->getTRVHvac()->isThermostatDisabled())
        return false;
      // not the age of the report (hours for a steady state): counted from
      // the save, and carried on when the shown value was itself restored
      age_ms = trv->getTRVOutputAgeMs();
      rec.flags |= REC_FLAG_ONLINE | REC_FLAG_AGE_KNOWN;
    } break;

    default:
      return false;
  }

  rec.age_ms = age_ms;

  switch (kind) {

    case SnapshotKind::ZB_THERMOMETER:
    case SnapshotKind::LOCAL_CALC_THERMO:
      rec.v1 = static_cast<Supla::Sensor::VirtualThermometer *>(element)->
        getValue();
      if (!isTemperatureValid(rec.v1))
        return false;
      break;

    case SnapshotKind::ZB_THERM_HYGRO:
    case SnapshotKind::LOCAL_VIRTUAL_TH: {
      auto *th = static_cast<Supla::Sensor::VirtualThermHygroMeter *>(element);
      rec.v1 = th->getTemp();
      rec.v2 = th->getHumi();
      rec.flags |= REC_FLAG_HAS_V2;
      if (!isTemperatureValid(rec.v1) &&
          (isnan(rec.v2) || (rec.v2 < 0)))
        return false;
    } break;

    case SnapshotKind::ZB_GPM:
    case SnapshotKind::LOCAL_VIRTUAL_GPM:
      rec.v1 = static_cast<Supla::Sensor::VirtualGeneralPurposeMeasurement *>(
        element)->getValue();
      if (isnan(rec.v1))
        return false;
      break;

    case SnapshotKind::ZB_GP_METER:
      rec.v1 = static_cast<Supla::Sensor::Z2S_GeneralPurposeMeter *>(
        element)->getValue();
      if (isnan(rec.v1))
        return false;
      break;

    case SnapshotKind::ZB_TRV:
      rec.v1 = getTRV(core)->getOutputValue();
      break;

    default:
      return false;
  }

  return true;
}

static bool s_snapshot_saved = false;

void Z2S_skipValuesSnapshot() {

  // no save on this boot, and drop a snapshot saved earlier (power-off button)
  s_snapshot_saved = true;
  Z2S_deleteFile(Z2S_VALUES_SNAPSHOT_FILE);
  log_i("Values snapshot: skipped for this restart");
}

bool Z2S_saveValuesSnapshot(uint8_t reason) {

  // once per boot: a restart can report STATUS_SOFTWARE_RESET twice
  // (scheduleSoftRestart() and softRestart()), LittleFS is closed after
  // the first one
  if (s_snapshot_saved)
    return true;
  s_snapshot_saved = true;

  // LittleFS already closed (filesystem OTA): nothing to do
  if (!Z2S_lockFs(200)) {
    log_i("Values snapshot: LittleFS closed - not saved");
    return false;
  }
  Z2S_unlockFs();

  readTRVRestoreSetting();

  std::vector<uint8_t> buffer;
  buffer.reserve(sizeof(z2s_values_snapshot_hdr_t) +
                 16 * sizeof(z2s_values_snapshot_rec_t));
  buffer.resize(sizeof(z2s_values_snapshot_hdr_t));

  uint16_t count = 0;
  z2s_values_snapshot_rec_t rec;

  for (auto *core : Z2S_Cores) {

    if (count >= Z2S_VALUES_SNAPSHOT_MAX_RECORDS)
      break;

    if (!fillRecord(core, rec))
      continue;

    const uint8_t *p = reinterpret_cast<const uint8_t *>(&rec);
    buffer.insert(buffer.end(), p, p + sizeof(rec));
    count++;
  }

  if (count == 0) {
    // Keep any existing snapshot: in forced config mode no channels exist,
    // so leaving config mode must not wipe the snapshot saved on entry.
    // A stale file is bounded by the 24 h cap and per-channel timeouts.
    log_i("Values snapshot: nothing to save, existing file kept");
    return true;
  }

  z2s_values_snapshot_hdr_t hdr = {};
  hdr.magic     = Z2S_VALUES_SNAPSHOT_MAGIC;
  hdr.version   = Z2S_VALUES_SNAPSHOT_VERSION;
  hdr.reason    = reason;
  hdr.count     = (uint8_t)count;
  time_t now    = time(nullptr);
  hdr.saved_utc = (now > (time_t)Z2S_VALUES_SNAPSHOT_UTC_MIN) ?
                  (uint32_t)now : 0;
  memcpy(buffer.data(), &hdr, sizeof(hdr));

  bool ok = Z2S_saveFileWithCRC(
    Z2S_VALUES_SNAPSHOT_FILE, buffer.data(), buffer.size());

  log_i("Values snapshot: %u channel(s) %s (reason %u, utc %lu)", count,
        ok ? "saved" : "NOT saved", reason, (unsigned long)hdr.saved_utc);
  return ok;
}

/*****************************************************************************/
/* Restore                                                                   */
/*****************************************************************************/

struct PendingAgeCheck {
  uint8_t  channel;
  uint8_t  kind;
  uint32_t age_ms;      // age at save
  uint32_t limit_ms;    // channel timeout or the cap
};

static std::vector<PendingAgeCheck> s_pending_age_checks;
static uint32_t s_pending_saved_utc  = 0;
static uint16_t s_restored_count     = 0;

uint16_t Z2S_getRestoredValuesCount() {

  return s_restored_count;
}

static uint32_t getLimitMs(Z2S_Core *core) {

  uint32_t timeout_ms = core->getTimeoutMs();
  return timeout_ms ? timeout_ms : Z2S_RESTORE_NO_TIMEOUT_CAP_MS;
}

static bool recordMatches(
  Z2S_Core *core, SnapshotKind kind, const z2s_values_snapshot_rec_t &rec) {

  z2s_device_params_t *params = core->getZ2SChannel();
  Supla::Channel *channel = getSnapshotChannel(core);

  return (channel->getChannelType() == rec.channel_type) &&
         (params->local_channel_type == rec.local_channel_type) &&
         (params->local_channel_func == rec.local_channel_func) &&
         (params->sub_id == rec.sub_id) &&
         (params->endpoint == rec.endpoint) &&
         (params->cluster_id == rec.cluster_id) &&
         (memcmp(params->ieee_addr, rec.ieee_addr,
                 sizeof(rec.ieee_addr)) == 0) &&
         (kind != SnapshotKind::NONE);
}

static void restoreRecord(
  Z2S_Core *core, SnapshotKind kind, const z2s_values_snapshot_rec_t &rec,
  uint32_t age_ms) {

  Supla::Element *element = core->getZ2SElementPtr();
  bool online = (rec.flags & REC_FLAG_ONLINE) != 0;

  switch (kind) {

    case SnapshotKind::ZB_THERMOMETER:
      static_cast<Supla::Sensor::Z2S_VirtualThermometer *>(element)->
        restoreValue(rec.v1, age_ms, online);
      break;

    case SnapshotKind::ZB_THERM_HYGRO:
      static_cast<Supla::Sensor::Z2S_VirtualThermHygroMeter *>(element)->
        restoreValues(rec.v1, rec.v2, age_ms, online);
      break;

    case SnapshotKind::ZB_GPM:
      static_cast<Supla::Sensor::Z2S_GeneralPurposeMeasurement *>(element)->
        restoreValue(rec.v1, age_ms, online);
      break;

    case SnapshotKind::ZB_GP_METER:
      static_cast<Supla::Sensor::Z2S_GeneralPurposeMeter *>(element)->
        restoreValue(rec.v1, age_ms, online);
      break;

    case SnapshotKind::LOCAL_VIRTUAL_TH:
      static_cast<Supla::Sensor::LocalVirtualThermHygroMeter *>(element)->
        restoreValues(rec.v1, rec.v2);
      break;

    case SnapshotKind::LOCAL_CALC_THERMO:
      static_cast<Supla::Sensor::CalculatedThermometer *>(element)->
        restoreValue(rec.v1);
      break;

    case SnapshotKind::LOCAL_VIRTUAL_GPM:
      static_cast<Supla::Sensor::LocalVirtualGPM *>(element)->
        restoreValue(rec.v1);
      break;

    default:
      break;
  }
}

void Z2S_loadValuesSnapshot() {

  s_restored_count = 0;
  s_pending_age_checks.clear();
  readTRVRestoreSetting();

  Z2S_FsLoadResult status = Z2S_FsLoadResult::OK;
  size_t data_size = Z2S_getFileSizeWithCRC(Z2S_VALUES_SNAPSHOT_FILE, &status);

  if (status == Z2S_FsLoadResult::NOT_FOUND)
    return;

  if ((status != Z2S_FsLoadResult::OK) ||
      (data_size < sizeof(z2s_values_snapshot_hdr_t)) ||
      (data_size > sizeof(z2s_values_snapshot_hdr_t) +
         Z2S_VALUES_SNAPSHOT_MAX_RECORDS * sizeof(z2s_values_snapshot_rec_t))) {
    log_e("Values snapshot: unreadable (status %u, size %u) - deleted",
          (unsigned)status, (unsigned)data_size);
    Z2S_deleteFile(Z2S_VALUES_SNAPSHOT_FILE);
    return;
  }

  std::vector<uint8_t> buffer(data_size);
  Z2S_FsLoadResult load_status = Z2S_loadFileWithCRCEx(
    Z2S_VALUES_SNAPSHOT_FILE, buffer.data(), data_size);

  // used once: a later crash must not bring these values back
  Z2S_deleteFile(Z2S_VALUES_SNAPSHOT_FILE);

  if (load_status != Z2S_FsLoadResult::OK) {
    log_e("Values snapshot: load failed (%u)", (unsigned)load_status);
    return;
  }

  z2s_values_snapshot_hdr_t hdr;
  memcpy(&hdr, buffer.data(), sizeof(hdr));

  if ((hdr.magic != Z2S_VALUES_SNAPSHOT_MAGIC) ||
      (hdr.version != Z2S_VALUES_SNAPSHOT_VERSION) ||
      (data_size != sizeof(hdr) + hdr.count * sizeof(z2s_values_snapshot_rec_t))) {
    log_e("Values snapshot: unknown format - ignored");
    return;
  }

  time_t now = time(nullptr);
  bool clock_valid = (hdr.saved_utc != 0) &&
                     (now > (time_t)Z2S_VALUES_SNAPSHOT_UTC_MIN) &&
                     (now >= (time_t)hdr.saved_utc);
  uint32_t downtime_ms = clock_valid ?
    (uint32_t)(now - (time_t)hdr.saved_utc) * 1000UL : 0;

  if (clock_valid && (downtime_ms > 24UL * 60UL * 60UL * 1000UL)) {
    log_i("Values snapshot: saved %lu s ago - ignored",
          (unsigned long)(downtime_ms / 1000));
    return;
  }

  log_i("Values snapshot: %u record(s), reason %u, downtime %s %lu s",
        hdr.count, hdr.reason, clock_valid ? "" : "unknown, at least",
        (unsigned long)(downtime_ms / 1000));

  for (uint16_t i = 0; i < hdr.count; i++) {

    z2s_values_snapshot_rec_t rec;
    memcpy(&rec, buffer.data() + sizeof(hdr) +
           i * sizeof(z2s_values_snapshot_rec_t), sizeof(rec));

    Z2S_Core *core = Z2S_Core::getZ2SCoreByChannelNumber(rec.channel);
    SnapshotKind kind = getSnapshotKind(core);

    if ((kind == SnapshotKind::NONE) || !recordMatches(core, kind, rec)) {
      log_i("Values snapshot: channel %u changed - skipped", rec.channel);
      continue;
    }

    if (!(rec.flags & REC_FLAG_ONLINE))
      continue;

    // Thermostats: own limit, whatever the channel timeout is, and only when
    // the length of the restart is known
    if (kind == SnapshotKind::ZB_TRV) {

      uint32_t trv_age_ms = rec.age_ms + downtime_ms;
      if (!clock_valid || (trv_age_ms >= Z2S_TRVRestoredOutput::LIMIT_MS) ||
          !(rec.v1 >= 0) || (rec.v1 > 100)) {
        log_i("Values snapshot: thermostat channel %u skipped (%lu s, clock %u)",
              rec.channel, (unsigned long)(trv_age_ms / 1000), clock_valid);
        continue;
      }
      getTRV(core)->restoreTRVOutput((uint8_t)rec.v1, trv_age_ms);
      s_restored_count++;
      continue;
    }

    uint32_t limit_ms = getLimitMs(core);
    uint32_t saved_age_ms = (rec.flags & REC_FLAG_AGE_KNOWN) ? rec.age_ms : 0;
    uint32_t age_ms = saved_age_ms + downtime_ms;

    if ((age_ms >= limit_ms) || ((limit_ms - age_ms) < 1000)) {
      log_i("Values snapshot: channel %u too old (%lu s) - skipped",
            rec.channel, (unsigned long)(age_ms / 1000));
      continue;
    }

    restoreRecord(core, kind, rec, age_ms);
    core->setValueRestored((limit_ms - age_ms) / 1000);
    s_restored_count++;

    // saved with a valid clock, but no valid clock yet: check later.
    // Saved without one (gateway without time): the timeouts decide.
    if (!clock_valid && (hdr.saved_utc != 0))
      s_pending_age_checks.push_back(
        {rec.channel, (uint8_t)kind, saved_age_ms, limit_ms});
  }

  s_pending_saved_utc = hdr.saved_utc;

  log_i("Values snapshot: %u channel(s) restored, %u wait for the clock",
        s_restored_count, (unsigned)s_pending_age_checks.size());
}

/*****************************************************************************/
/* Age check once the clock is valid (restore without a valid clock)        */
/*****************************************************************************/

static void dropRestored(Z2S_Core *core, SnapshotKind kind) {

  Supla::Element *element = core->getZ2SElementPtr();

  switch (kind) {
    case SnapshotKind::ZB_THERMOMETER:
      static_cast<Supla::Sensor::Z2S_VirtualThermometer *>(element)->
        dropRestoredValue();
      break;
    case SnapshotKind::ZB_THERM_HYGRO:
      static_cast<Supla::Sensor::Z2S_VirtualThermHygroMeter *>(element)->
        dropRestoredValues();
      break;
    case SnapshotKind::ZB_GPM:
      static_cast<Supla::Sensor::Z2S_GeneralPurposeMeasurement *>(element)->
        dropRestoredValue();
      break;
    case SnapshotKind::ZB_GP_METER:
      static_cast<Supla::Sensor::Z2S_GeneralPurposeMeter *>(element)->
        dropRestoredValue();
      break;
    case SnapshotKind::LOCAL_VIRTUAL_TH:
      static_cast<Supla::Sensor::LocalVirtualThermHygroMeter *>(element)->
        restoreValues(TEMPERATURE_NOT_AVAILABLE, HUMIDITY_NOT_AVAILABLE);
      core->clearValueRestored();
      break;
    case SnapshotKind::LOCAL_CALC_THERMO:
      static_cast<Supla::Sensor::CalculatedThermometer *>(element)->
        restoreValue(TEMPERATURE_NOT_AVAILABLE);
      core->clearValueRestored();
      break;
    case SnapshotKind::LOCAL_VIRTUAL_GPM:
      static_cast<Supla::Sensor::LocalVirtualGPM *>(element)->
        restoreValue(NAN);
      core->clearValueRestored();
      break;
    default:
      break;
  }
}

// the restored age didn't include the downtime: add it now
static void addDowntime(Z2S_Core *core, SnapshotKind kind, uint32_t ms) {

  Supla::Element *element = core->getZ2SElementPtr();
  Z2S_RestoredAge *restored_age = nullptr;

  switch (kind) {
    case SnapshotKind::ZB_THERMOMETER:
      restored_age = static_cast<Supla::Sensor::Z2S_VirtualThermometer *>(
        element)->getRestoredAge();
      break;
    case SnapshotKind::ZB_THERM_HYGRO:
      restored_age = static_cast<Supla::Sensor::Z2S_VirtualThermHygroMeter *>(
        element)->getRestoredAge();
      break;
    case SnapshotKind::ZB_GPM:
      restored_age =
        static_cast<Supla::Sensor::Z2S_GeneralPurposeMeasurement *>(
          element)->getRestoredAge();
      break;
    case SnapshotKind::ZB_GP_METER:
      restored_age = static_cast<Supla::Sensor::Z2S_GeneralPurposeMeter *>(
        element)->getRestoredAge();
      break;
    default:
      break;
  }

  if (restored_age && restored_age->active)
    restored_age->restored_age_ms += ms;
}

static void checkPendingAges() {

  if (s_pending_age_checks.empty())
    return;

  time_t now = time(nullptr);

  if (now <= (time_t)Z2S_VALUES_SNAPSHOT_UTC_MIN) {

    if (millis() > Z2S_VALUES_SNAPSHOT_CLOCK_WAIT_MS) {
      log_i("Values snapshot: no valid clock - age check skipped, "
            "the channel timeouts apply");
      s_pending_age_checks.clear();
    }
    return;
  }

  uint32_t downtime_ms = 0;
  if (now >= (time_t)s_pending_saved_utc)
    downtime_ms = (uint32_t)(now - (time_t)s_pending_saved_utc) * 1000UL;
  // time since boot is already counted by the restored age
  uint32_t uptime_ms = millis();
  downtime_ms = (downtime_ms > uptime_ms) ? (downtime_ms - uptime_ms) : 0;

  for (auto &pending : s_pending_age_checks) {

    Z2S_Core *core = Z2S_Core::getZ2SCoreByChannelNumber(pending.channel);
    SnapshotKind kind = getSnapshotKind(core);

    if ((kind == SnapshotKind::NONE) || ((uint8_t)kind != pending.kind) ||
        !core->isValueRestored())
      continue;   // a real value came already

    if ((pending.age_ms + downtime_ms + uptime_ms) >= pending.limit_ms) {
      log_i("Values snapshot: channel %u restored value too old - dropped",
            pending.channel);
      dropRestored(core, kind);
    } else {
      addDowntime(core, kind, downtime_ms);
    }
  }

  s_pending_age_checks.clear();
}

/*****************************************************************************/
/* The element: late age check. The save itself runs from the gateway's     */
/* STATUS_SOFTWARE_RESET handler (Z2S_Gateway.ino), which every SuplaDevice  */
/* soft restart goes through and which closes LittleFS right after.         */
/*****************************************************************************/

namespace {

class Z2S_ValuesSnapshotElement : public Supla::Element {

 public:

  void iterateAlways() override {

    if (s_pending_age_checks.empty())
      return;

    uint32_t millis_ms = millis();
    if ((millis_ms - _last_check_ms) < 1000)
      return;
    _last_check_ms = millis_ms;

    checkPendingAges();
  }

 private:

  uint32_t _last_check_ms = 0;
};

Z2S_ValuesSnapshotElement s_values_snapshot_element;

}  // namespace
