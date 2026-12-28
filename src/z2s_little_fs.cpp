#include <Arduino.h>
#include "Z2S_log.h"
#include <LittleFS.h>
#include <esp_rom_crc.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdio.h>
#include <string.h>

#include "z2s_little_fs.h"
#include "z2s_task_wdt.h"

/*****************************************************************************/

// Keep unpacked layout identical to legacy on-disk format (16 bytes on ESP32)
struct FileHeader {
  uint32_t magic;
  uint16_t version;
  uint32_t dataSize;
  uint32_t crc32;
};

static_assert(sizeof(FileHeader) == 16,
  "FileHeader size changed - would break existing LittleFS files");

static constexpr uint32_t FILE_MAGIC              = 0x5344425A; // "ZBDS"
static constexpr uint32_t Z2S_FS_MUTEX_TIMEOUT_MS = 2000;
static constexpr size_t   Z2S_FS_PATH_MAX         = 96;

// Flash takes about 50 ms per 4 KB, so a 256 KB Lua script more than 3 s. Files
// over BIG are written in steps with a pause after each: others get the FS mutex
// (they give up after Z2S_FS_MUTEX_TIMEOUT_MS) and the task watchdog is reset.
static constexpr size_t   Z2S_FS_BIG_FILE         = 64 * 1024;
static constexpr size_t   Z2S_FS_BIG_STEP         = 32 * 1024;
static constexpr uint32_t Z2S_FS_BIG_PAUSE_MS     = 10;

/*****************************************************************************/

extern SemaphoreHandle_t saveMutex;
extern bool _restart_scheduled;

static bool          s_fs_mounted        = false;
static bool          s_gateway_dir_ready = false;
static volatile bool s_fs_shutdown       = false;

static void registerShutdownHandlerOnce();

/*****************************************************************************/

