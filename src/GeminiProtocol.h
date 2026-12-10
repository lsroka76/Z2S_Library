#pragma once

#include <Arduino.h>
#include <driver/uart.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <freertos/queue.h>

// Auto-enable Gemini Protocol when building for ESP32-S3 or C6 Co-Processor
#if CONFIG_IDF_TARGET_ESP32S3 || defined(Z2S_C6_COPROCESSOR_FIRMWARE)
  #ifndef USE_GEMINI_PROTOCOL
    #define USE_GEMINI_PROTOCOL 1
  #endif
#endif

#if defined(USE_GEMINI_PROTOCOL)
  #if CONFIG_IDF_TARGET_ESP32S3
    #define USE_GEMINI_PROTOCOL_HOST 1
  #elif defined(Z2S_C6_COPROCESSOR_FIRMWARE)
    #define USE_GEMINI_PROTOCOL_NCP  1
  #else
    #undef USE_GEMINI_PROTOCOL
  #endif
#endif

#include "ZigbeeGateway.h"

#ifndef GEMINI_UART_NUM
  #define GEMINI_UART_NUM      UART_NUM_1
#endif
#ifndef GEMINI_UART_BAUD
  #define GEMINI_UART_BAUD     2000000 // 2 Mbps
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST) // ESP32-S3 Native USB Port Pins
  #ifndef GEMINI_PIN_TX
    #define GEMINI_PIN_TX      19   // S3 USB D- (TX -> C6 D-)
    #define GEMINI_PIN_RX      20   // S3 USB D+ (RX <- C6 D+)
    #define GEMINI_PIN_RTS     -1   // No RTS/CTS wires in USB 2.0 cable
    #define GEMINI_PIN_CTS     -1
    #define GEMINI_PIN_C6_EN   -1
    #define GEMINI_PIN_C6_BOOT -1
  #endif
#elif defined(USE_GEMINI_PROTOCOL_NCP) // ESP32-C6 Native USB Port Pins
  // A build for other pins (e.g. XIAO C6 D6/D7) passes all four:
  // -DGEMINI_PIN_TX=16 -DGEMINI_PIN_RX=17 -DGEMINI_PIN_RTS=-1 -DGEMINI_PIN_CTS=-1
  #ifndef GEMINI_PIN_TX
    #define GEMINI_PIN_TX      13   // C6 USB D+ (TX -> S3 D+)
    #define GEMINI_PIN_RX      12   // C6 USB D- (RX <- S3 D-)
    #define GEMINI_PIN_RTS     -1
    #define GEMINI_PIN_CTS     -1
  #endif
#endif

#define GEMINI_SYNC_1           0x5A // 'Z'
#define GEMINI_SYNC_2           0x32 // '2'
#define GEMINI_MAX_PAYLOAD      320
// The C6 NCP's default link pins (its USB D+ / D-). NCP images for other
// pins are separate builds; every image carries GEMINI_LINK_PINS_MARKER.
#define GEMINI_NCP_DEFAULT_PIN_TX 13
#define GEMINI_NCP_DEFAULT_PIN_RX 12
#define GEMINI_LINK_PINS_MARKER   "Z2S-NCP-LINK-PINS:"
// G_CMD_NCP_OTA_END reply rsp[1] when the image is for other link pins
#define GEMINI_OTA_ERR_LINK_PINS  0xF1

#define GEMINI_PROTOCOL_VERSION 3  // 2: G_CMD_CHANNEL_CHANGE / G_RSP_CHANNEL_STATUS
                                   // 3: G_CMD_NCP_SET_BOARD, G_CMD_NCP_HEARTBEAT
#define GEMINI_PROTOCOL_V_BOARD 3

// S3 -> C6 heartbeat while the link is up. The C6 shows "S3 lost" on its
// LED after GEMINI_HOST_LOST_MS without any frame from the S3 - only once it
// has seen a heartbeat, so an older S3 (no heartbeats) never trips it.
#define GEMINI_HEARTBEAT_MS     30000
#define GEMINI_HOST_LOST_MS     75000

