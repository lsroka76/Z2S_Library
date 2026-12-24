#pragma once

// Remote relays and resent temperature/humidity over the gateway link
// (rules: z2s_remote_core.h). Used by the channels through Z2S_remoteLink
// (src/Z2S_remote_link.h) as soon as the link has a key; without a key they
// send the old TCP commands themselves.

#include <cstdint>

// Channels of this gateway
struct Z2S_RemoteHost {
  // State of the remote relay 'ch', false = no such channel
  bool (*relay_get)(uint8_t ch, bool *on);
  void (*relay_set)(uint8_t ch, bool on);
  // Temperature or humidity x 100 from channel 'src' of the gateway 'ip',
  // false = no channel that takes it
  bool (*th_set)(uint8_t dst, uint32_t ip, uint8_t src, bool humidity, int32_t value);
};

// setup(): starts the gateway link too
void Z2S_remoteLinkBegin(const Z2S_RemoteHost &host);

// loop(), after Z2S_linkLoop()
void Z2S_remoteLinkLoop();

// loop(): an old TCP command changed the remote relay 'ch'
void Z2S_remoteRelayChanged(uint8_t ch);

// Port 1234 for the unsigned commands of older gateways. Kept in NVS.
bool Z2S_oldCommandsAllowed();
bool Z2S_setOldCommandsAllowed(bool on);
// setup() of a gateway that has never run before: off, unless already chosen.
// Gateways from before 1.9.54 keep it on, their remote relays may need it.
void Z2S_oldCommandsOffByDefault();
