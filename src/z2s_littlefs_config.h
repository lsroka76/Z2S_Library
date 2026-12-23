#ifndef Z2S_LITTLEFS_CONFIG_H_
#define Z2S_LITTLEFS_CONFIG_H_

#include <supla/storage/littlefs_config.h>

/*****************************************************************************/
/*
 * Supla::LittleFsConfig (SuplaDevice 26.12+) used as-is, with the gateway
 * specific behaviour kept here, so SuplaDevice storage files can be updated
 * verbatim on every release:
 *
 *  1. Every LittleFS access of the Supla config is serialized with Z2S file
 *     I/O (saveMutex). The lock is re-entrant for the task that already holds
 *     saveMutex and it is NOT blocked by Z2S_freezeLittleFs(): SuplaDevice
 *     saves its config in softRestart() after STATUS_SOFTWARE_RESET, so the
 *     gateway only freezes Z2S file I/O there and LittleFS is unmounted in
 *     the esp_restart() shutdown handler (z2s_little_fs.cpp).
 *
 *  2. commit() is refused when the heap has no block for the serialize
 *     buffer (plain new[] aborts on ESP32 instead of returning nullptr).
 *     A refused or lock-timed-out commit is retried by SuplaDevice
 *     (saveWithDelay / saveIfNeeded, every 5 s).
 *
 *  3. Gateway identity guard (GUID / AuthKey):
 *     - GUID, AuthKey, e-mail, server and Wi-Fi keys are always serialized
 *       first, so a SuplaDevice older than 26.12 (Z2S 1.7.x) that silently
 *       drops the keys that don't fit into the buffer never drops them,
 *     - if /supla-dev.cfg (or .bak) exists but can't be read, or it was read
 *       but has no GUID/AuthKey, a new identity is NOT generated and the
 *       config files are NOT written (write lock) - the gateway would
 *       otherwise silently become a new device in Supla Cloud. Use the
 *       telnet commands CONFIG-RESTORE-IDENTITY / CONFIG-NEW-IDENTITY;
 *       meanwhile SuplaDevice runs with a RAM-only placeholder identity and
 *       an invalid e-mail, so it can't register as a new device,
 *     - the serialized config size is tracked for the GUI / telnet and a
 *       warning is logged above 80 % of the buffer.
 *
 * Since 26.12 SuplaDevice itself never calls LittleFS.end() and reuses an
 * application-owned mount, so no SuplaDevice changes are needed for that.
 *
 * If a future SuplaDevice changes one of these virtual signatures, the
 * "override" below fails to compile - adjust the signature here.
 */
/*****************************************************************************/

// SuplaDevice config buffer of every Z2S release up to 1.8.30: a file above
// this size is rejected by them ("config file is too big") - the .bak file is
// kept within it (see commit())
#define Z2S_CONFIG_COMPAT_SIZE          4160
// upper limit of the dynamically grown buffer
#define Z2S_CONFIG_MAX_BUFFER_SIZE      16384

#define Z2S_CONFIG_USAGE_WARN_PERCENT   80
#define Z2S_CONFIG_USAGE_ALERT_PERCENT  95

enum class Z2S_ConfigGuard : uint8_t {
  OK          = 0,  // identity loaded or generated on an empty filesystem
  UNREADABLE  = 1,  // config file exists but could not be loaded
  NO_IDENTITY = 2   // config file loaded, but GUID or AuthKey is missing
};

class Z2S_LittleFsConfig : public Supla::LittleFsConfig {
 public:
  explicit Z2S_LittleFsConfig(
    int configMaxSize = SUPLA_LITTLEFS_CONFIG_BUF_SIZE);

  bool init() override;
  bool commit() override;
  void removeAll() override;
  bool removeAllChecked() override;

  Supla::ConfigIterationResult forEachKey(
    const char *filter, Supla::ConfigKeyCallback callback,
    void *context) override;

  bool getCustomCA(char *result, int maxSize) override;
  int  getCustomCASize() override;
  bool setCustomCA(const char *customCA) override;
  bool getMqttCA(char *result, int maxSize) override;
  int  getMqttCASize() override;
  bool setMqttCA(const char *mqttCA) override;