// C6 antenna (the XIAO ESP32C6 RF switch): GPIO3 LOW powers the switch,
// GPIO14 picks the antenna - LOW the built-in ceramic one, HIGH the U.FL
// socket. On other C6 boards these are plain GPIOs. Stored by the gateway
// (Z2S_c6_ant), part of G_CMD_NCP_SET_BOARD. Missing = external.
#define GEMINI_C6_ANT_EXTERNAL       0  // U.FL socket (the default)
#define GEMINI_C6_ANT_BUILTIN        1  // built-in ceramic antenna
#define GEMINI_C6_ANT_NONE           2  // not a XIAO C6: GPIO3/14 not driven
#define GEMINI_C6_RF_SWITCH_PWR_PIN  3
#define GEMINI_C6_ANT_SELECT_PIN     14

#if !CONFIG_IDF_TARGET_ESP32S3
// Set the RF switch pins for an antenna mode. GEMINI_C6_ANT_NONE releases
// both pins (input) - at boot don't call it for NONE: the pins stay untouched.
static inline void geminiApplyC6Antenna(uint8_t mode) {
  if (mode == GEMINI_C6_ANT_NONE) {
    pinMode(GEMINI_C6_RF_SWITCH_PWR_PIN, INPUT);
    pinMode(GEMINI_C6_ANT_SELECT_PIN, INPUT);
    return;
  }
  pinMode(GEMINI_C6_RF_SWITCH_PWR_PIN, OUTPUT);
  digitalWrite(GEMINI_C6_RF_SWITCH_PWR_PIN, LOW);
  pinMode(GEMINI_C6_ANT_SELECT_PIN, OUTPUT);
  digitalWrite(GEMINI_C6_ANT_SELECT_PIN,
               (mode == GEMINI_C6_ANT_BUILTIN) ? LOW : HIGH);
}
#endif

// C6 NCP status LED, set by the S3 (G_CMD_NCP_SET_BOARD) and kept in the
// C6's NVS. Same type values as the gateway's Z2S_STATUS_LED_TYPE_*.
#define GEMINI_C6_LED_RGB            0  // addressable (WS2812)
#define GEMINI_C6_LED_PLAIN_HIGH     1  // plain LED, on = HIGH
#define GEMINI_C6_LED_PLAIN_LOW      2  // plain LED, on = LOW (XIAO C6, GPIO15)
#define GEMINI_C6_LED_NONE           3
#define GEMINI_C6_LED_DEFAULT_PIN    8  // the RGB LED of the C6 DevKit / SuperMini
#define GEMINI_C6_LED_FLAG_TRAFFIC   0x01  // short flash on Zigbee traffic
#define GEMINI_C6_GPIO_COUNT         31    // ESP32-C6: GPIO0..GPIO30
#define GEMINI_C6_BOOT_PIN           9
#define GEMINI_C6_USB_DM_PIN         12
#define GEMINI_C6_USB_DP_PIN         13

// GeminiBridge::hostSetC6Board() results
#define GEMINI_BOARD_APPLIED         0  // the C6 confirmed it
#define GEMINI_BOARD_LINK_DOWN       1  // stored, sent at the next link-up
#define GEMINI_BOARD_NCP_TOO_OLD     2  // stored, the NCP has no board command
#define GEMINI_BOARD_NO_REPLY        3  // stored, the C6 didn't confirm
#define GEMINI_BOARD_LED_REFUSED     4  // antenna set, the C6 refused the LED GPIO

// Header seq_num usage (backward compatible with seq 0 = "async"):
//   0x00        async frame from a legacy peer (not numbered)
//   0x01..0x7F  request/reply correlation of sendCommandWaitReply()
//   0x80..0xFF  async frame carrying a 7-bit link counter (bit 7 set);
//               the receiver counts gaps = frames lost on the wire.
// Replies (0x80..0x9F msg types) echo the request's seq and are never
// counted.
#define GEMINI_SEQ_ASYNC_FLAG   0x80
#define GEMINI_SEQ_SYNC_MAX     0x7F


