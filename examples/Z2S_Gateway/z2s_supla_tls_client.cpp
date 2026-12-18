#include "z2s_supla_tls_client.h"

#if Z2S_SUPLA_BEARSSL

#include <Arduino.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <new>

#include <esp_heap_caps.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <lwip/apps/sntp.h>

#include <supla/log_wrapper.h>
#include <supla/network/esp32_tcp_abort.h>

// Only for BearSSL (bundled with ESP_SSLClient). These macros must match
// z2s_pushover.cpp, z2s_version_info.cpp and Z2S_local_action_handlers.cpp:
// they change the layout of ESP_SSLClient's classes (two layouts corrupt
// memory). This file uses the BearSSL C API only, not those classes.
#define SSLCLIENT_INSECURE_ONLY
#define SSLCLIENT_HALF_DUPLEX
#include <ESP_SSLClient.h>

/*****************************************************************************/

namespace {

// Record buffers, as in the SDK's ESP8266 client (same Supla servers). BearSSL
// announces max_fragment_length from the smaller of the two (512 B), so the
// server sends records of at most 512 B; the 1 KB input leaves headroom.
#ifndef Z2S_SUPLA_TLS_IN_FRAG
#define Z2S_SUPLA_TLS_IN_FRAG 1024
#endif
#ifndef Z2S_SUPLA_TLS_OUT_FRAG
#define Z2S_SUPLA_TLS_OUT_FRAG 512
#endif
constexpr size_t   kInputSize   = Z2S_SUPLA_TLS_IN_FRAG + 325;
constexpr size_t   kOutputSize  = Z2S_SUPLA_TLS_OUT_FRAG + 85;
constexpr size_t   kMonoSize    = BR_SSL_BUFSIZE_MONO;  // 16384 + 325
constexpr uint32_t kSntpWaitMs  = 10000;
constexpr uint16_t kDnsTimeoutMs = 10000;

using Engine = Z2S_SuplaTlsClient::Engine;

bool   s_sntp_tried   = false;  // SNTP is tried once per boot
bool   s_sntp_running = false;
bool   s_full_records = false;  // server ignored max_fragment_length
Engine s_last_engine  = Engine::None;

/*---------------------------------------------------------------------------*/
// Clock

time_t buildEpoch() {
  // __DATE__ = "Mmm dd yyyy"
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char *date = __DATE__;
  int month = 0;
  for (int i = 0; i < 12; i++)
    if (!strncmp(date, months + i * 3, 3)) month = i + 1;
  const int day  = atoi(date + 4);
  const int year = atoi(date + 7);
  // days from civil (Howard Hinnant)
  const int y = year - (month <= 2);
  const int era = y / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long days = era * 146097L + static_cast<long>(doe) - 719468L;
  return static_cast<time_t>(days) * 86400;
}

// The Supla clock sets the system time to the user's local time, so allow a
// day of slack against the build date.
bool clockValid() {
  static const time_t built = buildEpoch();
  return time(nullptr) > built - 86400;
}

void sntpCall(bool start) {
#ifdef CONFIG_LWIP_TCPIP_CORE_LOCKING
  const bool lock = !sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER);
  if (lock) LOCK_TCPIP_CORE();
#endif
  if (sntp_enabled()) sntp_stop();
  if (start) {
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, (char *)"pool.ntp.org");
    sntp_setservername(1, (char *)"time.google.com");
    sntp_init();
  }
#ifdef CONFIG_LWIP_TCPIP_CORE_LOCKING
  if (lock) UNLOCK_TCPIP_CORE();
#endif
}

// SNTP runs only until the first answer (or the wait ends): left running it
// would fight the Supla clock, which writes local time.
void sntpStart() {
  if (s_sntp_tried) return;
  s_sntp_tried   = true;
  s_sntp_running = true;
  sntpCall(true);
  SUPLA_LOG_INFO("Supla TLS: no valid clock, asking SNTP");
}

void sntpStop() {
  if (!s_sntp_running) return;
  s_sntp_running = false;
  sntpCall(false);
}

/*---------------------------------------------------------------------------*/
// Trust anchors from the PEM text the SDK passes in setCACert()

