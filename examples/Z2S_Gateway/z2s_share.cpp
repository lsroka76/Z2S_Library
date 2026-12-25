#include "z2s_share.h"

#include <Arduino.h>
#include <cstdio>
#include <new>

#include <Z2S_log.h>

#include "z2s_link.h"
#include "z2s_share_core.h"
#include "src/tft/tft_remote.h"

using namespace z2s_share;

namespace {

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

z2s_link::Status Z2S_shareReceived(uint32_t ip, const uint8_t *data, size_t len) {
  if (data[0] == STATE || data[0] == LIST_PART) return tftRemoteReceived(data, len);
  if (!s_run) s_run = new (std::nothrow) Running();
  if (!s_run) return z2s_link::Status::BUSY;
  const uint8_t before = s_run->source.watchers();
  const z2s_link::Status st = s_run->source.received(ip, data, len, millis());
  if (s_run->source.watchers() > before)
    log_i("channels are shown on the display of another gateway");
  return st;
}

void Z2S_shareFinished(uint16_t id, z2s_link::Result r) {
  if (id & ID_VIEWER) tftRemoteFinished(id, r);
  else if (s_run) s_run->source.finished(id, r, millis());
}

void Z2S_shareLoop() {
  if (s_run) s_run->source.loop(millis());
}