enum GeminiMsgType : uint8_t {
  // --- S3 Host -> C6 NCP Commands ---
  G_CMD_ZB_BEGIN             = 0x01,
  G_CMD_OPEN_NETWORK         = 0x02,
  G_CMD_FACTORY_RESET        = 0x03,
  G_CMD_SET_CHANNEL_MASK     = 0x04,
  G_CMD_FIND_ENDPOINT        = 0x05,
  G_CMD_ACTIVE_EP_DISC       = 0x06,
  G_CMD_SIMPLE_DESC_REQ      = 0x07,
  G_CMD_IEEE_ADDR_REQ        = 0x08,
  G_CMD_CLEAR_LOCAL_BINDINGS = 0x09,
  G_CMD_SET_TIME_CLUSTER     = 0x0A,
  G_CMD_SET_TX_POWER         = 0x0B,
  G_CMD_GET_TX_POWER         = 0x0C,
  G_CMD_IC_ADD               = 0x0D,
  G_CMD_IC_REMOVE_ALL        = 0x0E,
  G_CMD_CHANNEL_CHANGE       = 0x0F,  // u8 new channel (0 = status only) -> G_RSP_CHANNEL_STATUS

  G_CMD_QUERY_BASIC          = 0x10,
  G_CMD_READ_ATTR            = 0x11,
  G_CMD_READ_ATTR_MULT       = 0x12,
  G_CMD_WRITE_ATTR           = 0x13,
  G_CMD_CONFIG_REPORT        = 0x14,
  G_CMD_READ_REPORT_CFG      = 0x15,
  G_CMD_READ_REPORT_CMD      = 0x16,
  G_CMD_CUSTOM_CLUSTER_REQ   = 0x17,
  G_CMD_APSDE_RAW_REQ        = 0x18,

  G_CMD_ON_OFF               = 0x20,
  G_CMD_LEVEL_MOVE           = 0x21,
  G_CMD_COLOR_MOVE           = 0x22,
  G_CMD_WINDOW_COVERING      = 0x23,
  G_CMD_IAS_ENROLL_RSP       = 0x24,
  G_CMD_ADD_GROUP            = 0x25,

  G_CMD_BIND_CLUSTER         = 0x30,
  G_CMD_BIND_DIRECT          = 0x31,
  G_CMD_LEAVE_REQ            = 0x32,
  G_CMD_DEV_FACTORY_RESET    = 0x33,
  G_CMD_OTA_NOTIFY_START     = 0x40,
  G_CMD_NCP_OTA_BEGIN        = 0x50,
  G_CMD_NCP_OTA_WRITE        = 0x51,
  G_CMD_NCP_OTA_END          = 0x52,
  G_CMD_ZB_STORAGE_BEGIN     = 0x53,
  G_CMD_ZB_STORAGE_WRITE     = 0x54,
  G_CMD_ZB_STORAGE_END       = 0x55,
  G_CMD_ZB_STORAGE_INFO      = 0x56,
  G_CMD_ZB_STORAGE_READ      = 0x57,
  G_CMD_NCP_RESTART          = 0x58,  // NCP replies G_RSP_STATUS, then esp_restart()
  G_CMD_NCP_OTA_ABORT        = 0x59,  // NCP drops a stale Update session (no activation)
  G_CMD_NCP_SET_BOARD        = 0x5A,  // G_PktNcpBoardCfg -> G_RSP_STATUS {ok, led_ok} (v3)
  G_CMD_NCP_HEARTBEAT        = 0x5B,  // no payload, every GEMINI_HEARTBEAT_MS (v3)

  // --- Synchronous Replies (0x80..0x9F) ---
  G_RSP_STATUS               = 0x80,
  G_RSP_QUERY_BASIC          = 0x81,
  G_RSP_READ_ATTR            = 0x82,
  G_RSP_WRITE_ATTR           = 0x83,
  G_RSP_READ_REPORT_CFG      = 0x84,
  G_RSP_CUSTOM_CMD           = 0x85,
  G_RSP_SIMPLE_DESC          = 0x86,
  G_RSP_OTA_CHUNK            = 0x87,
  G_RSP_TX_POWER             = 0x88,
  G_RSP_ZB_STORAGE_INFO      = 0x89,
  G_RSP_ZB_STORAGE_READ      = 0x8A,
  G_RSP_CHANNEL_STATUS       = 0x8B,