  bool setBlob(const char *key, const char *value, size_t blobSize) override;
  // zero-valued channel config change flags are erased instead of stored
  // (a missing flag reads as 0 in SuplaDevice)
  bool setUInt8(const char *key, const uint8_t value) override;
  bool setUInt32(const char *key, const uint32_t value) override;
  bool getBlob(const char *key, char *value, size_t blobSize) override;
  bool eraseKey(const char *key) override;

  // called by SuplaDevice only when GUID or AuthKey is missing
  bool generateGuidAndAuthkey() override;

  // while the identity is locked SuplaDevice gets a RAM-only placeholder
  // GUID/AuthKey (begin() refuses to start the network without them) and a
  // placeholder e-mail on the reserved .invalid domain, so the server answers
  // BAD_CREDENTIALS and never creates a device - Wi-Fi, GUI, telnet, Zigbee
  // and local actions keep working
  bool getGUID(char *result) override;
  bool getAuthKey(char *result) override;
  bool getEmail(char *result) override;

  // --- identity guard / usage (thread safe, take saveMutex)
  Z2S_ConfigGuard guardState() const { return _guard; }
  // current serialized size of the config; false if the lock timed out
  bool getUsage(size_t &used, size_t &max_size);
  // per-group usage (bytes / entries): Supla device keys, Z2S_* keys,
  // channel keys ("<ch>_..." and "corr_<ch>_<i>")
  struct UsageBreakdown {
    size_t   supla_bytes = 0, z2s_bytes = 0, channel_bytes = 0;
    uint16_t supla_keys  = 0, z2s_keys  = 0, channel_keys  = 0;
    uint16_t channels    = 0;  // distinct channel numbers
  };
  bool getUsageBreakdown(UsageBreakdown &out);
  // true if the last commit was refused because the config is too big
  bool isOversize() const { return _oversize; }
  // writes the given identity (keeps everything else that was loaded);
  // an unreadable config file is renamed to *.broken first
  bool restoreIdentity(const uint8_t guid[16], const uint8_t authkey[16]);
  // generates a new identity - the gateway becomes a NEW device in Cloud;
  // refused when the identity is fine
  bool newIdentity();

  // keys and /supla/<key> files of channels that don't exist; apply = false
  // only counts them (log lists them); returns false on lock timeout
  struct PruneResult {
    uint16_t keys = 0, files = 0;
    size_t   key_bytes = 0, file_bytes = 0;
  };
  bool pruneMissingChannels(bool apply, PruneResult &result);

  // current buffer size (grows with the config, see commit())
  size_t bufferSize() const { return (size_t)configMaxSize; }

  // the Supla config was there before this start (loaded or not)
  bool filesExisted() const { return _files_existed; }

  static Z2S_LittleFsConfig *instance() { return _instance; }

 protected:
  int getBlobSize(const char *key) override;

 private:
  bool   commitPrecheck();
  bool   writeLocked(const char *what);
  void   identityKeysFirst();
  size_t serializedSize();
  bool   moveBrokenFiles();
  void   sweepZeroFlags();
  bool   writeFileAtomic(const char *path, const uint8_t *data, size_t size);
  size_t serializeCompat(uint8_t *out, size_t max_size);

  static Z2S_LittleFsConfig *_instance;

  Z2S_ConfigGuard _guard         = Z2S_ConfigGuard::OK;
  bool            _files_existed = false;
  bool            _oversize      = false;
  bool            _usage_warned  = false;
  uint8_t         _placeholder_guid[16]    = {};
  uint8_t         _placeholder_authkey[16] = {};
};

// GUI helper: "<used> of <max> bytes used (<p>%)", coloured above
// Z2S_CONFIG_USAGE_WARN_PERCENT and when the config was not saved
void Z2S_configUsageHtml(char *buf, size_t len);
// GUI helper: empty when OK, red warning when the identity is locked
const char *Z2S_configGuardHtml();
const char *Z2S_configGuardText();

#endif  // Z2S_LITTLEFS_CONFIG_H_
