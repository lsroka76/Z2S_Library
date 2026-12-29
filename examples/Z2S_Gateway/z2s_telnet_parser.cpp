// Z2S telnet console - table-driven command parser
//
// Every command is one entry in TELNET_COMMANDS[] (name, alias, argument
// count, flags, handler, usage, help). The dispatcher checks argument count,
// handles CONFIRM for destructive commands and prints usage on errors; HELP is
// generated from the same table, so code and help text cannot drift apart.
//
// Input rules (see z2s_telnet_server.cpp):
//  - command names are case-insensitive, arguments keep their case,
//  - "double quoted" arguments may contain spaces,
//  - numbers accept decimal or 0x-hex (channel numbers: decimal only).

#include "z2s_telnet_parser.h"
#include <z2s_littlefs_config.h>
#include "z2s_telnet_server.h"
#include "z2s_auth.h"
#include "z2s_values_snapshot.h"
#include "z2s_diag.h"
#include "z2s_suplan.h"
#include "z2s_restart_info.h"

namespace {

/*****************************************************************************/
// Output helpers

#define TOUT(...) telnet.printf(__VA_ARGS__)

/*****************************************************************************/
// Argument access & validation (telnet input is untrusted network data)

struct Args {
  uint8_t n;
  char  **v;

  bool has(uint8_t i) const { return i < n; }
  const char *str(uint8_t i) const { return (i < n) ? v[i] : nullptr; }
  bool is(uint8_t i, const char *literal) const {
    return (i < n) && (strcasecmp(v[i], literal) == 0);
  }

  bool u32(uint8_t i, uint32_t &out, uint32_t min, uint32_t max,
           const char *what, int base = 0) const {
    const char *s = str(i);
    char *end = nullptr;
    if (!s || !*s || (*s == '-')) return fail(s, what, min, max);
    unsigned long v = strtoul(s, &end, base);
    if ((end == s) || (*end != '\0') || (v < min) || (v > max))
      return fail(s, what, min, max);
    out = (uint32_t)v;
    return true;
  }

  bool i32(uint8_t i, int32_t &out, int32_t min, int32_t max,
           const char *what) const {
    const char *s = str(i);
    char *end = nullptr;
    if (!s || !*s) return failSigned(s, what, min, max);
    long v = strtol(s, &end, 0);
    if ((end == s) || (*end != '\0') || (v < min) || (v > max))
      return failSigned(s, what, min, max);
    out = (int32_t)v;
    return true;
  }

  bool u8(uint8_t i, uint8_t &out, uint8_t min, uint8_t max,
          const char *what) const {
    uint32_t v;
    if (!u32(i, v, min, max, what)) return false;
    out = (uint8_t)v;
    return true;
  }

  bool u16(uint8_t i, uint16_t &out, uint16_t min, uint16_t max,
           const char *what) const {
    uint32_t v;
    if (!u32(i, v, min, max, what)) return false;
    out = (uint16_t)v;
    return true;
  }

  bool channel(uint8_t i, uint8_t &out) const {
    uint32_t v;
    if (!u32(i, v, 0, 254, "channel number", 10)) return false;
    out = (uint8_t)v;
    return true;
  }