struct Der {
  uint8_t *data = nullptr;
  size_t   len  = 0;
  size_t   cap  = 0;
  bool     err  = false;
  ~Der() { free(data); }
};

void derAppend(void *ctx, const void *src, size_t len) {
  auto der = static_cast<Der *>(ctx);
  if (der->err) return;
  if (der->len + len > der->cap) {
    size_t cap = der->cap ? der->cap * 2 : 1024;
    while (cap < der->len + len) cap *= 2;
    auto grown = static_cast<uint8_t *>(realloc(der->data, cap));
    if (!grown) {
      der->err = true;
      return;
    }
    der->data = grown;
    der->cap  = cap;
  }
  memcpy(der->data + der->len, src, len);
  der->len += len;
}

struct Anchors {
  br_x509_trust_anchor *ta    = nullptr;
  size_t                count = 0;
  ~Anchors() {
    for (size_t i = 0; i < count; i++) delete[] ta[i].dn.data;  // one block
    free(ta);
  }

  // One heap block per anchor: DN, then the key bytes.
  bool add(const uint8_t *der, size_t len) {
    auto dc = new (std::nothrow) br_x509_decoder_context;
    Der  dn;
    if (!dc) return false;
    br_x509_decoder_init(dc, derAppend, &dn);
    br_x509_decoder_push(dc, der, len);
    const br_x509_pkey *pk = br_x509_decoder_get_pkey(dc);
    bool ok = pk && !dn.err && dn.len;
    size_t key_len = 0;
    if (ok) {
      if (pk->key_type == BR_KEYTYPE_RSA)
        key_len = pk->key.rsa.nlen + pk->key.rsa.elen;
      else if (pk->key_type == BR_KEYTYPE_EC)
        key_len = pk->key.ec.qlen;
      else
        ok = false;
    }
    auto grown = ok ? static_cast<br_x509_trust_anchor *>(
                          realloc(ta, (count + 1) * sizeof(*ta)))
                    : nullptr;
    uint8_t *block = grown ? new (std::nothrow) uint8_t[dn.len + key_len]
                           : nullptr;
    if (grown) ta = grown;
    if (!block) {
      delete dc;
      return false;
    }
    br_x509_trust_anchor &a = ta[count];
    memset(&a, 0, sizeof(a));
    memcpy(block, dn.data, dn.len);
    a.dn.data = block;
    a.dn.len  = dn.len;
    a.flags   = br_x509_decoder_isCA(dc) ? BR_X509_TA_CA : 0;
    uint8_t *key = block + dn.len;
    a.pkey.key_type = pk->key_type;
    if (pk->key_type == BR_KEYTYPE_RSA) {
      memcpy(key, pk->key.rsa.n, pk->key.rsa.nlen);
      memcpy(key + pk->key.rsa.nlen, pk->key.rsa.e, pk->key.rsa.elen);
      a.pkey.key.rsa.n    = key;
      a.pkey.key.rsa.nlen = pk->key.rsa.nlen;
      a.pkey.key.rsa.e    = key + pk->key.rsa.nlen;
      a.pkey.key.rsa.elen = pk->key.rsa.elen;
    } else {
      memcpy(key, pk->key.ec.q, pk->key.ec.qlen);
      a.pkey.key.ec.curve = pk->key.ec.curve;
      a.pkey.key.ec.q     = key;
      a.pkey.key.ec.qlen  = pk->key.ec.qlen;
    }
    count++;
    delete dc;
    return true;
  }

  bool parsePem(const char *pem) {
    auto pc = new (std::nothrow) br_pem_decoder_context;
    if (!pc) return false;
    br_pem_decoder_init(pc);
    Der  der;
    bool in_cert = false;
    bool ok      = true;
    const char *p   = pem;
    size_t      len = strlen(pem);
    bool        tail = false;  // push a final newline after the text
    while (ok && (len || !tail)) {
      if (!len) {
        p    = "\n";
        len  = 1;
        tail = true;
      }
      const size_t used = br_pem_decoder_push(pc, p, len);
      p   += used;
      len -= used;
      switch (br_pem_decoder_event(pc)) {
        case BR_PEM_BEGIN_OBJ: {
          const char *name = br_pem_decoder_name(pc);
          in_cert = !strcmp(name, "CERTIFICATE") ||
                    !strcmp(name, "X509 CERTIFICATE");
          der.len = 0;
          der.err = false;
          br_pem_decoder_setdest(pc, in_cert ? derAppend : nullptr, &der);
        } break;
        case BR_PEM_END_OBJ:
          if (in_cert) ok = !der.err && add(der.data, der.len);
          in_cert = false;
          break;
        case BR_PEM_ERROR:
          ok = false;
          break;
        default:
          break;
      }
    }
    delete pc;
    return ok && count;
  }
};

