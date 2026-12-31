#include "z2s_tls_verify.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <z2s_little_fs.h>

#include "z2s_clock.h"
#include "z2s_tls_roots.h"

namespace {

constexpr const char *CA_FILE = "lua_ca.pem";
constexpr time_t      MIN_VALID_TIME = 1764547200;   // 2025-12-01

}  // namespace

/*****************************************************************************/

Z2S_TlsVerifier::~Z2S_TlsVerifier() {
  free(_all);
  delete _own;
}

bool Z2S_TlsVerifier::begin(bool own_ca) {
  time_t local, utc;
  Z2S_Clock::now(local, utc);
  if (utc < MIN_VALID_TIME) {
    _error = "the gateway's clock is not set yet";
    return false;
  }
  _utc   = static_cast<uint32_t>(utc);
  _count = z2s_tls_roots::COUNT;
  if (!own_ca) return true;

  size_t len = 0;
  char  *pem = Z2S_caLoad(len, &_error);
  if (!pem) return _error == nullptr;

  _own = new (std::nothrow) z2s_tls::Anchors;
  const bool ok = _own && _own->parsePem(pem);
  free(pem);
  if (ok)
    _all = static_cast<br_x509_trust_anchor *>(
      malloc((_count + _own->count) * sizeof(*_all)));
  if (!_all) {
    _error = "can't read the own CA file (low memory?)";
    return false;
  }
  memcpy(_all, z2s_tls_roots::ANCHORS, _count * sizeof(*_all));
  memcpy(_all + _count, _own->ta, _own->count * sizeof(*_all));
  _count += _own->count;
  return true;
}

void Z2S_TlsVerifier::installCertStore(br_x509_minimal_context *ctx) {
  _checked = false;
  _no_name = false;
  _result  = 0;

  // begin() not called or failed: no trust anchors, so nothing passes
  ctx->trust_anchors     = _all ? _all : z2s_tls_roots::ANCHORS;
  ctx->trust_anchors_num = _error ? 0 : _count;
  br_x509_minimal_set_time(ctx, _utc / 86400 + 719528, _utc % 86400);

  _hook.vtable             = *ctx->vtable;
  _hook.vtable.start_chain = startChain;
  _hook.vtable.end_chain   = endChain;
  _hook.self               = this;
  ctx->vtable              = &_hook.vtable;
}

void Z2S_TlsVerifier::startChain(const br_x509_class **ctx, const char *server_name) {
  // BearSSL skips the name check when it gets no name
  reinterpret_cast<const Hook *>(*ctx)->self->_no_name = !server_name || !*server_name;
  br_x509_minimal_vtable.start_chain(ctx, server_name);
}

unsigned Z2S_TlsVerifier::endChain(const br_x509_class **ctx) {
  Z2S_TlsVerifier *self = reinterpret_cast<const Hook *>(*ctx)->self;
  unsigned r = br_x509_minimal_vtable.end_chain(ctx);
  if (!r && self->_no_name) r = BR_ERR_X509_BAD_SERVER_NAME;
  self->_result  = r;
  self->_checked = true;
  return r;
}

const char *Z2S_TlsVerifier::error() const {
  if (_error) return _error;
  if (!_checked) return "the certificate was not checked";
  switch (_result) {
    case 0:                           return "";
    case BR_ERR_X509_EXPIRED:         return "certificate expired or not valid yet";
    case BR_ERR_X509_BAD_SERVER_NAME: return "certificate is for another host name";
    case BR_ERR_X509_NOT_TRUSTED:     return "certificate not from a trusted CA";
    case BR_ERR_X509_BAD_SIGNATURE:   return "certificate has a wrong signature";
    default:                          return "certificate not accepted";
  }
}

const uint8_t *Z2S_tlsRootBundle(size_t &len) {
  len = sizeof(z2s_tls_roots::BUNDLE);
  return z2s_tls_roots::BUNDLE;
}

/*****************************************************************************/

Z2S_CaResult Z2S_caSave(const char *pem, size_t len, size_t *count) {
  if (count) *count = 0;
  if (len == 0) {
    if (Z2S_fileExists(CA_FILE) == 0) return Z2S_CaResult::OK;
    return Z2S_deleteFile(CA_FILE) ? Z2S_CaResult::OK : Z2S_CaResult::IO_ERROR;
  }
  if (len > Z2S_CA_FILE_MAX) return Z2S_CaResult::TOO_BIG;

  auto *a = new (std::nothrow) z2s_tls::Anchors;
  if (!a) return Z2S_CaResult::NO_MEMORY;
  bool ok = strlen(pem) == len && a->parsePem(pem);
  // a server certificate here would never match: tell the user now
  for (size_t k = 0; k < a->count; k++)
    if (!(a->ta[k].flags & BR_X509_TA_CA)) ok = false;
  if (count) *count = a->count;
  delete a;
  if (!ok) return Z2S_CaResult::NOT_A_CA;

  return Z2S_saveFileWithCRC(CA_FILE, reinterpret_cast<const uint8_t *>(pem), len)
           ? Z2S_CaResult::OK : Z2S_CaResult::IO_ERROR;
}

char *Z2S_caLoad(size_t &len, const char **error) {
  *error = nullptr;
  len = 0;
  const int8_t there = Z2S_fileExists(CA_FILE);
  if (there == 0) return nullptr;

  const size_t size = there > 0 ? Z2S_getFileSizeWithCRC(CA_FILE) : 0;
  char *pem = size && size <= Z2S_CA_FILE_MAX
                ? static_cast<char *>(malloc(size + 1)) : nullptr;
  if (!pem || !Z2S_loadFileWithCRC(CA_FILE, reinterpret_cast<uint8_t *>(pem), size)) {
    free(pem);
    *error = "can't read the own CA file";
    return nullptr;
  }
  pem[size] = '\0';
  len = size;
  return pem;
}