  // --- C6 NCP -> S3 Host Asynchronous Events ---
  G_EVT_STACK_STARTED        = 0xA0,
  G_EVT_OPEN_NETWORK         = 0xA1,
  G_EVT_DEVICE_UPDATE        = 0xA2,
  G_EVT_DEVICE_ANNCE         = 0xA3,
  G_EVT_DEVICE_LEAVE         = 0xA4,
  G_EVT_NEW_DEVICE_JOINED    = 0xA5,
  G_EVT_ATTR_REPORT          = 0xB0,
  G_EVT_IAS_STATUS_CHANGE    = 0xB1,
  G_EVT_RAW_CUSTOM_CMD       = 0xB2,
  G_EVT_CUSTOM_CLUSTER_CMD   = 0xB3,
  G_EVT_UPDATE_RSSI          = 0xB4,
  G_EVT_OTA_CHUNK_REQ        = 0xC0,
  G_EVT_OTA_STATUS           = 0xC1
};

enum GeminiColorSubCmd : uint8_t {
  G_COLOR_MOVE_HUE             = 1,
  G_COLOR_MOVE_SAT             = 2,
  G_COLOR_MOVE_HUE_SAT         = 3,
  G_COLOR_ENH_MOVE_HUE_SAT     = 4,
  G_COLOR_MOVE_XY              = 5,
  G_COLOR_MOVE_CT              = 6
};

struct __attribute__((packed)) GeminiFrameHeader {
  uint8_t  sync1;
  uint8_t  sync2;
  uint8_t  msg_type;
  uint8_t  seq_num;
  uint16_t payload_len;
};

struct __attribute__((packed)) G_PktZbBegin {
  uint32_t channel_mask;
  uint8_t  role;
  uint8_t  erase_nvs;
  uint8_t  open_network_sec;
};

// G_CMD_NCP_SET_BOARD: the C6 board settings, kept on the S3
struct __attribute__((packed)) G_PktNcpBoardCfg {
  uint8_t antenna;    // GEMINI_C6_ANT_*
  uint8_t led_type;   // GEMINI_C6_LED_*
  int8_t  led_pin;    // C6 GPIO, -1 = none
  uint8_t led_flags;  // GEMINI_C6_LED_FLAG_*
};

struct __attribute__((packed)) G_PktEvtStackStarted {
  uint8_t  coordinator_ieee[8];
  uint8_t  extended_pan_id[8];
  uint8_t  current_channel;
  int8_t   tx_power;
  uint8_t  is_factory_new;
  char     ncp_version[24];
  uint32_t c6_boot_id;
  uint32_t c6_uptime_ms;
  uint16_t protocol_version;
  // appended later - older NCPs don't send them (= GEMINI_NCP_DEFAULT_PIN_*)
  uint8_t  link_tx_pin;      // C6 GPIOs of its end of the link
  uint8_t  link_rx_pin;
};

struct __attribute__((packed)) G_PktChannelStatus {
  uint8_t current_channel;
  uint8_t state;           // zigbee_channel_change_state_t
  uint8_t target_channel;  // channel of the last change request (0 = none)
};

struct __attribute__((packed)) G_PktNcpOtaWrite {
  uint16_t len;
  uint8_t  data[256];
};

struct __attribute__((packed)) G_PktTimeClusterSync {
  uint32_t utc_time;
  uint32_t local_time;
  uint8_t  time_status;
};

struct __attribute__((packed)) G_PktIcAdd {
  uint8_t  ieee_addr[8];
  uint8_t  ic_type;
  uint8_t  ic_data[18];
};

struct __attribute__((packed)) G_PktQueryBasicReq {
  zbg_device_params_t device;
  uint8_t             single_attribute;
  uint16_t            attribute_id;
};

struct __attribute__((packed)) G_PktQueryBasicRsp {
  uint8_t                    success;
  query_basic_cluster_data_t data;
};

struct __attribute__((packed)) G_PktReadAttrReq {
  uint16_t short_addr;
  uint8_t  ieee_addr[8];
  uint8_t  src_endpoint;
  uint8_t  dst_endpoint;
  uint16_t cluster_id;
  uint16_t attribute_id;
  uint8_t  ack;
  uint8_t  direction;
  uint8_t  dis_default_resp;
  uint8_t  manuf_specific;
  uint16_t manuf_code;
};

