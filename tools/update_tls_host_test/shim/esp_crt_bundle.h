#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mbedtls/ssl.h"
#ifdef __cplusplus
extern "C" {
#endif
int  esp_crt_bundle_attach(void *conf);
void esp_crt_bundle_detach(mbedtls_ssl_config *conf);
int  esp_crt_bundle_set(const uint8_t *x509_bundle, size_t bundle_size);
#ifdef __cplusplus
}
#endif
