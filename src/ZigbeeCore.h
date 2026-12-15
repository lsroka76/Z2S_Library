/* Zigbee core class */

#pragma once
#include "Z2S_log.h"

 #include "soc/soc_caps.h"
#include "sdkconfig.h"
//#if SOC_IEEE802154_SUPPORTED 
//&& CONFIG_ZB_ENABLED
#if CONFIG_ZB_ENABLED

#include "esp_zigbee_core.h"
#include "zdo/esp_zigbee_zdo_common.h"
#include "aps/esp_zigbee_aps.h"
#include <esp32-hal-log.h>
#include <list>
#include "ZigbeeEP.h"
class ZigbeeEP;

typedef void (*voidFuncPtr)(void);
typedef void (*voidFuncPtrArg)(void *);

typedef esp_zb_network_descriptor_t zigbee_scan_result_t;

// enum of Zigbee Roles
typedef enum {
  ZIGBEE_COORDINATOR = 0,
  ZIGBEE_ROUTER = 1,
  ZIGBEE_END_DEVICE = 2
} zigbee_role_t;

// Live network channel change (Mgmt_NWK_Update_req, ScanDuration 0xFE).
// Values travel over Gemini (G_PktChannelStatus.state) - append only.
typedef enum : uint8_t {
  ZB_CH_CHANGE_IDLE        = 0,  // no change requested since boot
  ZB_CH_CHANGE_PENDING     = 1,  // broadcast sent, waiting for the switch
  ZB_CH_CHANGE_RETRY       = 2,  // request sent to the coordinator itself, waiting for its switch
  ZB_CH_CHANGE_DONE        = 3,  // coordinator is on the new channel
  ZB_CH_CHANGE_FAILED      = 4,  // coordinator still on the old channel
  ZB_CH_CHANGE_UNSUPPORTED = 5   // S3: C6 NCP firmware too old (no reply)
} zigbee_channel_change_state_t;

#define ZB_CH_CHANGE_SELF_REQ_MS 9000   // = nwkNetworkBroadcastDeliveryTime: routers switch now
#define ZB_CH_CHANGE_VERIFY_MS   12000  // coordinator switches ~3-5 s after the request to itself

#define ZB_SCAN_RUNNING (-1)
#define ZB_SCAN_FAILED  (-2)

#define DEVICE_ANNCE_RESULT_JOIN    0x00
#define DEVICE_ANNCE_RESULT_REJOIN  0x01
#define DEVICE_ANNCE_RESULT_LEAVE   0x03
#define DEVICE_ANNCE_RESULT_UNKNOWN 0xFF

#define ZIGBEE_DEFAULT_ED_CONFIG()                                      \
  {                                                                     \
    .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED, .install_code_policy = false, \
    .nwk_cfg = {                                                        \
      .zed_cfg =                                                        \
        {                                                               \
          .ed_timeout = ESP_ZB_ED_AGING_TIMEOUT_64MIN,                  \
          .keep_alive = 3000,                                           \
        },                                                              \
    },                                                                  \
  }

#define ZIGBEE_DEFAULT_ROUTER_CONFIG()                                                   \
  {                                                                                      \
    .esp_zb_role = ESP_ZB_DEVICE_TYPE_ROUTER, .install_code_policy = false, .nwk_cfg = { \
      .zczr_cfg =                                                                        \
        {                                                                                \
          .max_children = 10,                                                            \
        },                                                                               \
    }                                                                                    \
  }

#define ZIGBEE_DEFAULT_COORDINATOR_CONFIG()                                                   \
  {                                                                                           \
    .esp_zb_role = ESP_ZB_DEVICE_TYPE_COORDINATOR, .install_code_policy = false, .nwk_cfg = { \
      .zczr_cfg =                                                                             \
        {                                                                                     \
          .max_children = 64,                                                                 \
        },                                                                                    \
    }                                                                                         \
  }

#define GATEWAY_RCP_UART_PORT   UART_NUM_1
#define GATEWAY_RCP_RX_PIN      18
#define GATEWAY_RCP_TX_PIN      17

#define ZIGBEE_DEFAULT_UART_RCP_RADIO_CONFIG()   \
  {                                              \
    .radio_mode = ZB_RADIO_MODE_UART_RCP,        \
    .radio_uart_config = {                       \
      .port = (uart_port_t)GATEWAY_RCP_UART_PORT,\
      .rx_pin = (gpio_num_t)GATEWAY_RCP_RX_PIN,  \
      .tx_pin = (gpio_num_t)GATEWAY_RCP_TX_PIN,  \
      .uart_config =                             \
        {                                        \
          .baud_rate = 921600,                   \
          .data_bits = UART_DATA_8_BITS,         \
          .parity = UART_PARITY_DISABLE,         \
          .stop_bits = UART_STOP_BITS_1,         \
          .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, \
          .rx_flow_ctrl_thresh = 0,              \
          .source_clk = UART_SCLK_DEFAULT,       \
        },                                       \
    },                                           \
  }

