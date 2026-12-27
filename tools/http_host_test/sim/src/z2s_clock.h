#pragma once
#include <ctime>
// Host stand-in: the real clock plus an offset the tests set
struct Z2S_Clock {
  static inline long offset = 0;
  static inline bool unset = false;
  static void now(time_t &local, time_t &utc) {
    utc = unset ? 1000 : time(nullptr) + offset;
    local = utc + 3600;
  }
};
