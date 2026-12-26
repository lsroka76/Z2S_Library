#include "z2s_share.h"

#include <Arduino.h>
#include <Preferences.h>
#include <cstdio>
#include <new>

#include <Z2S_log.h>

#include "z2s_channel_control.h"
#include "z2s_link.h"
#include "z2s_share_core.h"
#include "src/tft/tft_remote.h"

using namespace z2s_share;

namespace {

constexpr const char *NVS_NS      = "z2s_link";
constexpr const char *NVS_CONTROL = "control";

volatile bool s_control = false;

class HostPort : public SourcePort {
 public:
  bool send(uint32_t ip, const uint8_t *data, size_t len, uint16_t id) override {
    const uint8_t *a = reinterpret_cast<const uint8_t *>(&ip);   // network order
    char to[16];
    snprintf(to, sizeof(to), "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    return Z2S_linkCommand(to, data, len, id);
  }
  bool read(uint8_t ch, TftChSnap &out) override { return Z2S_readChannelSnap(ch, out); }
  void name(uint8_t ch, char *out, size_t cap) override { Z2S_channelSnapName(ch, out, cap); }
  uint16_t count() override { return Z2S_channelCount(-1); }
  uint8_t list(uint16_t first, uint8_t *out, uint8_t max) override {
    return Z2S_listChannels(-1, first, out, max);
  }
  bool controlAllowed() override { return s_control; }
  bool control(uint32_t ip, uint8_t ch, Control what, uint8_t part, int32_t value) override {
    const uint8_t *a = reinterpret_cast<const uint8_t *>(&ip);
    log_i("channel %u: command %u, value %ld from the display of %u.%u.%u.%u",
          ch, what, (long)value, a[0], a[1], a[2], a[3]);
    switch (what) {
      case CTL_SWITCH:    return Z2S_channelToggle(ch);
      case CTL_VALUE:     return Z2S_channelSetValue(ch, value, part == 1);
      case CTL_HVAC_TEMP: return Z2S_channelSetHvacTemp(ch, value);
      case CTL_HVAC_MODE: return Z2S_channelSetHvacMode(ch, value);
      case CTL_COLOR:     return Z2S_channelSetColour(ch, static_cast<uint32_t>(value));
      case CTL_WHITE:     return Z2S_channelSetWhite(ch, value, part == NO_CCT ? -1 : part);
    }
    return false;
  }
};

struct Running {
  HostPort port;
  Source   source;
  Running() : source(port) {}
};
Running *s_run = nullptr;                      // from the first request on

}  // namespace

/*****************************************************************************/

bool Z2S_isShareCommand(const uint8_t *data, size_t len) { return isShare(data, len); }

bool Z2S_isShareId(uint16_t id) { return (id & ID_SHARE) == ID_SHARE; }

void Z2S_shareBegin() {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/true)) return;
  s_control = prefs.getBool(NVS_CONTROL, false);
  prefs.end();
}

bool Z2S_shareControlAllowed() { return s_control; }

bool Z2S_setShareControlAllowed(bool on) {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return false;
  const bool ok = prefs.putBool(NVS_CONTROL, on) == 1;
  prefs.end();
  if (ok) s_control = on;
  return ok;
}

z2s_link::Status Z2S_shareReceived(uint32_t ip, const uint8_t *data, size_t len,
                                   uint32_t *extra) {
  if (data[0] == STATE || data[0] == LIST_PART) return tftRemoteReceived(data, len);
  if (!s_run) s_run = new (std::nothrow) Running();
  if (!s_run) return z2s_link::Status::BUSY;
  const uint8_t before = s_run->source.watchers();
  const z2s_link::Status st = s_run->source.received(ip, data, len, millis(), extra);
  if (s_run->source.watchers() > before)
    log_i("channels are shown on the display of another gateway");
  return st;
}

void Z2S_shareFinished(uint16_t id, z2s_link::Result r, uint32_t extra) {
  if (id & ID_VIEWER) tftRemoteFinished(id, r, extra);
  else if (s_run) s_run->source.finished(id, r, millis());
}

void Z2S_shareLoop() {
  if (s_run) s_run->source.loop(millis());
}
