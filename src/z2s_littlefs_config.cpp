#include "z2s_littlefs_config.h"

#include <LittleFS.h>
#include <Preferences.h>
#include <SuplaDevice.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <supla/element.h>
#include <supla/log_wrapper.h>

#include <new>

/*****************************************************************************/

extern SemaphoreHandle_t saveMutex;

static constexpr uint32_t Z2S_SUPLA_FS_LOCK_TIMEOUT_MS   = 2000;
static constexpr size_t   Z2S_SUPLA_COMMIT_HEAP_MARGIN   = 1024;
static constexpr uint16_t Z2S_SUPLA_COMMIT_RETRY_MS      = 5000;

// SuplaDevice file names (internal linkage in littlefs_config.cpp)
static const char Z2S_CFG_FILE[]        = "/supla-dev.cfg";
static const char Z2S_CFG_BAK_FILE[]    = "/supla-dev.cfg.bak";
static const char Z2S_CFG_BROKEN_FILE[] = "/supla-dev.cfg.broken";
static const char Z2S_CFG_BAK_BROKEN[]  = "/supla-dev.cfg.bak.broken";

// serialized first - see z2s_littlefs_config.h, point 3; written last to
// first, the list ends up in this order
static const char *const Z2S_IDENTITY_KEYS[] = {
  "guid", "authkey", "email", "suplaserver", "wifissid", "wifipasswd"
};

// After this many consecutive boots with a locked identity the lock is
// released automatically (files kept as *.broken) - otherwise a gateway that
// lost its Wi-Fi settings too would stay unreachable forever
static constexpr uint8_t Z2S_CFG_GUARD_AUTO_UNLOCK_BOOTS = 5;
static const char Z2S_CFG_GUARD_NVS_NS[]  = "z2s_cfg_guard";
static const char Z2S_CFG_GUARD_NVS_KEY[] = "locked_boots";

static uint8_t lockedBootsUpdate(bool reset) {
  Preferences prefs;
  if (!prefs.begin(Z2S_CFG_GUARD_NVS_NS, false)) return 0;
  uint8_t n = 0;
  if (reset) {
    if (prefs.getUChar(Z2S_CFG_GUARD_NVS_KEY, 0) != 0)
      prefs.putUChar(Z2S_CFG_GUARD_NVS_KEY, 0);
  } else {
    n = prefs.getUChar(Z2S_CFG_GUARD_NVS_KEY, 0);
    if (n < 255) n++;
    prefs.putUChar(Z2S_CFG_GUARD_NVS_KEY, n);
  }
  prefs.end();
  return n;
}

// KeyValue element header: key + data type + uint16 size
// RFC 2606 reserved TLD - no Supla account can have it
static const char Z2S_LOCKED_EMAIL[] = "z2s-identity-locked@invalid";

static constexpr size_t Z2S_KV_HEADER_SIZE = SUPLA_STORAGE_KEY_SIZE + 1 + 2;

/*****************************************************************************/

namespace {

// Re-entrant for the task that already holds saveMutex (also when it was
// taken by Z2S code via Z2S_lockFs()), and deliberately not gated by the
// Z2S shutdown flag - see z2s_littlefs_config.h.
class SuplaFsLock {
 public:
  SuplaFsLock() {
    if (saveMutex == nullptr) {
      _locked = true;
      return;
    }
    if (xSemaphoreGetMutexHolder(saveMutex) == xTaskGetCurrentTaskHandle()) {
      _locked = true;
      return;
    }
    _taken = _locked =
      (xSemaphoreTake(saveMutex, pdMS_TO_TICKS(Z2S_SUPLA_FS_LOCK_TIMEOUT_MS))
       == pdTRUE);
    if (!_locked) {
      SUPLA_LOG_ERROR("Z2S LittleFsConfig: saveMutex timeout");
    }
  }

  ~SuplaFsLock() {
    if (_taken) {
      xSemaphoreGive(saveMutex);
    }
  }

  bool locked() const { return _locked; }

  SuplaFsLock(const SuplaFsLock &)            = delete;
  SuplaFsLock &operator=(const SuplaFsLock &) = delete;

 private:
  bool _locked = false;
  bool _taken  = false;
};

}  // namespace

/*****************************************************************************/

Z2S_LittleFsConfig *Z2S_LittleFsConfig::_instance = nullptr;

Z2S_LittleFsConfig::Z2S_LittleFsConfig(int configMaxSize)
  : Supla::LittleFsConfig(configMaxSize) {
  _instance = this;
}

