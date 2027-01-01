#pragma once
#include <cstdint>
#include <map>
#include <string>
inline std::map<std::string, int> g_nvs;
struct Preferences {
  bool begin(const char*, bool) { return true; }
  void end() {}
  int  get(const char* k, int d) { auto i = g_nvs.find(k); return i == g_nvs.end() ? d : i->second; }
  bool getBool(const char* k, bool d) { return get(k, d); }
  uint16_t getUShort(const char* k, uint16_t d) { return get(k, d); }
  void putBool(const char* k, bool v) { g_nvs[k] = v; }
  void putUShort(const char* k, uint16_t v) { g_nvs[k] = v; }
};