class FsMutexGuard {
public:
  explicit FsMutexGuard(uint32_t timeout_ms = Z2S_FS_MUTEX_TIMEOUT_MS) {
    if (s_fs_shutdown) {
      return;
    }
    if (saveMutex == nullptr) {
      _locked    = true;
      _has_mutex = false;
      return;
    }
    if (xSemaphoreTake(saveMutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
      if (s_fs_shutdown) {
        xSemaphoreGive(saveMutex);
        return;
      }
      _locked    = true;
      _has_mutex = true;
    }
  }

  ~FsMutexGuard() {
    if (_locked && _has_mutex && saveMutex != nullptr) {
      xSemaphoreGive(saveMutex);
    }
  }

  bool locked() const { return _locked; }

  // Lets others have the mutex for a moment. false = not locked any more
  // (timeout, or a shutdown has begun).
  bool pause() {
    if (!_locked) {
      return false;
    }
    if (_has_mutex) {
      _locked    = false;
      _has_mutex = false;
      xSemaphoreGive(saveMutex);
      // a delay, not just a yield: the waiting task may have a lower priority
      vTaskDelay(pdMS_TO_TICKS(Z2S_FS_BIG_PAUSE_MS));
      if (s_fs_shutdown ||
          xSemaphoreTake(saveMutex, pdMS_TO_TICKS(Z2S_FS_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        return false;
      }
      _locked    = true;
      _has_mutex = true;
    }
    return !s_fs_shutdown;
  }

  FsMutexGuard(const FsMutexGuard &)            = delete;
  FsMutexGuard &operator=(const FsMutexGuard &) = delete;

private:
  bool _locked    = false;
  bool _has_mutex = false;
};

/*****************************************************************************/

static bool buildGatewayPath(
  char *dst, size_t dst_size, const char *file_name,
  const char *suffix = "") {

  if (!dst || dst_size == 0 || !file_name || file_name[0] == '\0' || !suffix) {
    return false;
  }

  int n = snprintf(dst, dst_size, "/z2s_gateway/%s%s", file_name, suffix);
  if (n < 0 || static_cast<size_t>(n) >= dst_size) {
    log_e("Z2S LittleFs: path truncated for \"%s%s\"", file_name, suffix);
    return false;
  }
  return true;
}

/*****************************************************************************/

static bool ensureMountedLocked(bool allow_format = false) {

  if (s_fs_shutdown) {
    log_w("Z2S LittleFs: access blocked (shutdown in progress)");
    return false;
  }

  if (s_fs_mounted) {
    return true;
  }

  bool result = LittleFS.begin(false);

  if (!result) {
    if (allow_format) {
      log_w("Z2S LittleFs: mount failed - explicitly formatting partition");
      if (LittleFS.format()) {
        result = LittleFS.begin(false);
      }
      if (!result) {
        log_e("Z2S LittleFs: failed to mount after format");
      }
    } else {
      log_e(
        "Z2S LittleFs: mount failed (auto-format disabled to protect data)");
    }
  }

  if (result) {
    s_fs_mounted = true;
  }
  return result;
}

/*****************************************************************************/

static bool ensureGatewayDirLocked() {

  if (s_gateway_dir_ready) {
    return true;
  }

  if (LittleFS.exists("/z2s_gateway") || LittleFS.mkdir("/z2s_gateway")) {
    s_gateway_dir_ready = true;
    return true;
  }

  log_e("Z2S LittleFs: failed to create /z2s_gateway directory");
  return false;
}

/*****************************************************************************/

static bool atomicRenameLocked(const char *src_path, const char *dst_path) {

  if (!LittleFS.exists(src_path)) {

    log_e("Z2S LittleFs: rename source \"%s\" does not exist", src_path);
    
    return false;
  }

  // LittleFS supports atomic overwrite via lfs_rename directly.
  if (LittleFS.rename(src_path, dst_path)) {
    return true;
  }

  // Fallback if VFS layer refuses rename over an existing target.
  if (LittleFS.exists(dst_path)) {
    if (!LittleFS.remove(dst_path)) {
      log_e("Z2S LittleFs: failed to remove \"%s\" before rename", dst_path);
      return false;
    }
    if (LittleFS.rename(src_path, dst_path)) {
      return true;
    }
  }

  log_e("Z2S LittleFs: failed to rename \"%s\" to \"%s\"", src_path, dst_path);
  return false;
}

/*****************************************************************************/

bool Z2S_lockFs(uint32_t timeout_ms) {

  if (s_fs_shutdown) {
    return false;
  }
  if (saveMutex == nullptr) {
    return true;
  }
  if (xSemaphoreTake(saveMutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE) {
    if (s_fs_shutdown) {
      xSemaphoreGive(saveMutex);
      return false;
    }
    return true;
  }
  log_e("Z2S LittleFs: Z2S_lockFs timeout!");
  return false;
}

void Z2S_unlockFs() {

  if (saveMutex != nullptr) {
    xSemaphoreGive(saveMutex);
  }
}

/*****************************************************************************/

bool Z2S_initLittleFs(bool allow_format) {

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: init mutex timeout!");
    return false;
  }

  registerShutdownHandlerOnce();

  return ensureMountedLocked(allow_format);
}

/*****************************************************************************/

bool Z2S_formatLittleFs() {

  FsMutexGuard guard(5000);
  if (!guard.locked()) {
    log_e("Z2S LittleFs: format mutex timeout!");
    return false;
  }

  if (s_fs_mounted) {
    LittleFS.end();
    s_fs_mounted        = false;
    s_gateway_dir_ready = false;
  }

  if (!LittleFS.format()) {
    log_e("Z2S LittleFs: format failed!");
    return false;
  }

  return ensureMountedLocked(false);
}

/*****************************************************************************/

static void endLittleFsLocked(TickType_t wait_ticks) {

  // Acquire mutex FIRST so any active write completes cleanly before unmount.
  bool taken = false;
  if (saveMutex != nullptr) {
    taken = (xSemaphoreTake(saveMutex, wait_ticks) == pdTRUE);
    if (!taken) {
      // only the shutdown handler waits a bounded time: the restart goes on,
      // an unmount under a running write would be worse than none
      s_fs_shutdown = true;
      return;
    }
  }

  s_fs_shutdown       = true;
  s_gateway_dir_ready = false;

  if (s_fs_mounted) {
    LittleFS.end();
    s_fs_mounted = false;
  }

  if (taken) {
    xSemaphoreGive(saveMutex);
  }
}

void Z2S_endLittleFs(bool force_end) {

  if (!force_end) {
    // Mutex lifetime is now managed internally by FsMutexGuard.
    // Kept as a no-op for compatibility with legacy call sites.
    return;
  }

  endLittleFsLocked(portMAX_DELAY);
}

/*****************************************************************************/

void Z2S_freezeLittleFs() {

  // Waits for a running Z2S write, then refuses every later Z2S file access
  // (FsMutexGuard / Z2S_lockFs / ensureMountedLocked check s_fs_shutdown).
  // LittleFS stays mounted: the Supla config (Z2S_LittleFsConfig, not gated
  // by s_fs_shutdown) is still saved by SuplaDevice::softRestart(); the
  // unmount happens in the esp_restart() shutdown handler below.
  if (saveMutex != nullptr) {
    xSemaphoreTake(saveMutex, portMAX_DELAY);
  }

  s_fs_shutdown = true;

  if (saveMutex != nullptr) {
    xSemaphoreGive(saveMutex);
  }
}

/*****************************************************************************/

// Runs inside esp_restart(), after SuplaDevice saved its config, for every
// software restart (SuplaDevice softRestart, ESP.restart, esp_restart).
static void z2sLittleFsShutdownHandler() {

  if (s_fs_mounted) {
    endLittleFsLocked(pdMS_TO_TICKS(Z2S_FS_MUTEX_TIMEOUT_MS));
  }
}

static void registerShutdownHandlerOnce() {

  static bool registered = false;
  if (registered) {
    return;
  }
  esp_err_t err = esp_register_shutdown_handler(z2sLittleFsShutdownHandler);
  registered = (err == ESP_OK) || (err == ESP_ERR_INVALID_STATE);
  if (!registered) {
    log_e("Z2S LittleFs: shutdown handler not registered (%d)", (int)err);
  }
}

/*****************************************************************************/

bool Z2S_saveFile(
  const char *z2s_file_name, const uint8_t *z2s_file_data,
  size_t z2s_file_size) {

  if (!z2s_file_name || (z2s_file_size > 0 && !z2s_file_data)) {
    return false;
  }

  log_d("Z2S LittleFs: saving file %s (%u B)",
        z2s_file_name, (unsigned)z2s_file_size);

  char file_name[Z2S_FS_PATH_MAX] = {};
  char tmp_name[Z2S_FS_PATH_MAX]  = {};

  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name) ||
      !buildGatewayPath(tmp_name, sizeof(tmp_name), z2s_file_name, ".tmp")) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout saving \"%s\"!", z2s_file_name);
    return false;
  }

  if (!ensureMountedLocked(false) || !ensureGatewayDirLocked()) {
    return false;
  }

  File file = LittleFS.open(tmp_name, "w");
  if (!file) {
    log_e("Z2S LittleFs: failed to open temp file \"%s\"", tmp_name);
    return false;
  }

  size_t written = 0;
  if (z2s_file_size > 0) {
    written = file.write(z2s_file_data, z2s_file_size);
  }

  file.flush();
  file.close();

  if (written != z2s_file_size) {
    log_e("Z2S LittleFs: short write for \"%s\" (%u/%u B)",
          z2s_file_name, (unsigned)written, (unsigned)z2s_file_size);
    LittleFS.remove(tmp_name);
    return false;
  }

  if (!atomicRenameLocked(tmp_name, file_name)) {
    LittleFS.remove(tmp_name);
    return false;
  }

  return true;
}

