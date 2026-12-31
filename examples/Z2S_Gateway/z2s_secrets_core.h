#pragma once

// Rules for stored keys ({{name}} in z2s.http), without Arduino code so that
// tools/http_host_test can test them.
//
// File text, one key per line: name TAB host TAB value LF

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>   // CONFIG_SPIRAM
#endif

#include "z2s_http_core.h"

namespace z2s_secrets {

constexpr size_t NAME_MAX_LEN  = 24;
constexpr size_t VALUE_MAX_LEN = 512;
constexpr size_t MAX_KEYS      = 8;
#if CONFIG_SPIRAM
constexpr size_t FILE_MAX      = 5120;   // 8 keys of any length: new tokens always fit
#else
constexpr size_t FILE_MAX      = 4096;
#endif
constexpr size_t SAVE_MAX      = 4;      // fields of one answer (z2s.http save)

inline bool nameChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == '-';
}

inline bool nameOk(const char *s, size_t n) {
  if (n == 0 || n > NAME_MAX_LEN) return false;
  for (size_t i = 0; i < n; i++) if (!nameChar(s[i])) return false;
  return true;
}

// Host name only: no scheme, port or path
inline bool hostOk(const char *s, size_t n) {
  if (n == 0 || n >= z2s_http::HOST_MAX) return false;
  for (size_t i = 0; i < n; i++) if (!z2s_http::hostCharOk(s[i])) return false;
  return true;
}

// Printable ASCII, no spaces at the ends: it goes into a header line
inline bool valueOk(const char *s, size_t n) {
  if (n == 0 || n > VALUE_MAX_LEN || s[0] == ' ' || s[n - 1] == ' ') return false;
  for (size_t i = 0; i < n; i++) if (s[i] < 0x20 || s[i] > 0x7E) return false;
  return true;
}

// Next {{name}} in s[from..n). false: none. "{{" with anything else after it
// is ordinary text.
inline bool findPlaceholder(const char *s, size_t n, size_t from,
                            size_t &start, size_t &name_len) {
  for (size_t i = from; i + 5 <= n; i++) {
    if (s[i] != '{' || s[i + 1] != '{') continue;
    size_t e = i + 2;
    while (e < n && nameChar(s[e])) e++;
    if (nameOk(s + i + 2, e - i - 2) && e + 1 < n && s[e] == '}' && s[e + 1] == '}') {
      start = i;
      name_len = e - i - 2;
      return true;
    }
  }
  return false;
}

inline bool hasPlaceholder(const char *s, size_t n) {
  size_t a, b;
  return s && findPlaceholder(s, n, 0, a, b);
}

struct Entry {
  const char *name, *host, *value;
  size_t      name_len, host_len, value_len;
  size_t      line_len;    // with the LF
};

// Reads the line at text[pos]. false: end of the text or a damaged line.
inline bool entryAt(const char *text, size_t len, size_t pos, Entry &e) {
  if (pos >= len) return false;
  const char *p = text + pos;
  const char *lf = static_cast<const char *>(memchr(p, '\n', len - pos));
  if (!lf) return false;
  const char *t1 = static_cast<const char *>(memchr(p, '\t', lf - p));
  if (!t1) return false;
  const char *t2 = static_cast<const char *>(memchr(t1 + 1, '\t', lf - t1 - 1));
  if (!t2) return false;
  e.name  = p;      e.name_len  = t1 - p;
  e.host  = t1 + 1; e.host_len  = t2 - t1 - 1;
  e.value = t2 + 1; e.value_len = lf - t2 - 1;
  e.line_len = lf - p + 1;
  return nameOk(e.name, e.name_len) && hostOk(e.host, e.host_len) &&
         valueOk(e.value, e.value_len);
}

inline bool find(const char *text, size_t len, const char *name, size_t name_len, Entry &e) {
  for (size_t pos = 0; entryAt(text, len, pos, e); pos += e.line_len)
    if (e.name_len == name_len && !memcmp(e.name, name, name_len)) return true;
  return false;
}

// How a value is written: as it is, percent-encoded, or inside a JSON string
enum class Enc : uint8_t { RAW = 0, URL, JSON };

enum class Expand : uint8_t { OK = 0, NO_KEY, OTHER_HOST, TOO_LONG };

