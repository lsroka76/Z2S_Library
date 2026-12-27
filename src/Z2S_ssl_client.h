#pragma once

// The only place that includes ESP_SSLClient.h.
//
// These macros change the layout of ESP_SSLClient's classes. If two source
// files saw different ones, the program would have two layouts of the same
// class and corrupt memory. So include this header, never ESP_SSLClient.h.

#ifdef ESP_SSLCLIENT_H
#error "Include Z2S_ssl_client.h instead of ESP_SSLClient.h"
#endif

#define SSLCLIENT_HALF_DUPLEX
// setCertStore(): the hook z2s_tls_verify.h uses to check certificates
#define ENABLE_FS

#include <ESP_SSLClient.h>

#ifndef ENABLE_FS   // ESP_SSLClient.h removes it when there is no FS.h
#error "ESP_SSLClient needs FS.h for the certificate check"
#endif
#undef ENABLE_FS