/*****************************************************************************/

bool Z2S_saveFilePartsWithCRC(
  const char *z2s_file_name, const Z2S_FsPart *parts, size_t parts_count,
  const char *backup_file_name) {

  if (!z2s_file_name || (parts_count > 0 && !parts)) {
    return false;
  }

  size_t z2s_file_size = 0;
  for (size_t i = 0; i < parts_count; i++) {
    if (parts[i].size > 0 && !parts[i].data) {
      return false;
    }
    z2s_file_size += parts[i].size;
  }

  log_d("Z2S LittleFs: saving CRC file %s (%u B)",
        z2s_file_name, (unsigned)z2s_file_size);

  char file_name[Z2S_FS_PATH_MAX] = {};
  char tmp_name[Z2S_FS_PATH_MAX]  = {};
  char bak_name[Z2S_FS_PATH_MAX]  = {};

  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name) ||
      !buildGatewayPath(tmp_name, sizeof(tmp_name), z2s_file_name, ".tmp")) {
    return false;
  }

  bool has_backup = (backup_file_name != nullptr && backup_file_name[0] != '\0');
  if (has_backup &&
      !buildGatewayPath(bak_name, sizeof(bak_name), backup_file_name)) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout saving CRC file \"%s\"!", z2s_file_name);
    return false;
  }

  if (!ensureMountedLocked(false) || !ensureGatewayDirLocked()) {
    return false;
  }

  uint32_t crc32 = 0xFFFFFFFF;
  for (size_t i = 0; i < parts_count; i++) {
    if (parts[i].size > 0) {
      crc32 = esp_rom_crc32_le(
        crc32, static_cast<const uint8_t *>(parts[i].data), parts[i].size);
    }
  }

  FileHeader hdr = {};
  hdr.magic      = FILE_MAGIC;
  hdr.version    = 1;
  hdr.dataSize   = z2s_file_size;
  hdr.crc32      = crc32;

  // 1. Write complete header + payload to temporary file first.
  File file = LittleFS.open(tmp_name, "w");
  if (!file) {
    log_e("Z2S LittleFs: failed to open temp file \"%s\"", tmp_name);
    return false;
  }

  size_t hdr_written = file.write(reinterpret_cast<const uint8_t *>(&hdr),
                                  sizeof(hdr));
  size_t data_written = 0;
  if (hdr_written == sizeof(hdr)) {
    const bool big       = z2s_file_size > Z2S_FS_BIG_FILE;
    size_t     step_left = Z2S_FS_BIG_STEP;
    bool       ok        = true;
    for (size_t i = 0; ok && i < parts_count; i++) {
      const uint8_t *data = static_cast<const uint8_t *>(parts[i].data);
      size_t         left = parts[i].size;
      while (ok && left > 0) {
        if (big && step_left == 0) {
          // closed during the pause: the file system may be unmounted then
          file.flush();
          file.close();
          Z2S_feedTaskWatchdog();
          if (!guard.pause() || !ensureMountedLocked(false)) {
            // the old file is untouched, the next save overwrites the .tmp
            log_e("Z2S LittleFs: saving \"%s\" interrupted", z2s_file_name);
            return false;
          }
          file = LittleFS.open(tmp_name, "a");
          if (!file || file.size() != sizeof(hdr) + data_written) {
            log_e("Z2S LittleFs: \"%s\" changed while saving", tmp_name);
            if (file) file.close();
            LittleFS.remove(tmp_name);
            return false;
          }
          step_left = Z2S_FS_BIG_STEP;
        }
        const size_t want = (big && left > step_left) ? step_left : left;
        const size_t n    = file.write(data, want);
        data_written += n;
        ok = (n == want);
        data += n;
        left -= n;
        if (big) step_left -= n;
      }
    }
  }

  file.flush();
  file.close();
  if (z2s_file_size > Z2S_FS_BIG_FILE) {
    Z2S_feedTaskWatchdog();
  }

  if (hdr_written != sizeof(hdr) || data_written != z2s_file_size) {
    log_e("Z2S LittleFs: write error for \"%s\" (hdr %u/%u, data %u/%u)",
          z2s_file_name, (unsigned)hdr_written, (unsigned)sizeof(hdr),
          (unsigned)data_written, (unsigned)z2s_file_size);
    LittleFS.remove(tmp_name);
    return false;
  }

  // 2. Rotate existing primary -> backup only AFTER temp file is committed.
  if (has_backup && LittleFS.exists(file_name)) {
    if (!atomicRenameLocked(file_name, bak_name)) {
      log_w("Z2S LittleFs: failed to rotate \"%s\" to \"%s\"",
            z2s_file_name, backup_file_name);
    }
  }

  // 3. Atomically promote temp file -> primary.
  if (!atomicRenameLocked(tmp_name, file_name)) {
    LittleFS.remove(tmp_name);
    return false;
  }

  return true;
}

