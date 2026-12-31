#pragma once

// Certificate and host name check for the ESP_SSLClient classes (BearSSL).
//
//   Z2S_TlsVerifier v;
//   if (!v.begin()) ...            // v.error() says why
//   ssl->setCertStore(&v);         // and no setInsecure()
//   ssl->connectSSL(host, port);
//   if (!v.passed()) ...           // send nothing
//
// Trusted: the built-in roots (z2s_tls_roots.h, in flash) and the user's own
// CA file, if there is one. All RAM belongs to the object and to the TLS
// client it is used with: nothing is allocated while no check runs.

#include <stddef.h>
#include <stdint.h>

#include <Z2S_ssl_client.h>

#include "z2s_tls_anchors.h"

class Z2S_TlsVerifier : public bssl::CertStoreBase {
 public:
  Z2S_TlsVerifier() = default;
  ~Z2S_TlsVerifier() override;
  Z2S_TlsVerifier(const Z2S_TlsVerifier &) = delete;
  Z2S_TlsVerifier &operator=(const Z2S_TlsVerifier &) = delete;

  // Reads the clock and the user's CA file. false: no check is possible,
  // don't connect. own_ca false: only the built-in roots count.
  bool begin(bool own_ca = true);

  // The server's certificate was checked and is good
  bool passed() const { return _checked && _result == 0; }
  // It was checked and refused: another attempt gives the same answer
  bool refused() const { return _checked && _result != 0; }
  // Why begin() or the check failed
  const char *error() const;

  // Called by the TLS client before the handshake
  void installCertStore(br_x509_minimal_context *ctx) override;

 private:
  static void     startChain(const br_x509_class **ctx, const char *server_name);
  static unsigned endChain(const br_x509_class **ctx);

  // The validator's function table with our two entries. The context points at
  // this copy, which is how they find the object again.
  struct Hook {
    br_x509_class    vtable;
    Z2S_TlsVerifier *self;
  } _hook = {};

  uint32_t              _utc     = 0;
  bool                  _checked = false;
  bool                  _no_name = false;
  unsigned              _result  = 0;       // BearSSL error, 0 = good
  const char           *_error   = nullptr;
  z2s_tls::Anchors     *_own     = nullptr;
  br_x509_trust_anchor *_all     = nullptr; // built-in + own, only with own ones
  size_t                _count   = 0;
};

// The built-in roots for mbedTLS, in the format of esp_crt_bundle_set().
// mbedTLS in the Arduino core doesn't look at the dates of a certificate.
const uint8_t *Z2S_tlsRootBundle(size_t &len);

/*****************************************************************************/
// The user's own CA certificates: PEM text, one or more certificates

constexpr size_t Z2S_CA_FILE_MAX = 4096;

enum class Z2S_CaResult : uint8_t { OK = 0, TOO_BIG, NOT_A_CA, NO_MEMORY, IO_ERROR };

// len 0 deletes the file. count: certificates in the text.
Z2S_CaResult Z2S_caSave(const char *pem, size_t len, size_t *count = nullptr);

// The saved text, NUL-terminated (free() it). nullptr with len 0: there is
// none; nullptr with *error set: it can't be read.
char *Z2S_caLoad(size_t &len, const char **error);