struct __attribute__((packed)) G_PktReadAttrMultReq {
  uint16_t short_addr;
  uint8_t  ieee_addr[8];
  uint8_t  dst_endpoint;
  uint16_t cluster_id;
  uint8_t  attr_number;
  uint16_t attr_ids[32];
};

struct __attribute__((packed)) G_PktReadAttrRsp {
  uint8_t  success;
  uint8_t  status;
  uint16_t attr_id;
  uint8_t  attr_type;
  uint16_t data_size;
  uint8_t  data[256];
};

struct __attribute__((packed)) G_PktWriteAttrReq {
  uint16_t short_addr;
  uint8_t  ieee_addr[8];
  uint8_t  src_endpoint;
  uint8_t  dst_endpoint;
  uint16_t cluster_id;
  uint16_t attribute_id;
  uint8_t  attribute_type;
  uint16_t attribute_size;
  uint8_t  ack;
  uint8_t  manuf_specific;
  uint16_t manuf_code;
  uint8_t  dis_default_resp;
  uint8_t  is_ext;
  uint16_t profile_id;
  uint8_t  value[248];
};

struct __attribute__((packed)) G_PktWriteAttrRsp {
  uint8_t  success;
  uint8_t  status;
  uint16_t attr_id;
};

struct __attribute__((packed)) G_PktConfigReportReq {
  zbg_device_params_t device;
  uint16_t            cluster_id;
  uint16_t            attribute_id;
  uint8_t             attribute_type;
  uint16_t            min_interval;
  uint16_t            max_interval;
  uint8_t             delta_bytes[8];
  uint8_t             ack;
  uint8_t             direction;
  uint8_t             dis_default_resp;
  uint8_t             manuf_specific;
  uint16_t            manuf_code;
};

struct __attribute__((packed)) G_PktReadReportCfgRsp {
  uint8_t                                        success;
  esp_zb_zcl_read_report_config_resp_variable_t variable;
};

struct __attribute__((packed)) G_PktCustomClusterReq {
  uint16_t short_addr;
  uint8_t  ieee_addr[8];
  uint8_t  dst_endpoint;
  int16_t  custom_cluster_id;
  uint16_t custom_command_id;
  uint8_t  data_type;
  uint16_t data_size;
  uint8_t  ack;
  uint8_t  direction;
  uint8_t  dis_default_resp;
  uint8_t  manuf_specific;
  uint16_t manuf_code;
  uint8_t  data[255];
};

struct __attribute__((packed)) G_PktApsdeRawReq {
  uint16_t short_addr;
  uint8_t  tsn;
  uint8_t  dst_endpoint;
  uint16_t cluster_id;
  uint8_t  command_id;
  uint8_t  direction;
  uint8_t  dis_default_resp;
  uint8_t  manuf_specific;
  uint16_t manuf_code;
  uint8_t  is_global;
  uint16_t profile_id;
  uint8_t  payload_size;
  uint8_t  payload[250];
};

struct __attribute__((packed)) G_PktSimpleCmd {
  uint16_t short_addr;
  uint8_t  ieee_addr[8];
  uint8_t  dst_endpoint;
  uint8_t  cmd_sub_type;
  uint16_t param1;
  uint16_t param2;
  uint16_t param3;
  uint8_t  flag1;
};

struct __attribute__((packed)) G_PktBindClusterReq {
  zbg_device_params_t device;
  uint16_t            cluster_id;
  uint8_t             groupcast_flag;
  uint8_t             mode;
};

struct __attribute__((packed)) G_PktBindDirectReq {
  uint8_t  src_ieee[8];
  uint8_t  dst_ieee[8];
  uint16_t dst_short_addr;
  uint8_t  src_ep;
  uint8_t  dst_ep;
  uint16_t cluster_id;
  uint8_t  unbind;
};

struct __attribute__((packed)) G_PktOtaNotifyStart {
  uint8_t  ieee_addr[8];
  uint8_t  header_raw[64];
};

struct __attribute__((packed)) G_PktOtaChunkReq {
  uint32_t offset;
  uint8_t  size;
};

struct __attribute__((packed)) G_PktOtaChunkRsp {
  uint8_t  bytes_read;
  uint8_t  data[128];
};

