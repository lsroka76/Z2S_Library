#ifndef Z2S_SUPLA_TLS_CLIENT_H_
#define Z2S_SUPLA_TLS_CLIENT_H_

/*****************************************************************************/
// Supla server connection over BearSSL on gateways without PSRAM (C6).
//
// The SDK's ESP32 client (Supla::EspAsyncClient) uses the core's prebuilt
// mbedTLS: 16 KB in + 16 KB out record buffers, ~38 KB of internal RAM in two
// 16.7 KB blocks, for the whole session. On S3 Z2S moves those blocks to
// PSRAM (Z2S_tlsUsePsram in the .ino), so S3 keeps the SDK client.
//
// Z2S_SuplaTlsClient uses BearSSL (the copy bundled with ESP_SSLClient) the
// same way the SDK's ESP8266 client does: TLS 1.2, full duplex, small record
// buffers (1 KB in, 512 B out). Small buffers make BearSSL ask the server
// for 512 B records (max_fragment_length). Steady state ~5.5 KB.
//   - Server ignores the request (record too large): later attempts in this
//     boot use one 16 KB half-duplex buffer (~20 KB).
//   - Certificate dates need a real clock. Cold boot: SNTP for up to 10 s,
//     once per boot. Still no time: that connection uses the SDK's mbedTLS
//     client, which does not check dates (same as before). Once the Supla
//     server has set the clock, later reconnects use BearSSL.
//   - No TLS (port 2015) or Z2S_SUPLA_BEARSSL=0: the SDK client, unchanged.
//
// The SDK asks the main network interface for its client
// (Network::createClient), so Z2S_ESPWifi returns this class there.
/*****************************************************************************/

#include <sdkconfig.h>

#ifndef Z2S_SUPLA_BEARSSL
#if defined(ARDUINO_ARCH_ESP32) && !defined(CONFIG_SPIRAM) && \
    !defined(BOARD_HAS_PSRAM)
#define Z2S_SUPLA_BEARSSL 1
#else
#define Z2S_SUPLA_BEARSSL 0
#endif
#endif

#if Z2S_SUPLA_BEARSSL

#include <new>

#include <supla/network/esp_async_client.h>
#include <supla/network/async_dns.h>

class Z2S_SuplaTlsClient : public Supla::EspAsyncClient {
 public:
  ~Z2S_SuplaTlsClient() override;
  int  available() override;
  bool isSecure() const override;

  // What the last connection used, for logs/telemetry.
  enum class Engine : uint8_t { None, Plain, BearSsl, BearSslFull, MbedTls };
  static Engine      lastEngine();
  static const char *engineName(Engine engine);

 protected:
  ConnectResult startTransport(const char *host, uint16_t port) override;
  ConnectResult pollTransport() override;
  void          closeTransport() override;
  bool          transportConnected() override;
  int           transmit(const uint8_t *data, size_t size) override;
  int           readImp(uint8_t *data, size_t size) override;
  size_t        writeImp(const uint8_t *data, size_t size) override;

 private:
  struct Tls;
  // Sdk: everything goes to EspAsyncClient (plain TCP or mbedTLS).
  enum class Mode : uint8_t { Sdk, WaitTime, Bear };
  enum class Phase : uint8_t { Dns, Tcp, Tls };

  ConnectResult startBear();
  ConnectResult startSdk(const char *reason);
  ConnectResult pollBear();
  ConnectResult failTls(int error);
  bool          setupTls();
  void          pumpTls();
  void          closeBear();

  Supla::AsyncDns dns_;
  Tls            *tls_        = nullptr;
  uint32_t        waitStart_  = 0;
  int             fd_         = -1;
  uint16_t        port_       = 0;
  Mode            mode_       = Mode::Sdk;
  Phase           phase_      = Phase::Dns;
  bool            failed_     = false;
  bool            peerClosed_ = false;
};

#endif  // Z2S_SUPLA_BEARSSL
#endif  // Z2S_SUPLA_TLS_CLIENT_H_
