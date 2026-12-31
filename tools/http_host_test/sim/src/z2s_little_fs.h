#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
// Host stand-in: files in memory
inline std::map<std::string, std::string> g_files;
inline bool g_fs_broken = false;
inline int  g_fs_refuse = 0;      // that many writes fail
inline int  g_fs_garble = 0;      // that many writes store something else
inline int  g_fs_writes = 0;
inline int8_t Z2S_fileExists(const char *n, bool = false) {
  return g_fs_broken ? -1 : (int8_t)g_files.count(n);
}
inline size_t Z2S_getFileSizeWithCRC(const char *n) { return g_files.count(n) ? g_files[n].size() : 0; }
inline bool Z2S_loadFileWithCRC(const char *n, uint8_t *d, size_t s) {
  if (!g_files.count(n) || g_files[n].size() != s) return false;
  memcpy(d, g_files[n].data(), s);
  return true;
}
inline bool Z2S_saveFileWithCRC(const char *n, const uint8_t *d, size_t s) {
  g_fs_writes++;
  if (g_fs_refuse) { g_fs_refuse--; return false; }
  g_files[n].assign((const char *)d, s);
  if (g_fs_garble) { g_fs_garble--; g_files[n][0] ^= 1; }
  return true;
}
inline bool Z2S_deleteFile(const char *n) { return g_files.erase(n) == 1; }
