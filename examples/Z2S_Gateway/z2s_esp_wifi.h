#include <supla/network/esp_wifi.h>
#include <esp_wifi.h>

#include "z2s_supla_tls_client.h"

class Z2S_ESPWifi : public Supla::ESPWifi {
 public:
  using Supla::ESPWifi::ESPWifi; 

  void setup() override {
    
    Supla::ESPWifi::setup();

    WiFi.setTxPower(txPower_);
    esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);

    SUPLA_LOG_DEBUG("Z2S WiFi: TX Power set to %.2f dBm (raw: %d)",
                    WiFi.getTxPower() * 0.25f, WiFi.getTxPower());
  }

  // The first host lookup after the gateway gets an IP address clears lwIP's
  // DNS cache (NetworkManager::hostByName(), Arduino core up to 3.3.x), without
  // the lwIP lock. If another lookup is waiting for its answer just then, such
  // as SuplaDevice's own one for the server, the gateway crashes: "udp_remove:
  // Required to lock TCPIP core functionality!". So do that first lookup here,
  // before the protocols start theirs. "127.1" is an address, but not one that
  // hostByName() recognises: it gets to the clearing and asks no DNS server.
  bool iterate() override {

    const bool ready = isReady();
    if (ready && !dns_cache_cleared_) {
      IPAddress ip;
      WiFi.hostByName("127.1", ip);
    }
    dns_cache_cleared_ = ready;
    return Supla::ESPWifi::iterate();
  }

#if Z2S_SUPLA_BEARSSL
  // The Supla connection asks the main network interface for its client.
  // Without PSRAM it gets the BearSSL client (z2s_supla_tls_client.h)
  // instead of the SDK's mbedTLS one. Same 3 s timeout as ClientBuilder().
  Supla::Client *createClient() override {

    auto client = new (std::nothrow) Z2S_SuplaTlsClient;
    if (client)
      client->setTimeoutMs(3000);
    return client;
  }
#endif

  void setZ2STxPower(wifi_power_t power) {
    
    txPower_ = power;
    if (WiFi.getMode() != WIFI_MODE_NULL) {
      WiFi.setTxPower(txPower_);
    }
  }

 private:
  bool dns_cache_cleared_ = false;

#if CONFIG_IDF_TARGET_ESP32S3
  wifi_power_t txPower_ = WIFI_POWER_11dBm;
#else
  wifi_power_t txPower_ = WIFI_POWER_15dBm;
#endif
};