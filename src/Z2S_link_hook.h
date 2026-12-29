#pragma once

// How channels reach other Z2S gateways over the signed gateway link. The
// sketch fills Z2S_remoteLink in (z2s_remote_link.cpp); it stays nullptr in
// firmware without the link, e.g. the C6 coprocessor.

#include <cstdint>

struct Z2S_RemoteLink {
  // The link has a key. Otherwise the old TCP commands are used.
  bool (*ready)();
  // Any task, none of them waits. 'src' is the channel here, 'to' the address
  // or mDNS name of the other gateway, 'dst' the channel there.
  // Switches the relay; it changes here when the other gateway confirms.
  bool (*relay)(uint8_t src, const char *to, uint8_t dst, bool on);
  // Takes over the state of the other relay
  bool (*query)(uint8_t src, const char *to, uint8_t dst);
  // Temperature or humidity x 100
  bool (*th)(uint8_t src, const char *to, uint8_t dst, bool humidity, int32_t value);
};

extern const Z2S_RemoteLink *Z2S_remoteLink;
