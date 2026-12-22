// Host test for z2s_timezone_core.h and z2s_timezones.h, see run.sh

#include "../../examples/Z2S_Gateway/z2s_timezones.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

using namespace z2s_tz;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; \
  printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int64_t at(int y, int mo, int d, int h, int mi) {
  return daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60;
}

// Every zone against the system's tz database, every 30 min, 2028..2030.
// 2027 is left out: Cuba skips winter time once in 2026/27, and the table keeps
// only the repeating rule.
static void testAllZones() {
  int zones = 0;
  for (const auto& group : Z2S_TIMEZONES) {
    for (const char* p = group.names; *p;) {
      const char* end = strchr(p, '\n');
      const std::string name(p, end - p);
      p = end + 1;
      zones++;
      CHECK(find(Z2S_TIMEZONES, name.c_str(), name.size()) == &group.rule);
      setenv("TZ", name.c_str(), 1);
      tzset();
      int bad = 0;
      for (time_t t = at(2028, 1, 1, 0, 0); t < at(2031, 1, 1, 0, 0); t += 1800) {
        struct tm tm;
        localtime_r(&t, &tm);
        const int32_t off = tm.tm_gmtoff;
        if (offsetAt(group.rule, t) != off) bad++;
        // The way the gateway uses it: local time in, a sync 5 min ago as hint
        if (offsetAtLocal(group.rule, t + off, t - 300) != off) bad++;
      }
      g_checks++;
      if (bad) {
        g_fail++;
        printf("FAIL %s: %d differences\n", name.c_str(), bad);
      }
    }
  }
  printf("%d zones\n", zones);
}

static void testWarsaw() {
  const Z2S_TzRule* w = find(Z2S_TIMEZONES, "Europe/Warsaw", 13);
  CHECK(w != nullptr);
  if (!w) return;
  // The reported case: 2026-12-22 20:19:03 local = 1797967143 UTC
  const int64_t local = 1797970743;
  CHECK(local - offsetAtLocal(*w, local, 0) == 1797967143);
  // Summer
  CHECK(offsetAtLocal(*w, at(2026, 7, 1, 12, 0), 0) == 7200);
  // Spring change
  CHECK(offsetAtLocal(*w, at(2027, 3, 28, 1, 59), 0) == 3600);
  CHECK(offsetAtLocal(*w, at(2027, 3, 28, 3, 0), 0) == 7200);
  // Autumn: 02:30 happens at 00:30 and at 01:30 UTC
  const int64_t twice = at(2027, 10, 31, 2, 30);
  CHECK(offsetAtLocal(*w, twice, at(2027, 10, 31, 0, 25)) == 7200);
  CHECK(offsetAtLocal(*w, twice, at(2027, 10, 31, 1, 25)) == 3600);
  CHECK(offsetAtLocal(*w, twice, 0) == 7200);
  CHECK(offsetAtLocal(*w, at(2027, 10, 31, 3, 0), 0) == 3600);
}

static void testNames() {
  CHECK(find(Z2S_TIMEZONES, "", 0) == nullptr);
  CHECK(find(Z2S_TIMEZONES, "Europe/Wars", 11) == nullptr);
  CHECK(find(Z2S_TIMEZONES, "Mars/Base", 9) == nullptr);
}

int main() {
  testNames();
  testWarsaw();
  testAllZones();
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