/*****************************************************************************/

static size_t roundUp512(size_t v) { return (v + 511) & ~(size_t)511; }

static bool fileHasData(const char *path) {
  if (!LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, "r");
  if (!f) return true;  // exists but can't be opened - treat as existing
  const bool has_data = f.size() > 0;
  f.close();
  return has_data;
}

const char *Z2S_configGuardText() {
  auto *cfg = Z2S_LittleFsConfig::instance();
  switch (cfg ? cfg->guardState() : Z2S_ConfigGuard::OK) {
    case Z2S_ConfigGuard::UNREADABLE:
      return "IDENTITY LOCKED: Supla config file exists but can't be read - "
             "nothing is written, see telnet CONFIG-INFO";
    case Z2S_ConfigGuard::NO_IDENTITY:
      return "IDENTITY LOCKED: GUID/AuthKey missing in Supla config - "
             "not registering with a new one, see telnet CONFIG-INFO";
    default:
      return "OK";
  }
}

const char *Z2S_configGuardHtml() {
  static char html[200];
  auto *cfg = Z2S_LittleFsConfig::instance();
  if (!cfg || cfg->guardState() == Z2S_ConfigGuard::OK) return "";
  snprintf(html, sizeof(html),
           "<span style='color:#f87171'><b>%s</b></span><br>",
           Z2S_configGuardText());
  return html;
}

