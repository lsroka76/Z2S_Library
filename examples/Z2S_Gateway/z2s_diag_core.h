#pragma once

// Pure helpers of the diagnostic mode (z2s_diag.cpp): the log ring that
// survives a crash, hiding of private data and line clean-up. No Arduino or
// ESP-IDF calls, so tools/diag_host_test can run them on a PC.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

namespace Z2S_Diag {

/*****************************************************************************/
// Ring in RTC memory. One producer (log lines, under a mutex) moves head,
// one consumer (writer task) moves tail; both only count up
// (they would wrap after 4 GB of logs, a recording is limited to 24 h).

constexpr uint32_t RING_MAGIC = 0x5A324447UL;  // "Z2DG", layout version 1
constexpr size_t   RING_TOTAL = 4096;

struct RingHeader {
  uint32_t magic;
  uint32_t magic_inv;
  uint32_t head;
  uint32_t tail;
  uint32_t uptime_s;    // uptime of the running boot
  uint32_t elapsed_s;   // recording time, all boots
  uint32_t crashes;     // abnormal resets within a minute of a start, in a row
};

constexpr size_t RING_SIZE = 2048 + 1024 + 512 + 256 + 128 + 64 + 32;  // 4064
static_assert(sizeof(RingHeader) + RING_SIZE <= RING_TOTAL, "ring too big");

struct Ring {
  RingHeader h;
  char       data[RING_SIZE];
};

inline void ringReset(Ring &r) {
  memset(&r.h, 0, sizeof(r.h));
  r.h.magic     = RING_MAGIC;
  r.h.magic_inv = ~RING_MAGIC;
}

// After a power loss (or an update that moved the ring) the content is random
inline bool ringValid(const Ring &r) {
  return (r.h.magic == RING_MAGIC) && (r.h.magic_inv == ~RING_MAGIC) &&
         ((uint32_t)(r.h.head - r.h.tail) <= RING_SIZE);
}

inline size_t ringUsed(const Ring &r) {
  return (uint32_t)(__atomic_load_n(&r.h.head, __ATOMIC_ACQUIRE) -
                    __atomic_load_n(&r.h.tail, __ATOMIC_ACQUIRE));
}

// All or nothing: a line is never cut in half
inline bool ringPush(Ring &r, const char *s, size_t len) {
  if (len > RING_SIZE - ringUsed(r)) return false;
  uint32_t head = r.h.head;
  size_t pos    = head % RING_SIZE;
  size_t first  = RING_SIZE - pos;
  if (first > len) first = len;
  memcpy(r.data + pos, s, first);
  memcpy(r.data, s + first, len - first);
  __atomic_store_n(&r.h.head, head + (uint32_t)len, __ATOMIC_RELEASE);
  return true;
}

// Oldest bytes that lie in one piece; ringDrop() them once they are saved
inline size_t ringPeek(const Ring &r, const char *&s) {
  size_t used  = ringUsed(r);
  size_t pos   = r.h.tail % RING_SIZE;
  size_t piece = RING_SIZE - pos;
  s = r.data + pos;
  return (used < piece) ? used : piece;
}

inline void ringDrop(Ring &r, size_t len) {
  __atomic_store_n(&r.h.tail, r.h.tail + (uint32_t)len, __ATOMIC_RELEASE);
}

/*****************************************************************************/
// Private data

// 32 hex digits, or the text as it may show up in a log line
struct Secrets {
  char guid[33];
  char auth_key[33];
  char ssid[33];
  char wifi_password[65];
  char email[257];
};

constexpr char HIDDEN[] = "***";

// Replaces text[pos, pos + len) with *** (or the tail of it for short parts)
inline void hideRange(char *text, size_t pos, size_t len) {
  size_t n = sizeof(HIDDEN) - 1;
  if (len < n) n = len;
  memcpy(text + pos, HIDDEN, n);
  memmove(text + pos + n, text + pos + len, strlen(text + pos + len) + 1);
}

// Hides every occurrence. A line cut at the buffer end may stop inside the
// secret: then its beginning (4+ characters) is hidden as well.
inline void hideValue(char *text, const char *secret, size_t min_len,
                      bool truncated) {
  size_t n = strlen(secret);
  if (n < min_len) return;

  for (size_t i = 0; text[i]; i++) {
    if (strncasecmp(text + i, secret, n) == 0) {
      hideRange(text, i, n);
      i += sizeof(HIDDEN) - 2;
    }
  }
  if (!truncated) return;

  size_t len = strlen(text);
  for (size_t k = (len < n - 1) ? len : n - 1; k >= 4; k--) {
    if (strncasecmp(text + len - k, secret, k) == 0) {
      hideRange(text, len - k, k);
      return;
    }
  }
}

inline bool isHexDigit(char c) {
  return ((c >= '0') && (c <= '9')) || ((c >= 'a') && (c <= 'f')) ||
         ((c >= 'A') && (c <= 'F'));
}

// By value once the settings are known, and by the wording of the known log
// lines, which also covers the first lines after a start and short names.
inline void hidePrivateData(char *text, const Secrets &s, bool truncated) {

  hideValue(text, s.auth_key, 32, truncated);
  hideValue(text, s.guid, 32, truncated);
  hideValue(text, s.wifi_password, 8, truncated);
  hideValue(text, s.email, 5, truncated);
  // a short network name could be an everyday word of the log
  hideValue(text, s.ssid, 6, truncated);

  char *p = strstr(text, "GUID: ");
  if (p) {
    p += 6;
    size_t n = 0;
    while (isHexDigit(p[n])) n++;
    if (n) hideRange(p, 0, n);
  }

  // before "SSID: ", which is a part of it
  if ((p = strstr(text, "BSSID: ")) != nullptr) {
    p += 7;
    size_t n = 0;
    while (isHexDigit(p[n]) || (p[n] == ':')) n++;
    if (n) hideRange(p, 0, n);
  }

  if ((p = strstr(text, "SSID: \"")) != nullptr) {
    p += 7;
    char *end = strrchr(p, '"');
    size_t n  = end ? (size_t)(end - p) : strlen(p);
    if (n) hideRange(p, 0, n);
  }

  // log lines that end with something private
  static const char *const kMarkers[] = {
    "SwitchBot device token: ", "SwitchBot device json payload: ",
    "Invalid URL (missing path): ", "Z2S_SOLAR_LOCATION = ",
    "solar location CSV: ",
  };
  for (const char *marker : kMarkers) {
    if ((p = strstr(text, marker)) == nullptr) continue;
    p += strlen(marker);
    size_t n = strcspn(p, "\r\n");
    if (n) hideRange(p, 0, n);
  }

  // "HTTP #3 GET host/path -> 200": Lua requests, paths may hold keys
  if (strncmp(text, "HTTP #", 6) == 0) {
    char *slash = strchr(text, '/');
    char *arrow = slash ? strstr(slash, " -> ") : nullptr;
    if (slash && (arrow || truncated)) {
      size_t n = arrow ? (size_t)(arrow - slash) : strlen(slash);
      if (n > 1) hideRange(slash, 1, n - 1);
    }
  }
}

/*****************************************************************************/

// Adds text to out as one log entry: CR LF line ends, further lines of a
// multi-line message indented, other control characters as '.'.
// Returns the new length; out always has room left for the final CR LF.
inline size_t appendClean(char *out, size_t size, size_t len,
                          const char *text) {
  bool line_break = false, any = false;

  for (; *text; text++) {
    char c = *text;
    if (c == '\r') continue;
    if (c == '\n') {
      line_break = any;  // leading and trailing empty lines are dropped
      continue;
    }
    size_t need = line_break ? 5 : 1;
    if (len + need + 2 > size) break;
    if (line_break) {
      memcpy(out + len, "\r\n  ", 4);
      len += 4;
      line_break = false;
    }
    if ((((uint8_t)c < 0x20) && (c != '\t')) || ((uint8_t)c == 0x7F) ||
        ((uint8_t)c == 0xFF))
      c = '.';
    out[len++] = c;
    any = true;
  }
  out[len++] = '\r';
  out[len++] = '\n';
  return len;
}

}  // namespace Z2S_Diag
