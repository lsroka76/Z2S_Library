#pragma once

// Pure Pushover helpers (no Arduino, no Supla): template rendering and the
// x-www-form-urlencoded request body. Kept header-only so they can be tested
// on a PC. Used by z2s_pushover.cpp.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctype.h>

namespace z2s_po {

/*****************************************************************************/
// Values for templates

enum class ValKind : uint8_t { NIL, BOOL, INT, NUMBER };

struct Val {
  ValKind kind = ValKind::NIL;
  bool    b = false;
  int32_t i = 0;
  double  f = 0.0;
};

// Channel reader and clock callbacks supplied by the caller.
typedef Val  (*ReadFn)(uint8_t ch, const char *field, int32_t phase);
typedef bool (*TimeFn)(bool date, char *out, size_t out_size);

// decimals: 0..3, or -1 = default (up to 2, trailing zeros removed).
inline size_t formatVal(const Val &v, int decimals, char *out, size_t n) {

  if (n == 0) return 0;
  int len = 0;

  switch (v.kind) {
    case ValKind::BOOL:
      len = snprintf(out, n, "%d", v.b ? 1 : 0);
      break;
    case ValKind::INT:
      if (decimals > 0)
        len = snprintf(out, n, "%.*f", decimals, (double)v.i);
      else
        len = snprintf(out, n, "%ld", (long)v.i);
      break;
    case ValKind::NUMBER:
      if (decimals >= 0) {
        len = snprintf(out, n, "%.*f", decimals, v.f);
      } else {
        len = snprintf(out, n, "%.2f", v.f);
        if (len > 0 && (size_t)len < n && strchr(out, '.')) {
          while (len > 0 && out[len - 1] == '0') out[--len] = '\0';
          if (len > 0 && out[len - 1] == '.') out[--len] = '\0';
        }
        if (strcmp(out, "-0") == 0) { out[0] = '0'; out[1] = '\0'; len = 1; }
      }
      break;
    default:
      len = snprintf(out, n, "--");
      break;
  }
  if (len < 0) { out[0] = '\0'; return 0; }
  return ((size_t)len < n) ? (size_t)len : n - 1;
}

/*****************************************************************************/
// Template rendering: {12} {12.humi} {12.voltage.2} {12|1} {time} {date}

namespace detail {

struct Out {
  char  *buf;
  size_t size;
  size_t len = 0;

