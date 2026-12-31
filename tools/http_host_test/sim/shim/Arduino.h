#pragma once
#ifndef __cplusplus
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#define PROGMEM
#define PSTR(s) (s)
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define pgm_read_word(p) (*(const uint16_t *)(p))
#define pgm_read_dword(p) (*(const uint32_t *)(p))
#define memcpy_P memcpy
#else
// Host shim: just enough Arduino for ESP_SSLClient + z2s_http.cpp
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <string>
#include <chrono>
#include <thread>
#include <algorithm>

#define PROGMEM
#define PSTR(s) (s)
#define F(s) (s)
typedef const char *PGM_P;
#define memcpy_P memcpy
#define strlen_P strlen
#define strcpy_P strcpy
#define strncpy_P strncpy
#define strcmp_P strcmp
#define snprintf_P snprintf
#define sprintf_P sprintf
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define pgm_read_word(p) (*(const uint16_t *)(p))
#define pgm_read_dword(p) (*(const uint32_t *)(p))

inline unsigned long millis() {
  using namespace std::chrono;
  static auto t0 = steady_clock::now();
  return (unsigned long)duration_cast<milliseconds>(steady_clock::now() - t0).count();
}
inline unsigned long micros() { return millis() * 1000; }
inline void delay(unsigned long ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline void yield() { std::this_thread::yield(); }
inline long random(long max) { return max ? rand() % max : 0; }
inline long random(long a, long b) { return a + random(b - a); }

extern int g_log_level;  // 0 none, 1 e, 2 w, 3 i
#define log_e(fmt, ...) do { if (g_log_level >= 1) fprintf(stderr, "[E] " fmt "\n", ##__VA_ARGS__); } while (0)
#define log_w(fmt, ...) do { if (g_log_level >= 2) fprintf(stderr, "[W] " fmt "\n", ##__VA_ARGS__); } while (0)
#define log_i(fmt, ...) do { if (g_log_level >= 3) fprintf(stderr, "[I] " fmt "\n", ##__VA_ARGS__); } while (0)
#define log_d(fmt, ...) do { } while (0)

class String {
 public:
  String() {}
  String(const char *s) : _s(s ? s : "") {}
  String(const std::string &s) : _s(s) {}
  const char *c_str() const { return _s.c_str(); }
  size_t length() const { return _s.size(); }
  String &operator+=(const char *s) { _s += s; return *this; }
  String &operator+=(const String &s) { _s += s._s; return *this; }
  bool operator==(const String &o) const { return _s == o._s; }
 private:
  std::string _s;
};

class IPAddress {
 public:
  IPAddress() {}
  IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) { _a[0]=a; _a[1]=b; _a[2]=c; _a[3]=d; }
  IPAddress(uint32_t v) { memcpy(_a, &v, 4); }
  operator uint32_t() const { uint32_t v; memcpy(&v, _a, 4); return v; }
  bool operator==(const IPAddress &o) const { return memcmp(_a, o._a, 4) == 0; }
  bool operator!=(const IPAddress &o) const { return !(*this == o); }
  uint8_t operator[](int i) const { return _a[i]; }
  int type() const { return 4; }
  String toString() const { char b[16]; snprintf(b, 16, "%u.%u.%u.%u", _a[0],_a[1],_a[2],_a[3]); return String(b); }
 private:
  uint8_t _a[4] = {0,0,0,0};
};
#define INADDR_NONE IPAddress(0,0,0,0)

class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t *b, size_t n) { size_t k = 0; while (n--) k += write(*b++); return k; }
  size_t write(const char *s) { return write((const uint8_t *)s, strlen(s)); }
  size_t print(const char *s) { return write(s); }
  size_t print(const String &s) { return write(s.c_str()); }
  size_t println(const char *s = "") { size_t n = write(s); return n + write("\r\n"); }
  size_t printf(const char *fmt, ...) {
    char buf[512]; va_list ap; va_start(ap, fmt); int n = vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    if (n < 0) return 0; if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
    return write((const uint8_t *)buf, (size_t)n);
  }
  virtual void flush() {}
  virtual int availableForWrite() { return 0; }
  int getWriteError() { return _write_error; }
  void clearWriteError() { _write_error = 0; }
 protected:
  void setWriteError(int e = 1) { _write_error = e; }
  int _write_error = 0;
};

class Stream : public Print {
 public:
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int peek() = 0;
  void setTimeout(unsigned long ms) { _timeout = ms; }
  size_t readBytes(char *b, size_t n) { return readBytes((uint8_t *)b, n); }
  size_t readBytes(uint8_t *b, size_t n) { size_t k = 0; while (k < n) { int c = read(); if (c < 0) break; b[k++] = (uint8_t)c; } return k; }
  bool find(const char *what) {
    const size_t n = strlen(what);
    size_t k = 0;
    for (int c; k < n && (c = timedReadByte()) >= 0;) k = c == what[k] ? k + 1 : c == what[0];
    return k == n;
  }
  size_t readBytesUntil(char end, char *b, size_t n) {
    size_t k = 0;
    for (int c; k < n && (c = timedReadByte()) >= 0 && c != end;) b[k++] = (char)c;
    return k;
  }
 protected:
  int timedReadByte() {
    for (unsigned long t = millis(); millis() - t < _timeout; delay(1)) { int c = read(); if (c >= 0) return c; }
    return -1;
  }
  unsigned long _timeout = 1000;
};

class Client : public Stream {
 public:
  virtual int connect(IPAddress ip, uint16_t port) = 0;
  virtual int connect(const char *host, uint16_t port) = 0;
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t *buf, size_t size) = 0;
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int read(uint8_t *buf, size_t size) = 0;
  virtual int peek() = 0;
  virtual void flush() = 0;
  virtual void stop() = 0;
  virtual uint8_t connected() = 0;
  virtual operator bool() = 0;
 protected:
  uint8_t *rawIPAddress(IPAddress &addr) { return nullptr; }
};

class HardwareSerialShim : public Stream {
 public:
  using Print::write;
  size_t write(uint8_t c) override { fputc(c, stderr); return 1; }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
};
extern HardwareSerialShim Serial;

#endif