/*****************************************************************************/

bool Z2S_saveFileWithCRCAndBackup(
  const char *z2s_file_name, const uint8_t *z2s_file_data,
  size_t z2s_file_size, const char *backup_file_name) {

  if (z2s_file_size > 0 && !z2s_file_data) {
    return false;
  }
  const Z2S_FsPart part = {z2s_file_data, z2s_file_size};
  return Z2S_saveFilePartsWithCRC(z2s_file_name, &part, 1, backup_file_name);
}

/*****************************************************************************/

bool Z2S_saveFileWithCRC(
  const char *z2s_file_name, const uint8_t *z2s_file_data,
  size_t z2s_file_size) {

  return Z2S_saveFileWithCRCAndBackup(
    z2s_file_name, z2s_file_data, z2s_file_size, nullptr);
}

/*****************************************************************************/

Z2S_FsLoadResult Z2S_loadFileEx(
  const char *z2s_file_name, uint8_t *z2s_file_data, size_t z2s_file_size) {

  if (!z2s_file_name || (z2s_file_size > 0 && !z2s_file_data)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout loading \"%s\"!", z2s_file_name);
    return Z2S_FsLoadResult::MUTEX_TIMEOUT;
  }

  if (!ensureMountedLocked(false)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  if (!LittleFS.exists(file_name)) {
    return Z2S_FsLoadResult::NOT_FOUND;
  }

  File file = LittleFS.open(file_name, "r");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\" for read", z2s_file_name);
    return Z2S_FsLoadResult::IO_ERROR;
  }

  size_t file_size = file.size();
  if (file_size != z2s_file_size) {
    log_e("Z2S LittleFs: invalid size for \"%s\" (on disk: %u, expected: %u)",
          z2s_file_name, (unsigned)file_size, (unsigned)z2s_file_size);
    file.close();
    return Z2S_FsLoadResult::CORRUPT;
  }

  size_t bytes_read = 0;
  if (file_size > 0) {
    bytes_read = file.read(z2s_file_data, file_size);
  }
  file.close();

  if (bytes_read != file_size) {
    log_e("Z2S LittleFs: short read for \"%s\" (%u/%u B)",
          z2s_file_name, (unsigned)bytes_read, (unsigned)file_size);
    return Z2S_FsLoadResult::IO_ERROR;
  }

  return Z2S_FsLoadResult::OK;
}