 private:
  static bool fail(const char *s, const char *what, uint32_t min,
                   uint32_t max) {
    TOUT("\n\rInvalid %s '%s' (expected %lu..%lu)", what, s ? s : "",
         (unsigned long)min, (unsigned long)max);
    return false;
  }
  static bool failSigned(const char *s, const char *what, int32_t min,
                         int32_t max) {
    TOUT("\n\rInvalid %s '%s' (expected %ld..%ld)", what, s ? s : "",
         (long)min, (long)max);
    return false;
  }
};

// Parse exactly `count` bytes from a hex string ("0A1B2C").
bool parseHexBytes(const char *hex, uint8_t *out, size_t out_cap,
                   size_t count) {

  if (!hex || !out || (count > out_cap)) return false;
  if (strlen(hex) < (count * 2)) return false;

  for (size_t i = 0; i < count; i++) {
    char byte_str[3] = { hex[i * 2], hex[i * 2 + 1], '\0' };
    if (!isxdigit((unsigned char)byte_str[0]) ||
        !isxdigit((unsigned char)byte_str[1]))
      return false;
    out[i] = (uint8_t)strtoul(byte_str, nullptr, 16);
  }
  return true;
}

/*****************************************************************************/
// Named values: symbolic name or (optionally) a number

struct NamedValue {
  const char *name;
  uint32_t    value;
};

template <size_t N>
bool lookupNamed(const Args &a, uint8_t i, const NamedValue (&table)[N],
                 uint32_t &out, const char *what, bool allow_number = false,
                 uint32_t num_max = 0xFFFF) {
  for (size_t k = 0; k < N; k++) {
    if (a.is(i, table[k].name)) {
      out = table[k].value;
      return true;
    }
  }
  if (allow_number) {
    const char *s = a.str(i);
    if (s && isdigit((unsigned char)*s))
      return a.u32(i, out, 0, num_max, what);
  }
  TOUT("\n\rUnknown %s '%s'. Allowed:", what, a.str(i) ? a.str(i) : "");
  for (size_t k = 0; k < N; k++) TOUT(" %s", table[k].name);
  if (allow_number) TOUT(" or a number");
  return false;
}

const NamedValue ATTRIBUTE_TYPES[] = {
  {"BOOL", 0x10}, {"8BITMAP", 0x18}, {"16BITMAP", 0x19}, {"32BITMAP", 0x1B},
  {"U8", 0x20}, {"U16", 0x21}, {"U24", 0x22}, {"U32", 0x23}, {"U48", 0x25},
  {"S8", 0x28}, {"S16", 0x29}, {"S32", 0x2B},
  {"ENUM8", 0x30}, {"ENUM16", 0x31}, {"SINGLE", 0x39},
  {"OCTSTR", 0x41}, {"CHARSTR", 0x42}, {"ARRAY", 0x48}, {"SET", 0x50},
};

const NamedValue CLUSTER_IDS[] = {
  {"BASIC", 0x0000}, {"POWER", 0x0001}, {"ONOFF", 0x0006}, {"LEVEL", 0x0008},
  {"POLL", 0x0020}, {"COVER", 0x0102}, {"THERMOSTAT", 0x0201},
  {"COLOR", 0x0300}, {"ILLUMINANCE", 0x0400}, {"TEMP", 0x0402},
  {"PRESSURE", 0x0403}, {"HUMI", 0x0405}, {"OCCUPANCY", 0x0406},
  {"IAS", 0x0500}, {"SM", 0x0702}, {"EM", 0x0B04},
};

const NamedValue TIMING_TYPES[] = {
  {"KEEPALIVE", 0x01}, {"TIMEOUT", 0x02}, {"REFRESH", 0x04},
};

const NamedValue RGB_MODES[] = {
  {"HS", 0x01}, {"XY", 0x03}, {"TUYA-HS", 0x11}, {"TUYA-XY", 0x13},
};

const NamedValue SUPLA_EVENTS[] = {
  {"ON_TURN_ON", Supla::ON_TURN_ON}, {"ON_TURN_OFF", Supla::ON_TURN_OFF},
  {"ON_CHANGE", Supla::ON_CHANGE},
};

const NamedValue SUPLA_ACTIONS[] = {
  {"TURN_ON", Supla::TURN_ON}, {"TURN_OFF", Supla::TURN_OFF},
  {"TOGGLE", Supla::TOGGLE}, {"SET", Supla::SET}, {"CLEAR", Supla::CLEAR},
  {"INCREASE_TEMPERATURE", Supla::INCREASE_TEMPERATURE},
  {"DECREASE_TEMPERATURE", Supla::DECREASE_TEMPERATURE},
  {"TOGGLE_OFF_MANUAL_WEEKLY_SCHEDULE_MODES",
   Supla::TOGGLE_OFF_MANUAL_WEEKLY_SCHEDULE_MODES},
  {"DIM_W", Supla::DIM_W}, {"BRIGHTEN_W", Supla::BRIGHTEN_W},
};

const NamedValue SUPLA_CONDITIONS[] = {
  {"ON_LESS", Supla::ON_LESS}, {"ON_LESS_EQ", Supla::ON_LESS_EQ},
  {"ON_GREATER", Supla::ON_GREATER}, {"ON_GREATER_EQ", Supla::ON_GREATER_EQ},
  {"ON_BETWEEN", Supla::ON_BETWEEN}, {"ON_BETWEEN_EQ", Supla::ON_BETWEEN_EQ},
  {"ON_EQUAL", Supla::ON_EQUAL},
  {"ON_LESS_ALT", Supla::ON_LESS_ALT}, 
  {"ON_LESS_EQ_ALT", Supla::ON_LESS_EQ_ALT},
  {"ON_GREATER_ALT", Supla::ON_GREATER_ALT}, 
  {"ON_GREATER_EQ_ALT", Supla::ON_GREATER_EQ_ALT},
  {"ON_BETWEEN_ALT", Supla::ON_BETWEEN_ALT}, 
  {"ON_BETWEEN_EQ_ALT", Supla::ON_BETWEEN_EQ_ALT},
  {"ON_EQUAL_ALT", Supla::ON_EQUAL_ALT},
};

const NamedValue BASIC_ATTRIBUTES[] = {
  {"MANUFACTURER_NAME", ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID},
  {"MODEL_ID", ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID},
  {"POWER_SOURCE", ESP_ZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID},
  {"SW_BUILD_ID", ESP_ZB_ZCL_ATTR_BASIC_SW_BUILD_ID},
};

// Flags: names map to masks, numbers are BIT INDEXES (0..31) as documented
// in telnet.md (the old parser mixed both up).
const NamedValue CHANNEL_FLAGS[] = {
  {"FLAG_DISABLE_NOTIFICATIONS", USER_DATA_FLAG_DISABLE_NOTIFICATIONS},
  {"FLAG_TRV_AUTO_TO_SCHEDULE", USER_DATA_FLAG_TRV_AUTO_TO_SCHEDULE},
  {"FLAG_IAS_MSG_DISABLED", USER_DATA_FLAG_MSG_DISABLED},
};

const NamedValue ZB_DEVICE_FLAGS[] = {
  {"ZBD_FLAG_DISABLE_BATTERY_MSG", ZBD_USER_DATA_FLAG_DISABLE_BATTERY_MSG},
  {"ZBD_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG",
   ZBD_USER_DATA_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG},
  {"ZBD_FLAG_DISABLE_BATTERY_VOLTAGE_MSG",
   ZBD_USER_DATA_FLAG_DISABLE_BATTERY_VOLTAGE_MSG},
};

bool parseFlagMask(const Args &a, uint8_t i, const NamedValue *table,
                   size_t count, uint32_t &mask) {
  for (size_t k = 0; k < count; k++) {
    if (a.is(i, table[k].name)) {
      mask = table[k].value;
      return true;
    }
  }
  uint32_t bit;
  if (!a.u32(i, bit, 0, 31, "flag bit (0..31) or flag name")) return false;
  mask = 1UL << bit;
  return true;
}

bool parseSetClear(const Args &a, uint8_t i, bool &set) {
  if (a.is(i, "SET"))   { set = true;  return true; }
  if (a.is(i, "CLEAR")) { set = false; return true; }
  TOUT("\n\rExpected SET or CLEAR, got '%s'", a.str(i) ? a.str(i) : "");
  return false;
}

// SYNC/ASYNC optional flag at position i, default when absent
bool parseSync(const Args &a, uint8_t i, bool default_sync) {
  if (!a.has(i)) return default_sync;
  return !a.is(i, "ASYNC");
}

/*****************************************************************************/
// Device helpers

bool deviceForChannel(uint8_t channel_id, zbg_device_params_t &device) {

  Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(channel_id);
  if (!z2s_core) {
    TOUT("\n\rNo Zigbee channel #%u", channel_id);
    return false;
  }
  memset(&device, 0, sizeof(device));
  device.endpoint   = z2s_core->getChannelEndpoint();
  device.cluster_id = z2s_core->getChannelClusterId();
  memcpy(device.ieee_addr, z2s_core->getChannelIeeeAddress(),
         sizeof(esp_zb_ieee_addr_t));
  device.short_addr = z2s_core->getChannelShortAddress();
  device.model_id   = z2s_core->getChannelModelId();
  return true;
}

Z2S_Core *coreForChannel(uint8_t channel_id) {
  Z2S_Core *z2s_core = Z2S_Core::getZ2SCoreByChannelNumber(channel_id);
  if (!z2s_core) TOUT("\n\rNo channel #%u", channel_id);
  return z2s_core;
}

/*****************************************************************************/
// File system & network scan helpers

void printDir(fs::FS &fs, const char *dirname, uint8_t levels) {

  File root = fs.open(dirname);
  if (!root) {
    TOUT("\n\rFailed to open directory %s", dirname);
    return;
  }
  if (!root.isDirectory()) {
    TOUT("\n\r%s is not a directory", dirname);
    root.close();
    return;
  }

  File file = root.openNextFile();
  while (file) {
    time_t t = file.getLastWrite();
    struct tm tm_info = {};
    localtime_r(&t, &tm_info);

    if (file.isDirectory()) {
      TOUT("\n\r- DIR : %s\n\r- LAST WRITE: %d-%02d-%02d %02d:%02d:%02d\n\r",
           file.name(), tm_info.tm_year + 1900, tm_info.tm_mon + 1,
           tm_info.tm_mday, tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec);

      char sub_path[64];
      strncpy(sub_path, file.path(), sizeof(sub_path) - 1);
      sub_path[sizeof(sub_path) - 1] = '\0';
      file.close();

      if (levels) printDir(fs, sub_path, levels - 1);
    } else {
      TOUT("\n\r-- FILE: %s  SIZE: %u  LAST WRITE: %d-%02d-%02d "
           "%02d:%02d:%02d",
           file.name(), (unsigned)file.size(), tm_info.tm_year + 1900,
           tm_info.tm_mon + 1, tm_info.tm_mday, tm_info.tm_hour,
           tm_info.tm_min, tm_info.tm_sec);
      file.close();
    }
    file = root.openNextFile();
  }
  root.close();
}

void localNeighbourScan() {

#if defined(USE_GEMINI_PROTOCOL_HOST)
  TOUT("\n\rNWK-SCAN of the local table is not available on S3+C6 builds "
       "(the table lives on the C6)");
  return;
#endif

  esp_zb_nwk_neighbor_info_t nb;
  esp_zb_nwk_info_iterator_t it = 0;
  uint16_t count = 0;

  for (;;) {
    esp_zb_lock_acquire(portMAX_DELAY);
    esp_err_t res = esp_zb_nwk_get_next_neighbor(&it, &nb);
    esp_zb_lock_release();

    if (res == ESP_ERR_INVALID_ARG) {
      TOUT("\n\rNeighbour scan error (invalid argument)");
      return;
    }
    if (res != ESP_OK) break;

    count++;
    TOUT("\n\r#%u IEEE %02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X short 0x%04X"
         " depth %u rx_on %u rel %u LQI %d RSSI %d cost %u age %u"
         " timeout %lu/%lu",
         count, nb.ieee_addr[7], nb.ieee_addr[6], nb.ieee_addr[5],
         nb.ieee_addr[4], nb.ieee_addr[3], nb.ieee_addr[2], nb.ieee_addr[1],
         nb.ieee_addr[0], nb.short_addr, nb.depth, nb.rx_on_when_idle,
         nb.relationship, nb.lqi, nb.rssi, nb.outgoing_cost, nb.age,
         (unsigned long)nb.device_timeout, (unsigned long)nb.timeout_counter);
  }
  TOUT("\n\rNeighbour scan completed, %u entries", count);
}

// Remote (Mgmt_Lqi_req) results arrive asynchronously in the Zigbee task.
esp_zb_zdo_mgmt_lqi_req_param_t s_lqi_req;

void remoteNeighbourTableCb(const esp_zb_zdo_mgmt_lqi_rsp_t *rsp,
                            void *user_ctx) {

  auto *req = static_cast<esp_zb_zdo_mgmt_lqi_req_param_t *>(user_ctx);

  if (rsp->status != ESP_ZB_ZDP_STATUS_SUCCESS) {
    TOUT("\n\rRemote neighbour table 0x%04X: status %u\n\r>", req->dst_addr,
         rsp->status);
    return;
  }
  if (rsp->neighbor_table_entries == 0) {
    TOUT("\n\rRemote neighbour table 0x%04X: empty\n\r>", req->dst_addr);
    return;
  }

  const esp_zb_zdo_neighbor_table_list_record_t *nb = rsp->neighbor_table_list;
  for (int i = 0; i < rsp->neighbor_table_list_count; i++, nb++) {
    TOUT("\n\r0x%04X #%u IEEE %02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X "
         "short 0x%04X type %u depth %u rx_on %u rel %u LQI %u",
         req->dst_addr, rsp->start_index + i, nb->extended_addr[7],
         nb->extended_addr[6], nb->extended_addr[5], nb->extended_addr[4],
         nb->extended_addr[3], nb->extended_addr[2], nb->extended_addr[1],
         nb->extended_addr[0], nb->network_addr, nb->device_type, nb->depth,
         nb->rx_when_idle, nb->relationship, nb->lqi);
  }

  uint16_t next = rsp->start_index + rsp->neighbor_table_list_count;
  if ((rsp->neighbor_table_list_count > 0) &&
      (next < rsp->neighbor_table_entries)) {
    req->start_index = next;  // already in the Zigbee task (lock held)
    esp_zb_zdo_mgmt_lqi_req(req, remoteNeighbourTableCb, req);
  } else {
    TOUT("\n\r0x%04X: %u entries\n\r>", req->dst_addr,
         rsp->neighbor_table_entries);
  }
}

/*****************************************************************************/
// Command handlers

void cmdHelp(const Args &a);

void cmdVersion(const Args &) {
  TOUT("\n\rGateway version: %s", Z2S_VERSION);
}

void cmdTime(const Args &) {
  time_t now = time(nullptr);
  char buf[32];
  struct tm tm_info = {};
  localtime_r(&now, &tm_info);
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_info);
  TOUT("\n\rGateway current time: %s", buf);
}

