#pragma once

// Gateway link: signed UDP messages between Z2S gateways on the local
// network (protocol: z2s_link_core.h). Used by Lua (z2s.send, z2s.send_fast
// and z2s.on_message, z2s_lua_link.cpp) and by the channels of other gateways
// (z2s_remote_link.cpp).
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
  // A message of Z2S_linkSendFast()
  void (*fast)(uint32_t ip, const z2s_link::Message &m);
};

// The same for channel commands
struct Z2S_LinkCommandHandlers {
  z2s_link::Status (*received)(uint32_t ip, const uint8_t sender[6],
                               const uint8_t *data, size_t len, uint32_t *extra);
  void (*finished)(uint16_t id, z2s_link::Result r, uint32_t extra);
};

// setup(): turns the link on and reads the key
void Z2S_linkBegin(const Z2S_LinkCommandHandlers &handlers);

// setup(), only with Lua switched on
void Z2S_linkSetHandlers(const Z2S_LinkHandlers &handlers);

// loop()
void Z2S_linkLoop();

// Any task. Queues a message; 'id' comes back in finished(). 'to' is an IP
// address or the mDNS name of the other gateway, with or without ".local".
// False with *err set: no key, too many waiting, no memory, bad argument.
bool Z2S_linkSend(const char *to, const char *name, const z2s_link::Value &value,
                  uint16_t id, const char **err);

// Any task. Sends a value of which only the newest matters: one packet, no
// answer, no retry. One that still waits for loop() is replaced by the next
// with the same 'to' and 'name'. False with *err set, as above.
bool Z2S_linkSendFast(const char *to, const char *name, const z2s_link::Value &value,
                      const char **err);

// loop() only. Queues a channel command; bit 7 of 'id' must be set. False:
// the link is not open or too many are waiting.
bool Z2S_linkCommand(const char *to, const uint8_t *data, size_t len, uint16_t id);

// loop() only. Gives up a channel command: it isn't sent again and its
// finished() isn't called. It may have arrived already.
void Z2S_linkCancel(uint16_t id);

// loop() only, link open. Address of a gateway, without waiting.
z2s_link::Port::Lookup Z2S_linkResolve(const char *to, uint32_t &ip);

bool Z2S_linkHasKey();
bool Z2S_linkIsOpen();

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