/*****************************************************************************/

bool Z2S_loadFile(
  const char *z2s_file_name, uint8_t *z2s_file_data, size_t z2s_file_size) {

  return Z2S_loadFileEx(z2s_file_name, z2s_file_data, z2s_file_size) ==
         Z2S_FsLoadResult::OK;
}

/*****************************************************************************/

bool Z2S_validateFileWithCRC(const char *z2s_file_name) {

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout validating \"%s\"!", z2s_file_name);
    return false;
  }

  if (!ensureMountedLocked(false) || !LittleFS.exists(file_name)) {
    return false;
  }

  File file = LittleFS.open(file_name, "r");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\" for validation", z2s_file_name);
    return false;
  }

  FileHeader hdr = {};
  if (file.read(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
    log_e("Z2S LittleFs: failed reading header for \"%s\"", z2s_file_name);
    file.close();
    return false;
  }

  if (hdr.magic != FILE_MAGIC ||
      file.size() != sizeof(FileHeader) + hdr.dataSize) {
    log_e("Z2S LittleFs: invalid header/size for \"%s\"", z2s_file_name);
    file.close();
    return false;
  }

  uint32_t crc32 = 0xFFFFFFFF;
  uint8_t  buf[256];
  size_t   total_read = 0;

  while (file.available()) {
    size_t n = file.read(buf, sizeof(buf));
    if (n == 0) {
      break;
    }
    crc32 = esp_rom_crc32_le(crc32, buf, n);
    total_read += n;
  }

  file.close();
  return (total_read == hdr.dataSize) && (crc32 == hdr.crc32);
}

/*****************************************************************************/

Z2S_FsLoadResult Z2S_loadFileWithCRCEx(
  const char *z2s_file_name, uint8_t *z2s_file_data, size_t z2s_file_size) {

  if (!z2s_file_name || (z2s_file_size > 0 && !z2s_file_data)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout loading CRC file \"%s\"!", z2s_file_name);
    return Z2S_FsLoadResult::MUTEX_TIMEOUT;
  }

  if (!ensureMountedLocked(false)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  if (!LittleFS.exists(file_name)) {
    return Z2S_FsLoadResult::NOT_FOUND;
  }

  File file = LittleFS.open(file_name, "r");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\" for read", z2s_file_name);
    return Z2S_FsLoadResult::IO_ERROR;
  }

  size_t disk_size = file.size();
  if (disk_size < sizeof(FileHeader)) {
    log_e("Z2S LittleFs: truncated file \"%s\" (%u B)",
          z2s_file_name, (unsigned)disk_size);
    file.close();
    return Z2S_FsLoadResult::CORRUPT;
  }

  FileHeader hdr = {};
  if (file.read(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
    log_e("Z2S LittleFs: error reading header for \"%s\"", z2s_file_name);
    file.close();
    return Z2S_FsLoadResult::IO_ERROR;
  }

  if (hdr.magic != FILE_MAGIC) {
    log_e("Z2S LittleFs: invalid magic (0x%08lX) for \"%s\"",
          (unsigned long)hdr.magic, z2s_file_name);
    file.close();
    return Z2S_FsLoadResult::CORRUPT;
  }

  if (hdr.dataSize != z2s_file_size ||
      disk_size != sizeof(FileHeader) + hdr.dataSize) {
    log_e("Z2S LittleFs: size mismatch for \"%s\" (hdr=%u, req=%u, disk=%u)",
          z2s_file_name, (unsigned)hdr.dataSize,
          (unsigned)z2s_file_size, (unsigned)disk_size);
    file.close();
    return Z2S_FsLoadResult::CORRUPT;
  }

  size_t bytes_read = 0;
  if (hdr.dataSize > 0) {
    bytes_read = file.read(z2s_file_data, hdr.dataSize);
  }
  file.close();

  if (bytes_read != hdr.dataSize) {
    log_e("Z2S LittleFs: error reading data from \"%s\" (%u/%u B)",
          z2s_file_name, (unsigned)bytes_read, (unsigned)hdr.dataSize);
    return Z2S_FsLoadResult::CORRUPT;
  }

  uint32_t crc32 = 0xFFFFFFFF;
  if (hdr.dataSize > 0) {
    crc32 = esp_rom_crc32_le(crc32, z2s_file_data, hdr.dataSize);
  }

  if (crc32 != hdr.crc32) {
    log_e("Z2S LittleFs: CRC mismatch for \"%s\" (calc=0x%08lX, hdr=0x%08lX)",
          z2s_file_name, (unsigned long)crc32, (unsigned long)hdr.crc32);
    return Z2S_FsLoadResult::CORRUPT;
  }

  return Z2S_FsLoadResult::OK;
}

