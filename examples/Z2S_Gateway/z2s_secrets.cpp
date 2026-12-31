#include "z2s_secrets.h"

#if Z2S_ENABLE_LUA

#include <stdlib.h>
#include <string.h>
#if CONFIG_SPIRAM
#include <Arduino.h>
#include <mutex>
#endif

#include <z2s_little_fs.h>

#include "z2s_secrets_core.h"

using namespace z2s_secrets;

namespace {

constexpr const char *KEYS_FILE = "lua_keys.z2s";

char *loadFile(size_t &len, const char **error) {
  *error = nullptr;
  len = 0;
  const int8_t there = Z2S_fileExists(KEYS_FILE);
  if (there == 0) return nullptr;

  const size_t size = there > 0 ? Z2S_getFileSizeWithCRC(KEYS_FILE) : 0;
  char *text = size && size <= FILE_MAX ? static_cast<char *>(malloc(size)) : nullptr;
  if (!text || !Z2S_loadFileWithCRC(KEYS_FILE, reinterpret_cast<uint8_t *>(text), size)) {
    Z2S_wipeFree(text, text ? size : 0);
    *error = "can't read the stored keys";
    return nullptr;
  }
  len = size;
  return text;
}

#if CONFIG_SPIRAM
std::mutex s_mutex;              // web server's task and HTTP task
#define KEYS_LOCK() std::lock_guard<std::mutex> keys_lock(s_mutex)

// The whole file with new tokens that the flash did not take. While it is
// there, it counts, not the file.
char    *s_unsaved = nullptr;
size_t   s_unsaved_len = 0;
uint32_t s_try_ms = 0;
constexpr uint32_t RETRY_MS = 60000;

void dropUnsaved() {
  Z2S_wipeFree(s_unsaved, s_unsaved_len);
  s_unsaved = nullptr;
  s_unsaved_len = 0;
}

// Writes the file and reads it back
bool writeChecked(const char *text, size_t len) {
  if (!Z2S_saveFileWithCRC(KEYS_FILE, reinterpret_cast<const uint8_t *>(text), len)) return false;
  size_t n = 0;
  const char *err = nullptr;
  char *back = loadFile(n, &err);
  const bool same = back && n == len && !memcmp(back, text, len);
  Z2S_wipeFree(back, n);
  return same;
}

void writeUnsaved() {
  s_try_ms = millis();
  if (writeChecked(s_unsaved, s_unsaved_len)) dropUnsaved();
}

char *load(size_t &len, const char **error) {
  if (s_unsaved && millis() - s_try_ms >= RETRY_MS) writeUnsaved();
  if (!s_unsaved) return loadFile(len, error);
  len = 0;
  *error = nullptr;
  char *text = static_cast<char *>(malloc(s_unsaved_len));
  if (!text) { *error = "not enough free gateway memory"; return nullptr; }
  len = s_unsaved_len;
  memcpy(text, s_unsaved, len);
  return text;
}
#else
#define KEYS_LOCK()
inline void dropUnsaved() {}
inline char *load(size_t &len, const char **error) { return loadFile(len, error); }
#endif

// Writes the file without the line of 'name' and with 'line' (may be empty)
// at the end.
const char *rewrite(const char *name, const char *line, size_t line_len) {
  KEYS_LOCK();
  size_t len = 0;
  const char *err = nullptr;
  char *old = load(len, &err);
  if (err) return err;

  const size_t name_len = strlen(name);
  const size_t cap = len + line_len + 1;
  char *text = static_cast<char *>(malloc(cap));
  if (!text) {
    Z2S_wipeFree(old, len);
    return "not enough free gateway memory";
  }
  size_t n = 0, keys = 0;
  bool found = false;
  Entry e;
  for (size_t pos = 0; old && entryAt(old, len, pos, e); pos += e.line_len) {
    if (e.name_len == name_len && !memcmp(e.name, name, name_len)) { found = true; continue; }
    memcpy(text + n, old + pos, e.line_len);
    n += e.line_len;
    keys++;
  }
  Z2S_wipeFree(old, len);
  memcpy(text + n, line, line_len);
  n += line_len;

  if (!line_len && !found)             err = "no key with this name";
  else if (line_len && keys >= MAX_KEYS) err = "too many keys";
  else if (n > FILE_MAX)               err = "all keys together are too long";
  else if (n == 0) { if (!Z2S_deleteFile(KEYS_FILE)) err = "the file system refused"; }
  else if (!Z2S_saveFileWithCRC(KEYS_FILE, reinterpret_cast<const uint8_t *>(text), n))
    err = "the file system refused";
  if (!err) dropUnsaved();
  Z2S_wipeFree(text, cap);
  return err;
}

}  // namespace

