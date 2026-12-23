#pragma once
#include <map>
#include <string>
#include <cstring>
#include <cstdint>
class Preferences {
 public:
  static std::map<std::string, std::string> &store() { static std::map<std::string, std::string> s; return s; }
  bool begin(const char *, bool) { return true; }
  void end() {}
  size_t getString(const char *k, char *o, size_t n) { auto &s = store()[k]; if (s.size() >= n) return 0; strcpy(o, s.c_str()); return s.size(); }
  size_t putString(const char *k, const char *v) { store()[k] = v; return strlen(v); }
  bool getBool(const char *k, bool d) { return store().count(k) ? store()[k] == "1" : d; }
  size_t putBool(const char *k, bool v) { store()[k] = v ? "1" : "0"; return 1; }
  bool isKey(const char *k) { return store().count(k); }
  bool remove(const char *k) { return store().erase(k); }
};