/*****************************************************************************/

bool Z2S_loadFileWithCRC(
  const char *z2s_file_name, uint8_t *z2s_file_data, size_t z2s_file_size) {

  return Z2S_loadFileWithCRCEx(z2s_file_name, z2s_file_data, z2s_file_size) ==
         Z2S_FsLoadResult::OK;
}

/*****************************************************************************/

size_t Z2S_getFileSizeWithCRC(
  const char *z2s_file_name, Z2S_FsLoadResult *status) {

  auto set_status = [&](Z2S_FsLoadResult res) {
    if (status) {
      *status = res;
    }
  };

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    set_status(Z2S_FsLoadResult::IO_ERROR);
    return 0;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout getting CRC size for \"%s\"!",
          z2s_file_name);
    set_status(Z2S_FsLoadResult::MUTEX_TIMEOUT);
    return 0;
  }

  if (!ensureMountedLocked(false)) {
    set_status(Z2S_FsLoadResult::IO_ERROR);
    return 0;
  }

  if (!LittleFS.exists(file_name)) {
    set_status(Z2S_FsLoadResult::NOT_FOUND);
    return 0;
  }

  File file = LittleFS.open(file_name, "r");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\" for read", z2s_file_name);
    set_status(Z2S_FsLoadResult::IO_ERROR);
    return 0;
  }

  size_t disk_size = file.size();
  FileHeader hdr   = {};

  if (disk_size < sizeof(FileHeader) ||
      file.read(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
    log_e("Z2S LittleFs: error reading header for \"%s\"", z2s_file_name);
    file.close();
    set_status(Z2S_FsLoadResult::CORRUPT);
    return 0;
  }

  file.close();

  if (hdr.magic != FILE_MAGIC ||
      disk_size != sizeof(FileHeader) + hdr.dataSize) {
    log_e("Z2S LittleFs: invalid header/size for \"%s\"", z2s_file_name);
    set_status(Z2S_FsLoadResult::CORRUPT);
    return 0;
  }

  set_status(Z2S_FsLoadResult::OK);
  return hdr.dataSize;
}

/*****************************************************************************/

size_t Z2S_loadBufferFromFile(
  const char *z2s_file_name, size_t z2s_file_offset, size_t z2s_buffer_size,
  uint8_t *z2s_buffer_data) {

  if (!z2s_file_name || !z2s_buffer_data || z2s_buffer_size == 0) {
    return 0;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout reading buffer from \"%s\"!",
          z2s_file_name);
    return 0;
  }

  if (!ensureMountedLocked(false) || !LittleFS.exists(z2s_file_name)) {
    return 0;
  }

  File file = LittleFS.open(z2s_file_name, "r");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\" for read", z2s_file_name);
    return 0;
  }

  size_t file_size = file.size();
  if (z2s_file_offset >= file_size) {
    log_e("Z2S LittleFs: offset %u exceeds file size %u for \"%s\"",
          (unsigned)z2s_file_offset, (unsigned)file_size, z2s_file_name);
    file.close();
    return 0;
  }

  size_t bytes_read = 0;
  if (file.seek(z2s_file_offset, SeekSet)) {
    bytes_read = file.read(z2s_buffer_data, z2s_buffer_size);
  } else {
    log_e("Z2S LittleFs: seek failed at %u for \"%s\"",
          (unsigned)z2s_file_offset, z2s_file_name);
  }

  file.close();
  return bytes_read;
}

