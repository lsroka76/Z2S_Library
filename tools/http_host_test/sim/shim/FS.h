#pragma once
#include <cstdint>
#include <cstddef>
#include <Arduino.h>
#define FILE_READ "r"
#define FILE_WRITE "w"
enum { SeekSet };
// Only the declarations ESP_SSLClient's CertStore.h needs (never called here)
class File : public Stream {
 public:
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  size_t read(uint8_t *, size_t) { return 0; }
  size_t write(uint8_t) override { return 0; }
  size_t write(const uint8_t *, size_t) override { return 0; }
  bool seek(uint32_t, int = 0) { return false; }
  size_t size() const { return 0; }
  void close() {}
  operator bool() const { return false; }
};
class FS { public: File open(const char *, const char *) { return File(); } };
