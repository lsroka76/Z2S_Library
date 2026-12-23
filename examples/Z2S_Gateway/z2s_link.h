#pragma once

// Gateway link: signed UDP messages between Z2S gateways on the local
// network (protocol: z2s_link_core.h). Used by Lua (z2s.send and
// z2s.on_message, z2s_lua_link.cpp); no Lua in here, so other parts of the
// gateway can use it too.
//
// The link runs in loop(): it never waits for the network and has no task
// of its own. Without a key there is no socket and no memory taken.

#include <cstdint>
#include "z2s_link_core.h"

constexpr uint16_t Z2S_LINK_PORT        = 1235;   // UDP
constexpr size_t   Z2S_LINK_KEY_MIN     = 12;
constexpr size_t   Z2S_LINK_KEY_MAX     = 63;

struct Z2S_LinkHandlers {
  // Both run in loop() and must not wait.
  // A new message (texts are only valid during the call)
  z2s_link::Status (*received)(uint32_t ip, const z2s_link::Message &m);
  // Final result of the message that Z2S_linkSend() got this id for
  void (*finished)(uint16_t id, z2s_link::Result r);
};

// setup(): turns the link on and reads the key
void Z2S_linkBegin(const Z2S_LinkHandlers &handlers);

// loop()
void Z2S_linkLoop();

// Any task. Queues a message; 'id' comes back in finished(). 'to' is an IP
// address or the mDNS name of the other gateway, with or without ".local".
// False with *err set: no key, too many waiting, no memory, bad argument.
bool Z2S_linkSend(const char *to, const char *name, const z2s_link::Value &value,
                  uint16_t id, const char **err);

bool Z2S_linkHasKey();

// Stores the shared key (Z2S_LINK_KEY_MIN..MAX characters, nullptr or "" =
// remove it) and uses it at once. False: wrong length or not saved.
bool Z2S_linkSetKey(const char *key);

struct Z2S_LinkStatus {
  bool            has_key;
  bool            open;      // listening
  uint8_t         pending;
  z2s_link::Stats stats;
};
void Z2S_linkGetStatus(Z2S_LinkStatus &out);