/*---------------------------------------------------------------------------*/
// "Skip CA check" (security level 2): accept the chain, take the leaf key.

struct LeafValidator {
  const br_x509_class   *vtable;
  br_x509_decoder_context decoder;
  bool                   complete;
};

void leafStartChain(const br_x509_class **ctx, const char *) {
  auto leaf = reinterpret_cast<LeafValidator *>(ctx);
  br_x509_decoder_init(&leaf->decoder, nullptr, nullptr);
  leaf->complete = false;
}
void leafStartCert(const br_x509_class **, uint32_t) {}
void leafAppend(const br_x509_class **ctx, const unsigned char *buf,
                size_t len) {
  auto leaf = reinterpret_cast<LeafValidator *>(ctx);
  if (!leaf->complete) br_x509_decoder_push(&leaf->decoder, buf, len);
}
void leafEndCert(const br_x509_class **ctx) {
  reinterpret_cast<LeafValidator *>(ctx)->complete = true;
}
unsigned leafEndChain(const br_x509_class **ctx) {
  auto leaf = reinterpret_cast<LeafValidator *>(ctx);
  return leaf->complete && !br_x509_decoder_last_error(&leaf->decoder)
             ? 0 : BR_ERR_X509_INVALID_VALUE;
}
const br_x509_pkey *leafKey(const br_x509_class *const *ctx,
                            unsigned *usages) {
  auto leaf = reinterpret_cast<const LeafValidator *>(ctx);
  if (usages) *usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
  return br_x509_decoder_get_pkey(
      const_cast<br_x509_decoder_context *>(&leaf->decoder));
}
const br_x509_class kLeafVtable = {
    sizeof(LeafValidator), leafStartChain, leafStartCert, leafAppend,
    leafEndCert, leafEndChain, leafKey};

// After the handshake (renegotiation is off) the verifier is freed; keep a
// fail-closed one in its place instead of a dangling pointer.
void rejStart(const br_x509_class **, const char *) {}
void rejAppend(const br_x509_class **, const unsigned char *, size_t) {}
void rejEnd(const br_x509_class **) {}
unsigned rejChain(const br_x509_class **) { return BR_ERR_X509_NOT_TRUSTED; }
const br_x509_pkey *rejKey(const br_x509_class *const *, unsigned *) {
  return nullptr;
}
const br_x509_class kRejectVtable = {
    sizeof(const br_x509_class *), rejStart, leafStartCert, rejAppend,
    rejEnd, rejChain, rejKey};