void Z2S_configUsageHtml(char *buf, size_t len) {
  if (!buf || !len) return;
  auto *cfg = Z2S_LittleFsConfig::instance();
  size_t used = 0, max_size = 0;
  if (!cfg || !cfg->getUsage(used, max_size)) {
    snprintf(buf, len, "unknown");
    return;
  }
  // percent of what Z2S <= 1.8.30 (and its .bak copy) can read
  const unsigned pct = (unsigned)((used * 100) / Z2S_CONFIG_COMPAT_SIZE);
  const char *color  = nullptr;
  const char *note   = "";
  if (cfg->isOversize()) {
    color = "#f87171";
    note  = " - NOT SAVED, config too large";
  } else if (used > Z2S_CONFIG_COMPAT_SIZE) {
    color = "#fbbf24";
    note  = " - older firmware gets a trimmed backup";
  } else if (pct >= Z2S_CONFIG_USAGE_WARN_PERCENT) {
    color = "#fbbf24";
    note  = " - near the limit of older firmware";
  }
  if (cfg->isOversize() || (used > Z2S_CONFIG_COMPAT_SIZE))
    // upscaled: the percentage of 4160 B no longer tells much - show the
    // size against the buffer and its 16 KB limit
    snprintf(buf, len,
             "<span style='color:%s'><b>%u bytes, buffer %u of max %u B%s"
             "</b></span>", color, (unsigned)used, (unsigned)max_size,
             (unsigned)Z2S_CONFIG_MAX_BUFFER_SIZE, note);
  else if (color)
    snprintf(buf, len,
             "<span style='color:%s'><b>%u of %u bytes (%u%%)%s</b></span>"
             ", buffer %u B", color, (unsigned)used,
             (unsigned)Z2S_CONFIG_COMPAT_SIZE, pct, note, (unsigned)max_size);
  else
    snprintf(buf, len, "%u of %u bytes (%u%%), buffer %u B", (unsigned)used,
             (unsigned)Z2S_CONFIG_COMPAT_SIZE, pct, (unsigned)max_size);
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::init() {
  SuplaFsLock lock;
  if (!lock.locked()) {
    // somebody uses the filesystem, so the config may well exist - don't
    // let SuplaDevice generate a new identity over it; a restart retries
    _files_existed = true;
    _guard         = Z2S_ConfigGuard::UNREADABLE;
    SUPLA_LOG_ERROR("Z2S LittleFsConfig: init lock timeout - config locked");
    esp_fill_random(_placeholder_guid, sizeof(_placeholder_guid));
    esp_fill_random(_placeholder_authkey, sizeof(_placeholder_authkey));
    initResult = false;
    return false;
  }

  // size the buffer for the files that are there (a config saved by this
  // release can be larger than SUPLA_LITTLEFS_CONFIG_BUF_SIZE)
  if (initLittleFs(false)) {
    size_t largest = 0;
    for (const char *path : {Z2S_CFG_FILE, Z2S_CFG_BAK_FILE}) {
      if (!LittleFS.exists(path)) continue;
      File f = LittleFS.open(path, "r");
      if (!f) continue;
      if (f.size() > largest) largest = f.size();
      f.close();
    }
    if (largest > (size_t)configMaxSize) {
      const size_t wanted = roundUp512(largest + 256);
      configMaxSize = (int)((wanted > Z2S_CONFIG_MAX_BUFFER_SIZE) ?
                            Z2S_CONFIG_MAX_BUFFER_SIZE : wanted);
      SUPLA_LOG_INFO("Z2S LittleFsConfig: config file %u B, buffer %d B",
                     (unsigned)largest, configMaxSize);
    }
  }

  const bool result = Supla::LittleFsConfig::init();

  // base init() mounted LittleFS (or formatted an unmountable partition)
  _files_existed = fileHasData(Z2S_CFG_FILE) || fileHasData(Z2S_CFG_BAK_FILE);

  if (_files_existed && !result) {
    const uint8_t n = lockedBootsUpdate(false);
    if (n >= Z2S_CFG_GUARD_AUTO_UNLOCK_BOOTS) {
      SUPLA_LOG_ERROR(
        "Z2S LittleFsConfig: config unreadable for %u boots - moving it to "
        "*.broken, the gateway starts with an EMPTY config", (unsigned)n);
      moveBrokenFiles();
      lockedBootsUpdate(true);
      _files_existed = false;
    } else {
      _guard = Z2S_ConfigGuard::UNREADABLE;
      SUPLA_LOG_ERROR(
        "Z2S LittleFsConfig: config file exists but can't be loaded - "
        "writes and GUID generation locked (boot %u of %u before auto "
        "unlock)", (unsigned)n, (unsigned)Z2S_CFG_GUARD_AUTO_UNLOCK_BOOTS);
    }
  }

  const bool has_identity = result &&
    (Supla::KeyValue::getBlobSize("guid") == 16) &&
    (Supla::KeyValue::getBlobSize("authkey") == 16);

  if (has_identity) {
    lockedBootsUpdate(true);  // healthy identity
  } else if (result && _files_existed) {
    const uint8_t n = lockedBootsUpdate(false);
    if (n >= Z2S_CFG_GUARD_AUTO_UNLOCK_BOOTS) {
      SUPLA_LOG_ERROR(
        "Z2S LittleFsConfig: GUID missing for %u boots - a NEW identity will "
        "be generated (new device in Supla Cloud)", (unsigned)n);
      lockedBootsUpdate(true);
      _files_existed = false;
    } else {
      _guard = Z2S_ConfigGuard::NO_IDENTITY;
      SUPLA_LOG_ERROR(
        "Z2S LittleFsConfig: GUID/AuthKey missing in an existing config - "
        "NOT generating a new identity, writes locked (boot %u of %u before "
        "auto unlock, telnet CONFIG-INFO)", (unsigned)n,
        (unsigned)Z2S_CFG_GUARD_AUTO_UNLOCK_BOOTS);
    }
  }

  if (_guard != Z2S_ConfigGuard::OK) {
    esp_fill_random(_placeholder_guid, sizeof(_placeholder_guid));
    esp_fill_random(_placeholder_authkey, sizeof(_placeholder_authkey));
  }

  if (result && (_guard == Z2S_ConfigGuard::OK)) sweepZeroFlags();

  if (result) {
    const size_t used = serializedSize();
    if (used * 100 >= (size_t)Z2S_CONFIG_COMPAT_SIZE *
                      Z2S_CONFIG_USAGE_WARN_PERCENT) {
      _usage_warned = true;
      SUPLA_LOG_WARNING(
        "Z2S LittleFsConfig: config uses %u B (%u%% of the %u B older "
        "releases can read), buffer %d B", (unsigned)used,
        (unsigned)((used * 100) / Z2S_CONFIG_COMPAT_SIZE),
        (unsigned)Z2S_CONFIG_COMPAT_SIZE, configMaxSize);
    }
  }
  return result;
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::writeLocked(const char *what) {
  if (_guard == Z2S_ConfigGuard::OK) return false;
  SUPLA_LOG_WARNING("Z2S LittleFsConfig: %s refused - %s", what,
                    Z2S_configGuardText());
  return true;
}

bool Z2S_LittleFsConfig::generateGuidAndAuthkey() {
  // never called while locked - the getters below return a placeholder
  if (_guard != Z2S_ConfigGuard::OK) return false;
  SUPLA_LOG_INFO("Z2S LittleFsConfig: no identity - generating one");
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::generateGuidAndAuthkey();
}

bool Z2S_LittleFsConfig::getGUID(char *result) {
  if (_guard == Z2S_ConfigGuard::OK)
    return Supla::LittleFsConfig::getGUID(result);
  if (!result) return false;
  memcpy(result, _placeholder_guid, sizeof(_placeholder_guid));
  return true;
}

bool Z2S_LittleFsConfig::getAuthKey(char *result) {
  if (_guard == Z2S_ConfigGuard::OK)
    return Supla::LittleFsConfig::getAuthKey(result);
  if (!result) return false;
  memcpy(result, _placeholder_authkey, sizeof(_placeholder_authkey));
  return true;
}

bool Z2S_LittleFsConfig::getEmail(char *result) {
  if (_guard == Z2S_ConfigGuard::OK)
    return Supla::LittleFsConfig::getEmail(result);
  if (!result) return false;
  strncpy(result, Z2S_LOCKED_EMAIL, SUPLA_EMAIL_MAXSIZE - 1);
  result[SUPLA_EMAIL_MAXSIZE - 1] = '\0';
  return true;
}

/*****************************************************************************/

void Z2S_LittleFsConfig::identityKeysFirst() {
  // move to the front in reverse order: the first key ends up first
  const int n = sizeof(Z2S_IDENTITY_KEYS) / sizeof(Z2S_IDENTITY_KEYS[0]);
  for (int i = n - 1; i >= 0; i--) {
    Supla::KeyValueElement *prev = nullptr;
    Supla::KeyValueElement *el   = first;
    while (el && !el->isKeyEqual(Z2S_IDENTITY_KEYS[i])) {
      prev = el;
      el   = el->getNext();
    }
    if (!el || !prev) continue;  // missing or already first
    prev->setNext(el->getNext());
    el->setNext(first);
    first = el;
  }
}

static size_t elementSize(Supla::KeyValueElement *el) {
  // same block sizes as KeyValueElement::serialize()
  size_t payload = 0;
  {
    switch (el->getValueType()) {
      case Supla::ConfigValueType::INT8:
      case Supla::ConfigValueType::UINT8:  payload = 1; break;
      case Supla::ConfigValueType::INT32:
      case Supla::ConfigValueType::UINT32: payload = 4; break;
      case Supla::ConfigValueType::BLOB: {
        const int bs = el->getBlobSize();
        payload = bs > 0 ? (size_t)bs : 0;
        break;
      }
      case Supla::ConfigValueType::STRING: {
        const int ss = el->getStringSize();
        payload = ss > 0 ? (size_t)ss : 0;
        break;
      }
      default: break;
    }
  }
  return Z2S_KV_HEADER_SIZE + payload;
}

size_t Z2S_LittleFsConfig::serializedSize() {
  size_t total = 0;
  for (auto *el = first; el; el = el->getNext()) {
    if (el->hasValue()) total += elementSize(el);
  }
  return total;
}

// channel number of a per-channel key, -1 for device keys
static int channelOfKey(const char *key) {
  const char *p = key;
  if (strncmp(p, "corr_", 5) == 0) p += 5;  // ThermHygroMeter correction
  if (*p < '0' || *p > '9') return -1;
  int ch = 0;
  while (*p >= '0' && *p <= '9') ch = ch * 10 + (*p++ - '0');
  return (*p == '_') ? ch : -1;
}

bool Z2S_LittleFsConfig::getUsageBreakdown(UsageBreakdown &out) {
  out = UsageBreakdown();
  SuplaFsLock lock;
  if (!lock.locked()) return false;
  uint32_t seen[8] = {};  // channels 0..255
  for (auto *el = first; el; el = el->getNext()) {
    if (!el->hasValue()) continue;
    const size_t sz  = elementSize(el);
    const char  *key = el->getKey();
    const int    ch  = channelOfKey(key);
    if (ch >= 0) {
      out.channel_bytes += sz;
      out.channel_keys++;
      if ((ch < 256) && !(seen[ch / 32] & (1UL << (ch % 32)))) {
        seen[ch / 32] |= 1UL << (ch % 32);
        out.channels++;
      }
    } else if (strncasecmp(key, "Z2S_", 4) == 0) {
      out.z2s_bytes += sz;
      out.z2s_keys++;
    } else {
      out.supla_bytes += sz;
      out.supla_keys++;
    }
  }
  return true;
}

bool Z2S_LittleFsConfig::getUsage(size_t &used, size_t &max_size) {
  SuplaFsLock lock;
  if (!lock.locked()) return false;
  used     = serializedSize();
  max_size = (size_t)configMaxSize;
  return true;
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::moveBrokenFiles() {
  const char *src[] = {Z2S_CFG_FILE, Z2S_CFG_BAK_FILE};
  const char *dst[] = {Z2S_CFG_BROKEN_FILE, Z2S_CFG_BAK_BROKEN};
  bool ok = true;
  for (int i = 0; i < 2; i++) {
    if (!LittleFS.exists(src[i])) continue;
    if (LittleFS.exists(dst[i])) LittleFS.remove(dst[i]);
    if (!LittleFS.rename(src[i], dst[i])) {
      SUPLA_LOG_ERROR("Z2S LittleFsConfig: rename %s failed", src[i]);
      ok = false;
    }
  }
  return ok;
}

bool Z2S_LittleFsConfig::restoreIdentity(const uint8_t guid[16],
                                         const uint8_t authkey[16]) {
  {
    SuplaFsLock lock;
    if (!lock.locked()) return false;
    if (_guard == Z2S_ConfigGuard::UNREADABLE && !moveBrokenFiles())
      return false;
    if (!Supla::KeyValue::setBlob("guid",
                                  reinterpret_cast<const char *>(guid), 16) ||
        !Supla::KeyValue::setBlob("authkey",
                                  reinterpret_cast<const char *>(authkey), 16))
      return false;
    _guard         = Z2S_ConfigGuard::OK;
    _files_existed = true;
  }
  lockedBootsUpdate(true);
  SUPLA_LOG_INFO("Z2S LittleFsConfig: identity restored");
  return commit();
}

bool Z2S_LittleFsConfig::newIdentity() {
  if (_guard == Z2S_ConfigGuard::OK) return false;
  {
    SuplaFsLock lock;
    if (!lock.locked()) return false;
    if (_guard == Z2S_ConfigGuard::UNREADABLE && !moveBrokenFiles())
      return false;
    _guard = Z2S_ConfigGuard::OK;
  }
  lockedBootsUpdate(true);
  SUPLA_LOG_WARNING("Z2S LittleFsConfig: generating a NEW identity");
  // KeyValue::generateGuidAndAuthkey(): setGUID/setAuthKey + commit()
  return Supla::LittleFsConfig::generateGuidAndAuthkey() && commit();
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::commitPrecheck() {
  // commit() allocates one buffer of max(config size, compat size)
  const size_t needed  = static_cast<size_t>(configMaxSize) +
                         Z2S_SUPLA_COMMIT_HEAP_MARGIN;
  const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  if (largest < needed) {
    SUPLA_LOG_WARNING(
      "Z2S LittleFsConfig: commit postponed, largest free block %u < %u",
      static_cast<unsigned>(largest), static_cast<unsigned>(needed));
    return false;
  }
  return true;
}

bool Z2S_LittleFsConfig::writeFileAtomic(const char *path,
                                         const uint8_t *data, size_t size) {
  char tmp[48];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  File f = LittleFS.open(tmp, "w");
  if (!f) {
    SUPLA_LOG_ERROR("Z2S LittleFsConfig: can't open %s", tmp);
    return false;
  }
  const size_t written = f.write(data, size);
  f.close();
  if (written != size) {
    SUPLA_LOG_ERROR("Z2S LittleFsConfig: short write %s (%u/%u)", tmp,
                    (unsigned)written, (unsigned)size);
    LittleFS.remove(tmp);
    return false;
  }
  // littlefs rename replaces the target atomically; fall back to remove +
  // rename if the VFS layer refuses an existing target
  if (!LittleFS.rename(tmp, path)) {
    LittleFS.remove(path);
    if (!LittleFS.rename(tmp, path)) {
      SUPLA_LOG_ERROR("Z2S LittleFsConfig: can't rename %s", tmp);
      LittleFS.remove(tmp);
      return false;
    }
  }
  return true;
}

// Trimmed copy for firmware with a 4160 B buffer: identity / network keys
// (they are first in the list), the other device and Z2S keys, then as many
// channel keys as fit. Missing channel keys come back from Supla Cloud.
size_t Z2S_LittleFsConfig::serializeCompat(uint8_t *out, size_t max_size) {
  size_t used = 0;
  for (int pass = 0; pass < 2; pass++) {
    for (auto *el = first; el; el = el->getNext()) {
      if (!el->hasValue()) continue;
      const bool channel_key = channelOfKey(el->getKey()) >= 0;
      if (channel_key != (pass == 1)) continue;
      const size_t sz = elementSize(el);
      if (used + sz > max_size) continue;
      const size_t w = el->serialize(out + used, max_size - used);
      if (w != sz) continue;
      used += w;
    }
  }
  return used;
}

bool Z2S_LittleFsConfig::commit() {
  // write lock: never overwrite a config that could not be loaded or that
  // lost its identity; no retry - the state changes only by a telnet command
  if (writeLocked("commit")) return false;

  bool result = false;
  {
    SuplaFsLock lock;
    if (lock.locked()) {
      identityKeysFirst();
      const size_t used = serializedSize();
      _oversize = used > Z2S_CONFIG_MAX_BUFFER_SIZE;

      // grow the buffer with the config (never shrink: init() of this boot
      // sized it for the file), so the next init() can read it back
      const size_t wanted = roundUp512(used + 256);
      if (!_oversize && (wanted > (size_t)configMaxSize))
        configMaxSize = (int)((wanted > Z2S_CONFIG_MAX_BUFFER_SIZE) ?
                              Z2S_CONFIG_MAX_BUFFER_SIZE : wanted);

      if (_oversize) {
        SUPLA_LOG_ERROR(
          "Z2S LittleFsConfig: config needs %u bytes, limit %u - NOT saved",
          (unsigned)used, (unsigned)Z2S_CONFIG_MAX_BUFFER_SIZE);
      } else if (commitPrecheck()) {
        if (!_usage_warned && used * 100 >= (size_t)Z2S_CONFIG_COMPAT_SIZE *
                                            Z2S_CONFIG_USAGE_WARN_PERCENT) {
          _usage_warned = true;
          SUPLA_LOG_WARNING(
            "Z2S LittleFsConfig: config uses %u bytes (%u%% of the %u B "
            "older releases can read)", (unsigned)used,
            (unsigned)((used * 100) / Z2S_CONFIG_COMPAT_SIZE),
            (unsigned)Z2S_CONFIG_COMPAT_SIZE);
        }
        const size_t buf_size = (used > Z2S_CONFIG_COMPAT_SIZE) ?
                                used : Z2S_CONFIG_COMPAT_SIZE;
        uint8_t *buf = new (std::nothrow) uint8_t[buf_size];
        if (!buf) {
          SUPLA_LOG_ERROR("Z2S LittleFsConfig: no memory for commit");
        } else {
          memset(buf, 0, buf_size);
          const size_t size = serializeToMemory(buf, used);
          if ((size == SIZE_MAX) || (size != used)) {
            SUPLA_LOG_ERROR("Z2S LittleFsConfig: serialize failed (%u/%u)",
                            (unsigned)size, (unsigned)used);
          } else if (writeFileAtomic(Z2S_CFG_FILE, buf, size)) {
            if (size <= Z2S_CONFIG_COMPAT_SIZE) {
              // same content - a full backup
              result = writeFileAtomic(Z2S_CFG_BAK_FILE, buf, size);
            } else {
              memset(buf, 0, buf_size);
              const size_t compat = serializeCompat(buf,
                                                    Z2S_CONFIG_COMPAT_SIZE);
              result = writeFileAtomic(Z2S_CFG_BAK_FILE, buf, compat);
              SUPLA_LOG_INFO(
                "Z2S LittleFsConfig: %u B saved, backup trimmed to %u B for "
                "older releases", (unsigned)size, (unsigned)compat);
            }
          }
          delete[] buf;
        }
      }
    }
  }
  if (!result) {
    // Direct commit() calls ignore the result - make sure it is retried.
    saveWithDelay(Z2S_SUPLA_COMMIT_RETRY_MS);
  }
  return result;
}

/*****************************************************************************/

void Z2S_LittleFsConfig::removeAll() {
  if (writeLocked("removeAll")) return;
  SuplaFsLock lock;
  if (lock.locked()) {
    Supla::LittleFsConfig::removeAll();
  }
}

bool Z2S_LittleFsConfig::removeAllChecked() {
  if (writeLocked("removeAll")) return false;
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::removeAllChecked();
}

/*****************************************************************************/

Supla::ConfigIterationResult Z2S_LittleFsConfig::forEachKey(
  const char *filter, Supla::ConfigKeyCallback callback, void *context) {
  SuplaFsLock lock;
  if (!lock.locked()) {
    return Supla::ConfigIterationResult::ERROR;
  }
  return Supla::LittleFsConfig::forEachKey(filter, callback, context);
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::getCustomCA(char *result, int maxSize) {
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::getCustomCA(result, maxSize);
}

int Z2S_LittleFsConfig::getCustomCASize() {
  SuplaFsLock lock;
  return lock.locked() ? Supla::LittleFsConfig::getCustomCASize() : 0;
}

bool Z2S_LittleFsConfig::setCustomCA(const char *customCA) {
  if (writeLocked("setCustomCA")) return false;
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::setCustomCA(customCA);
}

bool Z2S_LittleFsConfig::getMqttCA(char *result, int maxSize) {
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::getMqttCA(result, maxSize);
}

int Z2S_LittleFsConfig::getMqttCASize() {
  SuplaFsLock lock;
  return lock.locked() ? Supla::LittleFsConfig::getMqttCASize() : 0;
}

bool Z2S_LittleFsConfig::setMqttCA(const char *mqttCA) {
  if (writeLocked("setMqttCA")) return false;
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::setMqttCA(mqttCA);
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::setBlob(
  const char *key, const char *value, size_t blobSize) {
  if (writeLocked("setBlob")) return false;
  SuplaFsLock lock;
  return lock.locked() &&
         Supla::LittleFsConfig::setBlob(key, value, blobSize);
}

bool Z2S_LittleFsConfig::getBlob(
  const char *key, char *value, size_t blobSize) {
  SuplaFsLock lock;
  return lock.locked() &&
         Supla::LittleFsConfig::getBlob(key, value, blobSize);
}

int Z2S_LittleFsConfig::getBlobSize(const char *key) {
  SuplaFsLock lock;
  return lock.locked() ? Supla::LittleFsConfig::getBlobSize(key) : -1;
}

bool Z2S_LittleFsConfig::eraseKey(const char *key) {
  if (writeLocked("eraseKey")) return false;
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::eraseKey(key);
}

/*****************************************************************************/
/*
 * Zero-valued config change flags.
 * SuplaDevice writes 0 to "<ch>_cfg_chng_t" (and the legacy "<ch>_cfg_chng",
 * "<ch>_weekly_chng", "devcfg_chng") after every sync with the server, so
 * every channel keeps 19..22 B of zeros forever. A missing key reads as 0:
 *  - cfg_chng_t missing -> legacy migration, which only writes when a legacy
 *    flag is 1 - the legacy siblings are erased together with cfg_chng_t,
 *  - isChannelConfigChangeFlagSet / weekly / devcfg read 0 when missing
 *    (same in SuplaDevice 26.9.2 - Z2S 1.7.x).
 */
/*****************************************************************************/

static bool keyEndsWith(const char *key, const char *suffix) {
  const size_t kl = strlen(key), sl = strlen(suffix);
  return (kl > sl) && (strcmp(key + kl - sl, suffix) == 0);
}

static bool isZeroFlagUInt8(const char *key) {
  if (!key) return false;
  if (strcmp(key, "devcfg_chng") == 0) return true;
  return (channelOfKey(key) >= 0) &&
         (keyEndsWith(key, "_cfg_chng") || keyEndsWith(key, "_weekly_chng"));
}

static bool isZeroFlagUInt32(const char *key) {
  return key && (channelOfKey(key) >= 0) && keyEndsWith(key, "_cfg_chng_t");
}


bool Z2S_LittleFsConfig::setUInt8(const char *key, const uint8_t value) {
  if ((value == 0) && isZeroFlagUInt8(key)) {
    SuplaFsLock lock;
    if (lock.locked()) return Supla::KeyValue::eraseKey(key);
  }
  return Supla::LittleFsConfig::setUInt8(key, value);
}

bool Z2S_LittleFsConfig::setUInt32(const char *key, const uint32_t value) {
  if ((value == 0) && isZeroFlagUInt32(key)) {
    SuplaFsLock lock;
    if (lock.locked()) {
      const int ch = channelOfKey(key);
      const char *suffixes[] = {"cfg_chng_t", "cfg_chng", "weekly_chng"};
      char k[SUPLA_CONFIG_MAX_KEY_SIZE];
      for (auto *suffix : suffixes) {
        snprintf(k, sizeof(k), "%d_%s", ch, suffix);
        Supla::KeyValue::eraseKey(k);
      }
      return true;
    }
  }
  return Supla::LittleFsConfig::setUInt32(key, value);
}

// once at init: erase zero flags left by earlier releases
void Z2S_LittleFsConfig::sweepZeroFlags() {
  uint16_t erased = 0;
  size_t   bytes  = 0;
  auto *el = first;
  while (el) {
    auto *next = el->getNext();
    const char *key = el->getKey();
    bool zero = false;
    if (el->hasValue()) {
      if ((el->getValueType() == Supla::ConfigValueType::UINT8) &&
          isZeroFlagUInt8(key)) {
        uint8_t v = 1;
        zero = el->getUInt8(&v) && (v == 0);
      } else if ((el->getValueType() == Supla::ConfigValueType::UINT32) &&
                 isZeroFlagUInt32(key)) {
        uint32_t v = 1;
        zero = el->getUInt32(&v) && (v == 0);
      }
    }
    if (zero && isZeroFlagUInt32(key)) {
      // keep cfg_chng_t while a legacy sibling is still 1 - without it the
      // boot migration would turn that stale legacy flag into a change
      const int ch = channelOfKey(key);
      char k[SUPLA_CONFIG_MAX_KEY_SIZE];
      const char *legacy[] = {"cfg_chng", "weekly_chng"};
      for (auto *suffix : legacy) {
        snprintf(k, sizeof(k), "%d_%s", ch, suffix);
        auto *s = find(k);
        uint8_t v = 0;
        if (s && s->hasValue() && s->getUInt8(&v) && v) zero = false;
      }
    }
    if (zero) {
      bytes += elementSize(el);
      erased++;
      Supla::KeyValue::eraseKey(key);  // deletes el only, next stays valid
    }
    el = next;
  }
  if (erased) {
    SUPLA_LOG_INFO("Z2S LittleFsConfig: %u zero change flags erased (%u B)",
                   (unsigned)erased, (unsigned)bytes);
    saveWithDelay(Z2S_SUPLA_COMMIT_RETRY_MS);
  }
}

/*****************************************************************************/
/*
 * CONFIG-PRUNE: keys "<ch>_..." / "corr_<ch>_..." and files /supla/<ch>_...
 * of channel numbers that have no element (channels removed before
 * Z2S_removeChannel called purgeConfig()). A new channel that reuses the
 * number would otherwise inherit the old function / correction / config.
 */
/*****************************************************************************/

static bool channelExists(int ch) {
  return Supla::Element::getElementByChannelNumber(ch) != nullptr;
}

bool Z2S_LittleFsConfig::pruneMissingChannels(bool apply,
                                              PruneResult &result) {
  result = PruneResult();
  if (apply && writeLocked("prune")) return false;
  {
    SuplaFsLock lock;
    if (!lock.locked()) return false;

    auto *el = first;
    while (el) {
      auto *next = el->getNext();
      const int ch = channelOfKey(el->getKey());
      if (el->hasValue() && (ch >= 0) && !channelExists(ch)) {
        result.keys++;
        result.key_bytes += elementSize(el);
        SUPLA_LOG_INFO("Z2S LittleFsConfig: %s key %s",
                       apply ? "pruning" : "stale", el->getKey());
        if (apply) Supla::KeyValue::eraseKey(el->getKey());
      }
      el = next;
    }

    // collect first, remove after the directory walk
    static constexpr int kMaxFiles = 64;
    char (*names)[32] = new (std::nothrow) char[kMaxFiles][32];
    int  count = 0;
    File dir = LittleFS.open("/supla", "r");
    if (dir && dir.isDirectory()) {
      File f = dir.openNextFile();
      while (f) {
        if (!f.isDirectory()) {
          const char *name = f.name();
          const char *slash = strrchr(name, '/');
          if (slash) name = slash + 1;
          const int ch = channelOfKey(name);
          if ((ch >= 0) && !channelExists(ch)) {
            result.files++;
            result.file_bytes += f.size();
            SUPLA_LOG_INFO("Z2S LittleFsConfig: %s file /supla/%s",
                           apply ? "pruning" : "stale", name);
            if (apply && names && (count < kMaxFiles)) {
              strncpy(names[count], name, 31);
              names[count][31] = '\0';
              count++;
            }
          }
        }
        f.close();
        f = dir.openNextFile();
      }
    }
    if (dir) dir.close();
    for (int i = 0; i < count; i++) {
      char path[48];
      snprintf(path, sizeof(path), "/supla/%s", names[i]);
      if (!LittleFS.remove(path))
        SUPLA_LOG_ERROR("Z2S LittleFsConfig: can't remove %s", path);
    }
    delete[] names;
  }
  if (apply && result.keys) commit();
  return true;
}
