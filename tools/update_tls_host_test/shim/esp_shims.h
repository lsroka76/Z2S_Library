#pragma once
// Force-included into the core's ssl_client.cpp and ESP-IDF's esp_crt_bundle.c
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/param.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
#define CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_MAX_CERTS 200
#define CONFIG_LWIP_IPV6 0
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 0x102
#define likely(x) (x)
#define unlikely(x) (x)
#define ESP_LOGE(tag, ...) ((void)tag)
#define ESP_LOGI(tag, ...) ((void)tag)
#define ESP_LOGD(tag, ...) ((void)tag)
typedef int esp_err_t;
#define lwip_socket socket
#define lwip_setsockopt setsockopt
#define lwip_close close
#ifdef __cplusplus
#include <Arduino.h>
#include <Network.h>
#define IPv6 6
#define log_v(...) do {} while (0)
#define vTaskDelay(t) delay(t)
struct EspShim { unsigned getFreeHeap() { return 0; } };
static EspShim ESP;
// the port the test routes the host to
inline int lwip_connect(int fd, sockaddr *a, socklen_t) {
  auto in = *reinterpret_cast<sockaddr_in *>(a);
  in.sin_port = htons(Network.g_port);
  return connect(fd, reinterpret_cast<sockaddr *>(&in), sizeof(in));
}
#endif
