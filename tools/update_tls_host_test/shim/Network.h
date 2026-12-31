#pragma once
// Just enough of the ESP32 network classes for the core's NetworkClientSecure
#include <WiFi.h>
#include <lwip/sockets.h>

typedef int esp_err_t;

// Test routing: where a host name leads to. 0 = not found.
int testPort(const char *host);

struct NetworkShim {
  bool hostByName(const char *host, IPAddress &ip) {
    ip = IPAddress(127, 0, 0, 1);
    g_port = testPort(host);
    return g_port != 0;
  }
  int g_port = 0;
};
extern NetworkShim Network;

class NetworkClient : public Client {
 public:
  virtual int connect(IPAddress ip, uint16_t port, int32_t timeout) = 0;
  virtual int connect(const char *host, uint16_t port, int32_t timeout) = 0;
  int available() override { return 0; }
  void flush() override {}
 protected:
  int setSocketOption(int, char *, size_t) { return 0; }
  int timedRead() { return read(); }
  bool _connected = false;
  int  _timeout = 5000, _lastReadTimeout = 0, _lastWriteTimeout = 0;
  virtual int fd() const { return -1; }
};
