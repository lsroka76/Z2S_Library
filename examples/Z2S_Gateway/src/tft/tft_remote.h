#pragma once

// ============================================================================
// Z2S TFT - channels of other gateways, states only
//
// Up to 4 gateways, by name or address, kept in NVS. A tile says which one it
// belongs to (TftSlotConfig::gateway). loopTask asks them for the channels in
// the layout over the gateway link (../../z2s_share_core.h) and keeps the
// last states in PSRAM, where the UI task reads them.
//
// Also builds on the host simulator (TFT_HOST_SIM).
// ============================================================================

#include "tft_config.h"
#include "../../z2s_link_core.h"

#if defined(USE_TFT_DISPLAY)

#include "../../z2s_channel_snapshot.h"

static constexpr size_t TFT_REMOTE_HOST_LEN = 17;   // address, or mDNS name (11 bytes)

enum TftRemoteListState : uint8_t {
  TFT_REMOTE_LIST_NONE = 0, TFT_REMOTE_LIST_LOADING, TFT_REMOTE_LIST_READY, TFT_REMOTE_LIST_FAILED,
};

struct TftRemoteItem {
  uint8_t ch;
  uint8_t kind;                                     // TftChKind
  char    name[TFT_NAME_LEN];
};

// --- loopTask ---------------------------------------------------------------
void tftRemoteBegin();                              // after tftConfigLoad()
void tftRemoteLoop();
void tftRemoteLayoutChanged();
z2s_link::Status tftRemoteReceived(const uint8_t* data, size_t len);
void tftRemoteFinished(uint16_t id, z2s_link::Result r);

// --- any task; gw = 1..4 ----------------------------------------------------
// false = nothing received yet; kind TFT_CK_NONE = no such channel there
bool tftRemoteRead(uint8_t gw, uint8_t ch, TftChSnap& out);
bool tftRemoteName(uint8_t gw, uint8_t ch, char* buf, size_t cap);
const char* tftRemoteTrouble(uint8_t gw);           // nullptr = connected
bool tftRemoteHasKey();
bool tftRemoteInUse(uint8_t gw);                    // the layout shows its channels

// --- web editor -------------------------------------------------------------
void tftRemoteHost(uint8_t gw, char* buf, size_t cap);
// Without spaces around, "mdns://" and ".local". false = not a name or address.
bool tftRemoteCleanHost(char (&dst)[TFT_REMOTE_HOST_LEN], const char* text);
void tftRemoteSetHosts(const char (&hosts)[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN]);
void tftRemoteRequestList(uint8_t gw);              // one at a time
uint8_t tftRemoteListState(uint8_t gw);
bool tftRemoteListItem(uint8_t gw, uint16_t index, TftRemoteItem& out);

#else

inline z2s_link::Status tftRemoteReceived(const uint8_t*, size_t) {
  return z2s_link::Status::NO_CHANNEL;
}
inline void tftRemoteFinished(uint16_t, z2s_link::Result) {}

#endif  // USE_TFT_DISPLAY
