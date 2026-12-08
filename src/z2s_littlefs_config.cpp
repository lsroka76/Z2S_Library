#include "z2s_littlefs_config.h"

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <supla/log_wrapper.h>

/*****************************************************************************/

extern SemaphoreHandle_t saveMutex;

static constexpr uint32_t Z2S_SUPLA_FS_LOCK_TIMEOUT_MS   = 2000;
static constexpr size_t   Z2S_SUPLA_COMMIT_HEAP_MARGIN   = 1024;
static constexpr uint16_t Z2S_SUPLA_COMMIT_RETRY_MS      = 5000;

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

Z2S_LittleFsConfig::Z2S_LittleFsConfig(int configMaxSize)
  : Supla::LittleFsConfig(configMaxSize) {
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::init() {
  SuplaFsLock lock;
  if (!lock.locked()) {
    initResult = false;
    return false;
  }
  return Supla::LittleFsConfig::init();
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::commitPrecheck() {
  // Base commit() allocates configMaxSize bytes with plain new[].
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

bool Z2S_LittleFsConfig::commit() {
  bool result = false;
  if (commitPrecheck()) {
    SuplaFsLock lock;
    if (lock.locked()) {
      result = Supla::LittleFsConfig::commit();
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
  SuplaFsLock lock;
  if (lock.locked()) {
    Supla::LittleFsConfig::removeAll();
  }
}

bool Z2S_LittleFsConfig::removeAllChecked() {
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
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::setMqttCA(mqttCA);
}

/*****************************************************************************/

bool Z2S_LittleFsConfig::setBlob(
  const char *key, const char *value, size_t blobSize) {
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
  SuplaFsLock lock;
  return lock.locked() && Supla::LittleFsConfig::eraseKey(key);
}