class GeminiBridge;

class ZigbeeCore {
  friend class GeminiBridge;
private:
  esp_zb_radio_config_t _radio_config;
  esp_zb_host_config_t _host_config;
  uint32_t _primary_channel_mask;
  int16_t _scan_status;
  uint8_t _scan_duration;
  bool _rx_on_when_idle;

  esp_zb_ep_list_t *_zb_ep_list;
  zigbee_role_t _role;
  bool _started;
  bool _connected;
  bool _permit_joining;
  bool _is_factory_new = false;
  bool _erase_nvs = false;
  
  uint8_t _open_network;
  zigbee_scan_result_t *_scan_result;
  SemaphoreHandle_t lock;

  uint16_t _manufacturer_code = 0x131B;

  TaskHandle_t _zigbee_task_handle = NULL;

  bool zigbeeInit(esp_zb_cfg_t *zb_cfg, bool erase_nvs);
  void sendHostBeginFrame();
  bool waitHostStackStarted(uint32_t timeout_ms);

  static void scanCompleteCallback(esp_zb_zdp_status_t zdo_status, uint8_t count, esp_zb_network_descriptor_t *nwk_descriptor);
  const char *getDeviceTypeString(esp_zb_ha_standard_devices_t deviceId);
  void searchBindings();
  static void bindingTableCb(const esp_zb_zdo_binding_table_info_t *table_info, void *user_ctx);

public:
  ZigbeeCore();
  ~ZigbeeCore();

  std::list<ZigbeeEP *> ep_objects;

  bool begin(zigbee_role_t role = ZIGBEE_END_DEVICE, bool erase_nvs = false);
  bool begin(esp_zb_cfg_t *role_cfg, bool erase_nvs = false);
  void retryHostBegin();
  void stop();
  void start();

  bool started() {
    return _started;
  }
  bool connected() {
    return _connected;
  }
  zigbee_role_t getRole() {
    return _role;
  }
  
  bool isFactoryStack() const { 
    return _is_factory_new; }
  
  bool isNetworkOpen() {
    return _permit_joining;
  }
  void setNetworkOpen(bool permit_joining) {

    _permit_joining = permit_joining;
  }

  TaskHandle_t getZigbeeTaskHandle() {

    return _zigbee_task_handle;
  }

  void addEndpoint(ZigbeeEP *ep);
  void addGatewayEndpoint(ZigbeeEP *ep);
  //void removeEndpoint(ZigbeeEP *ep);

  void setRadioConfig(esp_zb_radio_config_t config);
  esp_zb_radio_config_t getRadioConfig();

  void setHostConfig(esp_zb_host_config_t config);
  esp_zb_host_config_t getHostConfig();

  // Move the running network to another channel without re-pairing.
  // Asynchronous: poll getChannelChangeState(). false = refused
  // (not started, invalid channel, change already running, NCP too old).
  bool changeChannel(uint8_t channel);
  zigbee_channel_change_state_t getChannelChangeState(
    uint8_t *current_channel = nullptr, uint8_t *target_channel = nullptr);

  void setPrimaryChannelMask(uint32_t mask);  // By default all channels are scanned (11-26) -> mask 0x07FFF800
  void setScanDuration(uint8_t duration);     // Can be set from 1 - 4. 1 is fastest, 4 is slowest
  uint8_t getScanDuration() {
    return _scan_duration;
  }

  void setRxOnWhenIdle(bool rx_on_when_idle) {
    _rx_on_when_idle = rx_on_when_idle;
  }
  bool getRxOnWhenIdle() {
    return _rx_on_when_idle;
  }

  uint16_t getManufacturerCode(){

    return _manufacturer_code;
  }

  void setManufacturerCode(uint16_t manufacturer_code){

    _manufacturer_code = manufacturer_code;
  }

  void setRebootOpenNetwork(uint8_t time);
  void openNetwork(uint8_t time);

  //scan_duration Time spent scanning each channel, in units of ((1 << scan_duration) + 1) * a beacon time. (15.36 microseconds)
  void scanNetworks(uint32_t channel_mask = ESP_ZB_TRANSCEIVER_ALL_CHANNELS_MASK, uint8_t scan_duration = 5);
  // Zigbee scan complete status check, -2: failed or not started, -1: running, 0: no networks found, >0: number of networks found
  int16_t scanComplete();
  zigbee_scan_result_t *getScanResult();
  void scanDelete();

  void factoryReset();
  void setNVRAMChannelMask(uint32_t mask);

  // Friend function declaration to allow access to private members
  friend void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct);
  
};

extern ZigbeeCore Zigbee;

#endif  //SOC_IEEE802154_SUPPORTED && CONFIG_ZB_ENABLED