struct __attribute__((packed)) G_PktEvtDeviceLifecycle {
  uint16_t short_addr;
  uint8_t  ieee_addr[8];
  uint8_t  param;
};

struct __attribute__((packed)) G_PktEvtAttrReport {
  uint16_t short_addr;
  uint16_t src_endpoint;
  uint16_t cluster_id;
  uint16_t attr_id;
  uint8_t  attr_type;
  uint8_t  is_reporting;
  uint8_t  is_basic_cluster;
  int8_t   rssi;
  uint16_t data_size;
  uint8_t  data[];
};

struct __attribute__((packed)) G_PktEvtIasStatus {
  uint16_t short_addr;
  uint16_t src_endpoint;
  uint16_t cluster_id;
  uint16_t zone_status;
  uint8_t  extended_status;
  uint8_t  zone_id;
  uint16_t delay;
  int8_t   rssi;
};

struct __attribute__((packed)) G_PktEvtRawCustomCmd {
  uint16_t short_addr;
  uint16_t endpoint_id;
  uint16_t cluster_id;
  uint8_t  cmd_id;
  uint16_t group_id;
  int8_t   rssi;
  uint8_t  buffer_size;
  uint8_t  buffer[];
};

struct __attribute__((packed)) G_PktEvtCustomClusterCmd {
  uint8_t  tsn;
  uint8_t  ieee_addr[8];
  uint16_t short_addr;
  uint16_t endpoint_id;
  uint16_t cluster_id;
  uint8_t  command_id;
  uint16_t payload_size;
  uint8_t  payload[];
};

struct __attribute__((packed)) G_PktZbStorageReadReq {
  uint32_t offset;
  uint16_t len;
};

struct __attribute__((packed)) G_PktZbStorageReadRsp {
  uint8_t  success;
  uint16_t len;
  uint8_t  data[256];
};

static_assert(sizeof(G_PktEvtStackStarted)         <= GEMINI_MAX_PAYLOAD, "G_PktEvtStackStarted > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktNcpOtaWrite)             <= GEMINI_MAX_PAYLOAD, "G_PktNcpOtaWrite > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktQueryBasicReq)           <= GEMINI_MAX_PAYLOAD, "G_PktQueryBasicReq > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktQueryBasicRsp)           <= GEMINI_MAX_PAYLOAD, "G_PktQueryBasicRsp > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktReadAttrMultReq)         <= GEMINI_MAX_PAYLOAD, "G_PktReadAttrMultReq > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktReadAttrRsp)             <= GEMINI_MAX_PAYLOAD, "G_PktReadAttrRsp > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktWriteAttrReq)            <= GEMINI_MAX_PAYLOAD, "G_PktWriteAttrReq > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktConfigReportReq)         <= GEMINI_MAX_PAYLOAD, "G_PktConfigReportReq > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktReadReportCfgRsp)        <= GEMINI_MAX_PAYLOAD, "G_PktReadReportCfgRsp > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktCustomClusterReq)        <= GEMINI_MAX_PAYLOAD, "G_PktCustomClusterReq > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktApsdeRawReq)             <= GEMINI_MAX_PAYLOAD, "G_PktApsdeRawReq > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktOtaChunkRsp)             <= GEMINI_MAX_PAYLOAD, "G_PktOtaChunkRsp > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktZbStorageReadRsp)        <= GEMINI_MAX_PAYLOAD, "G_PktZbStorageReadRsp > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktEvtAttrReport)     + 256 <= GEMINI_MAX_PAYLOAD, "G_PktEvtAttrReport max > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktEvtRawCustomCmd)   + 255 <= GEMINI_MAX_PAYLOAD, "G_PktEvtRawCustomCmd max > GEMINI_MAX_PAYLOAD");
static_assert(sizeof(G_PktEvtCustomClusterCmd)+255 <= GEMINI_MAX_PAYLOAD, "G_PktEvtCustomClusterCmd max > GEMINI_MAX_PAYLOAD");

static inline uint16_t geminiCrc16(const uint8_t *data, size_t len, uint16_t crc = 0xFFFF) {
  while (len--) {
    crc ^= (uint16_t)(*data++) << 8;
    for (uint8_t i = 0; i < 8; i++) {
      crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) : (crc << 1);
    }
  }
  return crc;
}