void Z2S_wipeFree(char *p, size_t n) {
  if (!p) return;
  volatile char *v = p;
  while (n--) *v++ = 0;
  free(p);
}

char *Z2S_secretsLoad(size_t &len, const char **error) {
  KEYS_LOCK();
  return load(len, error);
}

#if CONFIG_SPIRAM
const char *Z2S_secretsUpdate(const char *host, const NewValue *items, size_t n,
                              const char *base, size_t base_len, char *work) {
  KEYS_LOCK();
  size_t len = 0, out_len = 0;
  const char *err = nullptr, *bad = "";
  char *now = load(len, &err);        // the user may have changed a key meanwhile
  const Expand e = err ? replaceValues(base, base_len, host, items, n, work, FILE_MAX, out_len, bad)
                       : replaceValues(now, len, host, items, n, work, FILE_MAX, out_len, bad);
  const bool same = now && len == out_len && !memcmp(now, work, len);
  Z2S_wipeFree(now, len);
  switch (e) {
    case Expand::OK:         break;
    case Expand::NO_KEY:     return "a key was deleted meanwhile";
    case Expand::OTHER_HOST: return "a key got another host meanwhile";
    default:                 return "all keys together are too long";
  }
  if (same && !s_unsaved) return nullptr;   // the same tokens again
  if (writeChecked(work, out_len) || writeChecked(work, out_len)) {
    dropUnsaved();
    return nullptr;
  }
  // The server has most likely made the old tokens invalid: keep the new ones
  char *keep = static_cast<char *>(malloc(out_len));
  if (!keep) return "the file system refused";
  memcpy(keep, work, out_len);
  dropUnsaved();
  s_unsaved = keep;
  s_unsaved_len = out_len;
  s_try_ms = millis();
  return "the file system refused, the new keys are only in RAM";
}

void Z2S_secretsFlush() {
  KEYS_LOCK();
  if (s_unsaved) writeUnsaved();
}
#endif

const char *Z2S_secretSave(const char *name, const char *host, const char *value) {
  const size_t nl = strlen(name), hl = strlen(host), vl = strlen(value);
  if (!nameOk(name, nl)) return "the name must have 1-24 letters, digits, - or _";
  if (!hostOk(host, hl)) return "the host must be a name like api.example.com, without https:// and path";
  if (!valueOk(value, vl)) return "the key must have 1-512 characters, no line breaks or special letters";

  const size_t n = nl + hl + vl + 3;
  char *line = static_cast<char *>(malloc(n));
  if (!line) return "not enough free gateway memory";
  char *p = line;
  memcpy(p, name, nl);  p += nl; *p++ = '\t';
  memcpy(p, host, hl);  p += hl; *p++ = '\t';
  memcpy(p, value, vl); p += vl; *p++ = '\n';
  const char *err = rewrite(name, line, n);
  Z2S_wipeFree(line, n);
  return err;
}

const char *Z2S_secretDelete(const char *name) {
  if (name) return rewrite(name, "", 0);
  // all of them, also when the file can't be read
  KEYS_LOCK();
  dropUnsaved();
  if (Z2S_fileExists(KEYS_FILE) == 0 || Z2S_deleteFile(KEYS_FILE)) return nullptr;
  return "the file system refused";
}

#endif  // Z2S_ENABLE_LUA
