#pragma once

// ============================================================================
// Z2S TFT - channels of other gateways
//
// Up to 4 gateways, by name or address, kept in NVS. A tile says which one it
// belongs to (TftSlotConfig::gateway). loopTask asks them for the channels in
// the layout, and for those the Devices page lists, over the gateway link (../../z2s_share_core.h) and keeps the
// last states in PSRAM, where the UI task reads them. Taps go back the same way;
// the other gateway decides whether it allows them.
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
void tftRemoteFinished(uint16_t id, z2s_link::Result r, uint32_t extra);

// --- any task; gw = 1..4 ----------------------------------------------------
// false = nothing received yet; kind TFT_CK_NONE = no such channel there
bool tftRemoteRead(uint8_t gw, uint8_t ch, TftChSnap& out);
bool tftRemoteName(uint8_t gw, uint8_t ch, char* buf, size_t cap);
const char* tftRemoteTrouble(uint8_t gw);           // nullptr = connected
bool tftRemoteHasKey();
bool tftRemoteInUse(uint8_t gw);                    // the layout shows its channels

// --- UI task ----------------------------------------------------------------
// action: TFT_ACT_TOGGLE (value = the state shown: 0 / 1), _SET_VALUE,
// _SET_HVAC_TEMP, _SET_HVAC_MODE, _SET_COLOR or _SET_WHITE. false = too many waiting.
bool tftRemoteControl(uint8_t gw, uint8_t ch, uint8_t action, uint8_t part, int32_t value);
bool tftRemoteWaiting(uint8_t gw, uint8_t ch);      // a tap, and no new state yet
const char* tftRemoteMessage();                     // why a tap failed, once; or nullptr
static constexpr uint8_t TFT_REMOTE_BROWSE_MAX = 64;
// States of these channels too, next to the layout's. They come first: with more
// than 64 together, tiles wait until this ends. gw = 0: none any more.
void tftRemoteBrowse(uint8_t gw, const uint8_t* ch, uint8_t n);

// --- UI task and web editor ---------------------------------------------------
void tftRemoteHost(uint8_t gw, char* buf, size_t cap);
// Without spaces around, "mdns://" and ".local". false = not a name or address.
bool tftRemoteCleanHost(char (&dst)[TFT_REMOTE_HOST_LEN], const char* text);
void tftRemoteSetHosts(const char (&hosts)[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN]);
void tftRemoteRequestList(uint8_t gw);              // one at a time
uint8_t tftRemoteListState(uint8_t gw);
uint16_t tftRemoteListCount(uint8_t gw);
bool tftRemoteListItem(uint8_t gw, uint16_t index, TftRemoteItem& out);

#else

inline z2s_link::Status tftRemoteReceived(const uint8_t*, size_t) {
  return z2s_link::Status::NO_CHANNEL;
}
inline void tftRemoteFinished(uint16_t, z2s_link::Result, uint32_t) {}

#endif  // USE_TFT_DISPLAY
