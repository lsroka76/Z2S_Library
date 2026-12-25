#pragma once
// LittleFS in RAM. As on flash, a written file only counts once it is flushed
// or closed, and rename replaces the target in one step. g_cut = N: the power
// fails at the Nth change from now (PowerCut is thrown, nothing more is stored).
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct PowerCut {};
typedef std::vector<uint8_t> Bytes;
inline std::map<std::string, Bytes> g_files;
inline size_t g_total   = 4 * 1024 * 1024;
inline long   g_cut     = -1;
inline long   g_changes = 0;
inline bool   g_dead    = false;

inline void change() {
  if (g_dead) throw PowerCut{};
  ++g_changes;
  if (g_cut > 0 && --g_cut == 0) { g_dead = true; throw PowerCut{}; }
}
inline size_t fsUsed() {
  size_t n = 8192;
  for (auto& f : g_files) n += (f.second.size() + 4095) / 4096 * 4096;
  return n;
}

enum SeekMode { SeekSet = 0 };
class File {
  struct H { std::string path; Bytes data; size_t pos = 0; bool write = false, dirty = false; };
  std::shared_ptr<H> h;
 public:
  File() = default;
  File(const std::string& p, const char* mode) {
    const bool rd = mode[0] == 'r';
    auto it = g_files.find(p);
    if (rd && it == g_files.end()) return;
    h = std::make_shared<H>();
    h->path = p;
    if (it != g_files.end() && mode[0] != 'w') h->data = it->second;
    if (mode[0] == 'a') h->pos = h->data.size();
    h->write = !rd;
    if (!rd && it == g_files.end()) { change(); g_files[p] = {}; }
    h->dirty = mode[0] == 'w';
  }
  explicit operator bool() const { return static_cast<bool>(h); }
  size_t size() { return h->data.size(); }
  int available() { return static_cast<int>(h->data.size() - h->pos); }
  size_t read(uint8_t* b, size_t n) {
    n = std::min(n, h->data.size() - h->pos);
    if (n) memcpy(b, h->data.data() + h->pos, n);
    h->pos += n;
    return n;
  }
  size_t write(const uint8_t* b, size_t n) {
    change();
    size_t others = fsUsed() - (g_files[h->path].size() + 4095) / 4096 * 4096;
    if (others + h->pos + n > g_total) return 0;          // full
    if (h->data.size() < h->pos + n) h->data.resize(h->pos + n);
    memcpy(h->data.data() + h->pos, b, n);
    h->pos += n;
    h->dirty = true;
    return n;
  }
  bool seek(size_t p, SeekMode = SeekSet) { h->pos = p; return p <= h->data.size(); }
  void flush() {
    if (h->write && h->dirty) { change(); g_files[h->path] = h->data; h->dirty = false; }
  }
  void close() { flush(); h.reset(); }
};

struct FakeLittleFS {
  bool begin(bool) { return true; }
  bool format() { g_files.clear(); return true; }
  void end() {}
  bool exists(const char* p) { return g_files.count(p) || !strcmp(p, "/z2s_gateway"); }
  bool mkdir(const char*) { return true; }
  File open(const char* p, const char* m) { return File(p, m); }
  bool remove(const char* p) {
    if (!g_files.count(p)) return false;
    change();
    return g_files.erase(p) > 0;
  }
  bool rename(const char* a, const char* b) {
    if (!g_files.count(a)) return false;
    change();
    g_files[b] = g_files[a];
    g_files.erase(a);
    return true;
  }
  size_t totalBytes() { return g_total; }
  size_t usedBytes() { return fsUsed(); }
};
inline FakeLittleFS LittleFS;
