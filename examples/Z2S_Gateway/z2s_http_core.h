#pragma once

// HTTP client core for z2s.http (Lua): URL parsing, request header checks,
// an incremental HTTP/1.1 response parser (Content-Length, chunked, or
// close-delimited bodies) and JSON path extraction.
//
// No Arduino or FreeRTOS dependencies: the transport lives in z2s_http.cpp,
// and tools/http_host_test builds this header on a PC (ASan, fuzzing).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace z2s_http {

/*****************************************************************************/
// URL

constexpr size_t HOST_MAX = 64;    // incl. '\0'

struct Url {
  bool        tls = false;
  uint16_t    port = 80;
  char        host[HOST_MAX] = {};
  const char *path = "/";          // points into the parsed string
};

inline bool hostCharOk(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_';
}

// "http[s]://host[:port][/path?query]". No user info, no IPv6 literals.
// Returns false and sets *err on a bad URL. 'path' points into 'url'
// ("/" when the URL has no path).
inline bool parseUrl(const char *url, Url &out, const char **err) {

  *err = nullptr;
  out = Url{};
  const char *p;
  if (strncmp(url, "http://", 7) == 0) {
    p = url + 7; out.tls = false; out.port = 80;
  } else if (strncmp(url, "https://", 8) == 0) {
    p = url + 8; out.tls = true; out.port = 443;
  } else {
    *err = "URL must start with http:// or https://";
    return false;
  }

  size_t h = 0;
  while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') {
    if (*p == '@') { *err = "user:password@ in URLs is not supported"; return false; }
    if (!hostCharOk(*p)) { *err = "bad character in host name"; return false; }
    if (h >= HOST_MAX - 1) { *err = "host name too long"; return false; }
    out.host[h++] = *p++;
  }
  out.host[h] = '\0';
  if (h == 0) { *err = "no host in URL"; return false; }

  if (*p == ':') {
    p++;
    uint32_t port = 0;
    size_t digits = 0;
    while (*p >= '0' && *p <= '9') {
      port = port * 10 + (uint32_t)(*p - '0');
      if (port > 65535) { *err = "bad port"; return false; }
      p++; digits++;
    }
    if (digits == 0 || port == 0) { *err = "bad port"; return false; }
    out.port = (uint16_t)port;
  }

  if (*p == '/') {
    out.path = p;
  } else if (*p == '?') {
    out.path = p;                  // "http://h?x" -> "?x", fixed when sent
  } else if (*p == '#' || *p == '\0') {
    out.path = "/";
  } else {
    *err = "bad URL";
    return false;
  }

  // the path is sent as is: no spaces or control characters
  for (const char *q = out.path; *q && *q != '#'; q++) {
    if ((unsigned char)*q <= 0x20 || *q == 0x7F) {
      *err = "URL path has spaces or control characters (use z2s.urlencode)";
      return false;
    }
  }
  return true;
}

// Length of the request target to send: the path up to '#'.
inline size_t pathLen(const char *path) {
  const char *h = strchr(path, '#');
  return h ? (size_t)(h - path) : strlen(path);
}

/*****************************************************************************/
// Request headers from Lua

inline bool tokenChar(char c) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
    return true;
  return strchr("!#$%&'*+-.^_`|~", c) != nullptr && c != '\0';
}

inline bool headerNameOk(const char *s, size_t n) {
  if (n == 0 || n > 64) return false;
  for (size_t i = 0; i < n; i++) if (!tokenChar(s[i])) return false;
  return true;
}

// No CR/LF/NUL (header injection) and no other control characters but tab.
inline bool headerValueOk(const char *s, size_t n) {
  for (size_t i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c == '\t') continue;
    if (c < 0x20 || c == 0x7F) return false;
  }
  return true;
}

inline bool ieq(const char *a, const char *b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
    if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
    if (x != y) return false;
  }
  return true;
}

