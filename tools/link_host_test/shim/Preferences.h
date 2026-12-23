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
  bool isKey(const char *k) { return store().count(k); }
  bool remove(const char *k) { return store().erase(k); }
};