#if defined(USE_GEMINI_PROTOCOL)
class GeminiBridge {
public:
  static bool initUart();

  // S3 host: UART pins of the link to the C6 (default GEMINI_PIN_TX/RX).
  // Takes effect only if called before initUart(); ignored on the NCP.
  static void setHostPins(int tx_pin, int rx_pin);
  static int getPinTx();
  static int getPinRx();

  // S3 host: the C6's own link pins as the NCP reported them (older NCPs:
  // GEMINI_NCP_DEFAULT_PIN_TX/RX). They pick the NCP update file.
  static int getNcpLinkPinTx();
  static int getNcpLinkPinRx();
  // rsp[1] of the last G_CMD_NCP_OTA_END (GEMINI_OTA_ERR_LINK_PINS, Update error)
  static uint8_t getNcpOtaLastError();

  // S3 host: the C6 board settings (antenna, LED). Stored here and sent to
  // the C6 after every G_EVT_STACK_STARTED; with the link up they are also
  // sent now and confirmed. Returns GEMINI_BOARD_*.
  static uint8_t hostSetC6Board(const G_PktNcpBoardCfg &cfg);
  static void getC6Board(G_PktNcpBoardCfg *cfg);
  static bool sendFrame(uint8_t msg_type, const void *payload, uint16_t len, uint8_t seq = 0);
  static bool sendCommandWaitReply(
    uint8_t cmd_type, const void *cmd_payload, uint16_t cmd_len,
    uint8_t expected_rsp_type, void *rsp_buf, uint16_t max_rsp_len,
    uint32_t timeout_ms = 3000);

  static void forwardAttrReport(
    uint16_t short_addr, uint16_t src_endpoint, uint16_t cluster_id,
    const esp_zb_zcl_attribute_t *attribute, bool reporting,
    bool is_basic = false, int8_t rssi = 0);

  static size_t requestOtaChunkFromHost(uint8_t *dest, uint32_t offset, uint8_t size);
  static void sendStackStartedEvt();
  static bool ncpEnsureZigbeeStarted();
  
  // S3 Host shims for direct ZBOSS SDK calls in Z2S_Gateway.ino & z2s_web_gui.cpp
  static void getCoordinatorIeee(uint8_t *ieee);
  static void getExtendedPanId(uint8_t *ext_pan_id);
  static uint8_t getCurrentChannel();
  static void hostGetTxPower(int8_t *power);
  static void hostSetTxPower(int8_t power);
  // new_channel 0 = status only. false = no reply (C6 NCP older than protocol v2)
  static bool hostChannelChange(uint8_t new_channel, G_PktChannelStatus *status);
  static esp_err_t hostIcAdd(uint8_t *ieee, uint8_t ic_type, uint8_t *ic_data);
  static esp_err_t hostIcRemoveAll();
  static esp_zb_zcl_status_t hostSetTimeAttr(uint16_t attr_id, void *value_p);
  static esp_zb_zcl_attr_t *hostGetTimeAttr(uint16_t attr_id);

  static void setNcpVersion(const char *ver);
  static const char *getNcpVersion();
  static bool hostNcpOtaBegin();
  static bool hostNcpOtaWrite(const uint8_t *data, size_t len);
  static bool hostNcpOtaEnd();
  // Drops a stale/abandoned C6 OTA session. Returns true if the C6 rebooted
  // (only possible with old NCP firmware when the stale session held a
  // complete, valid image - then it was activated).
  static bool hostNcpOtaAbort();
  // Restart the C6: hardware EN pulse if wired, else G_CMD_NCP_RESTART.
  // false = C6 firmware too old for the soft restart and no EN pin.
  static bool hostNcpRestart();

  static bool hostZbStorageBegin();
  static bool hostZbStorageWrite(const uint8_t *data, size_t len);
  static bool hostZbStorageEnd();

  static uint32_t hostZbStorageSize();
  static bool hostZbStorageRead(uint32_t offset, uint8_t *dst, size_t len);

  static uint32_t getC6Millis();
  static uint32_t getC6BootId();
  static bool     didNcpResetSinceLastHostBoot();