// Headers the client writes itself.
inline bool headerReserved(const char *s, size_t n) {
  static const char *const names[] = {
    "host", "content-length", "connection", "transfer-encoding", "te",
    "upgrade", "keep-alive", "accept-encoding"
  };
  for (const char *r : names)
    if (strlen(r) == n && ieq(s, r, n)) return true;
  return false;
}

enum Method : uint8_t { GET = 0, POST, PUT, PATCH, DEL, HEAD, METHOD_COUNT };

inline const char *methodName(uint8_t m) {
  static const char *const n[] = {"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD"};
  return m < METHOD_COUNT ? n[m] : "GET";
}

inline int methodFromName(const char *s) {
  for (uint8_t m = 0; m < METHOD_COUNT; m++) {
    const char *n = methodName(m);
    if (strlen(n) == strlen(s) && ieq(n, s, strlen(n))) return m;
  }
  return -1;
}

/*****************************************************************************/
// Redirects

// Builds the next URL from a Location header: absolute http(s) URL, or an
// absolute path on the same origin. Returns false for anything else
// (relative paths, other schemes, too long).
inline bool resolveRedirect(const Url &cur, const char *location,
                            char *out, size_t out_size) {

  if (strncmp(location, "http://", 7) == 0 || strncmp(location, "https://", 8) == 0) {
    size_t n = strlen(location);
    if (n + 1 > out_size) return false;
    memcpy(out, location, n + 1);
    return true;
  }
  if (location[0] == '/' && location[1] != '/') {
    bool default_port = (cur.tls && cur.port == 443) || (!cur.tls && cur.port == 80);
    int n;
    if (default_port)
      n = snprintf(out, out_size, "%s://%s%s", cur.tls ? "https" : "http",
                   cur.host, location);
    else
      n = snprintf(out, out_size, "%s://%s:%u%s", cur.tls ? "https" : "http",
                   cur.host, (unsigned)cur.port, location);
    return n > 0 && (size_t)n < out_size;
  }
  return false;
}

inline bool isRedirect(int status) {
  return status == 301 || status == 302 || status == 303 ||
         status == 307 || status == 308;
}

/*****************************************************************************/
// Response parser

struct BodySink {
  virtual void body(const uint8_t *data, size_t n) = 0;
  virtual ~BodySink() = default;
};

class ResponseParser {
 public:
  static constexpr size_t LINE_CAP     = 256;  // longer header lines are cut
  static constexpr size_t LOCATION_MAX = 256;

  enum class State : uint8_t {
    STATUS, HEADERS, BODY_LENGTH, BODY_CLOSE, CHUNK_SIZE, CHUNK_DATA,
    CHUNK_DATA_END, TRAILERS, DONE, FAILED
  };

  // head_request: no body follows whatever the headers say
  explicit ResponseParser(bool head_request = false) : _head(head_request) {}

  // Feeds bytes; body bytes go to sink. Returns false once the response is
  // malformed (error() says why). Bytes after DONE are ignored.
  bool feed(const uint8_t *data, size_t n, BodySink &sink) {
    _received += n;
    size_t i = 0;
    while (i < n) {
      switch (_state) {
        case State::DONE:
          return true;
        case State::FAILED:
          return false;

        case State::BODY_LENGTH: {
          size_t take = n - i;
          if ((uint64_t)take > _remaining) take = (size_t)_remaining;
          sink.body(data + i, take);
          i += take;
          _remaining -= take;
          if (_remaining == 0) _state = State::DONE;
          break;
        }
        case State::BODY_CLOSE:
          sink.body(data + i, n - i);
          i = n;
          break;

        case State::CHUNK_DATA: {
          size_t take = n - i;
          if ((uint64_t)take > _remaining) take = (size_t)_remaining;
          sink.body(data + i, take);
          i += take;
          _remaining -= take;
          if (_remaining == 0) { _state = State::CHUNK_DATA_END; _line_len = 0; }
          break;
        }

        default: {
          // line-based states
          char c = (char)data[i++];
          if (c == '\n') {
            size_t len = _line_len;
            if (len && _line[len - 1] == '\r') len--;
            _line[len < LINE_CAP ? len : LINE_CAP - 1] = '\0';
            bool cut = _line_cut;
            _line_len = 0;
            _line_cut = false;
            if (!onLine(_line, len, cut)) { _state = State::FAILED; return false; }
          } else {
            if (_line_len < LINE_CAP - 1) _line[_line_len++] = c;
            else _line_cut = true;
            if (++_line_total > 8192 && (_state == State::STATUS || _state == State::HEADERS)) {
              return fail("response headers too long");
            }
          }
          break;
        }
      }
    }
    return _state != State::FAILED;
  }