/*****************************************************************************/

bool Z2S_appendFile(
  const char *z2s_file_name, const uint8_t *z2s_data, size_t z2s_size,
  bool first) {

  if (!z2s_file_name || !z2s_data || z2s_size == 0) {
    return false;
  }

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout appending to \"%s\"!", z2s_file_name);
    return false;
  }

  if (!ensureMountedLocked(false) || !ensureGatewayDirLocked()) {
    return false;
  }

  File file = LittleFS.open(file_name, first ? "w" : "a");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\" for append", file_name);
    return false;
  }

  const size_t written = file.write(z2s_data, z2s_size);
  file.flush();
  file.close();

  if (written != z2s_size) {
    log_e("Z2S LittleFs: short write for \"%s\" (%u/%u B)",
          z2s_file_name, (unsigned)written, (unsigned)z2s_size);
    return false;
  }
  return true;
}

/*****************************************************************************/

bool Z2S_deleteFile(const char *z2s_file_name) {

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout deleting \"%s\"!", z2s_file_name);
    return false;
  }

  if (!ensureMountedLocked(false)) {
    return false;
  }

  if (!LittleFS.exists(file_name)) {
    return false;
  }

  bool result = LittleFS.remove(file_name);
  if (!result) {
    log_e("Z2S LittleFs: failed to remove \"%s\"", z2s_file_name);
  }
  return result;
}

/*****************************************************************************/

bool Z2S_renameFile(const char *z2s_file_name, const char *z2s_new_file_name) {

  char file_name[Z2S_FS_PATH_MAX]     = {};
  char new_file_name[Z2S_FS_PATH_MAX] = {};

  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name) ||
      !buildGatewayPath(new_file_name, sizeof(new_file_name), z2s_new_file_name)) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout renaming \"%s\"!", z2s_file_name);
    return false;
  }

  if (!ensureMountedLocked(false)) {
    return false;
  }

  return atomicRenameLocked(file_name, new_file_name);
}

/*****************************************************************************/

int Z2S_getFileSize(const char *z2s_file_name, bool init_fs, bool full_path) {

  (void)init_fs;

  if (!z2s_file_name || z2s_file_name[0] == '\0') {
    return 0;
  }

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (full_path) {
    int n = snprintf(file_name, sizeof(file_name), "%s", z2s_file_name);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(file_name)) {
      return 0;
    }
  } else if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return 0;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout getting size of \"%s\"!", file_name);
    return 0;
  }

  if (!ensureMountedLocked(false) || !LittleFS.exists(file_name)) {
    return 0;
  }

  File file = LittleFS.open(file_name, "r");
  if (!file) {
    log_e("Z2S LittleFs: failed to open \"%s\"", file_name);
    return 0;
  }

  int file_size = static_cast<int>(file.size());
  file.close();
  return file_size;
}

/*****************************************************************************/

int8_t Z2S_fileExists(const char *z2s_file_name, bool full_path) {

  if (!z2s_file_name || z2s_file_name[0] == '\0') {
    return -1;
  }

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (full_path) {
    int n = snprintf(file_name, sizeof(file_name), "%s", z2s_file_name);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(file_name)) {
      return -1;
    }
  } else if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return -1;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    return -1;
  }

  if (!ensureMountedLocked(false)) {
    return -1;
  }

  return LittleFS.exists(file_name) ? 1 : 0;
}
/*****************************************************************************/
// Streaming CRC files (see z2s_little_fs.h)

namespace {
struct StreamWriteCtx {
  File     *file;
  uint32_t  crc;
  size_t    size;
};

bool streamWrite(void *wctx, const void *data, size_t len) {
  StreamWriteCtx *w = static_cast<StreamWriteCtx *>(wctx);
  if (len == 0) return true;
  if (w->file->write(static_cast<const uint8_t *>(data), len) != len) {
    return false;
  }
  w->crc   = esp_rom_crc32_le(w->crc, static_cast<const uint8_t *>(data), len);
  w->size += len;
  return true;
}

struct StreamReadCtx {
  File  *file;
  size_t left;
};

size_t streamRead(void *rctx, void *buf, size_t cap) {
  StreamReadCtx *r = static_cast<StreamReadCtx *>(rctx);
  if (r->left == 0 || cap == 0) return 0;
  size_t n = r->file->read(static_cast<uint8_t *>(buf),
                           cap < r->left ? cap : r->left);
  r->left -= n;
  return n;
}
}  // namespace

