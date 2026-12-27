#pragma once

// BearSSL trust anchors from PEM text, kept on the heap while the object
// lives. Used by the Supla TLS client and by z2s_tls_verify.cpp.

#include <stdlib.h>
#include <string.h>
#include <new>

#include <Z2S_ssl_client.h>

namespace z2s_tls {

struct Der {
  uint8_t *data = nullptr;
  size_t   len  = 0;
  size_t   cap  = 0;
  bool     err  = false;
  ~Der() { free(data); }
};

inline void derAppend(void *ctx, const void *src, size_t len) {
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

}  // namespace z2s_tls