void cmdMemory(const Args &) {
  TOUT("\n\rFlash chip size:   %u B"
       "\n\rFree sketch space: %u B"
       "\n\rHeap size:         %u B"
       "\n\rFree heap:         %u B"
       "\n\rMax alloc heap:    %u B"
       "\n\rMin free heap:     %u B"
       "\n\rSupla uptime:      %lu s",
       ESP.getFlashChipSize(), ESP.getFreeSketchSpace(), ESP.getHeapSize(),
       ESP.getFreeHeap(), ESP.getMaxAllocHeap(), ESP.getMinFreeHeap(),
       (unsigned long)SuplaDevice.uptime.getUptime());
  TOUT("\n\rSaved channel states: %s", Z2S_stateRestoreStatusText());
}

void cmdStateStorage(const Args &) {
  TOUT("\n\rSaved channel states at boot: %s", Z2S_stateRestoreStatusText());
}

void cmdRestartInfo(const Args &a) {
  if (a.has(0) && !(a.is(0, "CLEAR") && Z2S_restartInfoClear())) {
    TOUT("\n\rNot cleared. Usage: RESTART-INFO [CLEAR]");
    return;
  }
  char buf[96];
  Z2S_restartInfoText(buf, sizeof(buf), false);
  TOUT("\n\rLast restart: %s", buf);
  if (Z2S_configModeText(buf, sizeof(buf)))
    TOUT("\n\rLast config mode: %s", buf);
}

static bool parseHex16(const char *s, uint8_t out[16]) {
  // 32 hex digits, '-' and ':' ignored (GUID as shown by Cloud or the GUI)
  uint8_t n = 0;
  for (; s && *s; s++) {
    if ((*s == '-') || (*s == ':')) continue;
    int v;
    if ((*s >= '0') && (*s <= '9')) v = *s - '0';
    else if ((*s >= 'a') && (*s <= 'f')) v = *s - 'a' + 10;
    else if ((*s >= 'A') && (*s <= 'F')) v = *s - 'A' + 10;
    else return false;
    if (n >= 32) return false;
    if ((n & 1) == 0) out[n / 2] = (uint8_t)(v << 4);
    else out[n / 2] |= (uint8_t)v;
    n++;
  }
  return n == 32;
}

void cmdConfigInfo(const Args &) {
  auto *cfg = Z2S_LittleFsConfig::instance();
  if (!cfg) {
    TOUT("\n\rSupla config: not available");
    return;
  }
  size_t used = 0, max_size = 0;
  if (cfg->getUsage(used, max_size))
    TOUT("\n\rSupla config size: %u B, %u%% of the %u B older firmware "
         "reads, buffer %u B (max %u)%s%s", (unsigned)used,
         (unsigned)((used * 100) / Z2S_CONFIG_COMPAT_SIZE),
         (unsigned)Z2S_CONFIG_COMPAT_SIZE, (unsigned)max_size,
         (unsigned)Z2S_CONFIG_MAX_BUFFER_SIZE,
         (used > Z2S_CONFIG_COMPAT_SIZE) ?
           "\n\r  backup file is trimmed for older firmware (channel keys "
           "that don't fit are left out)" : "",
         cfg->isOversize() ? "\n\r  NOT SAVED - config too large" : "");
  else
    TOUT("\n\rSupla config size: unknown (lock timeout)");
  Z2S_LittleFsConfig::UsageBreakdown b;
  if (cfg->getUsageBreakdown(b))
    TOUT("\n\r  Supla device keys: %5u B in %3u keys"
         "\n\r  Z2S keys:          %5u B in %3u keys"
         "\n\r  Channel keys:      %5u B in %3u keys, %u channels"
         " (avg %u B per channel)",
         (unsigned)b.supla_bytes, b.supla_keys,
         (unsigned)b.z2s_bytes, b.z2s_keys,
         (unsigned)b.channel_bytes, b.channel_keys, b.channels,
         b.channels ? (unsigned)(b.channel_bytes / b.channels) : 0u);
  TOUT("\n\r  (blobs of 32 B and more are stored as /supla/<key> files and "
       "don't count)");
  TOUT("\n\rIdentity: %s", Z2S_configGuardText());
  if (cfg->guardState() != Z2S_ConfigGuard::OK)
    TOUT("\n\rOptions:"
         "\n\r  CONFIG-RESTORE-IDENTITY <guid> <authkey> CONFIRM"
         " - old identity from a backup"
         "\n\r  CONFIG-NEW-IDENTITY CONFIRM - new device in Supla Cloud"
         "\n\r  or restart - the lock is released automatically after"
         " several locked boots");
}

void cmdConfigRestoreIdentity(const Args &a) {
  uint8_t guid[16], authkey[16];
  if (!parseHex16(a.str(0), guid) || !parseHex16(a.str(1), authkey)) {
    TOUT("\n\rGUID and AuthKey must be 32 hex digits each");
    return;
  }
  auto *cfg = Z2S_LittleFsConfig::instance();
  if (!cfg || !cfg->restoreIdentity(guid, authkey)) {
    TOUT("\n\rRestoring the identity FAILED");
    return;
  }
  TOUT("\n\rIdentity saved. Restarting...");
  SuplaDevice.scheduleSoftRestart(1000);
}

void cmdConfigNewIdentity(const Args &) {
  auto *cfg = Z2S_LittleFsConfig::instance();
  if (!cfg || cfg->guardState() == Z2S_ConfigGuard::OK) {
    TOUT("\n\rIdentity is OK - nothing to do");
    return;
  }
  if (!cfg->newIdentity()) {
    TOUT("\n\rGenerating a new identity FAILED");
    return;
  }
  TOUT("\n\rNew identity saved - the gateway registers as a NEW device "
       "(Cloud: enable adding new devices). Restarting...");
  SuplaDevice.scheduleSoftRestart(1000);
}

void cmdConfigPrune(const Args &a) {
  auto *cfg = Z2S_LittleFsConfig::instance();
  if (!cfg) {
    TOUT("\n\rSupla config: not available");
    return;
  }
  if (SuplaDevice.getDeviceMode() == Supla::DEVICE_MODE_CONFIG) {
    TOUT("\n\rNot in config mode - channels are not all loaded");
    return;
  }
  const bool apply = a.is(0, "CONFIRM");
  if (a.has(0) && !apply) {
    TOUT("\n\rUsage: CONFIG-PRUNE [CONFIRM]");
    return;
  }
  // a channels table that failed to load would make every key look stale
  int channels = 0;
  for (auto *el = Supla::Element::begin(); el; el = el->next())
    if (el->getChannelNumber() >= 0) channels++;
  if (apply && channels < 2) {
    TOUT("\n\rOnly %d channel(s) loaded - refusing to prune", channels);
    return;
  }
  Z2S_LittleFsConfig::PruneResult r;
  if (!cfg->pruneMissingChannels(apply, r)) {
    TOUT("\n\rCONFIG-PRUNE FAILED (config locked or busy)");
    return;
  }
  TOUT("\n\r%s: %u keys (%u B), %u files (%u B) of channels that don't "
       "exist (%d channels loaded)", apply ? "Pruned" : "Stale",
       r.keys, (unsigned)r.key_bytes, r.files, (unsigned)r.file_bytes,
       channels);
  if (!apply && (r.keys || r.files))
    TOUT("\n\rList in the log; CONFIG-PRUNE CONFIRM removes them");
}

void cmdTrvRestore(const Args &a) {
  auto *cfg = Supla::Storage::ConfigInstance();
  if (a.has(0)) {
    const bool on = a.is(0, "ON");
    if (!on && !a.is(0, "OFF")) {
      TOUT("\n\rUsage: TRV-RESTORE [ON|OFF]");
      return;
    }
    // ON is the default: no key, the settings are as they were before
    if (on) {
      cfg->eraseKey(Z2S_TRV_RESTORE);
    } else if (!cfg->setUInt8(Z2S_TRV_RESTORE, 0)) {
      TOUT("\n\rSaving the setting FAILED");
      return;
    }
    cfg->commit();
  }
  uint8_t enabled = 1;
  cfg->getUInt8(Z2S_TRV_RESTORE, &enabled);
  TOUT("\n\rThermostat heating state kept over a restart: %s%s",
       enabled ? "ON" : "OFF", a.has(0) ? " (used from the next restart)" : "");
}

