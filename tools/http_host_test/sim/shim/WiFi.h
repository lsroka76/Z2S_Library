#pragma once
// POSIX-socket WiFiClient for host tests
#include "Arduino.h"
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <errno.h>
#define WL_CONNECTED 3
struct WiFiShim { int s = WL_CONNECTED; int status() { return s; } };
extern WiFiShim WiFi;
class WiFiClient : public Client {
 public:
  ~WiFiClient() override { stop(); }
  int connect(IPAddress ip, uint16_t port) override { return connect(ip.toString().c_str(), port, 5000); }
  int connect(const char *host, uint16_t port) override { return connect(host, port, 5000); }
  int connect(IPAddress ip, uint16_t port, int32_t ms) { return connect(ip.toString().c_str(), port, ms); }
  int connect(const char *host, uint16_t port, int32_t timeout_ms) {
    stop();
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    char ps[8]; snprintf(ps, 8, "%u", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) return 0;
    _fd = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(_fd, F_SETFL, O_NONBLOCK);
    int r = ::connect(_fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (r < 0 && errno != EINPROGRESS) { stop(); return 0; }
    pollfd p{_fd, POLLOUT, 0};
    if (poll(&p, 1, timeout_ms) != 1) { stop(); return 0; }
    int err = 0; socklen_t l = sizeof(err);
    getsockopt(_fd, SOL_SOCKET, SO_ERROR, &err, &l);
    if (err) { stop(); return 0; }
    _eof = false;
    return 1;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *b, size_t n) override {
    size_t done = 0;
    while (done < n && _fd >= 0) {
      ssize_t w = ::send(_fd, b + done, n - done, MSG_NOSIGNAL);
      if (w > 0) { done += (size_t)w; continue; }
      if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) { pollfd p{_fd, POLLOUT, 0}; poll(&p, 1, 1000); continue; }
      break;
    }
    return done;
  }
  void fill() {
    if (_fd < 0 || _eof || _len) return;
    ssize_t r = ::recv(_fd, _buf, sizeof(_buf), 0);
    if (r > 0) { _len = (size_t)r; _pos = 0; }
    else if (r == 0) _eof = true;
    else if (errno != EAGAIN && errno != EWOULDBLOCK) _eof = true;
  }
  int available() override { fill(); return (int)_len; }
  int read() override { uint8_t c; return read(&c, 1) == 1 ? c : -1; }
  int read(uint8_t *b, size_t n) override {
    fill();
    if (!_len) return -1;
    size_t k = std::min(n, _len);
    memcpy(b, _buf + _pos, k); _pos += k; _len -= k;
    return (int)k;
  }
  int peek() override { fill(); return _len ? _buf[_pos] : -1; }
  // like arduino-esp32 3.x NetworkClient::flush(): drops buffered rx data
  void flush() override { _len = 0; _pos = 0; }
  void stop() override { if (_fd >= 0) { ::close(_fd); _fd = -1; } _len = 0; }
  uint8_t connected() override { fill(); return _fd >= 0 && (!_eof || _len); }
  operator bool() override { return _fd >= 0; }
 private:
  int _fd = -1;
  bool _eof = false;
  uint8_t _buf[1460];
  size_t _len = 0, _pos = 0;
};
