#pragma once

// The gateway password: one password for the web GUI (every page, address and
// upload) and the telnet console.
//
// Kept in NVS (z2s_auth) as a salted, iterated SHA-256, never in plain text.
// NVS and not the Supla config, so it still counts when that file can't be
// read. No password = everything is open, as in older versions.
//
// Forgotten: the "NEW GATEWAY PASSWORD" field of the configuration page (needs
// the gateway in hand) leaves the text in the Supla config; the next start
// takes it over with Z2S_authApplyPendingPassword().

#include <cstddef>
#include <cstdint>

#include "z2s_auth_core.h"

// Key kept from the time the field set the telnet password only
inline constexpr const char Z2S_NEW_PASSWORD_KEY[] = "Z2S_tn_newpw";

constexpr size_t Z2S_AUTH_SALT_BYTES = 8;

// Salted SHA-256, 2000 rounds
void Z2S_authHash(const char *password, const uint8_t salt[Z2S_AUTH_SALT_BYTES],
                  uint8_t out[32]);

// setup(), before the GUI, telnet and Z2S_authApplyPendingPassword()
void Z2S_authBegin();
// setup(), after Supla::Storage::Init()
void Z2S_authApplyPendingPassword();

bool Z2S_authHasPassword();
bool Z2S_authCheckPassword(const char *password);
// nullptr or "" removes the password. Ends every login and replaces a
// separate telnet password. False: bad length or characters, or NVS error.
// loopTask or setup() only.
bool Z2S_authSetPassword(const char *password);

// Cookie header of a request: is this browser logged in?
bool Z2S_authCookieValid(const char *cookie_header);
// One login from the web GUI, async_tcp task only
enum class Z2S_LoginResult : uint8_t { OK, WRONG, LOCKED };
Z2S_LoginResult Z2S_authLogin(const char *password,
                              char token[Z2S_Auth::TOKEN_LEN + 1],
                              uint32_t *locked_seconds);

// "Telnet console" switch, kept in NVS, on by default
bool Z2S_telnetEnabled();
bool Z2S_setTelnetEnabled(bool on);
