#include "z2s_clock.h"

#include <Arduino.h>
#include <SuplaDevice.h>
#include <cmath>
#include <esp_attr.h>
#include <mutex>

#include <Z2S_solar.h>
#include <supla/protocol/supla_srpc.h>

#include "z2s_timezones.h"

namespace {

// The system clock survives a software restart, still in local time, so the
// offset has to survive with it.
struct RetainedOffset {
  uint32_t magic;
  int32_t  offset_s;
  uint32_t check;
};

constexpr uint32_t OFFSET_MAGIC = 0x5A32545A;

// Until the server's first answer. Later the SDK asks every 5 min.
constexpr uint32_t SYNC_RETRY_MS = 10000;

RTC_NOINIT_ATTR RetainedOffset s_retained;

std::mutex        s_mutex;         // clock and offset change together
int32_t           s_offset_s = 0;
const Z2S_TzRule* s_zone     = nullptr;
bool              s_synced   = false;

// Time zone from the gateway's sunrise/sunset location setting
bool solarRule(Z2S_TzRule& rule) {
  Z2S_SolarConfig cfg{};
  if (!Z2S_Solar::getGatewayConfig(cfg)) return false;
  rule.std_min = static_cast<int16_t>(lroundf(cfg.tz_h * 60.0f));
  rule.dst_min = rule.std_min + (cfg.eu_dst ? 60 : 0);
  // EU: last Sunday of March and October, both at 01:00 UTC
  rule.start = {3, 5, 0, static_cast<int16_t>(60 + rule.std_min)};
  rule.end   = {10, 5, 0, static_cast<int16_t>(60 + rule.dst_min)};
  return true;
}

}  // namespace

Z2S_Clock::Z2S_Clock() {
  if (time(nullptr) >= Z2S_SOLAR_MIN_VALID_TIME &&
      s_retained.magic == OFFSET_MAGIC &&
      s_retained.check ==
          (OFFSET_MAGIC ^ static_cast<uint32_t>(s_retained.offset_s))) {
    s_offset_s = s_retained.offset_s;
    // Schedules don't have to wait for the server. It is still asked for the
    // time after the first connection.
    isClockReady = true;
  } else {
    s_retained.magic = 0;
  }
}

void Z2S_Clock::parseLocaltimeFromServer(TSDC_UserLocalTimeResult* result) {
  if (!result) return;

  std::lock_guard<std::mutex> lock(s_mutex);

  const time_t utc_before = s_synced ? time(nullptr) - s_offset_s : 0;

  Supla::Clock::parseLocaltimeFromServer(result);

  const time_t local = time(nullptr);
  if (local < Z2S_SOLAR_MIN_VALID_TIME) return;

  // A time set by hand has no zone name: keep the last one.
  const size_t len = strnlen(result->timezone, sizeof(result->timezone));
  if (len > 0) {
    s_zone = z2s_tz::find(Z2S_TIMEZONES, result->timezone, len);
    if (!s_zone)
      log_w("Clock: unknown time zone %.*s", (int)len, result->timezone);
  }

  Z2S_TzRule solar{};
  const Z2S_TzRule* rule = s_zone;
  if (!rule && solarRule(solar)) rule = &solar;

  s_offset_s = rule ? z2s_tz::offsetAtLocal(*rule, local, utc_before) : 0;
  s_synced   = true;

  s_retained.offset_s = s_offset_s;
  s_retained.check    = OFFSET_MAGIC ^ static_cast<uint32_t>(s_offset_s);
  s_retained.magic    = OFFSET_MAGIC;
}

// The SDK calls this when any protocol is ready. SupLAN is ready about 1 s
// before the gateway is registered: the request was dropped then, and the next
// one came 5 min later.
bool Z2S_Clock::iterateConnected() {
  auto* srpc = SuplaDevice.getSrpcLayer();
  if (!srpc || !srpc->isRegisteredAndReady()) return true;

  if (!s_synced && lastServerUpdate != 0 &&
      millis() - lastServerUpdate >= SYNC_RETRY_MS)
    lastServerUpdate = 0;  // ask again now

  return Supla::Clock::iterateConnected();
}

void Z2S_Clock::now(time_t& local, time_t& utc) {
  std::lock_guard<std::mutex> lock(s_mutex);
  local = time(nullptr);
  utc   = local - s_offset_s;
}