  // Call when the connection is closed by the peer. Returns true if the
  // response is complete.
  bool finish() {
    if (_state == State::BODY_CLOSE) _state = State::DONE;
    if (_state == State::DONE) return true;
    if (_state != State::FAILED) {
      _error = (_state == State::STATUS || _state == State::HEADERS)
               ? "connection closed before the response headers"
               : "connection closed before the end of the body";
    }
    return false;
  }

  bool done() const { return _state == State::DONE; }
  size_t received() const { return _received; }  // raw bytes fed
  bool failed() const { return _state == State::FAILED; }
  bool headersDone() const { return _state > State::HEADERS; }
  int  status() const { return _status; }
  bool chunked() const { return _chunked; }
  int64_t contentLength() const { return _content_length; }
  const char *location() const { return _location; }
  const char *error() const { return _error ? _error : ""; }
  State state() const { return _state; }

 private:
  bool fail(const char *e) { _error = e; _state = State::FAILED; return false; }

  static bool parseDecimal(const char *s, size_t n, int64_t &out) {
    while (n && (*s == ' ' || *s == '\t')) { s++; n--; }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (n == 0 || n > 15) return false;
    int64_t v = 0;
    for (size_t i = 0; i < n; i++) {
      if (s[i] < '0' || s[i] > '9') return false;
      v = v * 10 + (s[i] - '0');
    }
    out = v;
    return true;
  }

  bool onLine(const char *line, size_t len, bool cut) {
    switch (_state) {
      case State::STATUS: {
        if (len == 0 && !_seen_status_blank) {  // tolerate one leading CRLF
          _seen_status_blank = true;
          return true;
        }
        // "HTTP/1.x SSS reason"
        if (len < 12 || strncmp(line, "HTTP/1.", 7) != 0 || line[8] != ' ')
          return fail("not an HTTP/1.x response");
        int st = 0;
        for (int k = 9; k < 12; k++) {
          if (line[k] < '0' || line[k] > '9') return fail("bad status code");
          st = st * 10 + (line[k] - '0');
        }
        if (len > 12 && line[12] != ' ') return fail("bad status line");
        if (st < 100) return fail("bad status code");
        _status = st;
        _http10 = (line[7] == '0');
        _state = State::HEADERS;
        return true;
      }

      case State::HEADERS: {
        if (len == 0) return headersEnd();
        if (line[0] == ' ' || line[0] == '\t') return true;   // obs-fold
        const char *colon = (const char *)memchr(line, ':', len < LINE_CAP ? len : LINE_CAP - 1);
        if (!colon) return fail("bad header line");
        size_t name_len = (size_t)(colon - line);
        const char *v = colon + 1;
        size_t vlen = strlen(v);
        while (vlen && (*v == ' ' || *v == '\t')) { v++; vlen--; }
        while (vlen && (v[vlen - 1] == ' ' || v[vlen - 1] == '\t')) vlen--;

        if (name_len == 14 && ieq(line, "content-length", 14)) {
          if (cut) return fail("bad Content-Length");
          int64_t cl;
          if (!parseDecimal(v, vlen, cl)) return fail("bad Content-Length");
          if (_content_length >= 0 && _content_length != cl)
            return fail("conflicting Content-Length");
          _content_length = cl;
        } else if (name_len == 17 && ieq(line, "transfer-encoding", 17)) {
          // the last coding must be chunked (RFC 9112 6.1)
          if (vlen >= 7 && ieq(v + vlen - 7, "chunked", 7)) _chunked = true;
          else return fail("unsupported Transfer-Encoding");
        } else if (name_len == 8 && ieq(line, "location", 8)) {
          if (cut || vlen >= LOCATION_MAX) {
            _location[0] = '\0';   // too long to follow
          } else {
            memcpy(_location, v, vlen);
            _location[vlen] = '\0';
          }
        }
        return true;
      }

      case State::CHUNK_SIZE: {
        // hex size, optional ";ext"
        size_t k = 0;
        uint64_t sz = 0;
        size_t digits = 0;
        while (k < len) {
          char c = line[k];
          int d;
          if (c >= '0' && c <= '9') d = c - '0';
          else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
          else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
          else break;
          if (++digits > 8) return fail("chunk too large");
          sz = sz * 16 + (uint64_t)d;
          k++;
        }
        if (digits == 0) return fail("bad chunk size");
        while (k < len && (line[k] == ' ' || line[k] == '\t')) k++;
        if (k < len && line[k] != ';') return fail("bad chunk size");
        if (sz == 0) { _state = State::TRAILERS; return true; }
        _remaining = sz;
        _state = State::CHUNK_DATA;
        return true;
      }

      case State::CHUNK_DATA_END:
        if (len != 0) return fail("missing CRLF after chunk");
        _state = State::CHUNK_SIZE;
        return true;

      case State::TRAILERS:
        if (len == 0) _state = State::DONE;
        return true;

      default:
        return fail("parser state");
    }
  }

