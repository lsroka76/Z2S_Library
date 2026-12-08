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
 *     saveMutex and it is NOT blocked by Z2S_endLittleFs(true): SuplaDevice
 *     saves its config in softRestart() after STATUS_SOFTWARE_RESET.
 *
 *  2. commit() is refused when the heap has no block for the serialize
 *     buffer (plain new[] aborts on ESP32 instead of returning nullptr).
 *     A refused or lock-timed-out commit is retried by SuplaDevice
 *     (saveWithDelay / saveIfNeeded, every 5 s).
 *
 * Since 26.12 SuplaDevice itself never calls LittleFS.end() and reuses an
 * application-owned mount, so no SuplaDevice changes are needed for that.
 *
 * If a future SuplaDevice changes one of these virtual signatures, the
 * "override" below fails to compile - adjust the signature here.
 */
/*****************************************************************************/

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
  bool getBlob(const char *key, char *value, size_t blobSize) override;
  bool eraseKey(const char *key) override;

 protected:
  int getBlobSize(const char *key) override;

 private:
  bool commitPrecheck();
};

#endif  // Z2S_LITTLEFS_CONFIG_H_