  void put(char c) {
    if (len + 1 < size) buf[len++] = c;
  }
  void put(const char *s, size_t n) {
    for (size_t k = 0; k < n; k++) put(s[k]);
  }
};

// Parses one placeholder starting at '{'. On success fills the output and
// returns the number of input chars consumed (including braces), else 0.
inline size_t placeholder(const char *p, Out &o, ReadFn rd, TimeFn tm) {

  const char *q = p + 1;
  char tmp[32];

  if (isalpha((unsigned char)*q)) {
    char word[8];
    size_t w = 0;
    while (isalpha((unsigned char)*q) && w < sizeof(word) - 1) word[w++] = *q++;
    word[w] = '\0';
    if (*q != '}') return 0;
    bool is_date = (strcmp(word, "date") == 0);
    if (!is_date && strcmp(word, "time") != 0) return 0;
    if (!(tm && tm(is_date, tmp, sizeof(tmp)))) strcpy(tmp, "--");
    o.put(tmp, strlen(tmp));
    return (size_t)(q - p) + 1;
  }

  if (!isdigit((unsigned char)*q)) return 0;

  int ch = 0, digits = 0;
  while (isdigit((unsigned char)*q) && digits < 4) { ch = ch * 10 + (*q++ - '0'); digits++; }
  if (digits > 3 || ch > 254) return 0;

  char field[16] = {};
  int32_t phase = 0;
  int decimals = -1;

  if (*q == '.') {
    q++;
    size_t f = 0;
    while ((islower((unsigned char)*q) || *q == '_') && f < sizeof(field) - 1)
      field[f++] = *q++;
    if (f == 0) return 0;
    if (*q == '.') {
      q++;
      if (*q < '1' || *q > '3') return 0;
      phase = *q++ - '0';
    }
  }
  if (*q == '|') {
    q++;
    if (*q < '0' || *q > '3') return 0;
    decimals = *q++ - '0';
  }
  if (*q != '}') return 0;

  Val v;
  if (rd) v = rd((uint8_t)ch, field[0] ? field : nullptr, phase);
  size_t n = formatVal(v, decimals, tmp, sizeof(tmp));
  o.put(tmp, n);
  return (size_t)(q - p) + 1;
}

}  // namespace detail

// Returns the length written (always NUL-terminated when out_size > 0).
inline size_t render(const char *in, char *out, size_t out_size,
                     ReadFn rd, TimeFn tm) {

  if (!out || out_size == 0) return 0;
  detail::Out o{out, out_size};

  for (const char *p = in; p && *p; ) {
    if (*p == '{') {
      size_t used = detail::placeholder(p, o, rd, tm);
      if (used) { p += used; continue; }
    }
    o.put(*p++);
  }
  // Do not leave a cut UTF-8 sequence at the end
  if (o.len + 1 >= out_size) {
    size_t k = o.len;
    while (k > 0 && ((unsigned char)out[k - 1] & 0xC0) == 0x80) k--;
    if (k > 0 && ((unsigned char)out[k - 1] & 0x80)) {
      unsigned char lead = (unsigned char)out[k - 1];
      size_t need = (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : 2;
      if (o.len - (k - 1) < need) o.len = k - 1;
    }
  }
  out[o.len] = '\0';
  return o.len;
}

/*****************************************************************************/
// Request body

struct Writer {
  size_t total = 0;
  virtual ~Writer() {}
  virtual void write(const char *s, size_t n) = 0;
  void put(const char *s, size_t n) { write(s, n); total += n; }
  void put(const char *s) { put(s, strlen(s)); }
};

struct CountWriter : Writer {
  void write(const char *, size_t) override {}
};

static constexpr const char *KNOWN_KEYS[] = {
  "title", "sound", "priority", "retry", "expire", "url", "url_title",
  "device", "html", "monospace", "ttl", "timestamp"
};

inline bool isKnownKey(const char *k, size_t n) {
  for (const char *key : KNOWN_KEYS)
    if (strlen(key) == n && strncmp(key, k, n) == 0) return true;
  return false;
}

inline void urlEncode(Writer &w, const char *s, size_t n) {
  static const char hex[] = "0123456789ABCDEF";
  char buf[48];
  size_t b = 0;
  for (size_t k = 0; k < n; k++) {
    unsigned char c = (unsigned char)s[k];
    if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
      buf[b++] = (char)c;
    } else {
      buf[b++] = '%'; buf[b++] = hex[c >> 4]; buf[b++] = hex[c & 0x0F];
    }
    if (b > sizeof(buf) - 4) { w.put(buf, b); b = 0; }
  }
  if (b) w.put(buf, b);
}

// Segment k of the text (split at '&'): known field "key=value" or not.
inline bool segmentField(const char *seg, size_t len, size_t &key_len) {
  const char *eq = (const char *)memchr(seg, '=', len);
  if (!eq) return false;
  key_len = (size_t)(eq - seg);
  return key_len > 0 && isKnownKey(seg, key_len);
}

// Writes token, user, message (first segment plus every '&' segment that is
// not a known field) and then the known fields. Returns the body length.
inline size_t buildBody(Writer &w, const char *api, const char *user,
                        const char *text) {

  w.put("token=");   urlEncode(w, api, strlen(api));
  w.put("&user=");   urlEncode(w, user, strlen(user));
  w.put("&message=");

  size_t message_start = w.total;

  // Pass 1: message parts
  const char *p = text;
  bool first = true;
  while (p) {
    const char *amp = strchr(p, '&');
    size_t len = amp ? (size_t)(amp - p) : strlen(p);
    size_t key_len;
    if (first) {
      urlEncode(w, p, len);
    } else if (!segmentField(p, len, key_len)) {
      urlEncode(w, "&", 1);
      urlEncode(w, p, len);
    }
    first = false;
    p = amp ? amp + 1 : nullptr;
  }
  if (w.total == message_start) w.put("-");  // Pushover needs a message

  // Pass 2: fields
  p = strchr(text, '&');
  while (p) {
    p++;
    const char *amp = strchr(p, '&');
    size_t len = amp ? (size_t)(amp - p) : strlen(p);
    size_t key_len;
    if (segmentField(p, len, key_len)) {
      w.put("&");
      w.put(p, key_len);
      w.put("=");
      urlEncode(w, p + key_len + 1, len - key_len - 1);
    }
    p = amp;
  }
  return w.total;
}

}  // namespace z2s_po