  bool headersEnd() {
    if (_status >= 100 && _status < 200) {   // 100 Continue etc.: next response
      _state = State::STATUS;
      _content_length = -1;
      _chunked = false;
      _location[0] = '\0';
      _seen_status_blank = false;
      _line_total = 0;
      return true;
    }
    if (_head || _status == 204 || _status == 304) {
      _state = State::DONE;
      return true;
    }
    if (_chunked) {
      if (_http10) return fail("chunked in an HTTP/1.0 response");
      _state = State::CHUNK_SIZE;   // Transfer-Encoding wins over Content-Length
      return true;
    }
    if (_content_length >= 0) {
      _remaining = (uint64_t)_content_length;
      _state = _remaining ? State::BODY_LENGTH : State::DONE;
      return true;
    }
    _state = State::BODY_CLOSE;
    return true;
  }

  State    _state = State::STATUS;
  bool     _head = false;
  bool     _http10 = false;
  bool     _chunked = false;
  bool     _line_cut = false;
  bool     _seen_status_blank = false;
  int      _status = 0;
  int64_t  _content_length = -1;
  uint64_t _remaining = 0;
  size_t   _line_len = 0;
  size_t   _line_total = 0;
  const char *_error = nullptr;
  size_t _received = 0;
  char     _line[LINE_CAP] = {};
  char     _location[LOCATION_MAX] = {};
};

/*****************************************************************************/
// Growable body buffer with a hard cap

class BodyBuffer : public BodySink {
 public:
  using AllocFn   = void *(*)(size_t);
  using ReallocFn = void *(*)(void *, size_t);

  BodyBuffer(size_t cap, ReallocFn re = ::realloc) : _cap(cap), _realloc(re) {}
  ~BodyBuffer() override { free(_buf); }
  BodyBuffer(const BodyBuffer &) = delete;
  BodyBuffer &operator=(const BodyBuffer &) = delete;

  void body(const uint8_t *data, size_t n) override {
    _total += n;
    if (_oom) return;
    size_t room = _cap - _len;
    size_t take = n < room ? n : room;
    if (take < n) _truncated = true;
    if (!take) return;
    if (_len + take + 1 > _alloc) {
      size_t want = _alloc ? _alloc * 2 : 512;
      while (want < _len + take + 1) want *= 2;
      if (want > _cap + 1) want = _cap + 1;
      void *p = _realloc(_buf, want);
      if (!p) { _oom = true; _truncated = true; return; }
      _buf = (char *)p;
      _alloc = want;
    }
    memcpy(_buf + _len, data, take);
    _len += take;
    _buf[_len] = '\0';
  }

