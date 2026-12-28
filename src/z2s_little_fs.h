#ifndef Z2S_LITTLE_FS_H_
#define Z2S_LITTLE_FS_H_

#include <stddef.h>
#include <stdint.h>

/*****************************************************************************/

enum class Z2S_FsLoadResult : uint8_t {
  OK = 0,
  NOT_FOUND,
  CORRUPT,
  IO_ERROR,
  MUTEX_TIMEOUT
};

/*****************************************************************************/

bool Z2S_initLittleFs(bool allow_format = false);

bool Z2S_formatLittleFs();

/*****************************************************************************/

void Z2S_endLittleFs(bool force_end = false);

// Software restart: block Z2S file I/O but keep LittleFS mounted, so that
// SuplaDevice can still save its config in softRestart(). LittleFS is then
// unmounted by an esp_restart() shutdown handler (registered by
// Z2S_initLittleFs).
void Z2S_freezeLittleFs();

bool Z2S_lockFs(uint32_t timeout_ms = 2000);
void Z2S_unlockFs();

/*****************************************************************************/

bool Z2S_saveFile(
  const char *z2s_file_name, const uint8_t *z2s_file_data,
  size_t z2s_file_size);

/*****************************************************************************/

bool Z2S_loadFile(
  const char *z2s_file_name, uint8_t *z2s_file_data,
  size_t z2s_file_size);

Z2S_FsLoadResult Z2S_loadFileEx(
  const char *z2s_file_name, uint8_t *z2s_file_data,
  size_t z2s_file_size);

/*****************************************************************************/

bool Z2S_validateFileWithCRC(const char *z2s_file_name);

/*****************************************************************************/

bool Z2S_saveFileWithCRC(
  const char *z2s_file_name, const uint8_t *z2s_file_data,
  size_t z2s_file_size);

bool Z2S_saveFileWithCRCAndBackup(
  const char *z2s_file_name, const uint8_t *z2s_file_data,
  size_t z2s_file_size, const char *backup_file_name);

// The same file, put together from several pieces in RAM (a header and a long
// text, for example), so they don't have to be copied into one buffer first.
// A file over 64 KB (here and in the two functions above) is written in steps
// of 32 KB that let others use the file system in between; two tasks must not
// save the same big file at the same time.
struct Z2S_FsPart {
  const void *data;
  size_t      size;
};
bool Z2S_saveFilePartsWithCRC(
  const char *z2s_file_name, const Z2S_FsPart *parts, size_t parts_count,
  const char *backup_file_name = nullptr);

/*****************************************************************************/

bool Z2S_loadFileWithCRC(
  const char *z2s_file_name, uint8_t *z2s_file_data,
  size_t z2s_file_size);

Z2S_FsLoadResult Z2S_loadFileWithCRCEx(
  const char *z2s_file_name, uint8_t *z2s_file_data,
  size_t z2s_file_size);

/*****************************************************************************/

size_t Z2S_getFileSizeWithCRC(
  const char *z2s_file_name, Z2S_FsLoadResult *status = nullptr);

/*****************************************************************************/

size_t Z2S_loadBufferFromFile(
  const char *z2s_file_name, size_t z2s_file_offset,
  size_t z2s_buffer_size, uint8_t *z2s_buffer_data);

/*****************************************************************************/

// Raw append without a header, for big files written in small pieces: every
// call opens, writes and closes, so others get the FS mutex in between.
// first = start the file again. Write to a temporary name and finish with
// Z2S_renameFile().
bool Z2S_appendFile(
  const char *z2s_file_name, const uint8_t *z2s_data, size_t z2s_size,
  bool first);

/*****************************************************************************/

bool Z2S_deleteFile(const char *z2s_file_name);

/*****************************************************************************/

bool Z2S_renameFile(const char *z2s_file_name, const char *z2s_new_file_name);

/*****************************************************************************/

int Z2S_getFileSize(
  const char *z2s_file_name, bool init_fs = true, bool full_path = false);

// Returns: 1 = exists, 0 = does not exist, -1 = FS/mutex error
int8_t Z2S_fileExists(const char *z2s_file_name, bool full_path = false);

/*****************************************************************************/

/*****************************************************************************/
// Streaming variants of the CRC files (same on-disk format as
// Z2S_saveFileWithCRC), for generated data that should not need one big RAM
// buffer (Lua bytecode cache).
//
// Save: 'producer' is called once and pushes the payload in pieces through
// write(wctx, data, len) (returns false on a write error). The file is
// written to <name>.tmp, its header patched with size + CRC, then renamed.
typedef bool (*Z2S_FsWriteFn)(void *wctx, const void *data, size_t len);
typedef bool (*Z2S_FsProducer)(void *ctx, Z2S_FsWriteFn write, void *wctx);
bool Z2S_saveFileWithCRCStream(
  const char *z2s_file_name, Z2S_FsProducer producer, void *ctx);

// Load: checks size + CRC in a first pass (256 B buffer), then calls
// 'consumer' once; it pulls the payload with read(rctx, buf, cap), which
// returns the bytes read (0 = end). The FS mutex is held during the call.
typedef size_t (*Z2S_FsReadFn)(void *rctx, void *buf, size_t cap);
typedef bool (*Z2S_FsConsumer)(void *ctx, Z2S_FsReadFn read, void *rctx,
                               size_t payload_size);
Z2S_FsLoadResult Z2S_loadFileWithCRCStream(
  const char *z2s_file_name, Z2S_FsConsumer consumer, void *ctx);

/*****************************************************************************/

#endif // Z2S_LITTLE_FS_H_