bool Z2S_saveFileWithCRCStream(
  const char *z2s_file_name, Z2S_FsProducer producer, void *ctx) {

  if (!z2s_file_name || !producer) return false;

  char file_name[Z2S_FS_PATH_MAX] = {};
  char tmp_name[Z2S_FS_PATH_MAX]  = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name) ||
      !buildGatewayPath(tmp_name, sizeof(tmp_name), z2s_file_name, ".tmp")) {
    return false;
  }

  FsMutexGuard guard;
  if (!guard.locked()) {
    log_e("Z2S LittleFs: mutex timeout saving stream \"%s\"!", z2s_file_name);
    return false;
  }
  if (!ensureMountedLocked(false) || !ensureGatewayDirLocked()) {
    return false;
  }

  File file = LittleFS.open(tmp_name, "w");
  if (!file) {
    log_e("Z2S LittleFs: failed to open temp file \"%s\"", tmp_name);
    return false;
  }

  FileHeader hdr = {};
  hdr.magic   = FILE_MAGIC;
  hdr.version = 1;
  bool ok = file.write(reinterpret_cast<const uint8_t *>(&hdr), sizeof(hdr)) ==
            sizeof(hdr);

  StreamWriteCtx w = {&file, 0xFFFFFFFF, 0};
  if (ok) ok = producer(ctx, streamWrite, &w);

  if (ok) {
    hdr.dataSize = w.size;
    hdr.crc32    = w.crc;
    ok = file.seek(0) &&
         file.write(reinterpret_cast<const uint8_t *>(&hdr), sizeof(hdr)) ==
             sizeof(hdr);
  }
  file.flush();
  file.close();

  if (!ok) {
    log_w("Z2S LittleFs: stream save of \"%s\" failed", z2s_file_name);
    LittleFS.remove(tmp_name);
    return false;
  }
  if (!atomicRenameLocked(tmp_name, file_name)) {
    LittleFS.remove(tmp_name);
    return false;
  }
  return true;
}

Z2S_FsLoadResult Z2S_loadFileWithCRCStream(
  const char *z2s_file_name, Z2S_FsConsumer consumer, void *ctx) {

  if (!z2s_file_name || !consumer) return Z2S_FsLoadResult::IO_ERROR;

  char file_name[Z2S_FS_PATH_MAX] = {};
  if (!buildGatewayPath(file_name, sizeof(file_name), z2s_file_name)) {
    return Z2S_FsLoadResult::IO_ERROR;
  }

  FsMutexGuard guard;
  if (!guard.locked()) return Z2S_FsLoadResult::MUTEX_TIMEOUT;
  if (!ensureMountedLocked(false)) return Z2S_FsLoadResult::IO_ERROR;
  if (!LittleFS.exists(file_name)) return Z2S_FsLoadResult::NOT_FOUND;

  File file = LittleFS.open(file_name, "r");
  if (!file) return Z2S_FsLoadResult::IO_ERROR;

  FileHeader hdr = {};
  if (file.read(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr) ||
      hdr.magic != FILE_MAGIC ||
      file.size() != sizeof(FileHeader) + hdr.dataSize) {
    file.close();
    return Z2S_FsLoadResult::CORRUPT;
  }

  // Pass 1: CRC only, so the consumer never sees damaged data
  uint32_t crc  = 0xFFFFFFFF;
  size_t   left = hdr.dataSize;
  uint8_t  buf[256];
  while (left > 0) {
    size_t n = file.read(buf, left < sizeof(buf) ? left : sizeof(buf));
    if (n == 0) break;
    crc   = esp_rom_crc32_le(crc, buf, n);
    left -= n;
  }
  if (left != 0 || crc != hdr.crc32) {
    file.close();
    return Z2S_FsLoadResult::CORRUPT;
  }

  // Pass 2: hand the payload to the consumer
  if (!file.seek(sizeof(FileHeader))) {
    file.close();
    return Z2S_FsLoadResult::IO_ERROR;
  }
  StreamReadCtx r = {&file, hdr.dataSize};
  bool ok = consumer(ctx, streamRead, &r, hdr.dataSize);
  file.close();
  return ok ? Z2S_FsLoadResult::OK : Z2S_FsLoadResult::CORRUPT;
}