  // Takes the memory for a full body at once. false: there is no such block.
  bool reserveAll() {
    void *p = _realloc(_buf, _cap + 1);
    if (!p) return false;
    _buf = (char *)p;
    _buf[_len] = '\0';
    _alloc = _cap + 1;
    return true;
  }

  const char *data() const { return _buf ? _buf : ""; }
  size_t size() const { return _len; }
  size_t total() const { return _total; }     // bytes received, also past cap
  bool truncated() const { return _truncated; }
  bool oom() const { return _oom; }
  // overwrites what was received
  void wipe() {
    volatile char *v = _buf;
    for (size_t i = 0; i < _len; i++) v[i] = 0;
    _len = 0;
  }
  // hands the buffer over (caller frees)
  char *release() { char *b = _buf; _buf = nullptr; _len = _alloc = 0; return b; }

 private:
  size_t    _cap;
  ReallocFn _realloc;
  char     *_buf = nullptr;
  size_t    _len = 0, _alloc = 0, _total = 0;
  bool      _truncated = false, _oom = false;
};

/*****************************************************************************/
// Percent-encoding (z2s.urlencode)

inline size_t urlEncode(const char *in, size_t n, char *out, size_t out_size) {
  static const char hex[] = "0123456789ABCDEF";
  size_t o = 0;
  for (size_t i = 0; i < n; i++) {
    unsigned char c = (unsigned char)in[i];
    bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
    if (plain) {
      if (o + 1 < out_size) out[o] = (char)c;
      o += 1;
    } else {
      if (o + 3 < out_size) { out[o] = '%'; out[o + 1] = hex[c >> 4]; out[o + 2] = hex[c & 15]; }
      o += 3;
    }
  }
  if (out_size) out[o < out_size ? o : out_size - 1] = '\0';
  return o;   // length needed (without '\0')
}

/*****************************************************************************/
// JSON path syntax (no ArduinoJson needed)

constexpr size_t JSON_PATH_MAX = 96;

inline bool segmentIsIndex(const char *s, size_t n, size_t &idx) {
  if (n == 0 || n > 5) return false;
  size_t v = 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
    v = v * 10 + (size_t)(s[i] - '0');
  }
  idx = v;
  return true;
}

// A filtered ArduinoJson parse skips what it does not keep and reports Ok
// for "<html>...": check the first character ourselves.
inline bool jsonStartsLikeJson(const char *src, size_t len) {
  size_t i = 0;
  while (i < len && (src[i] == ' ' || src[i] == '\t' || src[i] == '\r' ||
                     src[i] == '\n')) i++;
  if (i + 3 <= len && (unsigned char)src[i] == 0xEF &&
      (unsigned char)src[i + 1] == 0xBB && (unsigned char)src[i + 2] == 0xBF) i += 3;  // BOM
  return i < len && (src[i] == '{' || src[i] == '[');
}

// The first "*" that is a whole path segment, nullptr without one
inline const char *jsonStar(const char *path) {
  for (const char *p = path; (p = strchr(p, '*')) != nullptr; p++) {
    if ((p == path || p[-1] == '.') && (p[1] == '.' || p[1] == '\0')) return p;
  }
  return nullptr;
}

inline bool jsonPathOk(const char *path) {
  size_t n = strlen(path);
  if (n == 0 || n >= JSON_PATH_MAX) return false;
  if (path[0] == '.' || path[n - 1] == '.' || strstr(path, "..")) return false;
  const char *star = jsonStar(path);
  return !star || !jsonStar(star + 1);       // one list, not a list of lists
}

}  // namespace z2s_http

/*****************************************************************************/
// JSON paths (ArduinoJson): "main.temp", "list.0.dt", "a.b.2"
//
// A "*" segment takes every element of an array: "news.*.title" is the list
// of all titles (one star per path).
// A path segment that is all digits indexes an array (or a numeric key of
// an object). The filter keeps only the requested leaves, so a 20 KB
// response parses into a few hundred bytes.