  static void lockJoinedDevices();
  static void unlockJoinedDevices();

  static uint32_t getQueueDropCount();
  static uint32_t getCrcErrorCount();
  static uint32_t getRxTimeoutCount();
  // async frames from the peer that never arrived (gaps in the link counter)
  static uint32_t getLinkLostCount();
  static void     resetLinkCounter();

  // Host: real replacement for the Zigbee stack lock (see esp_zb_lock_* below)
  static bool hostZbLockAcquire(TickType_t ticks);
  static void hostZbLockRelease();
  static uint16_t getNcpProtocolVersion();
  static bool     isProtocolVersionMatch();

private:
  static void rxTask(void *arg);
  static void handleFrame(const GeminiFrameHeader &hdr, const uint8_t *payload);
  static void cmdWorkerTask(void *arg);
  static void fastWorkerTask(void *arg);

  static SemaphoreHandle_t _tx_mutex;
static SemaphoreHandle_t _sync_cmd_mutex;
static SemaphoreHandle_t _sync_rsp_sem;
static volatile uint8_t  _expected_rsp_type;
static volatile uint8_t  _active_seq;
static portMUX_TYPE      _sync_lock;
static volatile bool     _sync_waiting;
static uint16_t          _sync_rsp_max_len;
static uint16_t          _sync_rsp_len;
static uint8_t           _sync_rsp_buf[GEMINI_MAX_PAYLOAD];
static volatile bool     _sync_rsp_ok;

};
#endif

#if defined(USE_GEMINI_PROTOCOL_NCP)
// C6 NCP status LED (GeminiProtocolNcpLed.cpp)
void ncpLedBegin();                         // NVS settings, LED task
// G_CMD_NCP_SET_BOARD: false = pin refused, the LED is off then
bool ncpLedSetConfig(uint8_t type, int8_t pin, uint8_t flags, uint8_t antenna);
void ncpLedNoteHostFrame(uint8_t msg_type); // rxTask: any frame from the S3
void ncpLedNoteTx(uint8_t msg_type);        // sendFrame: frames to the S3
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST)
  #if !SOC_IEEE802154_SUPPORTED
    static inline void esp_coex_wifi_i154_enable() {}
  #endif

  // On the standalone C6, application code holding esp_zb_lock excludes the
  // Zigbee task, which is where all Z2S callbacks run. On the S3 the same
  // callbacks run in the gemini_wrk task, so the lock must be a real mutex
  // that gemini_wrk also holds while dispatching each event - otherwise
  // loop()/web GUI code and the callbacks run concurrently.
  #define esp_zb_lock_acquire(t)                GeminiBridge::hostZbLockAcquire(t)
  #define esp_zb_lock_release()                 GeminiBridge::hostZbLockRelease()
  #define esp_zb_get_long_address(a)            GeminiBridge::getCoordinatorIeee(a)
  #define esp_zb_get_extended_pan_id(a)         GeminiBridge::getExtendedPanId(a)
  #define esp_zb_get_current_channel()          GeminiBridge::getCurrentChannel()
  #define esp_zb_get_tx_power(p)                GeminiBridge::hostGetTxPower(p)
  #define esp_zb_set_tx_power(p)                GeminiBridge::hostSetTxPower(p)
  #define esp_zb_secur_ic_add(ieee, t, ic)      GeminiBridge::hostIcAdd(ieee, t, ic)
  #define esp_zb_secur_ic_remove_all_req()      GeminiBridge::hostIcRemoveAll()
  #define esp_zb_zcl_set_attribute_val(ep, cl, role, attr_id, val_p, chk) \
    GeminiBridge::hostSetTimeAttr(attr_id, val_p)
  #define esp_zb_zcl_get_attribute(ep, cl, role, attr_id) \
    GeminiBridge::hostGetTimeAttr(attr_id)
  #define esp_zb_get_primary_network_channel_set() (1UL << GeminiBridge::getCurrentChannel())
  #define esp_zb_nwk_get_next_neighbor(it, nb)     ESP_ERR_NOT_FOUND
  #define esp_zb_zdo_mgmt_lqi_req(req, cb, ctx)    ((void)0)
#endif