bool wouldBlock() {
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

uint8_t *allocBuffer(size_t size) {
  return static_cast<uint8_t *>(
      heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

}  // namespace

/*****************************************************************************/

struct Z2S_SuplaTlsClient::Tls {
  br_ssl_client_context    cc;
  br_x509_minimal_context *minimal = nullptr;  // only during the handshake
  LeafValidator           *leaf    = nullptr;  // only during the handshake
  Anchors                 *anchors = nullptr;  // only during the handshake
  const br_x509_class     *reject  = &kRejectVtable;
  uint8_t                 *input   = nullptr;
  uint8_t                 *output  = nullptr;  // null in mono (16 KB) mode
  size_t                   input_size  = 0;
  size_t                   output_size = 0;

  void releaseVerifier() {
    br_ssl_engine_set_x509(&cc.eng, &reject);
    delete minimal;
    minimal = nullptr;
    delete leaf;
    leaf = nullptr;
    delete anchors;
    anchors = nullptr;
  }
  ~Tls() {
    releaseVerifier();
    memset(&cc, 0, sizeof(cc));
    if (input) {
      memset(input, 0, input_size);
      heap_caps_free(input);
    }
    if (output) {
      memset(output, 0, output_size);
      heap_caps_free(output);
    }
  }
};

/*****************************************************************************/

Z2S_SuplaTlsClient::~Z2S_SuplaTlsClient() {
  // ~EspAsyncClient's stop() would only reach the SDK part.
  stop();
}

Z2S_SuplaTlsClient::Engine Z2S_SuplaTlsClient::lastEngine() {
  return s_last_engine;
}

const char *Z2S_SuplaTlsClient::engineName(Engine engine) {
  switch (engine) {
    case Engine::Plain:       return "plain TCP";
    case Engine::BearSsl:     return "BearSSL";
    case Engine::BearSslFull: return "BearSSL 16K";
    case Engine::MbedTls:     return "mbedTLS";
    default:                  return "-";
  }
}

/*---------------------------------------------------------------------------*/

Supla::Client::ConnectResult Z2S_SuplaTlsClient::startTransport(
    const char *host, uint16_t port) {
  port_ = port;
  failed_ = false;
  peerClosed_ = false;

  if (!sslEnabled) {
    mode_ = Mode::Sdk;
    s_last_engine = Engine::Plain;
    return EspAsyncClient::startTransport(host, port);
  }
  if (clockValid()) {
    sntpStop();
    return startBear();
  }
  if (!s_sntp_tried) {
    sntpStart();
    mode_ = Mode::WaitTime;
    waitStart_ = millis();
    noteProgress(kSntpWaitMs + 2000);
    return ConnectResult::Pending;
  }
  return startSdk("no valid clock");
}

Supla::Client::ConnectResult Z2S_SuplaTlsClient::startSdk(const char *reason) {
  sntpStop();
  mode_ = Mode::Sdk;
  s_last_engine = Engine::MbedTls;
  SUPLA_LOG_INFO("Supla TLS: %s, this connection uses mbedTLS", reason);
  noteProgress();
  return EspAsyncClient::startTransport(connectionHost(), port_);
}

Supla::Client::ConnectResult Z2S_SuplaTlsClient::startBear() {
  mode_  = Mode::Bear;
  phase_ = Phase::Dns;
  s_last_engine = s_full_records ? Engine::BearSslFull : Engine::BearSsl;
  noteProgress(kDnsTimeoutMs);
  if (!dns_.start(connectionHost())) {
    connectionError_ = Supla::ConnectionError::DNS;
    setFailure(kCannotResolveHostname);
    return ConnectResult::Failed;
  }
  return ConnectResult::Pending;
}

Supla::Client::ConnectResult Z2S_SuplaTlsClient::pollTransport() {
  switch (mode_) {
    case Mode::Sdk:
      return EspAsyncClient::pollTransport();
    case Mode::WaitTime:
      if (clockValid()) {
        sntpStop();
        SUPLA_LOG_INFO("Supla TLS: clock set by SNTP");
        return startBear();
      }
      if (millis() - waitStart_ >= kSntpWaitMs)
        return startSdk("SNTP gave no time");
      return ConnectResult::Pending;
    case Mode::Bear:
    default:
      return pollBear();
  }
}

Supla::Client::ConnectResult Z2S_SuplaTlsClient::pollBear() {
  if (phase_ == Phase::Dns) {
    uint32_t address = 0;
    const int result = dns_.poll(&address);
    if (!result) return ConnectResult::Pending;
    if (result < 0) {
      connectionError_ = Supla::ConnectionError::DNS;
      setFailure(kCannotResolveHostname);
      return ConnectResult::Failed;
    }
    phase_ = Phase::Tcp;
    noteProgress();
    fd_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd_ < 0 || fcntl(fd_, F_SETFL, O_NONBLOCK) < 0) {
      setFailure(kCannotCreateSocket);
      return ConnectResult::Failed;
    }
    sockaddr_in remote = {};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(port_);
    remote.sin_addr.s_addr = address;
    const int status =
        ::connect(fd_, reinterpret_cast<sockaddr *>(&remote), sizeof(remote));
    if (status < 0 && errno != EINPROGRESS && !wouldBlock()) {
      connectionError_ = Supla::ConnectionError::CONNECTION_REFUSED;
      setFailure(kFailedConnectToHost);
      return ConnectResult::Failed;
    }
    return ConnectResult::Pending;
  }

  if (phase_ == Phase::Tcp) {
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(fd_, &writable);
    timeval timeout = {};
    const int ready = select(fd_ + 1, nullptr, &writable, nullptr, &timeout);
    if (ready < 0 && !wouldBlock()) {
      setFailure(kFailedConnectToHost);
      return ConnectResult::Failed;
    }
    if (ready <= 0) return ConnectResult::Pending;
    int error = 0;
    socklen_t length = sizeof(error);
    if (getsockopt(fd_, SOL_SOCKET, SO_ERROR, &error, &length) || error) {
      connectionError_ = Supla::ConnectionError::CONNECTION_REFUSED;
      setFailure(kFailedConnectToHost);
      return ConnectResult::Failed;
    }
    sockaddr_in local = {};
    length = sizeof(local);
    if (!getsockname(fd_, reinterpret_cast<sockaddr *>(&local), &length))
      srcIp = local.sin_addr.s_addr;
    phase_ = Phase::Tls;
    noteProgress();
    if (!setupTls()) {
      if (connectionError_ == Supla::ConnectionError::NONE)
        connectionError_ = Supla::ConnectionError::TLS_ERROR;
      setFailure(kTlsSetupFailed);
      return ConnectResult::Failed;
    }
    return ConnectResult::Pending;
  }

  // TLS handshake
  pumpTls();
  const unsigned state = br_ssl_engine_current_state(&tls_->cc.eng);
  if (failed_ || state == BR_SSL_CLOSED)
    return failTls(br_ssl_engine_last_error(&tls_->cc.eng));
  if (state & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) {
    tls_->releaseVerifier();
    SUPLA_LOG_INFO("Supla TLS: BearSSL %s, buffers %u+%u B, free heap %u, "
                   "largest %u",
                   tls_->output ? "full duplex" : "16K half duplex",
                   (unsigned)tls_->input_size, (unsigned)tls_->output_size,
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                   (unsigned)heap_caps_get_largest_free_block(
                       MALLOC_CAP_INTERNAL));
    return ConnectResult::Connected;
  }
  return ConnectResult::Pending;
}

Supla::Client::ConnectResult Z2S_SuplaTlsClient::failTls(int error) {
  using CE = Supla::ConnectionError;
  if (error == BR_ERR_TOO_LARGE && !s_full_records) {
    s_full_records = true;
    SUPLA_LOG_WARNING("Supla TLS: server ignored max_fragment_length, next "
                      "attempts use one 16 KB buffer");
  }
  switch (error) {
    case BR_ERR_X509_EXPIRED:         connectionError_ = CE::CERTIFICATE_EXPIRED; break;
    case BR_ERR_X509_BAD_SERVER_NAME: connectionError_ = CE::HOSTNAME_MISMATCH; break;
    case BR_ERR_X509_NOT_TRUSTED:     connectionError_ = CE::UNTRUSTED_CERTIFICATE; break;
    default:
      connectionError_ = (error >= BR_ERR_X509_OK && error < 64)
                             ? CE::CERTIFICATE_ERROR : CE::TLS_ERROR;
      break;
  }
  SUPLA_LOG_WARNING("Supla TLS: BearSSL handshake failed, error %d", error);
  setFailure(kTlsHandshakeFailed, error);
  return ConnectResult::Failed;
}

bool Z2S_SuplaTlsClient::setupTls() {
  tls_ = new (std::nothrow) Tls;
  if (!tls_) return false;
  memset(&tls_->cc, 0, sizeof(tls_->cc));

  if (rootCACert) {
    tls_->anchors = new (std::nothrow) Anchors;
    if (!tls_->anchors) return false;
    if (!tls_->anchors->parsePem(rootCACert)) {
      SUPLA_LOG_ERROR("Supla TLS: CA certificate parse failed");
      connectionError_ = Supla::ConnectionError::CERTIFICATE_ERROR;
      setFailure(kCaParseFailed);
      return false;
    }
    tls_->minimal = new (std::nothrow) br_x509_minimal_context;
    if (!tls_->minimal) return false;
    br_ssl_client_init_full(&tls_->cc, tls_->minimal, tls_->anchors->ta,
                            tls_->anchors->count);
    const time_t now = time(nullptr);
    br_x509_minimal_set_time(tls_->minimal,
                             static_cast<uint32_t>(now / 86400 + 719528),
                             static_cast<uint32_t>(now % 86400));
  } else {
    // Security level 2: no certificate check (as with mbedTLS VERIFY_NONE).
    tls_->minimal = new (std::nothrow) br_x509_minimal_context;
    tls_->leaf = new (std::nothrow) LeafValidator;
    if (!tls_->minimal || !tls_->leaf) return false;
    br_ssl_client_init_full(&tls_->cc, tls_->minimal, nullptr, 0);
    memset(tls_->leaf, 0, sizeof(*tls_->leaf));
    tls_->leaf->vtable = &kLeafVtable;
    br_ssl_engine_set_x509(&tls_->cc.eng, &tls_->leaf->vtable);
    delete tls_->minimal;
    tls_->minimal = nullptr;
  }

  auto engine = &tls_->cc.eng;
  if (s_full_records) {
    tls_->input_size = kMonoSize;
    tls_->input = allocBuffer(kMonoSize);
    if (!tls_->input) return false;
    br_ssl_engine_set_buffer(engine, tls_->input, kMonoSize, 0);
  } else {
    tls_->input_size  = kInputSize;
    tls_->output_size = kOutputSize;
    tls_->input  = allocBuffer(kInputSize);
    tls_->output = allocBuffer(kOutputSize);
    if (!tls_->input || !tls_->output) return false;
    br_ssl_engine_set_buffers_bidi(engine, tls_->input, kInputSize,
                                   tls_->output, kOutputSize);
  }
  br_ssl_engine_set_versions(engine, BR_TLS12, BR_TLS12);
  br_ssl_engine_add_flags(engine, BR_OPT_NO_RENEGOTIATION);

  uint8_t entropy[32];
  esp_fill_random(entropy, sizeof(entropy));
  br_ssl_engine_inject_entropy(engine, entropy, sizeof(entropy));
  memset(entropy, 0, sizeof(entropy));

  if (!br_ssl_client_reset(&tls_->cc, connectionHost(), 0)) {
    SUPLA_LOG_ERROR("Supla TLS: BearSSL reset failed, error %d",
                    br_ssl_engine_last_error(engine));
    return false;
  }
  return true;
}

// Moves records between BearSSL and the socket. Never waits for I/O.
void Z2S_SuplaTlsClient::pumpTls() {
  if (!tls_ || fd_ < 0 || failed_) return;
  auto engine = &tls_->cc.eng;
  for (int step = 0; step < 8; ++step) {
    const unsigned state = br_ssl_engine_current_state(engine);
    if (state == BR_SSL_CLOSED) {
      failed_ = true;
      return;
    }
    bool moved = false;
    size_t size = 0;
    if (state & BR_SSL_SENDREC) {
      auto data = br_ssl_engine_sendrec_buf(engine, &size);
      const int sent = ::send(fd_, data, size, MSG_DONTWAIT);
      if (sent > 0) {
        br_ssl_engine_sendrec_ack(engine, sent);
        moved = true;
      } else if (sent < 0 && !wouldBlock()) {
        failed_ = true;
        return;
      }
    }
    if ((state & BR_SSL_RECVREC) && !peerClosed_) {
      auto data = br_ssl_engine_recvrec_buf(engine, &size);
      const int got = ::recv(fd_, data, size, MSG_DONTWAIT);
      if (got > 0) {
        br_ssl_engine_recvrec_ack(engine, got);
        moved = true;
      } else if (got == 0) {
        peerClosed_ = true;
      } else if (!wouldBlock()) {
        failed_ = true;
        return;
      }
    }
    if (!moved) break;
    if (!connectionReady()) noteProgress();
  }
}

/*---------------------------------------------------------------------------*/

void Z2S_SuplaTlsClient::closeBear() {
  dns_.cancel();
  if (fd_ >= 0) Supla::abortTcpConnection(fd_);
  delete tls_;
  tls_ = nullptr;
  if (fd_ >= 0) ::close(fd_);
  fd_ = -1;
  failed_ = false;
  peerClosed_ = false;
}

void Z2S_SuplaTlsClient::closeTransport() {
  closeBear();
  EspAsyncClient::closeTransport();
  if (mode_ == Mode::WaitTime) sntpStop();
  mode_ = Mode::Sdk;
}

bool Z2S_SuplaTlsClient::transportConnected() {
  if (mode_ != Mode::Bear) return EspAsyncClient::transportConnected();
  if (!tls_ || fd_ < 0) return false;
  size_t size = 0;
  br_ssl_engine_recvapp_buf(&tls_->cc.eng, &size);
  if (size) return true;
  if (failed_ || peerClosed_) return false;
  return br_ssl_engine_current_state(&tls_->cc.eng) != BR_SSL_CLOSED;
}

bool Z2S_SuplaTlsClient::isSecure() const {
  if (mode_ != Mode::Bear) return EspAsyncClient::isSecure();
  return connectionReady() && sslEnabled && tls_ && !failed_;
}

int Z2S_SuplaTlsClient::available() {
  if (mode_ != Mode::Bear) return EspAsyncClient::available();
  if (!connectionReady() || !tls_) return 0;
  pumpTls();
  size_t size = 0;
  br_ssl_engine_recvapp_buf(&tls_->cc.eng, &size);
  return static_cast<int>(size);
}

int Z2S_SuplaTlsClient::readImp(uint8_t *data, size_t size) {
  if (mode_ != Mode::Bear) return EspAsyncClient::readImp(data, size);
  if (!connectionReady() || !size || !tls_) return -1;
  pumpTls();
  size_t avail = 0;
  auto input = br_ssl_engine_recvapp_buf(&tls_->cc.eng, &avail);
  if (!avail) {
    if (failed_ || peerClosed_) {
      if (failed_)
        SUPLA_LOG_WARNING("Supla TLS: connection lost, error %d",
                          br_ssl_engine_last_error(&tls_->cc.eng));
      connectionError_ = Supla::ConnectionError::CONNECTION_LOST;
      stop();
      return 0;
    }
    return -1;
  }
  if (size > avail) size = avail;
  memcpy(data, input, size);
  br_ssl_engine_recvapp_ack(&tls_->cc.eng, size);
  return static_cast<int>(size);
}

int Z2S_SuplaTlsClient::transmit(const uint8_t *data, size_t size) {
  if (mode_ != Mode::Bear) return EspAsyncClient::transmit(data, size);
  if (!tls_) return 0;
  pumpTls();
  if (failed_) return 0;
  size_t room = 0;
  auto output = br_ssl_engine_sendapp_buf(&tls_->cc.eng, &room);
  if (!room) return -1;
  if (size > room) size = room;
  memcpy(output, data, size);
  br_ssl_engine_sendapp_ack(&tls_->cc.eng, size);
  br_ssl_engine_flush(&tls_->cc.eng, 0);
  pumpTls();
  return failed_ ? 0 : static_cast<int>(size);
}

// The base class returns once BearSSL has taken the data; also hand the last
// record to the socket before returning, like the SDK's ESP8266 client.
size_t Z2S_SuplaTlsClient::writeImp(const uint8_t *data, size_t size) {
  const size_t sent = EspAsyncClient::writeImp(data, size);
  if (mode_ != Mode::Bear || !sent || !tls_) return sent;
  const uint32_t started = millis();
  while (tls_ && !failed_ &&
         (br_ssl_engine_current_state(&tls_->cc.eng) & BR_SSL_SENDREC)) {
    pumpTls();
    if (!tls_ || failed_) break;
    if (!(br_ssl_engine_current_state(&tls_->cc.eng) & BR_SSL_SENDREC)) break;
    if (millis() - started >= timeoutMs) {
      connectionError_ = Supla::ConnectionError::CONNECTION_TIMEOUT;
      stop();
      return 0;
    }
    delay(1);
  }
  if (!tls_ || failed_) {
    connectionError_ = Supla::ConnectionError::CONNECTION_LOST;
    stop();
    return 0;
  }
  return sent;
}

#endif  // Z2S_SUPLA_BEARSSL