// Copies in to out (NUL-terminated) with every {{name}} replaced. A key is
// only given to its own host.
// bad/bad_len: the name an error is about.
inline Expand expand(const char *in, size_t n, const char *keys, size_t keys_len,
                     const char *host, Enc enc, char *out, size_t cap, size_t &out_len,
                     const char *&bad, size_t &bad_len) {
  size_t o = 0, pos = 0;
  auto put = [&](const char *s, size_t k) {
    if (o + k >= cap) return false;
    memcpy(out + o, s, k);
    o += k;
    return true;
  };
  for (;;) {
    size_t start = 0, name_len = 0;
    const bool more = findPlaceholder(in, n, pos, start, name_len);
    if (!put(in + pos, (more ? start : n) - pos)) return Expand::TOO_LONG;
    if (!more) break;
    bad = in + start + 2;
    bad_len = name_len;
    Entry e;
    if (!find(keys, keys_len, bad, name_len, e)) return Expand::NO_KEY;
    if (strlen(host) != e.host_len || !z2s_http::ieq(host, e.host, e.host_len))
      return Expand::OTHER_HOST;
#if CONFIG_SPIRAM
    if (enc == Enc::JSON) {              // printable ASCII: only these two need it
      for (size_t i = 0; i < e.value_len; i++) {
        const char c = e.value[i];
        if ((c == '"' || c == '\\') && !put("\\", 1)) return Expand::TOO_LONG;
        if (!put(&c, 1)) return Expand::TOO_LONG;
      }
    } else
#endif
    if (enc == Enc::URL) {
      const size_t need = z2s_http::urlEncode(e.value, e.value_len, nullptr, 0);
      if (o + need >= cap) return Expand::TOO_LONG;
      z2s_http::urlEncode(e.value, e.value_len, out + o, cap - o);
      o += need;
    } else if (!put(e.value, e.value_len)) {
      return Expand::TOO_LONG;
    }
    pos = start + name_len + 4;
  }
  out[o] = '\0';
  out_len = o;
  return Expand::OK;
}

#if CONFIG_SPIRAM
// A new value for a stored key, from an answer
struct NewValue {
  const char *name, *value;
};

// Copies the text of the keys file with new values for some keys. Names, hosts
// and all other lines stay. Every key must exist already and belong to host,
// otherwise nothing of out may be used. bad: the name an error is about.
inline Expand replaceValues(const char *text, size_t len, const char *host,
                            const NewValue *items, size_t n, char *out, size_t cap,
                            size_t &out_len, const char *&bad) {
  for (size_t i = 0; i < n; i++) {
    Entry e;
    bad = items[i].name;
    if (!find(text, len, bad, strlen(bad), e)) return Expand::NO_KEY;
    if (strlen(host) != e.host_len || !z2s_http::ieq(host, e.host, e.host_len))
      return Expand::OTHER_HOST;
  }
  size_t o = 0;
  Entry e;
  for (size_t pos = 0; entryAt(text, len, pos, e); pos += e.line_len) {
    const char *value = e.value;
    size_t value_len = e.value_len;
    for (size_t i = 0; i < n; i++) {
      if (strlen(items[i].name) == e.name_len && !memcmp(items[i].name, e.name, e.name_len)) {
        value = items[i].value;
        value_len = strlen(value);
      }
    }
    const size_t head = e.value - e.name;    // name TAB host TAB
    if (o + head + value_len + 1 > cap) return Expand::TOO_LONG;
    memcpy(out + o, e.name, head);       o += head;
    memcpy(out + o, value, value_len);   o += value_len;
    out[o++] = '\n';
  }
  out_len = o;
  return Expand::OK;
}

// The Content-Type of a request says how keys go into its body. RAW: no
// type that a key can be written into.
inline Enc bodyEnc(const char *headers, size_t len) {
  static const char NAME[] = "content-type:";
  const size_t nl = sizeof(NAME) - 1;
  for (size_t pos = 0; pos < len; ) {
    const char *line = headers + pos;
    const char *lf = static_cast<const char *>(memchr(line, '\n', len - pos));
    const size_t n = lf ? (size_t)(lf - line) : len - pos;
    if (n > nl && z2s_http::ieq(NAME, line, nl)) {
      size_t a = nl;
      while (a < n && line[a] == ' ') a++;
      size_t e = a;                          // without "; charset=..."
      while (e < n && line[e] != ';' && line[e] != ' ' && line[e] != '\r') e++;
      auto is = [&](const char *t) {
        return strlen(t) == e - a && z2s_http::ieq(t, line + a, e - a);
      };
      if (is("application/json") || (e - a > 5 && z2s_http::ieq("+json", line + e - 5, 5)))
        return Enc::JSON;
      return is("application/x-www-form-urlencoded") ? Enc::URL : Enc::RAW;
    }
    pos += n + 1;
  }
  return Enc::RAW;
}
#endif

}  // namespace z2s_secrets
