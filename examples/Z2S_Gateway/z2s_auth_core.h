#pragma once

// Rules behind the gateway password, without hardware or network calls:
// login cookie, lockout after wrong passwords, stored password text.
// Tested on a computer by tools/auth_host_test.

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Z2S_Auth {

constexpr size_t PASSWORD_MIN = 6;
constexpr size_t PASSWORD_MAX = 32;   // bytes

// Length in range and no control characters
inline bool validPassword(const char *password) {
  if (!password) return false;
  const size_t n = strnlen(password, PASSWORD_MAX + 1);
  if (n < PASSWORD_MIN || n > PASSWORD_MAX) return false;
  for (size_t i = 0; i < n; i++) {
    const uint8_t c = (uint8_t)password[i];
    if (c < 0x20 || c == 0x7F) return false;
  }
  return true;
}

inline void toHex(const uint8_t *in, size_t len, char *out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[i * 2]     = digits[in[i] >> 4];
    out[i * 2 + 1] = digits[in[i] & 0x0F];
  }
  out[len * 2] = '\0';
}

// Compares without telling by its duration how much matched
inline bool sameBytes(const void *a, const void *b, size_t len) {
  auto x = static_cast<const uint8_t *>(a);
  auto y = static_cast<const uint8_t *>(b);
  uint8_t diff = 0;
  for (size_t i = 0; i < len; i++) diff |= x[i] ^ y[i];
  return diff == 0;
}

/*****************************************************************************/
// Login cookie
//
// The gateway keeps no list of logins: the cookie says when it was made and
// is signed with a key kept in NVS, so it also survives a restart. A new
// password makes a new key, which ends every login.
//
// Text: <Unix time, 8 hex><random, 16 hex><signature, 32 hex>. The time is 0
// if the clock wasn't set; then only the browser ends the login.

constexpr const char *COOKIE_NAME = "z2s_login";
constexpr uint32_t LOGIN_SECONDS  = 30UL * 24UL * 3600UL;
constexpr uint32_t CLOCK_MIN      = 1700000000UL;   // Unix time is set
constexpr size_t   NONCE_BYTES    = 8;
constexpr size_t   SIGNED_LEN     = 8 + NONCE_BYTES * 2;
constexpr size_t   MAC_BYTES      = 16;
constexpr size_t   TOKEN_LEN      = SIGNED_LEN + MAC_BYTES * 2;

// Mac: void(const void *data, size_t len, uint8_t out[32])
template <typename Mac>
void makeToken(uint32_t now, const uint8_t nonce[NONCE_BYTES], Mac mac,
               char out[TOKEN_LEN + 1]) {
  snprintf(out, 9, "%08lx",
           (unsigned long)(now >= CLOCK_MIN ? now : 0));
  toHex(nonce, NONCE_BYTES, out + 8);
  uint8_t sum[32];
  mac(out, SIGNED_LEN, sum);
  toHex(sum, MAC_BYTES, out + SIGNED_LEN);
}

template <typename Mac>
bool checkToken(const char *token, uint32_t now, Mac mac) {
  if (!token || strnlen(token, TOKEN_LEN + 1) != TOKEN_LEN) return false;
  uint8_t sum[32];
  char    want[MAC_BYTES * 2 + 1];
  mac(token, SIGNED_LEN, sum);
  toHex(sum, MAC_BYTES, want);
  if (!sameBytes(want, token + SIGNED_LEN, MAC_BYTES * 2)) return false;

  char made_hex[9];
  memcpy(made_hex, token, 8);
  made_hex[8] = '\0';
  const uint32_t made = (uint32_t)strtoul(made_hex, nullptr, 16);
  if (made == 0 || now < CLOCK_MIN || now < made) return true;
  return now - made <= LOGIN_SECONDS;
}

// Calls fn(value) with every cookie of that name in a Cookie header until it
// returns true. A browser can send two, e.g. of an old and a new login.
template <typename Fn>
bool anyCookie(const char *header, const char *name, Fn fn) {
  const size_t name_len = strlen(name);
  const char  *p = header;
  while (p && *p) {
    while (*p == ' ' || *p == ';') p++;
    const size_t n = strcspn(p, ";");
    if (n > name_len && p[name_len] == '=' && strncmp(p, name, name_len) == 0) {
      const char *value = p + name_len + 1;
      size_t len = n - name_len - 1;
      while (len && value[len - 1] == ' ') len--;
      char buf[TOKEN_LEN + 1];
      if (len < sizeof(buf)) {
        memcpy(buf, value, len);
        buf[len] = '\0';
        if (fn(static_cast<const char *>(buf))) return true;
      }
    }
    p += n;
  }
  return false;
}

/*****************************************************************************/
// After MAX_WRONG wrong passwords logging in is off for a time that doubles:
// 30 s, 1 min ... 8 min. It is one count for the whole network, as an address
// is easy to change. Browsers that are logged in are not affected.

class Lockout {
 public:
  static constexpr uint8_t  MAX_WRONG = 5;
  static constexpr uint32_t FIRST_MS  = 30UL * 1000UL;
  static constexpr uint32_t LAST_MS   = 8UL * 60UL * 1000UL;

  // Seconds until the next try, 0 = now
  uint32_t secondsLeft(uint32_t now_ms) {
    if (!_active) return 0;
    const uint32_t passed = now_ms - _start_ms;
    if (passed >= _lock_ms) {
      _active = false;
      return 0;
    }
    return (_lock_ms - passed + 999) / 1000;
  }

  void wrong(uint32_t now_ms) {
    if (++_wrong < MAX_WRONG) return;
    _wrong   = 0;
    _lock_ms = _lock_ms ? _lock_ms * 2 : FIRST_MS;
    if (_lock_ms > LAST_MS) _lock_ms = LAST_MS;
    _start_ms = now_ms;
    _active   = true;
  }

  void right() { *this = Lockout(); }

 private:
  uint8_t  _wrong    = 0;
  bool     _active   = false;
  uint32_t _start_ms = 0;
  uint32_t _lock_ms  = 0;
};

}  // namespace Z2S_Auth
