#include "z2s_secrets.h"

#if Z2S_ENABLE_LUA

#include <stdlib.h>
#include <string.h>

#include <z2s_little_fs.h>

#include "z2s_secrets_core.h"

using namespace z2s_secrets;

namespace {

constexpr const char *KEYS_FILE = "lua_keys.z2s";

// Writes the file without the line of 'name' and with 'line' (may be empty)
// at the end. Only the web server's task gets here.
const char *rewrite(const char *name, const char *line, size_t line_len) {
  size_t len = 0;
  const char *err = nullptr;
  char *old = Z2S_secretsLoad(len, &err);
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
  else if (n > FILE_MAX)               err = "all keys together are longer than 4 KB";
  else if (n == 0) { if (!Z2S_deleteFile(KEYS_FILE)) err = "the file system refused"; }
  else if (!Z2S_saveFileWithCRC(KEYS_FILE, reinterpret_cast<const uint8_t *>(text), n))
    err = "the file system refused";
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
  if (Z2S_fileExists(KEYS_FILE) == 0 || Z2S_deleteFile(KEYS_FILE)) return nullptr;
  return "the file system refused";
}

#endif  // Z2S_ENABLE_LUA
