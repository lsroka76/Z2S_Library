#pragma once

// Time zone rules without any ESP or Supla dependency, so that they can be
// tested on a PC (tools/clock_host_test).

#include <cstddef>
#include <cstdint>
#include <cstring>

struct Z2S_TzChange {
  uint8_t month;    // 1..12
  uint8_t week;     // 1..5, 5 = the last one in the month
  uint8_t weekday;  // 0 = Sunday
  int16_t minute;   // local time of the change, minutes from midnight; may be
                    // below 0 or above 1440 (another day)
};

struct Z2S_TzRule {
  int16_t      std_min;  // UTC offset in minutes, east is positive
  int16_t      dst_min;  // same as std_min = no summer time
  Z2S_TzChange start;    // start of summer time, in standard time
  Z2S_TzChange end;      // end of summer time, in summer time
};

struct Z2S_TimezoneGroup {
  Z2S_TzRule  rule;
  const char* names;  // each name ends with '\n'
};

namespace z2s_tz {

// Days since 1970-01-01 (Howard Hinnant's days_from_civil)
inline int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t  era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

inline int yearOf(int64_t t) {
  int64_t days = t / 86400 - (t % 86400 < 0 ? 1 : 0);
  int year = 1970 + static_cast<int>(days / 366);
  while (daysFromCivil(year + 1, 1, 1) <= days) ++year;
  return year;
}

// Local seconds since 1970 of a change in the given year
inline int64_t changeTime(const Z2S_TzChange& c, int year) {
  const int64_t first = daysFromCivil(year, c.month, 1);
  const int64_t next  = (c.month == 12) ? daysFromCivil(year + 1, 1, 1)
                                        : daysFromCivil(year, c.month + 1, 1);
  const int first_wday = static_cast<int>((first + 4) % 7);  // 1970-01-01: Thu
  int64_t day = first + (c.weekday - first_wday + 7) % 7 + (c.week - 1) * 7;
  while (day >= next) day -= 7;
  return day * 86400 + c.minute * 60;
}

// UTC offset in seconds at a UTC time
inline int32_t offsetAt(const Z2S_TzRule& r, int64_t utc) {
  if (r.std_min == r.dst_min) return r.std_min * 60;
  const int     year  = yearOf(utc + r.std_min * 60);
  const int64_t start = changeTime(r.start, year) - r.std_min * 60;
  const int64_t end   = changeTime(r.end, year) - r.dst_min * 60;
  const bool    dst   = (start < end) ? (utc >= start && utc < end)
                                      : (utc >= start || utc < end);
  return (dst ? r.dst_min : r.std_min) * 60;
}

// UTC offset in seconds at a local time (seconds since 1970 as if it were
// UTC). In autumn one hour happens twice: the reading closer to utc_hint
// wins, or summer time (the first one) without a hint (0).
inline int32_t offsetAtLocal(const Z2S_TzRule& r, int64_t local,
                             int64_t utc_hint) {
  const int32_t dst    = r.dst_min * 60;
  const int32_t std    = r.std_min * 60;
  const bool    dst_ok = offsetAt(r, local - dst) == dst;
  const bool    std_ok = offsetAt(r, local - std) == std;
  if (dst_ok && std_ok && utc_hint != 0) {
    const int64_t a = local - dst - utc_hint;
    const int64_t b = local - std - utc_hint;
    return ((a < 0 ? -a : a) <= (b < 0 ? -b : b)) ? dst : std;
  }
  return dst_ok ? dst : std;
}

// Finds a tz database name such as "Europe/Warsaw"
template <size_t N>
const Z2S_TzRule* find(const Z2S_TimezoneGroup (&groups)[N], const char* name,
                       size_t len) {
  if (!name || len == 0) return nullptr;
  for (const Z2S_TimezoneGroup& group : groups) {
    for (const char* p = group.names; *p;) {
      const char*  end = strchr(p, '\n');
      const size_t n   = static_cast<size_t>(end - p);
      if (n == len && memcmp(p, name, len) == 0) return &group.rule;
      p = end + 1;
    }
  }
  return nullptr;
}

}  // namespace z2s_tz