#if Z2S_ENABLE_SUPLAN
void cmdSuplan(const Args &a) {
  if (a.has(0)) {
    const bool on = a.is(0, "ON");
    if (!on && !a.is(0, "OFF")) {
      TOUT("\n\rUsage: SUPLAN [ON|OFF]");
      return;
    }
    if (!Z2S_suplanSetEnabled(on)) {
      TOUT("\n\rSaving the setting FAILED");
      return;
    }
  }
  char status[160];
  Z2S_suplanStatusText(status, sizeof(status));
  TOUT("\n\rSupLAN: %s", status);
  for (uint16_t ch = Z2S_CHANNELS_MAX_NUMBER;
       ch < GATEWAY_EVENTS_CHANNEL_NUMBER; ch++)
    if (Z2S_suplanRemoteText(ch, status, sizeof(status)))
      TOUT("\n\r  channel %u: %s", ch, status);
}
#endif

void cmdResetStateStorage(const Args &) {
  if (!Supla::Storage::ConfigInstance()->setUInt8(Z2S_RESET_STATE_STORAGE, 1)) {
    TOUT("\n\rSaving the reset request FAILED");
    return;
  }
  Supla::Storage::ConfigInstance()->commit();
  // "start clean": no channel values snapshot for this restart
  Z2S_skipValuesSnapshot();
  TOUT("\n\rSaved channel states will be cleared at boot. Restarting...");
  SuplaDevice.scheduleSoftRestart(1000);
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
void cmdBotr9vBootTimer(const Args &a) {
  auto *cfg = Supla::Storage::ConfigInstance();
  if (a.has(0)) {
    const bool on = a.is(0, "ON");
    if (!on && !a.is(0, "OFF")) {
      TOUT("\n\rUsage: BOTR9V-BOOT-TIMER [ON|OFF]");
      return;
    }
    // ON is the default: no key, the settings are as they were before
    if (on) {
      cfg->eraseKey(Z2S_BOTR9V_BOOT_TIMER);
    } else if (!cfg->setUInt8(Z2S_BOTR9V_BOOT_TIMER, 0)) {
      TOUT("\n\rSaving the setting FAILED");
      return;
    }
    cfg->commit();
  }
  uint8_t enabled = 1;
  cfg->getUInt8(Z2S_BOTR9V_BOOT_TIMER, &enabled);
  TOUT("\n\rBOTR9V boot timer: %s%s", enabled ? "ON" : "OFF",
       a.has(0) ? " (used from the next restart)" : "");
}
#endif

void cmdTasks(const Args &a) {
  if (a.is(0, "RESET")) {
    TOUT("\n\rResetting task stats is not implemented");
    return;
  }
  // heap, only while the command runs: keeps it off the loop() stack and
  // out of permanent RAM
  constexpr size_t TASK_INFO_SIZE = 1024;
  char *task_info = static_cast<char *>(malloc(TASK_INFO_SIZE));
  if (!task_info) {
    TOUT("\n\rNot enough memory");
    return;
  }
  GatewayTaskInfo.get(task_info, TASK_INFO_SIZE);
  telnet.println("");
  telnet.println(task_info);   // may exceed the printf buffer
  free(task_info);
}

void cmdDir(const Args &) {
  Z2S_initLittleFs();
  printDir(LittleFS, "/", 3);
}

void cmdRestart(const Args &a) {
  uint32_t restart_ms = 1000;
  if (a.has(0) && !a.u32(0, restart_ms, 0, 600000, "delay (ms)")) return;
  TOUT("\n\rRestarting gateway in %lu ms!", (unsigned long)restart_ms);
  Supla::Storage::ConfigInstance()->commit();
  SuplaDevice.scheduleSoftRestart(restart_ms);
}

#if Z2S_DIAG_ENABLED
void cmdDiag(const Args &a) {
  const char *error = nullptr;
  uint32_t hours = Z2S_DIAG_HOURS_DEFAULT;

  if (a.is(0, "START") || a.is(0, "BOOT")) {
    if (a.has(1) && !a.u32(1, hours, 1, Z2S_DIAG_HOURS_MAX, "time (h)")) return;
    error = Z2S_diagStart(hours);
    if (!error && a.is(0, "BOOT")) {
      TOUT("\n\rRecording is on, restarting the gateway...");
      SuplaDevice.scheduleSoftRestart(1000);
      return;
    }
  } else if (a.is(0, "STOP")) {
    Z2S_diagStop();
  } else if (a.is(0, "DELETE")) {
    error = Z2S_diagDelete();
  } else if (a.has(0) && !a.is(0, "STATUS")) {
    TOUT("\n\rUse START, BOOT, STOP, STATUS or DELETE");
    return;
  }
  char status[256];
  Z2S_diagStatus(status, sizeof(status), false);
  TOUT("\n\r%s", error ? error : status);
}

void cmdReport(const Args &) {
  if (Z2S_diagTelnetReport())
    TOUT("\n\r");
  else
    TOUT("\n\r%s", Z2S_diagHasReport() ? "Not enough memory"
         : "No finished report - see DIAG STATUS");
}
#endif

void cmdOpenNetwork(const Args &a) {
  uint8_t time_s = 180;
  if (a.has(0) && !a.u8(0, time_s, 0, 254, "permit-join time (s)")) return;
  Zigbee.openNetwork(time_s);
  TOUT("\n\rNetwork %s", time_s ? "opened" : "closed");
  if (time_s) TOUT(" for %u s", time_s);
}

void cmdCloseNetwork(const Args &) {
  Zigbee.openNetwork(0);
  TOUT("\n\rNetwork closed");
}

void cmdGetPrimaryChannel(const Args &) {
  esp_zb_lock_acquire(portMAX_DELAY);
  uint32_t mask = esp_zb_get_primary_network_channel_set();
  esp_zb_lock_release();
  TOUT("\n\rZigbee primary channel(s):");
  for (uint8_t i = 11; i <= 26; i++)
    if (mask & (1UL << i)) TOUT(" %u", i);

  if (!Zigbee.started()) return;

  uint8_t current = 0, target = 0;
  zigbee_channel_change_state_t state =
    Zigbee.getChannelChangeState(&current, &target);
  TOUT("\n\rCurrent network channel: %u", current);
  switch (state) {
    case ZB_CH_CHANGE_PENDING:
    case ZB_CH_CHANGE_RETRY:
      TOUT("\n\rChange to channel %u in progress", target); break;
    case ZB_CH_CHANGE_DONE:
      TOUT("\n\rLast change to channel %u: done", target); break;
    case ZB_CH_CHANGE_FAILED:
      TOUT("\n\rLast change to channel %u: FAILED", target); break;
    case ZB_CH_CHANGE_UNSUPPORTED:
      TOUT("\n\rC6 NCP firmware too old for channel change"); break;
    default: break;
  }
}

void cmdChangeChannel(const Args &a) {
  uint8_t ch;
  if (!a.u8(0, ch, 11, 26, "Zigbee channel")) return;
  if (!Zigbee.started()) {
    TOUT("\n\rZigbee not running - use SET-ZIGBEE-PRIMARY-CHANNEL");
    return;
  }
  if (Supla::Storage::ConfigInstance()->setUInt32(Z2S_ZIGBEE_PRIMARY_CHANNEL,
                                                  1UL << ch))
    Supla::Storage::ConfigInstance()->commit();

  if (Zigbee.changeChannel(ch))
    TOUT("\n\rChannel change to %u started - check with "
         "GET-ZIGBEE-PRIMARY-CHANNEL in about 25 s", ch);
  else
    TOUT("\n\rChannel change to %u refused (in progress, or NCP too old)", ch);
}

void cmdSetPrimaryChannel(const Args &a) {
  uint8_t ch;
  if (!a.u8(0, ch, 11, 26, "Zigbee channel")) return;

  uint32_t mask = 1UL << ch;
  if (!Supla::Storage::ConfigInstance()->setUInt32(Z2S_ZIGBEE_PRIMARY_CHANNEL,
                                                   mask)) {
    TOUT("\n\rSaving primary channel %u failed!", ch);
    return;
  }
  Supla::Storage::ConfigInstance()->commit();
  TOUT("\n\rZigbee primary channel %u (mask 0x%08lX) saved. Restarting...",
       ch, (unsigned long)mask);
  SuplaDevice.scheduleSoftRestart(1000);
}

void cmdGetTxPower(const Args &) {
  int8_t power = 0;
  esp_zb_lock_acquire(portMAX_DELAY);
  esp_zb_get_tx_power(&power);
  esp_zb_lock_release();
  TOUT("\n\rZigbee TX power: %d dBm", power);
}

void cmdSetTxPower(const Args &a) {
  int32_t power = 20;
  if (a.has(0) && !a.i32(0, power, -24, 20, "TX power (dBm)")) return;
  esp_zb_lock_acquire(portMAX_DELAY);
  esp_zb_set_tx_power((int8_t)power);
  esp_zb_lock_release();
  TOUT("\n\rZigbee TX power set to %ld dBm", (long)power);
}

void cmdStartGui(const Args &a) {
  if (Z2S_isGUIStarted()) {
    TOUT("\n\rGUI already started!");
    return;
  }
  uint32_t mode = minimal_gui_mode;
  uint32_t flags = 0;
  // old parser ignored the mode when flags were given as well
  if (a.has(0) && !a.u32(0, mode, 0, gui_modes_number - 1, "GUI mode")) return;
  if (a.has(1) && !a.u32(1, flags, 0, 0xFFFFFFFF, "GUI flags")) return;

  TOUT("\n\rStarting GUI! Mode %lu, flags 0x%04lX", (unsigned long)mode,
       (unsigned long)flags);
  if (!Z2S_isGUIBuilt()) Z2S_buildWebGUI((gui_modes_t)mode, flags);
  Z2S_startWebGUI();
  Z2S_startUpdateServer();
  onTuyaCustomClusterReceive(GUI_onTuyaCustomClusterReceive);
}

void cmdStopGui(const Args &) {
  if (!Z2S_isGUIStarted()) {
    TOUT("\n\rGUI not started!");
    return;
  }
  TOUT("\n\rStopping GUI!");
  Z2S_stopWebGUI();
}

void cmdListChannels(const Args &) { Z2S_printChannelsTableSlots(true); }
void cmdListZbDevices(const Args &) { Z2S_printZbDevicesTableSlots(true); }

void cmdRemoveChannel(const Args &a) {
  uint8_t ch;
  if (!a.channel(0, ch)) return;

  int16_t slot = Z2S_Core::getZ2SChannelIndexByChannelNumber(ch);
  if (slot < 0) {
    TOUT("\n\rNo channel #%u", ch);
    return;
  }
  if (Z2S_removeChannel(slot)) {
    TOUT("\n\rChannel #%u removed. Restarting...", ch);
    SuplaDevice.scheduleSoftRestart(1000);
  } else {
    TOUT("\n\rRemoving channel #%u failed", ch);
  }
}

void cmdDeprecated(const Args &) {
  TOUT("\n\rThis command is deprecated - use UPDATE-DEVICE-TIMINGS");
}

void cmdUpdateTimings(const Args &a) {
  uint8_t ch;
  uint32_t selector, secs;
  if (!a.channel(0, ch) ||
      !lookupNamed(a, 1, TIMING_TYPES, selector, "timing type") ||
      !a.u32(2, secs, 0, 0xFFFFFFFF / 1000, "time (s)"))
    return;

  Z2S_Core *core = coreForChannel(ch);
  if (!core) return;

  switch (selector) {
    case 0x01: core->setKeepAliveValue(secs); break;
    case 0x02: core->setTimeoutValue(secs);   break;
    case 0x04: core->setRefreshValue(secs);   break;
  }
  TOUT("\n\rChannel #%u %s set to %lu", ch, a.str(1), (unsigned long)secs);
}

void cmdUpdateRgbMode(const Args &a) {
  uint8_t ch;
  uint32_t mode;
  if (!a.channel(0, ch) || !lookupNamed(a, 1, RGB_MODES, mode, "RGB mode"))
    return;
  Z2S_Core *core = coreForChannel(ch);
  if (!core) return;
  core->setRGBColorMode(mode);
  TOUT("\n\rChannel #%u RGB mode set to %s", ch, a.str(1));
}

void cmdSetTemp(const Args &a) {
  uint8_t ch;
  int32_t temp;
  if (!a.channel(0, ch) ||
      !a.i32(1, temp, -27300, 100000, "temperature (x100)"))
    return;

  // updateDeviceTemperature() expects the channel INDEX, the old parser
  // passed the channel number
  int16_t slot = Z2S_Core::getZ2SChannelIndexByChannelNumber(ch);
  if (slot < 0) {
    TOUT("\n\rNo channel #%u", ch);
    return;
  }
  updateDeviceTemperature((uint8_t)slot, temp);
}

void cmdAddAction(const Args &a) {
  // name src action dst event
  // name src action dst condition threshold1 threshold2
  if ((a.n != 5) && (a.n != 7)) {
    TOUT("\n\rExpected 5 or 7 arguments");
    return;
  }
  uint8_t src, dst;
  uint32_t action;
  if (!a.channel(1, src) || !a.channel(3, dst) ||
      !lookupNamed(a, 2, SUPLA_ACTIONS, action, "Supla action"))
    return;

  bool ok = false;
  if (a.n == 5) {
    uint32_t event;
    if (!lookupNamed(a, 4, SUPLA_EVENTS, event, "Supla event")) return;
    ok = Z2S_add_action(a.str(0), src, action, dst, event, false);
  } else {
    uint32_t condition;
    if (!lookupNamed(a, 4, SUPLA_CONDITIONS, condition, "Supla condition"))
      return;
    char *end1 = nullptr, *end2 = nullptr;
    double t1 = strtod(a.str(5), &end1);
    double t2 = strtod(a.str(6), &end2);
    if ((end1 == a.str(5)) || *end1 || (end2 == a.str(6)) || *end2) {
      TOUT("\n\rInvalid threshold value");
      return;
    }
    ok = Z2S_add_action(a.str(0), src, action, dst, condition, true, t1, t2);
  }
  TOUT("\n\rAction '%s' %s", a.str(0), ok ? "added" : "NOT added");
}

void cmdUpdateChannelFlags(const Args &a) {
  uint8_t ch;
  bool set;
  uint32_t mask;
  if (!a.channel(0, ch) || !parseSetClear(a, 1, set) ||
      !parseFlagMask(a, 2, CHANNEL_FLAGS,
                     sizeof(CHANNEL_FLAGS) / sizeof(CHANNEL_FLAGS[0]), mask))
    return;

  Z2S_Core *core = coreForChannel(ch);
  if (!core) return;

  bool ok = set ? core->setChannelUserDataFlags(mask)
                : core->clearChannelUserDataFlags(mask);
  TOUT("\n\rChannel #%u flags 0x%08lX %s %s", ch, (unsigned long)mask,
       set ? "set" : "cleared", ok ? "OK" : "FAILED");
}

void cmdUpdateZbDeviceFlags(const Args &a) {
  uint8_t ch;
  bool set;
  uint32_t mask;
  if (!a.channel(0, ch) || !parseSetClear(a, 1, set) ||
      !parseFlagMask(a, 2, ZB_DEVICE_FLAGS,
                     sizeof(ZB_DEVICE_FLAGS) / sizeof(ZB_DEVICE_FLAGS[0]),
                     mask))
    return;

  Z2S_Core *core = coreForChannel(ch);
  if (!core) return;

  uint8_t slot = core->getZbDeviceId();
  Z2S_Device *device =
    (slot < 0xFF) ? Z2S_Device::getZ2SDeviceByDeviceIndex(slot) : nullptr;
  if (!device) {
    TOUT("\n\rNo Zigbee device for channel #%u", ch);
    return;
  }
  if (set) device->setDeviceUserDataFlags(mask, false);
  else     device->clearDeviceUserDataFlags(mask, false);

  TOUT("\n\rZigbee device (channel #%u) flags 0x%08lX %s %s", ch,
       (unsigned long)mask, set ? "set" : "cleared",
       device->saveDeviceData() ? "OK" : "- SAVE FAILED");
}

void cmdUpdateDeviceParams(const Args &a) {
  uint8_t ch, id;
  int32_t value;
  if (!a.channel(0, ch) || !a.u8(1, id, 1, 4, "param id") ||
      !a.i32(2, value, INT32_MIN, INT32_MAX, "param value"))
    return;
  Z2S_Core *core = coreForChannel(ch);
  if (!core) return;

  switch (id) {
    case 1: core->setChannelUserData1(value); break;
    case 2: core->setChannelUserData2(value); break;
    case 3: core->setChannelUserData3(value); break;
    case 4: core->setChannelUserData4(value); break;
  }
  TOUT("\n\rChannel #%u user data %u = %ld", ch, id, (long)value);
}

void cmdBindZbDevices(const Args &a) {
  uint8_t src_slot, dst_slot, src_ep, dst_ep;
  uint16_t cluster;
  uint32_t cluster32;
  if (!a.u8(0, src_slot, 0, Z2S_DEVICES_MAX_NUMBER - 1, "source slot") ||
      !a.u8(1, dst_slot, 0, Z2S_DEVICES_MAX_NUMBER - 1, "destination slot") ||
      !a.u8(2, src_ep, 1, 240, "source endpoint") ||
      !a.u8(3, dst_ep, 1, 240, "destination endpoint") ||
      !lookupNamed(a, 4, CLUSTER_IDS, cluster32, "cluster", true))
    return;
  cluster = (uint16_t)cluster32;

  bool unbind = a.has(5) && (a.is(5, "1") || a.is(5, "UNBIND"));

  Z2S_Device *src = Z2S_Device::getZ2SDeviceByDeviceIndex(src_slot);
  Z2S_Device *dst = Z2S_Device::getZ2SDeviceByDeviceIndex(dst_slot);
  if (!src || !dst) {
    TOUT("\n\rInvalid device slot (source or destination)");
    return;
  }
  zbGateway.bindDevices(src->getDeviceIeeeAddress(),
                        dst->getDeviceIeeeAddress(),
                        src->getDeviceShortAddress(), src_ep, dst_ep, cluster,
                        unbind);
  TOUT("\n\r%s request sent", unbind ? "Unbind" : "Bind");
}

void cmdResetZigbeeStack(const Args &) {
  TOUT("\n\rFactory resetting Zigbee stack...");
  Zigbee.factoryReset();
}

void cmdNwkScan(const Args &a) {
  if (!a.has(0)) {
    localNeighbourScan();
    return;
  }
#if defined(USE_GEMINI_PROTOCOL_HOST)
  TOUT("\n\rRemote NWK-SCAN is not available on S3+C6 builds");
  return;
#endif
  uint16_t addr;
  if (!a.u16(0, addr, 0, 0xFFF7, "short address")) return;
  s_lqi_req.start_index = 0;
  s_lqi_req.dst_addr    = addr;
  esp_zb_lock_acquire(portMAX_DELAY);
  esp_zb_zdo_mgmt_lqi_req(&s_lqi_req, remoteNeighbourTableCb, &s_lqi_req);
  esp_zb_lock_release();
  TOUT("\n\rMgmt_Lqi_req sent to 0x%04X - results follow asynchronously",
       addr);
}

void printReadResult() {
  const esp_zb_zcl_attribute_t *res = zbGateway.getReadAttrLastResult();
  const uint8_t *bytes = (const uint8_t *)res->data.value;
  const uint16_t size  = bytes ? res->data.size : 0;

  TOUT("\n\rRead OK - type 0x%02X, size %u", res->data.type, size);
  if ((res->data.type != ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING) && (size >= 1) &&
      (size <= 4)) {
    uint32_t v = 0;
    for (uint16_t i = 0; i < size; i++) v |= ((uint32_t)bytes[i]) << (8 * i);
    TOUT(", value 0x%lX (%lu)", (unsigned long)v, (unsigned long)v);
    return;
  }
  TOUT(", bytes:");
  for (uint16_t i = 0; i < size; i++) TOUT(" %02X", bytes[i]);
  if ((res->data.type == ESP_ZB_ZCL_ATTR_TYPE_CHAR_STRING) && (size > 1)) {
    TOUT("\n\rString: \"");   // ZCL string: first byte is the length
    for (uint16_t i = 1; (i < size) && (i <= bytes[0]); i++)
      TOUT("%c", isprint(bytes[i]) ? bytes[i] : '.');
    TOUT("\"");
  }
}

void cmdReadAttribute(const Args &a) {
  // ch cluster attr [SYNC|ASYNC] [direction] [ddr] [manuf_specific] [manuf_code]
  uint8_t ch;
  uint32_t cluster;
  uint16_t attr, manuf_code = 0;
  uint8_t direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_SRV, ddr = 1, ms = 0;
  if (!a.channel(0, ch) ||
      !lookupNamed(a, 1, CLUSTER_IDS, cluster, "cluster", true) ||
      !a.u16(2, attr, 0, 0xFFFF, "attribute id"))
    return;
  bool sync = parseSync(a, 3, true);
  if ((a.has(4) && !a.u8(4, direction, 0, 1, "direction")) ||
      (a.has(5) && !a.u8(5, ddr, 0, 1, "disable default response")) ||
      (a.has(6) && !a.u8(6, ms, 0, 1, "manufacturer specific")) ||
      (a.has(7) && !a.u16(7, manuf_code, 0, 0xFFFF, "manufacturer code")))
    return;

  zbg_device_params_t device;
  if (!deviceForChannel(ch, device)) return;

  TOUT("\n\rread-attribute ch %u (0x%04X) cluster 0x%04lX attr 0x%04X", ch,
       device.short_addr, (unsigned long)cluster, attr);

  if (!sync) {
    zbGateway.sendAttributeRead(&device, cluster, attr, false, direction, ddr,
                                ms, manuf_code);
    TOUT("\n\rAsync request sent");
    return;
  }
  if (zbGateway.sendAttributeRead(&device, cluster, attr, true, direction, ddr,
                                  ms, manuf_code))
    printReadResult();
  else
    TOUT("\n\rReading attribute failed (timeout or error)");
}

void cmdConfigureReporting(const Args &a) {
  // ch cluster attr type min max delta [SYNC|ASYNC]
  uint8_t ch;
  uint32_t cluster, type;
  uint16_t attr, min_i, max_i, delta;
  if (!a.channel(0, ch) ||
      !lookupNamed(a, 1, CLUSTER_IDS, cluster, "cluster", true) ||
      !a.u16(2, attr, 0, 0xFFFF, "attribute id") ||
      !lookupNamed(a, 3, ATTRIBUTE_TYPES, type, "attribute type", true, 0xFF) ||
      !a.u16(4, min_i, 0, 0xFFFF, "min interval") ||
      !a.u16(5, max_i, 0, 0xFFFF, "max interval") ||
      !a.u16(6, delta, 0, 0xFFFF, "delta"))
    return;
  bool sync = parseSync(a, 7, true);

  zbg_device_params_t device;
  if (!deviceForChannel(ch, device)) return;

  bool ok = zbGateway.setClusterReporting(&device, cluster, attr, type, min_i,
                                          max_i, delta, sync);
  if (sync)
    TOUT("\n\rConfigure reporting %s", ok ? "OK" : "FAILED");
  else
    TOUT("\n\rConfigure reporting async request sent");
}

void cmdDeviceDiscovery(const Args &a) {
  uint8_t ch;
  if (!a.channel(0, ch)) return;
  zbg_device_params_t device;
  if (!deviceForChannel(ch, device)) return;
  TOUT("\n\rdevice-discovery ch %u short 0x%04X", ch, device.short_addr);
  zbGateway.zbPrintDeviceDiscovery(&device);
}

void cmdQueryDeviceInfo(const Args &a) {
  uint8_t ch;
  uint32_t attr;
  if (!a.channel(0, ch) ||
      !lookupNamed(a, 1, BASIC_ATTRIBUTES, attr, "basic attribute"))
    return;
  zbg_device_params_t device;
  if (!deviceForChannel(ch, device)) return;

  if (!zbGateway.zbQueryDeviceBasicCluster(&device, true, attr)) {
    TOUT("\n\rQuery failed");
    return;
  }
  auto *data = zbGateway.getQueryBasicClusterData();
  switch (attr) {
    case ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID:
      TOUT("\n\r0x%04X manufacturer: %s", device.short_addr,
           data->zcl_manufacturer_name);
      break;
    case ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID:
      TOUT("\n\r0x%04X model: %s", device.short_addr, data->zcl_model_name);
      break;
    case ESP_ZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID:
      TOUT("\n\r0x%04X power source: 0x%02X", device.short_addr,
           data->zcl_power_source_id);
      break;
    case ESP_ZB_ZCL_ATTR_BASIC_SW_BUILD_ID:
      TOUT("\n\r0x%04X firmware build: %s", device.short_addr,
           data->software_build_ID);
      break;
  }
}

void cmdWriteAttribute(const Args &a) {
  // ch cluster attr type size value [manuf_specific manuf_code]
  uint8_t ch, ms = 0;
  uint32_t cluster, type;
  uint16_t attr, size, manuf_code = 0;
  static uint8_t payload[64];

  if (!a.channel(0, ch) ||
      !lookupNamed(a, 1, CLUSTER_IDS, cluster, "cluster", true) ||
      !a.u16(2, attr, 0, 0xFFFF, "attribute id") ||
      !lookupNamed(a, 3, ATTRIBUTE_TYPES, type, "attribute type", true, 0xFF) ||
      !a.u16(4, size, 1, sizeof(payload), "attribute size"))
    return;
  if ((a.has(6) && !a.u8(6, ms, 0, 1, "manufacturer specific")) ||
      (a.has(7) && !a.u16(7, manuf_code, 0, 0xFFFF, "manufacturer code")))
    return;

  memset(payload, 0, sizeof(payload));
  bool is_raw = (type >= ESP_ZB_ZCL_ATTR_TYPE_OCTET_STRING) &&
                (type <= ESP_ZB_ZCL_ATTR_TYPE_BAG);

  if (is_raw) {
    if (!parseHexBytes(a.str(5), payload, sizeof(payload), size)) {
      TOUT("\n\rValue must be %u hex bytes (e.g. 0A1B...)", size);
      return;
    }
  } else {
    if ((size != 1) && (size != 2) && (size != 4)) {
      TOUT("\n\rNumeric attribute size must be 1, 2 or 4 (use a hex type "
           "for other sizes)");
      return;
    }
    char *end = nullptr;
    const char *s = a.str(5);
    uint32_t v = (*s == '-') ? (uint32_t)strtol(s, &end, 0)
                             : (uint32_t)strtoul(s, &end, 0);
    if ((end == s) || *end) {
      TOUT("\n\rInvalid numeric value '%s'", s);
      return;
    }
    memcpy(payload, &v, size);   // little-endian, as ZCL expects
  }

  zbg_device_params_t device;
  if (!deviceForChannel(ch, device)) return;

  TOUT("\n\rwrite-attribute ch %u cluster 0x%04lX attr 0x%04X type 0x%02lX "
       "size %u:", ch, (unsigned long)cluster, attr, (unsigned long)type, size);
  for (uint16_t i = 0; i < size; i++) TOUT(" %02X", payload[i]);

  zbGateway.sendAttributeWrite(&device, cluster, attr,
                               (esp_zb_zcl_attr_type_t)type, size, payload,
                               false, ms, manuf_code);
  TOUT("\n\rWrite attribute async request sent");
}

void cmdCustomCmd(const Args &a) {
  // ch cluster cmd type size hex [SYNC|ASYNC] [dir] [ddr] [manuf_spec] [manuf_code]
  uint8_t ch, direction = 0, ddr = 0, ms = 0;
  uint32_t cluster, type;
  uint16_t cmd_id, size, manuf_code = 0;
  static uint8_t payload[64];

  if (!a.channel(0, ch) ||
      !lookupNamed(a, 1, CLUSTER_IDS, cluster, "cluster", true) ||
      !a.u16(2, cmd_id, 0, 0xFF, "command id") ||
      !lookupNamed(a, 3, ATTRIBUTE_TYPES, type, "data type", true, 0xFF) ||
      !a.u16(4, size, 0, sizeof(payload), "data size"))
    return;
  bool sync = parseSync(a, 6, false);
  if ((a.has(7) && !a.u8(7, direction, 0, 1, "direction")) ||
      (a.has(8) && !a.u8(8, ddr, 0, 1, "disable default response")) ||
      (a.has(9) && !a.u8(9, ms, 0, 1, "manufacturer specific")) ||
      (a.has(10) && !a.u16(10, manuf_code, 0, 0xFFFF, "manufacturer code")))
    return;

  memset(payload, 0, sizeof(payload));
  if ((size > 0) && !parseHexBytes(a.str(5), payload, sizeof(payload), size)) {
    TOUT("\n\rPayload must be %u hex bytes", size);
    return;
  }

  zbg_device_params_t device;
  if (!deviceForChannel(ch, device)) return;

  TOUT("\n\rcustom-cmd ch %u cluster 0x%04lX cmd 0x%02X size %u:", ch,
       (unsigned long)cluster, cmd_id, size);
  for (uint16_t i = 0; i < size; i++) TOUT(" %02X", payload[i]);

  bool ok = zbGateway.sendCustomClusterCmd(
    &device, (int16_t)cluster, cmd_id, (esp_zb_zcl_attr_type_t)type, size,
    payload, sync, direction, ddr, ms, manuf_code);

  if (sync) TOUT("\n\rCustom command %s", ok ? "acknowledged" : "FAILED");
  else      TOUT("\n\rCustom command async request sent");
}

// With a gateway password the console has none of its own
bool gatewayPasswordInUse() {
  if (!Z2S_authHasPassword()) return false;
  TOUT("\n\rTelnet uses the gateway password. Change or remove it in the web "
       "GUI:\n\rGateway tab, Security");
  return true;
}

void cmdSetTelnetPassword(const Args &a) {
  if (gatewayPasswordInUse()) return;
  size_t len = strlen(a.str(0));
  if ((len < Z2S_TELNET_PASSWORD_MIN_LEN) ||
      (len > Z2S_TELNET_PASSWORD_MAX_LEN)) {
    TOUT("\n\rPassword must be %u..%u characters (use \"quotes\" for spaces)",
         (unsigned)Z2S_TELNET_PASSWORD_MIN_LEN,
         (unsigned)Z2S_TELNET_PASSWORD_MAX_LEN);
    return;
  }
  TOUT(Z2S_telnetSetPassword(a.str(0))
         ? "\n\rTelnet password set - required from the next login"
         : "\n\rSaving telnet password FAILED");
}

void cmdClearTelnetPassword(const Args &) {
  if (gatewayPasswordInUse()) return;
  Z2S_telnetSetPassword(nullptr);
  TOUT("\n\rTelnet password removed - console is open to your network");
}

/*****************************************************************************/
// Command table

enum : uint8_t {
  CMD_FLAG_CONFIRM = 0x01,   // last argument must be CONFIRM
  CMD_FLAG_SECRET  = 0x02,   // never log arguments
};

struct TelnetCommand {
  const char   *name;
  const char   *alias;
  uint8_t       min_args;
  uint8_t       max_args;
  uint8_t       flags;
  void        (*handler)(const Args &);
  const char   *usage;
  const char   *help;
};

const TelnetCommand TELNET_COMMANDS[] = {
  // --- general
  {"HELP", "?", 0, 1, 0, cmdHelp, "[command]", "List commands or show details"},
  {"VERSION", nullptr, 0, 0, 0, cmdVersion, "", "Gateway firmware version"},
  {"TIME", nullptr, 0, 0, 0, cmdTime, "", "Gateway local time"},
  {"MEMORY", nullptr, 0, 0, 0, cmdMemory, "", "Heap / flash statistics"},
  {"TASKS", nullptr, 0, 1, 0, cmdTasks, "", "FreeRTOS task CPU usage"},
  {"DIR", nullptr, 0, 0, 0, cmdDir, "", "List LittleFS files"},
  {"STATE-STORAGE", nullptr, 0, 0, 0, cmdStateStorage, "",
   "Were saved channel states restored at boot?"},
  {"RESET-STATE-STORAGE", nullptr, 0, 0, CMD_FLAG_CONFIRM,
   cmdResetStateStorage, "CONFIRM",
   "Clear saved channel states at next boot and restart"},
  {"TRV-RESTORE", nullptr, 0, 1, 0, cmdTrvRestore, "[ON|OFF]",
   "Keep Zigbee thermostats' heating state over a planned restart"},
#if Z2S_ENABLE_SUPLAN
  {"SUPLAN", nullptr, 0, 1, 0, cmdSuplan, "[ON|OFF]",
   "Direct links to other Supla devices (experimental): status, switch"},
#endif
  {"CONFIG-INFO", nullptr, 0, 0, 0, cmdConfigInfo, "",
   "Supla config size and gateway identity state"},
  {"CONFIG-RESTORE-IDENTITY", nullptr, 2, 2,
   CMD_FLAG_CONFIRM | CMD_FLAG_SECRET, cmdConfigRestoreIdentity,
   "guid authkey CONFIRM",
   "Write GUID/AuthKey (32 hex digits each) and restart"},
  {"CONFIG-NEW-IDENTITY", nullptr, 0, 0, CMD_FLAG_CONFIRM,
   cmdConfigNewIdentity, "CONFIRM",
   "Locked identity only: generate a new one (new device in Cloud)"},
  {"CONFIG-PRUNE", nullptr, 0, 1, 0, cmdConfigPrune, "[CONFIRM]",
   "Config keys/files of removed channels: list, CONFIRM removes"},
#if Z2S_DIAG_ENABLED
  {"DIAG", nullptr, 0, 2, 0, cmdDiag, "[START|BOOT|STOP|STATUS|DELETE] [hours]",
   "Diagnostic mode: record the log to flash (BOOT = with a restart)"},
  {"REPORT", nullptr, 0, 0, 0, cmdReport, "",
   "Print the report of the last recording"},
#endif
  {"RESTART-INFO", nullptr, 0, 1, 0, cmdRestartInfo, "[CLEAR]",
   "Why the gateway restarted, brownout and crash counters"},
  {"RESTART", nullptr, 0, 1, 0, cmdRestart, "[delay_ms]", "Restart gateway"},
  {"START-GUI", nullptr, 0, 2, 0, cmdStartGui, "[mode] [flags]",
   "Start web GUI"},
  {"STOP-GUI", nullptr, 0, 0, 0, cmdStopGui, "", "Stop web GUI"},
  {"SET-TELNET-PASSWORD", nullptr, 1, 1, CMD_FLAG_SECRET,
   cmdSetTelnetPassword, "\"password\"",
   "Set/replace the console password (no gateway password set)"},
  {"CLEAR-TELNET-PASSWORD", nullptr, 0, 0, CMD_FLAG_CONFIRM,
   cmdClearTelnetPassword, "CONFIRM", "Remove the console password"},

  // --- Zigbee network
  {"OPEN-NETWORK", nullptr, 0, 1, 0, cmdOpenNetwork, "[seconds 0..254]",
   "Permit joining (default 180 s, 0 closes)"},
  {"CLOSE-NETWORK", nullptr, 0, 0, 0, cmdCloseNetwork, "", "Stop permit join"},
  {"GET-ZIGBEE-PRIMARY-CHANNEL", nullptr, 0, 0, 0, cmdGetPrimaryChannel, "",
   "Show Zigbee channel"},
  {"SET-ZIGBEE-PRIMARY-CHANNEL", nullptr, 1, 1, CMD_FLAG_CONFIRM,
   cmdSetPrimaryChannel, "channel(11..26) CONFIRM",
   "Save channel for a new network (factory reset) and restart"},
  {"CHANGE-ZIGBEE-CHANNEL", nullptr, 1, 1, CMD_FLAG_CONFIRM,
   cmdChangeChannel, "channel(11..26) CONFIRM",
   "Move the running network to a channel (no re-pairing)"},
  {"GET-ZIGBEE-TX-POWER", nullptr, 0, 0, 0, cmdGetTxPower, "",
   "Show TX power"},
  {"SET-ZIGBEE-TX-POWER", nullptr, 0, 1, 0, cmdSetTxPower,
   "[dBm -24..20]", "Set TX power (default 20)"},
  {"NWK-SCAN", nullptr, 0, 1, 0, cmdNwkScan, "[short_address]",
   "Neighbour table: local or of a router"},
  {"RESET-ZIGBEE-STACK", nullptr, 0, 0, CMD_FLAG_CONFIRM, cmdResetZigbeeStack,
   "CONFIRM", "Factory reset Zigbee stack (all devices must re-pair)"},

  // --- channels & devices
  {"LIST-CHANNELS", "LIST-DEVICES", 0, 0, 0, cmdListChannels, "",
   "List Supla channels"},
  {"LIST-ZB-DEVICES", nullptr, 0, 0, 0, cmdListZbDevices, "",
   "List Zigbee devices"},
  {"REMOVE-CHANNEL", nullptr, 1, 1, CMD_FLAG_CONFIRM, cmdRemoveChannel,
   "channel CONFIRM", "Remove channel and restart"},
  {"UPDATE-DEVICE-TIMINGS", nullptr, 3, 3, 0, cmdUpdateTimings,
   "channel KEEPALIVE|TIMEOUT|REFRESH seconds", "Set channel timings"},
  {"UPDATE-SED-TIMEOUT", nullptr, 0, 12, 0, cmdDeprecated, "",
   "Deprecated"},
  {"UPDATE-DEVICE-RGB-MODE", nullptr, 2, 2, 0, cmdUpdateRgbMode,
   "channel HS|XY|TUYA-HS|TUYA-XY", "Set RGB color mode"},
#if defined(USE_GEMINI_PROTOCOL_HOST)
  {"BOTR9V-BOOT-TIMER", nullptr, 0, 1, 0, cmdBotr9vBootTimer, "[ON|OFF]",
   "BOTR9V: allow commands 60 s after a restart of the S3 alone"},
#endif
  {"SET-TEMP", nullptr, 2, 2, 0, cmdSetTemp, "channel temperature_x100",
   "Set virtual thermometer value"},
  {"ADD-ACTION", nullptr, 5, 7, 0, cmdAddAction,
   "name src action dst event | name src action dst condition t1 t2",
   "Add local action"},
  {"UPDATE-CHANNEL-FLAGS", "UPDATE-DEVICE-FLAGS", 3, 3, 0,
   cmdUpdateChannelFlags, "channel SET|CLEAR bit|FLAG_NAME",
   "Set/clear channel flag"},
  {"UPDATE-ZB-DEVICE-FLAGS", nullptr, 3, 3, 0, cmdUpdateZbDeviceFlags,
   "channel SET|CLEAR bit|ZBD_FLAG_NAME", "Set/clear Zigbee device flag"},
  {"UPDATE-DEVICE-PARAMS", nullptr, 3, 3, 0, cmdUpdateDeviceParams,
   "channel param_id(1..4) value", "Set channel user data"},
  {"BIND-ZB-DEVICES", nullptr, 5, 6, 0, cmdBindZbDevices,
   "src_slot dst_slot src_ep dst_ep cluster [UNBIND]",
   "Bind two Zigbee devices"},

  // --- ZCL tools
  {"READ-ATTRIBUTE", nullptr, 3, 8, 0, cmdReadAttribute,
   "channel cluster attr [SYNC|ASYNC] [dir] [ddr] [manuf_spec] [manuf_code]",
   "Read ZCL attribute"},
  {"WRITE-ATTRIBUTE", nullptr, 6, 8, 0, cmdWriteAttribute,
   "channel cluster attr type size value [manuf_spec manuf_code]",
   "Write ZCL attribute (hex value for string types)"},
  {"CONFIGURE-REPORTING", nullptr, 7, 8, 0, cmdConfigureReporting,
   "channel cluster attr type min max delta [SYNC|ASYNC]",
   "Configure attribute reporting"},
  {"CUSTOM-CMD", nullptr, 6, 11, 0, cmdCustomCmd,
   "channel cluster cmd type size hex [SYNC|ASYNC] [dir] [ddr] "
   "[manuf_spec] [manuf_code]", "Send cluster command"},
  {"DEVICE-DISCOVERY", nullptr, 1, 1, 0, cmdDeviceDiscovery, "channel",
   "Print endpoints/clusters"},
  {"QUERY-DEVICE-INFO", nullptr, 2, 2, 0, cmdQueryDeviceInfo,
   "channel MANUFACTURER_NAME|MODEL_ID|POWER_SOURCE|SW_BUILD_ID",
   "Read Basic cluster info"},
};

const size_t TELNET_COMMANDS_COUNT =
  sizeof(TELNET_COMMANDS) / sizeof(TELNET_COMMANDS[0]);

const TelnetCommand *findCommand(const char *name) {
  for (size_t i = 0; i < TELNET_COMMANDS_COUNT; i++) {
    const TelnetCommand &c = TELNET_COMMANDS[i];
    if ((strcasecmp(name, c.name) == 0) ||
        (c.alias && (strcasecmp(name, c.alias) == 0)))
      return &c;
  }
  return nullptr;
}

void printUsage(const TelnetCommand &c) {
  TOUT("\n\rUsage: %s %s", c.name, c.usage);
}

void cmdHelp(const Args &a) {
  if (a.has(0)) {
    const TelnetCommand *c = findCommand(a.str(0));
    if (!c) {
      TOUT("\n\rUnknown command '%s'", a.str(0));
      return;
    }
    TOUT("\n\r%s - %s", c->name, c->help);
    printUsage(*c);
    if (c->alias) TOUT("\n\rAlias: %s", c->alias);
    return;
  }
  TOUT("\n\rCommands (case-insensitive, HELP <command> for details):");
  for (size_t i = 0; i < TELNET_COMMANDS_COUNT; i++) {
    const TelnetCommand &c = TELNET_COMMANDS[i];
    TOUT("\n\r  %-27s %s", c.name, c.help);
  }
  TOUT("\n\r  %-27s %s", "QUIT", "Disconnect");
}

}  // namespace

/*****************************************************************************/
// Entry point called by the telnet server for every authenticated line

void Z2S_onTelnetCmd(char *cmd, uint8_t params_number, char **param) {

  const TelnetCommand *c = findCommand(cmd);
  if (!c) {
    TOUT("\n\rUnknown command '%s' - type HELP\n\r>", cmd);
    return;
  }

  // never log arguments of secret commands (passwords)
  if (c->flags & CMD_FLAG_SECRET)
    log_i("telnet cmd: %s <hidden>", c->name);
  else
    log_i("telnet cmd: %s (%u params)", c->name, params_number);

  Args args{params_number, param};

  if (c->flags & CMD_FLAG_CONFIRM) {
    if ((args.n == 0) || !args.is(args.n - 1, "CONFIRM")) {
      TOUT("\n\r%s is destructive - add CONFIRM as the last argument",
           c->name);
      printUsage(*c);
      TOUT("\n\r>");
      return;
    }
    args.n--;   // strip CONFIRM
  }

  if ((args.n < c->min_args) || (args.n > c->max_args)) {
    TOUT("\n\rWrong number of arguments");
    printUsage(*c);
    TOUT("\n\r>");
    return;
  }

  c->handler(args);
  TOUT("\n\r>");
}
