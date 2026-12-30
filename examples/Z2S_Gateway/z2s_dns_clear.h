#pragma once

// Clears lwIP's DNS cache in the way hostByName() of the Arduino core does
// after an IP address change, but with the lwIP lock held.
//
// NetworkManager::hostByName() (core up to 3.3.x) clears the cache without that
// lock on its first call after the gateway got or lost its IP address. If any
// lookup waits for its answer just then (SuplaDevice's own one, z2s.http), the
// gateway crashes: "udp_remove: Required to lock TCPIP core functionality!"
// (seen on a device in 1.9.77). Call this first on every such change: the next
// hostByName() has nothing to clear then. Waiting lookups end with an error.
void Z2S_dnsClear();