#if defined(ARDUINOJSON_VERSION) || defined(Z2S_HTTP_WITH_JSON)
#include <ArduinoJson.h>

namespace z2s_http {

// Adds one path to the filter document. Array segments in a filter use
// element 0 for "every element", so "list.3.x" keeps "x" of every element
// of "list" (the value is still read from element 3).
inline bool jsonFilterAdd(JsonDocument &filter, const char *path) {
  if (!jsonPathOk(path)) return false;
  JsonVariant cur = filter.as<JsonVariant>();
  char seg[JSON_PATH_MAX];
  const char *p = path;
  while (true) {
    const char *dot = strchr(p, '.');
    size_t n = dot ? (size_t)(dot - p) : strlen(p);
    memcpy(seg, p, n);
    seg[n] = '\0';
    size_t idx;
    bool last = (dot == nullptr);
    JsonVariant next;
    const bool star = (n == 1 && seg[0] == '*');
    if ((star || segmentIsIndex(seg, n, idx)) && (cur.is<JsonArray>() || cur.isNull())) {
      // keep both readings: array element and object key "3"
      JsonArray arr = cur.is<JsonArray>() ? cur.as<JsonArray>() : cur.to<JsonArray>();
      if (arr.size() == 0) arr.add<JsonVariant>();
      next = arr[0];
    } else {
      if (!cur.is<JsonObject>()) {
        if (cur.isNull()) cur.to<JsonObject>();
        else if (cur.is<bool>()) return true;     // already keeps everything below
        else return false;                        // object vs array clash
      }
      JsonVariant child = cur[seg];
      if (child.is<bool>()) return true;          // a shorter path keeps it all
      next = child.isNull() ? cur[seg].to<JsonVariant>() : child;
    }
    if (last) {
      next.set(true);
      return !filter.overflowed();
    }
    cur = next;
    p = dot + 1;
  }
}

inline JsonVariantConst jsonGet(JsonVariantConst root, const char *path) {
  JsonVariantConst cur = root;
  char seg[JSON_PATH_MAX];
  const char *p = path;
  while (true) {
    const char *dot = strchr(p, '.');
    size_t n = dot ? (size_t)(dot - p) : strlen(p);
    if (n >= sizeof(seg)) return JsonVariantConst();
    memcpy(seg, p, n);
    seg[n] = '\0';
    size_t idx;
    if (cur.is<JsonArrayConst>()) {
      if (!segmentIsIndex(seg, n, idx)) return JsonVariantConst();
      cur = cur[idx];
    } else if (cur.is<JsonObjectConst>()) {
      cur = cur[(const char *)seg];
    } else {
      return JsonVariantConst();
    }
    if (cur.isNull() || !dot) return cur;
    p = dot + 1;
  }
}

// Calls f(element) for every element of the list a path gives: the array it
// points to, or with "*" the rest of the path read from each element (null
// where it is missing, so lists of the same array stay in step). f returns
// false to stop. False when the path gives no list.
template <typename F>
inline bool jsonEach(JsonVariantConst root, const char *path, F f) {
  const char *star = jsonStar(path);
  JsonVariantConst v = root;
  if (!star) {
    v = jsonGet(root, path);
  } else if (star != path) {
    char head[JSON_PATH_MAX];
    const size_t n = (size_t)(star - path) - 1;   // without the dot
    if (n >= sizeof(head)) return false;
    memcpy(head, path, n);
    head[n] = '\0';
    v = jsonGet(root, head);
  }
  if (!v.is<JsonArrayConst>()) return false;
  const char *rest = (star && star[1] == '.') ? star + 2 : nullptr;
  for (JsonVariantConst e : v.as<JsonArrayConst>()) {
    if (!f(rest ? jsonGet(e, rest) : e)) break;
  }
  return true;
}

}  // namespace z2s_http
#endif
