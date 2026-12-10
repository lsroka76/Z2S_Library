#include "soc/usb_serial_jtag_struct.h"
#include "driver/gpio.h"
#include <esp_attr.h>

#include "GeminiProtocol.h"

#if defined(USE_GEMINI_PROTOCOL)

#include "ZigbeeCore.h"
#include "ZigbeeGateway.h"

#if defined(USE_GEMINI_PROTOCOL_NCP)
#include <Update.h>
#include <esp_partition.h>
#include <esp_ota_ops.h>

#define ZB_STORAGE_SIZE_16K  0x4000UL  // 16,384 bytes (legacy backup)
#define ZB_STORAGE_SIZE_64K  0x10000UL // 65,536 bytes (64 KB backup)
#define ZB_PAGE_OFFSET_16K   0x2000UL  // 8 KB  (legacy Page 1 offset)
#define ZB_PAGE_OFFSET_64K   0x8000UL  // 32 KB (new 64 KB Page 1 offset)

static const esp_partition_t *s_zb_stage_part   = nullptr;
static uint32_t               s_zb_stage_offset = 0;
static bool                   s_zb_stage_error  = false;

static bool copyStageToZbStorage(
  const esp_partition_t *stage_part, const esp_partition_t *zb_part,
  uint32_t src_off, uint32_t dst_off, uint32_t len)
{
  uint8_t buf[256];
  for (uint32_t off = 0; off < len; off += sizeof(buf)) {
    if (esp_partition_read(stage_part, src_off + off, buf, sizeof(buf)) != ESP_OK ||
        esp_partition_write(zb_part, dst_off + off, buf, sizeof(buf)) != ESP_OK) {
      return false;
    }
  }
  return true;
}
#endif


static char s_ncp_version[24] = "NCP-1.0.0";

#if defined(USE_GEMINI_PROTOCOL_HOST)
extern bool Z2S_syncRtcDeviceTable(uint32_t c6_boot_id);
static volatile int32_t  s_c6_time_offset       = 0;
static volatile uint32_t s_c6_boot_id           = 0;
static volatile bool     s_ncp_reset_detected   = true;
static volatile uint16_t s_ncp_protocol_version = 0;
#elif defined(USE_GEMINI_PROTOCOL_NCP)
#include <esp_random.h>
static uint32_t          s_c6_boot_id         = 0;
static SemaphoreHandle_t s_zb_begin_mutex     = nullptr;
static StaticSemaphore_t s_zb_begin_mutex_buf = {};
static volatile bool     s_host_begin_pending = false;
#endif

static StaticSemaphore_t s_tx_mutex_buf       = {};
static StaticSemaphore_t s_sync_cmd_mutex_buf = {};
static StaticSemaphore_t s_sync_rsp_sem_buf   = {};
static uint8_t s_tx_frame_buf[sizeof(GeminiFrameHeader) + GEMINI_MAX_PAYLOAD + sizeof(uint16_t)] = {};

// Link pins: the compile-time defaults, changed on the S3 host by
// setHostPins() (gateway settings Z2S_ncp_tx / Z2S_ncp_rx) before initUart()
static int s_pin_tx = GEMINI_PIN_TX;
static int s_pin_rx = GEMINI_PIN_RX;

// S3 host: the C6's link pins from G_EVT_STACK_STARTED
static int s_ncp_link_pin_tx = GEMINI_NCP_DEFAULT_PIN_TX;
static int s_ncp_link_pin_rx = GEMINI_NCP_DEFAULT_PIN_RX;
static uint8_t s_ncp_ota_last_error = 0;

// S3 host: the C6 board settings sent after every G_EVT_STACK_STARTED
static portMUX_TYPE     s_c6_board_lock = portMUX_INITIALIZER_UNLOCKED;
static G_PktNcpBoardCfg s_c6_board      = {
  GEMINI_C6_ANT_EXTERNAL, GEMINI_C6_LED_RGB, GEMINI_C6_LED_DEFAULT_PIN,
  GEMINI_C6_LED_FLAG_TRAFFIC };

#if defined(USE_GEMINI_PROTOCOL_NCP)
#define GEMINI_STR_(x) #x
#define GEMINI_STR(x)  GEMINI_STR_(x)
// Read back from a new image by the NCP OTA check (ncpOtaImagePinsMatch):
// an image built for other link pins is refused, as it would cut the link.
// Referenced in initUart() so the linker keeps it.
static const char s_link_pins_marker[] =
  GEMINI_LINK_PINS_MARKER GEMINI_STR(GEMINI_PIN_TX) "," GEMINI_STR(GEMINI_PIN_RX) ";";
#endif

SemaphoreHandle_t GeminiBridge::_tx_mutex          = nullptr;
SemaphoreHandle_t GeminiBridge::_sync_cmd_mutex    = nullptr;
SemaphoreHandle_t GeminiBridge::_sync_rsp_sem      = nullptr;
volatile uint8_t  GeminiBridge::_expected_rsp_type = 0;
volatile uint8_t  GeminiBridge::_active_seq        = 0;
portMUX_TYPE      GeminiBridge::_sync_lock         = portMUX_INITIALIZER_UNLOCKED;
volatile bool     GeminiBridge::_sync_waiting      = false;
uint16_t          GeminiBridge::_sync_rsp_max_len  = 0;
uint16_t          GeminiBridge::_sync_rsp_len      = 0;
uint8_t           GeminiBridge::_sync_rsp_buf[GEMINI_MAX_PAYLOAD] = {};
volatile bool     GeminiBridge::_sync_rsp_ok       = false;

static uint8_t           s_coord_ieee[8]       = {};
static uint8_t           s_ext_pan_id[8]       = {};
static uint8_t           s_current_channel     = 20;
static int8_t            s_tx_power            = 20;
static uint32_t          s_host_utc_time       = 0;
static uint32_t          s_host_local_time     = 0;
static uint8_t           s_host_time_status    = 0x02;
static esp_zb_zcl_attr_t s_dummy_zcl_attr      = {};

struct QueuedCommand {
  GeminiFrameHeader hdr;
  uint8_t           payload[GEMINI_MAX_PAYLOAD];
};

#if defined(USE_GEMINI_PROTOCOL_HOST) && defined(BOARD_HAS_PSRAM)
  // 48 x 326 B = 15.6 KB: created in PSRAM with xQueueCreateWithCaps()
  // (EXT_RAM_BSS_ATTR is empty in the Arduino core, so a static buffer
  // would stay in internal RAM). Only used from task context - never from
  // an ISR - which a PSRAM queue requires.
  #define GEMINI_CMD_QUEUE_LEN 48
  #define GEMINI_CMD_QUEUE_IN_PSRAM 1
#elif defined(USE_GEMINI_PROTOCOL_HOST)
  #define GEMINI_CMD_QUEUE_LEN 24
  static uint8_t s_cmd_queue_storage[GEMINI_CMD_QUEUE_LEN * sizeof(QueuedCommand)];
#else
  #define GEMINI_CMD_QUEUE_LEN 12
  static uint8_t s_cmd_queue_storage[GEMINI_CMD_QUEUE_LEN * sizeof(QueuedCommand)];
#endif

#if !defined(GEMINI_CMD_QUEUE_IN_PSRAM)
static StaticQueue_t     s_cmd_queue_struct = {};
#else
#include <esp_heap_caps.h>
#include <freertos/idf_additions.h>
#endif
static QueueHandle_t     s_cmd_queue        = nullptr;
static volatile uint32_t s_queue_drop_count = 0;
static volatile uint32_t s_crc_error_count  = 0;
static volatile uint32_t s_rx_timeout_count = 0;

// Link counters for async frames (see GEMINI_SEQ_ASYNC_FLAG)
static uint8_t           s_tx_link_seq      = 0;     // under _tx_mutex
static volatile int16_t  s_rx_link_expected = -1;    // -1 = unsynced
static volatile uint32_t s_link_lost_count  = 0;

#if defined(USE_GEMINI_PROTOCOL_HOST)
static StaticSemaphore_t s_host_zb_lock_buf = {};

// Function-local static: C++ guarantees one thread-safe initialisation on
// first use (works even before initUart()), and no FreeRTOS call ever runs
// inside a critical section.
static SemaphoreHandle_t hostZbLockHandle() {
  static SemaphoreHandle_t lock =
    xSemaphoreCreateRecursiveMutexStatic(&s_host_zb_lock_buf);
  return lock;
}
#endif

bool GeminiBridge::hostZbLockAcquire(TickType_t ticks) {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  return xSemaphoreTakeRecursive(hostZbLockHandle(), ticks) == pdTRUE;
#else
  (void)ticks;
  return true;
#endif
}

void GeminiBridge::hostZbLockRelease() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  xSemaphoreGiveRecursive(hostZbLockHandle());
#endif
}

uint32_t GeminiBridge::getLinkLostCount() {
  return s_link_lost_count;
}

void GeminiBridge::resetLinkCounter() {
  s_rx_link_expected = -1;
}

// rxTask context: track the peer's async link counter
static void trackRxLinkSeq(uint8_t msg_type, uint8_t seq) {
  if ((msg_type >= 0x80) && (msg_type < 0xA0)) return;   // replies echo seq
  if (!(seq & GEMINI_SEQ_ASYNC_FLAG)) return;             // legacy / sync

  uint8_t counter = seq & 0x7F;

  // The peer just (re)started and its counter restarted: resync, don't count
  if ((msg_type == G_EVT_STACK_STARTED) || (msg_type == G_CMD_ZB_BEGIN))
    s_rx_link_expected = -1;

  // one snapshot: resetLinkCounter() may run in another task between reads
  const int16_t expected = s_rx_link_expected;
  if (expected >= 0) {
    uint8_t lost = (uint8_t)((counter - (uint8_t)expected) & 0x7F);
    if (lost != 0) {
      s_link_lost_count += lost;
      log_w("GeminiBridge: %u frame(s) lost on the link (total %lu)",
            (unsigned)lost, (unsigned long)s_link_lost_count);
    }
  }
  s_rx_link_expected = (counter + 1) & 0x7F;
}

#if defined(USE_GEMINI_PROTOCOL_NCP)
#define GEMINI_FAST_MAX_PAYLOAD 24
#define GEMINI_FAST_QUEUE_LEN   16

struct FastQueuedCommand {
  GeminiFrameHeader hdr;
  uint8_t           payload[GEMINI_FAST_MAX_PAYLOAD];
};

static_assert(sizeof(G_PktSimpleCmd)       <= GEMINI_FAST_MAX_PAYLOAD, "G_PktSimpleCmd > GEMINI_FAST_MAX_PAYLOAD");
static_assert(sizeof(G_PktTimeClusterSync) <= GEMINI_FAST_MAX_PAYLOAD, "G_PktTimeClusterSync > GEMINI_FAST_MAX_PAYLOAD");

static StaticQueue_t s_fast_queue_struct = {};
static uint8_t       s_fast_queue_storage[GEMINI_FAST_QUEUE_LEN * sizeof(FastQueuedCommand)];
static QueueHandle_t s_fast_cmd_queue    = nullptr;

static inline bool isFastLaneCmd(uint8_t msg_type) {
  switch (msg_type) {
    case G_CMD_ON_OFF:
    case G_CMD_LEVEL_MOVE:
    case G_CMD_COLOR_MOVE:
    case G_CMD_WINDOW_COVERING:
    case G_CMD_IAS_ENROLL_RSP:
    case G_CMD_ADD_GROUP:
    case G_CMD_OPEN_NETWORK:
    case G_CMD_SET_TIME_CLUSTER:
    case G_CMD_SET_TX_POWER:
      return true;
    default:
      return false;
  }
}
#endif

uint32_t GeminiBridge::getQueueDropCount() {
  return s_queue_drop_count;
}

uint32_t GeminiBridge::getCrcErrorCount() {
  return s_crc_error_count;
}

uint32_t GeminiBridge::getRxTimeoutCount() {
  return s_rx_timeout_count;
}

uint16_t GeminiBridge::getNcpProtocolVersion() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  return s_ncp_protocol_version;
#else
  return GEMINI_PROTOCOL_VERSION;
#endif
}

bool GeminiBridge::isProtocolVersionMatch() {
  return getNcpProtocolVersion() == GEMINI_PROTOCOL_VERSION;
}

void GeminiBridge::setHostPins(int tx_pin, int rx_pin) {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (_tx_mutex != nullptr) return;  // link already running
  if ((tx_pin < 0) || (rx_pin < 0) || (tx_pin == rx_pin)) return;
  s_pin_tx = tx_pin;
  s_pin_rx = rx_pin;
#else
  (void)tx_pin;
  (void)rx_pin;
#endif
}

int GeminiBridge::getPinTx() {
  return s_pin_tx;
}

int GeminiBridge::getPinRx() {
  return s_pin_rx;
}

int GeminiBridge::getNcpLinkPinTx() {
  return s_ncp_link_pin_tx;
}

int GeminiBridge::getNcpLinkPinRx() {
  return s_ncp_link_pin_rx;
}

uint8_t GeminiBridge::getNcpOtaLastError() {
  return s_ncp_ota_last_error;
}

uint8_t GeminiBridge::hostSetC6Board(const G_PktNcpBoardCfg &cfg_in) {
  G_PktNcpBoardCfg cfg = cfg_in;
  if (cfg.antenna > GEMINI_C6_ANT_NONE) cfg.antenna = GEMINI_C6_ANT_EXTERNAL;
  if (cfg.led_type > GEMINI_C6_LED_NONE) cfg.led_type = GEMINI_C6_LED_NONE;
  if ((cfg.led_pin < 0) || (cfg.led_pin >= GEMINI_C6_GPIO_COUNT))
    cfg.led_type = GEMINI_C6_LED_NONE;
  if (cfg.led_type == GEMINI_C6_LED_NONE) cfg.led_pin = -1;

  portENTER_CRITICAL(&s_c6_board_lock);
  s_c6_board = cfg;
  portEXIT_CRITICAL(&s_c6_board_lock);

#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (!_tx_mutex || !Zigbee.started()) return GEMINI_BOARD_LINK_DOWN;
  if (s_ncp_protocol_version < GEMINI_PROTOCOL_V_BOARD)
    return GEMINI_BOARD_NCP_TOO_OLD;

  uint8_t rsp[2] = {};
  if (!sendCommandWaitReply(G_CMD_NCP_SET_BOARD, &cfg, sizeof(cfg),
                            G_RSP_STATUS, rsp, sizeof(rsp), 500) ||
      (rsp[0] == 0)) {
    log_w("C6 board settings: no confirmation from the C6");
    return GEMINI_BOARD_NO_REPLY;
  }
  if ((cfg.led_type != GEMINI_C6_LED_NONE) && (rsp[1] == 0)) {
    log_w("C6 board settings: the C6 refused GPIO%d for its LED", cfg.led_pin);
    return GEMINI_BOARD_LED_REFUSED;
  }
  log_i("C6 board settings applied by the C6");
  return GEMINI_BOARD_APPLIED;
#else
  return GEMINI_BOARD_LINK_DOWN;
#endif
}

void GeminiBridge::getC6Board(G_PktNcpBoardCfg *cfg) {
  if (!cfg) return;
  portENTER_CRITICAL(&s_c6_board_lock);
  *cfg = s_c6_board;
  portEXIT_CRITICAL(&s_c6_board_lock);
}

#if defined(USE_GEMINI_PROTOCOL_NCP)
// Link pins of the image just written by Update (the next boot partition):
// the first GEMINI_LINK_PINS_MARKER followed by "tx,rx;". Images without a
// marker are older builds for the default pins.
static bool ncpOtaImagePins(int *tx_pin, int *rx_pin) {

  *tx_pin = GEMINI_NCP_DEFAULT_PIN_TX;
  *rx_pin = GEMINI_NCP_DEFAULT_PIN_RX;

  const esp_partition_t *part = esp_ota_get_boot_partition();
  if ((part == nullptr) || (part == esp_ota_get_running_partition()))
    return false;

  static const char prefix[] = GEMINI_LINK_PINS_MARKER;
  const size_t prefix_len = sizeof(prefix) - 1;
  const size_t tail_len   = 16;  // room for "tx,rx;"
  const size_t chunk      = 1024;

  uint8_t *buf = (uint8_t *)malloc(chunk + prefix_len + tail_len);
  if (buf == nullptr) return false;

  bool found = false;
  // step by chunk, read a little more so a marker across the border is seen
  for (size_t off = 0; !found && (off < part->size); off += chunk) {

    size_t len = chunk + prefix_len + tail_len;
    if (off + len > part->size) len = part->size - off;
    if (esp_partition_read(part, off, buf, len) != ESP_OK) break;

    for (size_t i = 0; (i < chunk) && (i + prefix_len < len); i++) {
      if ((buf[i] != (uint8_t)prefix[0]) ||
          (memcmp(buf + i, prefix, prefix_len) != 0))
        continue;

      char tail[17] = {};
      size_t n = len - (i + prefix_len);
      if (n > tail_len) n = tail_len;
      memcpy(tail, buf + i + prefix_len, n);

      int tx = -1, rx = -1;
      char end = 0;
      // the search pattern itself is in the image too (followed by '\0')
      if ((sscanf(tail, "%d,%d%c", &tx, &rx, &end) == 3) && (end == ';')) {
        *tx_pin = tx;
        *rx_pin = rx;
        found = true;
        break;
      }
    }
  }

  free(buf);
  return found;
}
#endif

bool GeminiBridge::initUart() {
  if (_tx_mutex != nullptr) return true; // Already initialized
#if defined(USE_GEMINI_PROTOCOL_NCP)
  (void)*(volatile const char *)s_link_pins_marker;  // keep the marker
#endif

  _tx_mutex       = xSemaphoreCreateMutexStatic(&s_tx_mutex_buf);
  _sync_cmd_mutex = xSemaphoreCreateMutexStatic(&s_sync_cmd_mutex_buf);
  _sync_rsp_sem   = xSemaphoreCreateBinaryStatic(&s_sync_rsp_sem_buf);

#if defined(USE_GEMINI_PROTOCOL_NCP)
  s_zb_begin_mutex = xSemaphoreCreateMutexStatic(&s_zb_begin_mutex_buf);
#endif

#if defined(USE_GEMINI_PROTOCOL_HOST)
  // Optional hardware reset of C6 if EN/BOOT pins are wired (>= 0)
  if (GEMINI_PIN_C6_BOOT >= 0) {
    pinMode(GEMINI_PIN_C6_BOOT, OUTPUT);
    digitalWrite(GEMINI_PIN_C6_BOOT, HIGH);
  }
  if (GEMINI_PIN_C6_EN >= 0) {
    pinMode(GEMINI_PIN_C6_EN, OUTPUT);
    digitalWrite(GEMINI_PIN_C6_EN, LOW);
    vTaskDelay(pdMS_TO_TICKS(50));
    digitalWrite(GEMINI_PIN_C6_EN, HIGH);
    vTaskDelay(pdMS_TO_TICKS(200));
  }

  // If using S3 Native USB port pins (GPIO19 D- / GPIO20 D+), disconnect internal USB PHY & pull-up.
  // On any other pins the S3's USB port keeps working.
  if (s_pin_tx == 19 || s_pin_rx == 20 || s_pin_tx == 20 || s_pin_rx == 19) {
    USB_SERIAL_JTAG.conf0.usb_pad_enable = 0;
    USB_SERIAL_JTAG.conf0.dp_pullup      = 0;
  }
  gpio_reset_pin((gpio_num_t)s_pin_tx);
  gpio_reset_pin((gpio_num_t)s_pin_rx);
  log_i("Gemini link: TX GPIO%d, RX GPIO%d", s_pin_tx, s_pin_rx);
#elif defined(USE_GEMINI_PROTOCOL_NCP)
  // If using C6 Native USB port pins (GPIO12 D- / GPIO13 D+), disconnect internal USB PHY & pull-up
  if (GEMINI_PIN_TX == 12 || GEMINI_PIN_RX == 13 || GEMINI_PIN_TX == 13 || GEMINI_PIN_RX == 12) {
    USB_SERIAL_JTAG.chip_rst.usb_uart_chip_rst_dis = 1; // Disable hardware USB reset detector
    USB_SERIAL_JTAG.conf0.usb_pad_enable = 0;
    USB_SERIAL_JTAG.conf0.dp_pullup      = 0;
    gpio_reset_pin((gpio_num_t)GEMINI_PIN_TX);
    gpio_reset_pin((gpio_num_t)GEMINI_PIN_RX);
  }
#endif

  bool use_hw_flow = (GEMINI_PIN_RTS >= 0 && GEMINI_PIN_CTS >= 0);

  const uart_config_t uart_cfg = {
    .baud_rate           = GEMINI_UART_BAUD,
    .data_bits           = UART_DATA_8_BITS,
    .parity              = UART_PARITY_DISABLE,
    .stop_bits           = UART_STOP_BITS_1,
    .flow_ctrl           = use_hw_flow ? UART_HW_FLOWCTRL_CTS_RTS : UART_HW_FLOWCTRL_DISABLE,
    .rx_flow_ctrl_thresh = (uint8_t)(use_hw_flow ? 96 : 0),
    .source_clk          = UART_SCLK_DEFAULT,
  };

  int rts_pin = (GEMINI_PIN_RTS >= 0) ? GEMINI_PIN_RTS : UART_PIN_NO_CHANGE;
  int cts_pin = (GEMINI_PIN_CTS >= 0) ? GEMINI_PIN_CTS : UART_PIN_NO_CHANGE;

#if defined(USE_GEMINI_PROTOCOL_HOST)
  constexpr int      GEMINI_UART_TX_BUF_SIZE = 2048;
  constexpr uint32_t GEMINI_WRK_STACK        = 6144;
  constexpr uint32_t GEMINI_RX_STACK         = 3072;
#else
  constexpr int      GEMINI_UART_TX_BUF_SIZE = 4096;
  constexpr uint32_t GEMINI_WRK_STACK        = 8192;
  constexpr uint32_t GEMINI_RX_STACK         = 4096;
#endif

  ESP_ERROR_CHECK(uart_driver_install(GEMINI_UART_NUM, 4096, GEMINI_UART_TX_BUF_SIZE, 0, NULL, 0));
  ESP_ERROR_CHECK(uart_param_config(GEMINI_UART_NUM, &uart_cfg));
  ESP_ERROR_CHECK(uart_set_pin(GEMINI_UART_NUM, s_pin_tx, s_pin_rx, rts_pin, cts_pin));
  vTaskDelay(pdMS_TO_TICKS(20)); // Let TX idle HIGH so peer UART exits BREAK state after reboot
  uart_flush_input(GEMINI_UART_NUM);

  // Low-latency FIFO tuning: trigger interrupt after 32 bytes or 2 idle byte-times (~10 us)
  uart_set_rx_full_threshold(GEMINI_UART_NUM, 32);
  uart_set_rx_timeout(GEMINI_UART_NUM, 2);

#if defined(GEMINI_CMD_QUEUE_IN_PSRAM)
  s_cmd_queue = xQueueCreateWithCaps(
    GEMINI_CMD_QUEUE_LEN, sizeof(QueuedCommand),
    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_cmd_queue) {
    log_w("GeminiBridge: PSRAM command queue failed - using internal RAM");
    s_cmd_queue = xQueueCreate(GEMINI_CMD_QUEUE_LEN, sizeof(QueuedCommand));
  }
#else
  s_cmd_queue = xQueueCreateStatic(
    GEMINI_CMD_QUEUE_LEN, sizeof(QueuedCommand),
    s_cmd_queue_storage, &s_cmd_queue_struct);
#endif

#if defined(USE_GEMINI_PROTOCOL_NCP)
  s_fast_cmd_queue = xQueueCreateStatic(
    GEMINI_FAST_QUEUE_LEN, sizeof(FastQueuedCommand),
    s_fast_queue_storage, &s_fast_queue_struct);
  xTaskCreate(fastWorkerTask, "gemini_fast", 4096, nullptr, 14, nullptr);
#endif

  xTaskCreate(cmdWorkerTask, "gemini_wrk", GEMINI_WRK_STACK, nullptr, 12, nullptr);
  xTaskCreate(rxTask,        "gemini_rx",  GEMINI_RX_STACK,  nullptr, 18, nullptr);

  return true;
}

bool GeminiBridge::sendFrame(uint8_t msg_type, const void *payload, uint16_t len, uint8_t seq) {
  if (!_tx_mutex || len > GEMINI_MAX_PAYLOAD) return false;
  if (len > 0 && payload == nullptr) return false;

#if defined(USE_GEMINI_PROTOCOL_NCP)
  ncpLedNoteTx(msg_type);  // Zigbee traffic, joins, device OTA for the C6 LED
#endif

  const size_t total_len = sizeof(GeminiFrameHeader) + len + sizeof(uint16_t);

#if defined(USE_GEMINI_PROTOCOL_HOST)
  // We are (re)starting the NCP's Zigbee stack or resetting it: its link
  // counter will restart, don't report that as lost frames.
  if ((msg_type == G_CMD_ZB_BEGIN) || (msg_type == G_CMD_FACTORY_RESET))
    resetLinkCounter();
#endif

  xSemaphoreTake(_tx_mutex, portMAX_DELAY);

  // Async frames get the next link counter value (in TX order, hence here).
  // Replies never do - the peer does not count them, so numbering one would
  // show up as a false "lost" frame.
  const bool is_reply = (msg_type >= 0x80) && (msg_type < 0xA0);
  if ((seq == 0) && !is_reply) {
    seq = GEMINI_SEQ_ASYNC_FLAG | (s_tx_link_seq & 0x7F);
    s_tx_link_seq = (s_tx_link_seq + 1) & 0x7F;
  }

  GeminiFrameHeader hdr = {
    .sync1       = GEMINI_SYNC_1,
    .sync2       = GEMINI_SYNC_2,
    .msg_type    = msg_type,
    .seq_num     = seq,
    .payload_len = len
  };

  uint16_t crc = geminiCrc16(reinterpret_cast<const uint8_t *>(&hdr), sizeof(hdr));
  if (len > 0) {
    crc = geminiCrc16(static_cast<const uint8_t *>(payload), len, crc);
  }

  memcpy(s_tx_frame_buf, &hdr, sizeof(hdr));
  if (len > 0) {
    memcpy(s_tx_frame_buf + sizeof(hdr), payload, len);
  }
  memcpy(s_tx_frame_buf + sizeof(hdr) + len, &crc, sizeof(crc));
  int written = uart_write_bytes(GEMINI_UART_NUM, s_tx_frame_buf, total_len);
  xSemaphoreGive(_tx_mutex);

  return (written == (int)total_len);
}

bool GeminiBridge::sendCommandWaitReply(
  uint8_t cmd_type, const void *cmd_payload, uint16_t cmd_len,
  uint8_t expected_rsp_type, void *rsp_buf, uint16_t max_rsp_len,
  uint32_t timeout_ms) {

  if (!_sync_cmd_mutex) return false;
  if (max_rsp_len > GEMINI_MAX_PAYLOAD) max_rsp_len = GEMINI_MAX_PAYLOAD;

  xSemaphoreTake(_sync_cmd_mutex, portMAX_DELAY);
  xSemaphoreTake(_sync_rsp_sem, 0); // Drop any stale signal

  static uint8_t s_seq = 0;
  // 1..0x7F: 0 = legacy async, 0x80+ = async link counter
  if (++s_seq > GEMINI_SEQ_SYNC_MAX) s_seq = 1;

  // Arm the wait atomically w.r.t. the RX task
  portENTER_CRITICAL(&_sync_lock);
  _active_seq        = s_seq;
  _expected_rsp_type = expected_rsp_type;
  _sync_rsp_max_len  = max_rsp_len;
  _sync_rsp_len      = 0;
  _sync_rsp_ok       = false;
  _sync_waiting      = true;
  portEXIT_CRITICAL(&_sync_lock);

  if (!sendFrame(cmd_type, cmd_payload, cmd_len, s_seq)) {
    portENTER_CRITICAL(&_sync_lock);
    _sync_waiting      = false;
    _expected_rsp_type = 0;
    portEXIT_CRITICAL(&_sync_lock);
    xSemaphoreGive(_sync_cmd_mutex);
    return false;
  }

  xSemaphoreTake(_sync_rsp_sem, pdMS_TO_TICKS(timeout_ms));

  // Disarm: RX will no longer touch _sync_rsp_buf, so copying below is safe
  portENTER_CRITICAL(&_sync_lock);
  _sync_waiting      = false;
  _expected_rsp_type = 0;
  bool     ok        = _sync_rsp_ok;
  uint16_t len       = _sync_rsp_len;
  portEXIT_CRITICAL(&_sync_lock);

  if (ok && rsp_buf && len > 0) {
    memcpy(rsp_buf, _sync_rsp_buf, len);
  }

  xSemaphoreGive(_sync_cmd_mutex);
  return ok;
}

void GeminiBridge::setNcpVersion(const char *ver) {
  if (ver) {
    strncpy(s_ncp_version, ver, sizeof(s_ncp_version) - 1);
    s_ncp_version[sizeof(s_ncp_version) - 1] = '\0';
  }
}

const char *GeminiBridge::getNcpVersion() {
  return s_ncp_version;
}

void GeminiBridge::sendStackStartedEvt() {
#if defined(USE_GEMINI_PROTOCOL_NCP)
  if (s_c6_boot_id == 0) {
    s_c6_boot_id = esp_random();
    if (s_c6_boot_id == 0) s_c6_boot_id = 1;
  }
  G_PktEvtStackStarted evt = {};
  esp_zb_lock_acquire(portMAX_DELAY);
  esp_zb_get_long_address(evt.coordinator_ieee);
  esp_zb_get_extended_pan_id(evt.extended_pan_id);
  evt.current_channel = esp_zb_get_current_channel();
  esp_zb_get_tx_power(&evt.tx_power);
  esp_zb_lock_release();
  evt.is_factory_new = Zigbee.isFactoryStack() ? 1 : 0;
  // full version string incl. build date (C6 uptime is sent in c6_uptime_ms)
  snprintf(evt.ncp_version, sizeof(evt.ncp_version), "%s", s_ncp_version);
  evt.c6_boot_id       = s_c6_boot_id;
  evt.c6_uptime_ms     = millis();
  evt.protocol_version = GEMINI_PROTOCOL_VERSION;
  evt.link_tx_pin      = (uint8_t)GEMINI_PIN_TX;
  evt.link_rx_pin      = (uint8_t)GEMINI_PIN_RX;
  sendFrame(G_EVT_STACK_STARTED, &evt, sizeof(evt));
#endif
}

#if defined(USE_GEMINI_PROTOCOL_NCP)
static bool ncpStartZigbee(
  zigbee_role_t role, bool erase_nvs,
  uint32_t channel_mask, uint8_t open_network_sec, bool from_host)
{
  if (!s_zb_begin_mutex) return false;

  if (from_host) {
    s_host_begin_pending = true;
  }

  xSemaphoreTake(s_zb_begin_mutex, portMAX_DELAY);

  if (from_host) {
    s_host_begin_pending = false;
  }

  bool started_now = false;
  if (!Zigbee.started()) {
    if (from_host) {
      Zigbee.setPrimaryChannelMask(channel_mask);
      Zigbee.setRebootOpenNetwork(open_network_sec);
    } else {
      log_i("Starting C6 Coordinator from NVRAM (S3 will sync when it boots)...");
    }
    started_now = Zigbee.begin(role, erase_nvs);
    if (!from_host && started_now) {
      log_i("C6 Zigbee Coordinator started!");
    }
  }

  bool is_started = Zigbee.started();
  if (is_started && (from_host || (started_now && !s_host_begin_pending))) {
    GeminiBridge::sendStackStartedEvt();
  }

  xSemaphoreGive(s_zb_begin_mutex);
  return is_started;
}
#endif

bool GeminiBridge::ncpEnsureZigbeeStarted() {
#if defined(USE_GEMINI_PROTOCOL_NCP)
  return ncpStartZigbee(ZIGBEE_COORDINATOR, false, 0, 0, false);
#else
  return false;
#endif
}

uint32_t GeminiBridge::getC6Millis() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  return (uint32_t)((int32_t)millis() + s_c6_time_offset);
#else
  return millis();
#endif
}

uint32_t GeminiBridge::getC6BootId() {
  return s_c6_boot_id;
}

bool GeminiBridge::didNcpResetSinceLastHostBoot() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  return s_ncp_reset_detected;
#else
  return true;
#endif
}

static uint32_t s_ota_bytes = 0;

bool GeminiBridge::hostNcpOtaBegin() {
  s_ota_bytes = 0;
  uint8_t rsp[2] = {};
  if (!sendCommandWaitReply(G_CMD_NCP_OTA_BEGIN, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 5000)) {
    log_e("C6 NCP OTA begin: no reply");
    return false;
  }
  if (rsp[0] != 0) return true;

  // Refused. The usual cause is a session left open by an earlier, abandoned
  // OTA (write timeout, stalled download, host restart, closed browser):
  // Arduino's Update.begin() then answers "already running" until the C6
  // reboots. Clear it and try once more.
  log_w("C6 NCP OTA begin refused (Update error %u) - clearing stale session", rsp[1]);
  if (hostNcpOtaAbort()) {
    // the stale session held a complete image and the C6 rebooted into it
    log_w("C6 NCP rebooted while clearing the stale OTA session");
    return false;
  }
  memset(rsp, 0, sizeof(rsp));
  if (!sendCommandWaitReply(G_CMD_NCP_OTA_BEGIN, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 5000)) {
    log_e("C6 NCP OTA begin (retry): no reply");
    return false;
  }
  if (rsp[0] == 0) log_e("C6 NCP OTA begin (retry) refused (Update error %u)", rsp[1]);
  return (rsp[0] != 0);
}

bool GeminiBridge::hostNcpOtaAbort() {
  uint8_t rsp[2] = {};
  // Current NCP firmware: explicit abort, never activates anything.
  if (sendCommandWaitReply(G_CMD_NCP_OTA_ABORT, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 1000)) {
    return false;
  }
  // Older NCP firmware ignores G_CMD_NCP_OTA_ABORT. There Update.end(true)
  // closes the stale session: a partial image fails esp_image_verify() in
  // esp_ota_set_boot_partition() and Update resets itself, nothing is
  // activated. Only a complete, valid image would be activated (C6 reboots).
  memset(rsp, 0, sizeof(rsp));
  if (sendCommandWaitReply(G_CMD_NCP_OTA_END, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 5000) &&
      rsp[0] != 0) {
    resetLinkCounter();
    return true;
  }
  return false;
}

bool GeminiBridge::hostNcpRestart() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  if (GEMINI_PIN_C6_EN >= 0) {
    log_i("C6 NCP hardware reset (EN pin %d)", (int)GEMINI_PIN_C6_EN);
    pinMode(GEMINI_PIN_C6_EN, OUTPUT);
    digitalWrite(GEMINI_PIN_C6_EN, LOW);
    vTaskDelay(pdMS_TO_TICKS(50));
    digitalWrite(GEMINI_PIN_C6_EN, HIGH);
    resetLinkCounter();
    return true;
  }
#endif
  uint8_t rsp[2] = {};
  if (sendCommandWaitReply(G_CMD_NCP_RESTART, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 1500) &&
      rsp[0] != 0) {
    log_i("C6 NCP soft restart acknowledged");
    resetLinkCounter();
    return true;
  }
  log_w("C6 NCP did not acknowledge G_CMD_NCP_RESTART (NCP firmware too old?)");
  return false;
}

bool GeminiBridge::hostNcpOtaWrite(const uint8_t *data, size_t len) {
  size_t offset = 0;
  while (offset < len) {
    uint16_t chunk = ((len - offset) > 256) ? 256 : (uint16_t)(len - offset);
    G_PktNcpOtaWrite pkt = {};
    pkt.len = chunk;
    memcpy(pkt.data, data + offset, chunk);

    uint8_t rsp[2] = {};
    if (!sendCommandWaitReply(
          G_CMD_NCP_OTA_WRITE, &pkt, sizeof(uint16_t) + chunk,
          G_RSP_STATUS, rsp, sizeof(rsp), 3000)) {
      log_e("C6 NCP OTA write TIMEOUT at offset %lu", (unsigned long)s_ota_bytes);
      return false;
    }
    if (rsp[0] == 0) {
      log_e("C6 NCP OTA write ERROR=%u at offset %lu", rsp[1], (unsigned long)s_ota_bytes);
      return false;
    }
    offset += chunk;
    s_ota_bytes += chunk;
  }
  return true;
}

bool GeminiBridge::hostNcpOtaEnd() {
  uint8_t rsp[2] = {};
  s_ncp_ota_last_error = 0;
  if (!sendCommandWaitReply(G_CMD_NCP_OTA_END, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 5000)) {
    return false;
  }
  s_ncp_ota_last_error = rsp[1];
  if (rsp[1] == GEMINI_OTA_ERR_LINK_PINS)
    log_e("C6 NCP OTA: the image is for other C6 link pins - refused by the C6");
  if (rsp[0] != 0) resetLinkCounter();   // C6 reboots into the new firmware
  return (rsp[0] != 0);
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
extern "C" bool z2s_ncp_ota_begin() { return GeminiBridge::hostNcpOtaBegin(); }
extern "C" bool z2s_ncp_ota_write(const uint8_t *data, size_t len) { return GeminiBridge::hostNcpOtaWrite(data, len); }
extern "C" bool z2s_ncp_ota_end() { return GeminiBridge::hostNcpOtaEnd(); }
extern "C" bool z2s_ncp_ota_abort() { return GeminiBridge::hostNcpOtaAbort(); }
extern "C" uint8_t z2s_ncp_ota_last_error() { return GeminiBridge::getNcpOtaLastError(); }
#endif

bool GeminiBridge::hostZbStorageBegin() {
  uint8_t rsp[2] = {};
  if (!sendCommandWaitReply(G_CMD_ZB_STORAGE_BEGIN, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 5000)) {
    return false;
  }
  return (rsp[0] != 0);
}

bool GeminiBridge::hostZbStorageWrite(const uint8_t *data, size_t len) {
  size_t offset = 0;
  while (offset < len) {
    uint16_t chunk = ((len - offset) > 256) ? 256 : (uint16_t)(len - offset);
    G_PktNcpOtaWrite pkt = {};
    pkt.len = chunk;
    memcpy(pkt.data, data + offset, chunk);

    uint8_t rsp[2] = {};
    if (!sendCommandWaitReply(
          G_CMD_ZB_STORAGE_WRITE, &pkt, sizeof(uint16_t) + chunk, G_RSP_STATUS, rsp, sizeof(rsp), 3000) ||
        rsp[0] == 0) {
      return false;
    }
    offset += chunk;
  }
  return true;
}

bool GeminiBridge::hostZbStorageEnd() {
  uint8_t rsp[2] = {};
  if (!sendCommandWaitReply(G_CMD_ZB_STORAGE_END, nullptr, 0, G_RSP_STATUS, rsp, sizeof(rsp), 10000)) {
    return false;
  }
  if (rsp[0] != 0) resetLinkCounter();   // C6 reboots with restored storage
  return (rsp[0] != 0);
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
extern "C" bool z2s_zb_storage_begin() { return GeminiBridge::hostZbStorageBegin(); }
extern "C" bool z2s_zb_storage_write(const uint8_t *data, size_t len) { return GeminiBridge::hostZbStorageWrite(data, len); }
extern "C" bool z2s_zb_storage_end() { return GeminiBridge::hostZbStorageEnd(); }
#endif

uint32_t GeminiBridge::hostZbStorageSize() {
  uint32_t part_size = 0;
  if (!sendCommandWaitReply(
        G_CMD_ZB_STORAGE_INFO, nullptr, 0, G_RSP_ZB_STORAGE_INFO, &part_size, sizeof(part_size), 2000)) {
    return 0;
  }
  return part_size;
}

bool GeminiBridge::hostZbStorageRead(uint32_t offset, uint8_t *dst, size_t len) {
  if (!dst) return false;
  size_t copied = 0;
  while (copied < len) {
    uint16_t chunk = ((len - copied) > 256) ? 256 : (uint16_t)(len - copied);
    G_PktZbStorageReadReq req = {
      .offset = offset + (uint32_t)copied,
      .len    = chunk
    };
    G_PktZbStorageReadRsp rsp = {};

    bool chunk_ok = false;
    for (uint8_t attempt = 0; attempt < 3; attempt++) {
      if (sendCommandWaitReply(
            G_CMD_ZB_STORAGE_READ, &req, sizeof(req),
            G_RSP_ZB_STORAGE_READ, &rsp, sizeof(rsp), 1000) &&
          rsp.success && rsp.len == chunk) {
        chunk_ok = true;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(2));
    }

    if (!chunk_ok) {
      return false;
    }

    memcpy(dst + copied, rsp.data, chunk);
    copied += chunk;
  }
  return true;
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
extern "C" uint32_t z2s_zb_storage_size() { return GeminiBridge::hostZbStorageSize(); }
extern "C" bool z2s_zb_storage_read(uint32_t offset, uint8_t *dst, size_t len) {
  return GeminiBridge::hostZbStorageRead(offset, dst, len);
}
#endif

void GeminiBridge::lockJoinedDevices() {
  ZigbeeGateway::lockJoinedDevices();
}

void GeminiBridge::unlockJoinedDevices() {
  ZigbeeGateway::unlockJoinedDevices();
}

void GeminiBridge::getCoordinatorIeee(uint8_t *ieee) {
  if (ieee) memcpy(ieee, s_coord_ieee, 8);
}

void GeminiBridge::getExtendedPanId(uint8_t *ext_pan_id) {
  if (ext_pan_id) memcpy(ext_pan_id, s_ext_pan_id, 8);
}

uint8_t GeminiBridge::getCurrentChannel() {
  return s_current_channel;
}

void GeminiBridge::hostGetTxPower(int8_t *power) {
  if (!power) return;
  int8_t rx_pwr = s_tx_power;
  if (sendCommandWaitReply(G_CMD_GET_TX_POWER, nullptr, 0, G_RSP_TX_POWER, &rx_pwr, sizeof(rx_pwr), 500)) {
    s_tx_power = rx_pwr;
  }
  *power = s_tx_power;
}

bool GeminiBridge::hostChannelChange(uint8_t new_channel, G_PktChannelStatus *status) {
  G_PktChannelStatus rsp = {};
  // C6 NCP older than protocol v2 ignores the command -> timeout
  if (!sendCommandWaitReply(G_CMD_CHANNEL_CHANGE, &new_channel, sizeof(new_channel),
                            G_RSP_CHANNEL_STATUS, &rsp, sizeof(rsp), 1000)) {
    return false;
  }
  if (rsp.current_channel >= 11 && rsp.current_channel <= 26) {
    s_current_channel = rsp.current_channel;
  }
  if (status) *status = rsp;
  return true;
}

void GeminiBridge::hostSetTxPower(int8_t power) {
  s_tx_power = power;
  sendFrame(G_CMD_SET_TX_POWER, &power, sizeof(power));
}

esp_err_t GeminiBridge::hostIcAdd(uint8_t *ieee, uint8_t ic_type, uint8_t *ic_data) {
  if (!ieee || !ic_data) return ESP_ERR_INVALID_ARG;
  G_PktIcAdd pkt = {};
  memcpy(pkt.ieee_addr, ieee, 8);
  pkt.ic_type = ic_type;
  memcpy(pkt.ic_data, ic_data, 18);
  return sendFrame(G_CMD_IC_ADD, &pkt, sizeof(pkt)) ? ESP_OK : ESP_FAIL;
}

esp_err_t GeminiBridge::hostIcRemoveAll() {
  return sendFrame(G_CMD_IC_REMOVE_ALL, nullptr, 0) ? ESP_OK : ESP_FAIL;
}

esp_zb_zcl_status_t GeminiBridge::hostSetTimeAttr(uint16_t attr_id, void *value_p) {
  if (!value_p) return ESP_ZB_ZCL_STATUS_FAIL;
  if (attr_id == ESP_ZB_ZCL_ATTR_TIME_TIME_ID) {
    memcpy(&s_host_utc_time, value_p, 4);
  } else if (attr_id == ESP_ZB_ZCL_ATTR_TIME_TIME_STATUS_ID) {
    s_host_time_status = *(uint8_t *)value_p;
  } else if (attr_id == ESP_ZB_ZCL_ATTR_TIME_LOCAL_TIME_ID) {
    memcpy(&s_host_local_time, value_p, 4);
    G_PktTimeClusterSync pkt = {
      .utc_time    = s_host_utc_time,
      .local_time  = s_host_local_time,
      .time_status = s_host_time_status
    };
    sendFrame(G_CMD_SET_TIME_CLUSTER, &pkt, sizeof(pkt));
  }
  return ESP_ZB_ZCL_STATUS_SUCCESS;
}

esp_zb_zcl_attr_t *GeminiBridge::hostGetTimeAttr(uint16_t attr_id) {
  if (attr_id == ESP_ZB_ZCL_ATTR_TIME_TIME_ID)
    s_dummy_zcl_attr.data_p = &s_host_utc_time;
  else if (attr_id == ESP_ZB_ZCL_ATTR_TIME_LOCAL_TIME_ID)
    s_dummy_zcl_attr.data_p = &s_host_local_time;
  else
    s_dummy_zcl_attr.data_p = &s_host_time_status;
  return &s_dummy_zcl_attr;
}

size_t GeminiBridge::requestOtaChunkFromHost(uint8_t *dest, uint32_t offset, uint8_t size) {
  G_PktOtaChunkReq req = { .offset = offset, .size = size };
  G_PktOtaChunkRsp rsp = {};
  if (sendCommandWaitReply(
        G_EVT_OTA_CHUNK_REQ, &req, sizeof(req), G_RSP_OTA_CHUNK, &rsp, sizeof(rsp), 1000)) {
    uint8_t copy_len = (rsp.bytes_read <= size) ? rsp.bytes_read : size;
    if (copy_len > 0 && dest) {
      memcpy(dest, rsp.data, copy_len);
    }
    return copy_len;
  }
  return 0;
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
// rxTask context: a G_CMD_NCP_HEARTBEAT every GEMINI_HEARTBEAT_MS while the
// link is up, so the C6 can show a lost S3 on its LED. Runs here and not in
// loop(): the RX task never blocks for long.
static void hostHeartbeatTick() {
  static uint32_t last_ms = 0;
  if (!Zigbee.started() ||
      (s_ncp_protocol_version < GEMINI_PROTOCOL_V_BOARD))
    return;
  const uint32_t now = millis();
  if ((now - last_ms) < GEMINI_HEARTBEAT_MS) return;
  last_ms = now;
  GeminiBridge::sendFrame(G_CMD_NCP_HEARTBEAT, nullptr, 0);
}
#endif

void GeminiBridge::rxTask(void *arg) {
  enum State { WAIT_S1, WAIT_S2, READ_HDR, READ_PAYLOAD, READ_CRC };
  State state = WAIT_S1;

  GeminiFrameHeader hdr = {};
  uint8_t  hdr_bytes[sizeof(GeminiFrameHeader)];
  uint8_t  payload[GEMINI_MAX_PAYLOAD];
  uint8_t  crc_bytes[2];
  uint16_t pos = 0;
  uint8_t  rx_chunk[64];

  for (;;) {
#if defined(USE_GEMINI_PROTOCOL_HOST)
    hostHeartbeatTick();
#endif
    int read_len = uart_read_bytes(GEMINI_UART_NUM, rx_chunk, 1, pdMS_TO_TICKS(20));
    if (read_len <= 0) {
      if (state != WAIT_S1) {
        s_rx_timeout_count++;
        state = WAIT_S1;
        pos   = 0;
      }
      continue;
    }

    int more = uart_read_bytes(GEMINI_UART_NUM, rx_chunk + 1, sizeof(rx_chunk) - 1, 0);
    if (more > 0) {
      read_len += more;
    }

    for (int i = 0; i < read_len; i++) {
      uint8_t b = rx_chunk[i];
      switch (state) {
        case WAIT_S1:
          if (b == GEMINI_SYNC_1) { hdr_bytes[0] = b; state = WAIT_S2; }
          break;
        case WAIT_S2:
          if (b == GEMINI_SYNC_2) { hdr_bytes[1] = b; pos = 2; state = READ_HDR; }
          else if (b == GEMINI_SYNC_1) { hdr_bytes[0] = b; state = WAIT_S2; }
          else { state = WAIT_S1; }
          break;
        case READ_HDR:
          hdr_bytes[pos++] = b;
          if (pos == sizeof(GeminiFrameHeader)) {
            memcpy(&hdr, hdr_bytes, sizeof(hdr));
            if (hdr.payload_len > GEMINI_MAX_PAYLOAD) {
              state = WAIT_S1;
            } else if (hdr.payload_len == 0) {
              pos = 0;
              state = READ_CRC;
            } else {
              pos = 0;
              state = READ_PAYLOAD;
            }
          }
          break;
        case READ_PAYLOAD:
          payload[pos++] = b;
          if (pos == hdr.payload_len) {
            pos = 0;
            state = READ_CRC;
          }
          break;
        case READ_CRC:
          crc_bytes[pos++] = b;
          if (pos == 2) {
            uint16_t rx_crc = 0;
            memcpy(&rx_crc, crc_bytes, 2);
            uint16_t calc_crc = geminiCrc16(hdr_bytes, sizeof(hdr));
            if (hdr.payload_len > 0) {
              calc_crc = geminiCrc16(payload, hdr.payload_len, calc_crc);
            }
            if (rx_crc == calc_crc) {
              trackRxLinkSeq(hdr.msg_type, hdr.seq_num);
              handleFrame(hdr, payload);
            } else {
              s_crc_error_count++;
              log_e("GeminiBridge CRC mismatch on msg 0x%02X (crc_err=%lu)",
                    hdr.msg_type, (unsigned long)s_crc_error_count);
            }
            state = WAIT_S1;
          }
          break;
      }
    }
  }
}

void GeminiBridge::handleFrame(const GeminiFrameHeader &hdr, const uint8_t *payload) {
#if defined(USE_GEMINI_PROTOCOL_NCP)
  // every frame from the S3 counts as a sign of life for the C6 LED
  ncpLedNoteHostFrame(hdr.msg_type);
  if (hdr.msg_type == G_CMD_NCP_HEARTBEAT) return;  // nothing else to do
#endif
  if (hdr.msg_type >= 0x80 && hdr.msg_type < 0xA0) {
    bool wake = false;

    portENTER_CRITICAL(&_sync_lock);
    if (_sync_waiting &&
        hdr.msg_type == _expected_rsp_type &&
        hdr.seq_num  == _active_seq) {
      if (hdr.payload_len <= _sync_rsp_max_len) {
        if (hdr.payload_len > 0) {
          memcpy(_sync_rsp_buf, payload, hdr.payload_len);
        }
        _sync_rsp_len = hdr.payload_len;
        _sync_rsp_ok  = true;
      }
      _sync_waiting = false; // One reply per request; ignore duplicates
      wake = true;
    }
    portEXIT_CRITICAL(&_sync_lock);

    if (wake) xSemaphoreGive(_sync_rsp_sem); // Outside critical section
    return;
  }

#if defined(USE_GEMINI_PROTOCOL_NCP)
  if (s_fast_cmd_queue && isFastLaneCmd(hdr.msg_type) &&
      hdr.payload_len <= GEMINI_FAST_MAX_PAYLOAD) {
    FastQueuedCommand fast_item;
    fast_item.hdr = hdr;
    if (hdr.payload_len > 0) {
      memcpy(fast_item.payload, payload, hdr.payload_len);
    }
    if (xQueueSend(s_fast_cmd_queue, &fast_item, 0) != pdTRUE) {
      s_queue_drop_count++;
      log_e("GeminiBridge fast queue full! Dropped msg 0x%02X (drops=%lu)",
            hdr.msg_type, (unsigned long)s_queue_drop_count);
    }
    return;
  }
#endif

  QueuedCommand item;
  item.hdr = hdr;
  if (hdr.payload_len > 0) {
    memcpy(item.payload, payload, hdr.payload_len);
  }
  if (xQueueSend(s_cmd_queue, &item, 0) != pdTRUE) {
    s_queue_drop_count++;
    log_e("GeminiBridge cmd queue full! Dropped msg 0x%02X (drops=%lu)",
          hdr.msg_type, (unsigned long)s_queue_drop_count);
  }
}

void GeminiBridge::forwardAttrReport(
  uint16_t short_addr, uint16_t src_endpoint, uint16_t cluster_id,
  const esp_zb_zcl_attribute_t *attribute, bool reporting,
  bool is_basic, int8_t rssi)
{
  if (!attribute) return;
  uint16_t data_size = (attribute->data.value && attribute->data.size <= 256)
                       ? attribute->data.size : 0;

  uint8_t buf[sizeof(G_PktEvtAttrReport) + 256];
  G_PktEvtAttrReport *pkt = reinterpret_cast<G_PktEvtAttrReport *>(buf);
  pkt->short_addr       = short_addr;
  pkt->src_endpoint     = src_endpoint;
  pkt->cluster_id       = cluster_id;
  pkt->attr_id          = attribute->id;
  pkt->attr_type        = attribute->data.type;
  pkt->is_reporting     = reporting ? 1 : 0;
  pkt->is_basic_cluster = is_basic ? 1 : 0;
  pkt->rssi             = rssi;
  pkt->data_size        = data_size;

  if (data_size > 0) {
    memcpy(pkt->data, attribute->data.value, data_size);
  }
  sendFrame(G_EVT_ATTR_REPORT, buf, sizeof(G_PktEvtAttrReport) + data_size);
}

void GeminiBridge::fastWorkerTask(void *arg) {
#if defined(USE_GEMINI_PROTOCOL_NCP)
  FastQueuedCommand item;
  for (;;) {
    if (xQueueReceive(s_fast_cmd_queue, &item, portMAX_DELAY) != pdTRUE) continue;
    if (!Zigbee.started()) continue;

    const uint8_t *p = item.payload;

    switch (item.hdr.msg_type) {
      case G_CMD_ON_OFF: {
        if (item.hdr.payload_len < sizeof(G_PktSimpleCmd)) break;
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        zbGateway.sendOnOffCmd(&dev, req->flag1 != 0);
      } break;

      case G_CMD_LEVEL_MOVE: {
        if (item.hdr.payload_len < sizeof(G_PktSimpleCmd)) break;
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        zbGateway.sendLevelMoveToLevelCmd(&dev, (uint8_t)req->param1, req->param2, req->flag1 != 0);
      } break;

      case G_CMD_COLOR_MOVE: {
        if (item.hdr.payload_len < sizeof(G_PktSimpleCmd)) break;
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        switch (req->cmd_sub_type) {
          case G_COLOR_MOVE_HUE:
            zbGateway.sendColorMoveToHueCmd(&dev, (uint8_t)req->param1, req->flag1, req->param2);
            break;
          case G_COLOR_MOVE_SAT:
            zbGateway.sendColorMoveToSaturationCmd(&dev, (uint8_t)req->param1, req->param2);
            break;
          case G_COLOR_MOVE_HUE_SAT:
            zbGateway.sendColorMoveToHueAndSaturationCmd(&dev, (uint8_t)req->param1, (uint8_t)req->param2, req->param3);
            break;
          case G_COLOR_ENH_MOVE_HUE_SAT:
            zbGateway.sendColorEnhancedMoveToHueAndSaturationCmd(&dev, req->param1, (uint8_t)req->param2, req->param3);
            break;
          case G_COLOR_MOVE_XY:
            zbGateway.sendColorMoveToColorCmd(&dev, req->param1, req->param2, req->param3);
            break;
          case G_COLOR_MOVE_CT:
            zbGateway.sendColorMoveToColorTemperatureCmd(&dev, req->param1, req->param2);
            break;
        }
      } break;

      case G_CMD_WINDOW_COVERING: {
        if (item.hdr.payload_len < sizeof(G_PktSimpleCmd)) break;
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        uint16_t val = req->param1;
        zbGateway.sendWindowCoveringCmd(&dev, req->cmd_sub_type, (req->flag1 != 0) ? (void *)&val : nullptr);
      } break;

      case G_CMD_IAS_ENROLL_RSP: {
        if (item.hdr.payload_len < sizeof(G_PktSimpleCmd)) break;
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        zbGateway.sendIASzoneEnrollResponseCmd(&dev, (uint8_t)req->param1, (uint8_t)req->param2);
      } break;

      case G_CMD_ADD_GROUP: {
        if (item.hdr.payload_len < sizeof(G_PktSimpleCmd)) break;
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        zbGateway.sendAddGroupRequestCmd(&dev, req->param1, req->flag1 != 0);
      } break;

      case G_CMD_OPEN_NETWORK: {
        if (item.hdr.payload_len < 1) break;
        uint8_t open_sec = *p;
        Zigbee.openNetwork(open_sec);
        sendFrame(G_EVT_OPEN_NETWORK, &open_sec, sizeof(uint8_t));
      } break;

      case G_CMD_SET_TIME_CLUSTER: {
        if (item.hdr.payload_len < sizeof(G_PktTimeClusterSync)) break;
        const auto *req = reinterpret_cast<const G_PktTimeClusterSync *>(p);
        uint32_t utc_t = req->utc_time;
        uint32_t loc_t = req->local_time;
        uint8_t  stat  = req->time_status;
        esp_zb_lock_acquire(portMAX_DELAY);
        esp_zb_zcl_set_attribute_val(
          1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
          ESP_ZB_ZCL_ATTR_TIME_TIME_ID, &utc_t, false);
        esp_zb_zcl_set_attribute_val(
          1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
          ESP_ZB_ZCL_ATTR_TIME_TIME_STATUS_ID, &stat, false);
        esp_zb_zcl_set_attribute_val(
          1, ESP_ZB_ZCL_CLUSTER_ID_TIME, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
          ESP_ZB_ZCL_ATTR_TIME_LOCAL_TIME_ID, &loc_t, false);
        esp_zb_lock_release();
      } break;

      case G_CMD_SET_TX_POWER: {
        if (item.hdr.payload_len < 1) break;
        int8_t pwr = (int8_t)(*p);
        esp_zb_lock_acquire(portMAX_DELAY);
        esp_zb_set_tx_power(pwr);
        esp_zb_lock_release();
      } break;
    }
  }
#else
  (void)arg;
  vTaskDelete(nullptr);
#endif
}

void GeminiBridge::cmdWorkerTask(void *arg) {
  QueuedCommand item;
  for (;;) {
    if (xQueueReceive(s_cmd_queue, &item, portMAX_DELAY) != pdTRUE) continue;

    const uint8_t *p = item.payload;

    #if defined(USE_GEMINI_PROTOCOL_HOST)
    // =========================================================================
    // S3 HOST WORKER: Process incoming events from C6 NCP
    // Runs the Z2S callbacks under the host Zigbee lock - same exclusion as
    // the Zigbee task gives them on the standalone C6.
    // =========================================================================
    GeminiBridge::hostZbLockAcquire(portMAX_DELAY);
    switch (item.hdr.msg_type) {
      
      case G_EVT_STACK_STARTED: {
        if (item.hdr.payload_len >= 18) {
          const auto *evt = reinterpret_cast<const G_PktEvtStackStarted *>(p);
          memcpy(s_coord_ieee, evt->coordinator_ieee, 8);
          memcpy(s_ext_pan_id, evt->extended_pan_id, 8);
          s_current_channel = evt->current_channel;
          s_tx_power        = evt->tx_power;
          if (item.hdr.payload_len >= 19) {
            Zigbee._is_factory_new = (evt->is_factory_new != 0);
          }
          if (item.hdr.payload_len >= 43 && evt->ncp_version[0] != '\0') {
            strncpy(s_ncp_version, evt->ncp_version, sizeof(s_ncp_version) - 1);
            s_ncp_version[sizeof(s_ncp_version) - 1] = '\0';
          }
          if (item.hdr.payload_len >= offsetof(G_PktEvtStackStarted, protocol_version)) {
            s_c6_time_offset = (int32_t)evt->c6_uptime_ms - (int32_t)millis();
            if (s_c6_boot_id != evt->c6_boot_id) {
              s_c6_boot_id         = evt->c6_boot_id;
              s_ncp_reset_detected = Z2S_syncRtcDeviceTable(evt->c6_boot_id);
            }
          } else {
            s_ncp_reset_detected = Z2S_syncRtcDeviceTable(0);
          }
          if (item.hdr.payload_len >= offsetof(G_PktEvtStackStarted, link_tx_pin)) {
            s_ncp_protocol_version = evt->protocol_version;
            if (s_ncp_protocol_version != GEMINI_PROTOCOL_VERSION) {
              log_w("GeminiBridge protocol mismatch: host=%u, ncp=%u",
                    (unsigned)GEMINI_PROTOCOL_VERSION,
                    (unsigned)s_ncp_protocol_version);
            }
          } else {
            s_ncp_protocol_version = 0; // Legacy C6 NCP build
          }
          // the C6's link pins - older NCPs: the default pins
          if (item.hdr.payload_len >= sizeof(G_PktEvtStackStarted)) {
            s_ncp_link_pin_tx = evt->link_tx_pin;
            s_ncp_link_pin_rx = evt->link_rx_pin;
          } else {
            s_ncp_link_pin_tx = GEMINI_NCP_DEFAULT_PIN_TX;
            s_ncp_link_pin_rx = GEMINI_NCP_DEFAULT_PIN_RX;
          }
          // the C6 board settings (antenna, LED): send the gateway's
          // choice after every (re)start - the C6 starts on the U.FL socket
          if (s_ncp_protocol_version >= GEMINI_PROTOCOL_V_BOARD) {
            G_PktNcpBoardCfg board;
            GeminiBridge::getC6Board(&board);
            sendFrame(G_CMD_NCP_SET_BOARD, &board, sizeof(board));
          }
        }
        Zigbee._started   = true;
        Zigbee._connected = true;
        xSemaphoreGive(Zigbee.lock);
      } break;

      case G_EVT_OPEN_NETWORK: {
        uint8_t open_sec = *p;
        Zigbee.setNetworkOpen(open_sec > 0);
        zbGateway.zbOpenNetwork(open_sec);
      } break;

      case G_EVT_DEVICE_UPDATE: {
        const auto *evt = reinterpret_cast<const G_PktEvtDeviceLifecycle *>(p);
        esp_zb_ieee_addr_t ieee;
        memcpy(ieee, evt->ieee_addr, 8);
        zbGateway.zbDeviceUpdate(evt->short_addr, ieee, evt->param);
      } break;

      case G_EVT_DEVICE_ANNCE: {
        const auto *evt = reinterpret_cast<const G_PktEvtDeviceLifecycle *>(p);
        esp_zb_ieee_addr_t ieee;
        memcpy(ieee, evt->ieee_addr, 8);
        uint8_t res = zbGateway.zbDeviceAnnce(evt->short_addr, ieee);
        if (res == DEVICE_ANNCE_RESULT_JOIN) {
          if (Zigbee.isNetworkOpen() && !zbGateway.isNewDeviceJoined()) {
            sendFrame(G_CMD_FIND_ENDPOINT, &evt->short_addr, sizeof(uint16_t));
          }
        } else if (res == DEVICE_ANNCE_RESULT_REJOIN) {
          zbGateway.zbDeviceRejoin(evt->short_addr, ieee);
        }
      } break;

      case G_EVT_DEVICE_LEAVE: {
        const auto *evt = reinterpret_cast<const G_PktEvtDeviceLifecycle *>(p);
        esp_zb_ieee_addr_t ieee;
        memcpy(ieee, evt->ieee_addr, 8);
        zbGateway.zbDeviceLeave(evt->short_addr, ieee, evt->param);
      } break;

      case G_EVT_NEW_DEVICE_JOINED: {
        
        if (item.hdr.payload_len >= sizeof(zbg_device_params_t)) {
          
          const auto *incoming = reinterpret_cast<const zbg_device_params_t *>(p);
          zbGateway.pushJoinedDevice(incoming);
        }
      } break;

      case G_EVT_UPDATE_RSSI: {
        uint16_t short_addr = 0;
        memcpy(&short_addr, p, 2);
        int8_t rssi = (int8_t)p[2];
        if (zbGateway._on_update_device_last_rssi) {
          zbGateway._on_update_device_last_rssi(short_addr, rssi);
        }
      } break;

      case G_EVT_ATTR_REPORT: {
        if (item.hdr.payload_len < sizeof(G_PktEvtAttrReport)) break;
        const auto *evt = reinterpret_cast<const G_PktEvtAttrReport *>(p);
        if (evt->rssi != 0 && zbGateway._on_update_device_last_rssi) {
          zbGateway._on_update_device_last_rssi(evt->short_addr, evt->rssi);
        }

        uint16_t max_avail = item.hdr.payload_len - sizeof(G_PktEvtAttrReport);
        uint16_t data_size = (evt->data_size <= max_avail) ? evt->data_size : max_avail;
        if (data_size > 256) data_size = 256;

        alignas(4) uint8_t aligned_data[256];
        if (data_size > 0) {
          memcpy(aligned_data, evt->data, data_size);
        }

        esp_zb_zcl_attribute_t attr = {};
        attr.id         = evt->attr_id;
        attr.data.type  = (esp_zb_zcl_attr_type_t)evt->attr_type;
        attr.data.size  = data_size;
        attr.data.value = (data_size > 0) ? (void *)aligned_data : nullptr;

        esp_zb_zcl_addr_t addr = {};
        addr.addr_type    = ESP_ZB_ZCL_ADDR_TYPE_SHORT;
        addr.u.short_addr = evt->short_addr;

        if (evt->is_basic_cluster) {
          if (zbGateway._on_basic_receive) {
            zbGateway._on_basic_receive(evt->short_addr, evt->src_endpoint, evt->cluster_id, &attr);
          }
        } else {
          zbGateway.zbProcessAttributeReporting(
            addr, evt->src_endpoint, evt->cluster_id, &attr, evt->is_reporting != 0);
        }
      } break;

      case G_EVT_IAS_STATUS_CHANGE: {
        const auto *evt = reinterpret_cast<const G_PktEvtIasStatus *>(p);
        if (evt->rssi != 0 && zbGateway._on_update_device_last_rssi) {
          zbGateway._on_update_device_last_rssi(evt->short_addr, evt->rssi);
        }
        esp_zb_zcl_ias_zone_status_change_notification_message_t msg = {};
        msg.info.src_address.u.short_addr = evt->short_addr;
        msg.info.src_endpoint             = evt->src_endpoint;
        msg.info.cluster                  = evt->cluster_id;
        msg.zone_status                   = evt->zone_status;
        msg.extended_status               = evt->extended_status;
        msg.zone_id                       = evt->zone_id;
        msg.delay                         = evt->delay;
        zbGateway.zbIASZoneStatusChangeNotification(&msg);
      } break;

      case G_EVT_RAW_CUSTOM_CMD: {
        const auto *evt = reinterpret_cast<const G_PktEvtRawCustomCmd *>(p);
        if (evt->rssi != 0 && zbGateway._on_update_device_last_rssi) {
          zbGateway._on_update_device_last_rssi(evt->short_addr, evt->rssi);
        }
        bool handled = false;
        if (zbGateway._on_custom_cmd_receive) {
          handled = zbGateway._on_custom_cmd_receive(
            evt->short_addr, evt->endpoint_id, evt->cluster_id,
            evt->cmd_id, evt->group_id, evt->buffer_size, (uint8_t *)evt->buffer);
        }
        if (!handled && zbGateway._on_cmd_custom_cluster_receive) {
          esp_zb_ieee_addr_t dummy_ieee = {};
          zbGateway._on_cmd_custom_cluster_receive(
            0, dummy_ieee, evt->short_addr, evt->endpoint_id,
            evt->cluster_id, evt->cmd_id, evt->buffer_size, (uint8_t *)evt->buffer);
        }
      } break;

      case G_EVT_CUSTOM_CLUSTER_CMD: {
        const auto *evt = reinterpret_cast<const G_PktEvtCustomClusterCmd *>(p);
        if (zbGateway._on_cmd_custom_cluster_receive) {
          esp_zb_ieee_addr_t ieee;
          memcpy(ieee, evt->ieee_addr, 8);
          zbGateway._on_cmd_custom_cluster_receive(
            evt->tsn, ieee, evt->short_addr, evt->endpoint_id,
            evt->cluster_id, evt->command_id, evt->payload_size, (uint8_t *)evt->payload);
        }
      } break;

      case G_EVT_OTA_CHUNK_REQ: {
        if (item.hdr.payload_len < sizeof(G_PktOtaChunkReq)) break;
        const auto *req = reinterpret_cast<const G_PktOtaChunkReq *>(p);
        G_PktOtaChunkRsp rsp = {};
        uint8_t max_sz = (req->size <= sizeof(rsp.data)) ? req->size : sizeof(rsp.data);
        if (zbGateway._on_fill_ota_buffer) {
          rsp.bytes_read = (uint8_t)zbGateway._on_fill_ota_buffer(rsp.data, req->offset, max_sz);
        }
        uint16_t tx_len = (uint16_t)(offsetof(G_PktOtaChunkRsp, data) + rsp.bytes_read);
        sendFrame(G_RSP_OTA_CHUNK, &rsp, tx_len, item.hdr.seq_num);
      } break;

      case G_EVT_OTA_STATUS: {
        uint32_t upgrade_time = 0;
        memcpy(&upgrade_time, p, 4);
        uint8_t server_status = p[4];
        if (zbGateway._on_fill_ota_buffer) {
          zbGateway._on_fill_ota_buffer(nullptr, upgrade_time, server_status);
        }
      } break;
    }
    GeminiBridge::hostZbLockRelease();

    #elif defined(USE_GEMINI_PROTOCOL_NCP)
    // =========================================================================
    // C6 NCP WORKER: Execute Zigbee commands requested by S3 Host
    // (Real-time actuation commands are routed directly to fastWorkerTask)
    // =========================================================================
    switch (item.hdr.msg_type) {
      
      case G_CMD_ZB_BEGIN: {
        const auto *req = reinterpret_cast<const G_PktZbBegin *>(p);
        ncpStartZigbee(
          (zigbee_role_t)req->role, req->erase_nvs != 0,
          req->channel_mask, req->open_network_sec, true);
      } break;

      case G_CMD_FACTORY_RESET: {
        Zigbee.factoryReset();
      } break;

      case G_CMD_SET_CHANNEL_MASK: {
        uint32_t mask = 0;
        memcpy(&mask, p, sizeof(uint32_t));
        Zigbee.setNVRAMChannelMask(mask);
      } break;

      case G_CMD_CHANNEL_CHANGE: {
        uint8_t new_channel = (item.hdr.payload_len >= 1) ? p[0] : 0;
        if (new_channel != 0) {
          Zigbee.changeChannel(new_channel);
        }
        G_PktChannelStatus rsp = {};
        rsp.state = (uint8_t)Zigbee.getChannelChangeState(
          &rsp.current_channel, &rsp.target_channel);
        sendFrame(G_RSP_CHANNEL_STATUS, &rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_NCP_SET_BOARD: {
        G_PktNcpBoardCfg cfg = {
          GEMINI_C6_ANT_EXTERNAL, GEMINI_C6_LED_RGB, GEMINI_C6_LED_DEFAULT_PIN,
          GEMINI_C6_LED_FLAG_TRAFFIC };
        memcpy(&cfg, p, (item.hdr.payload_len < sizeof(cfg)) ?
                        item.hdr.payload_len : sizeof(cfg));

        const bool ant_ok = (cfg.antenna <= GEMINI_C6_ANT_NONE);
        if (ant_ok) {
          geminiApplyC6Antenna(cfg.antenna);
          log_i("C6 antenna: %s",
                (cfg.antenna == GEMINI_C6_ANT_BUILTIN) ? "built-in" :
                (cfg.antenna == GEMINI_C6_ANT_NONE) ? "GPIO3/14 released" : "U.FL");
        }
        // an unknown antenna value leaves GPIO3/14 as they are: keep them
        // off limits for the LED
        const bool led_ok = ncpLedSetConfig(
          cfg.led_type, cfg.led_pin, cfg.led_flags,
          ant_ok ? cfg.antenna : GEMINI_C6_ANT_EXTERNAL);

        // reply only to a waiting request - the link-up send is async
        if ((item.hdr.seq_num != 0) && (item.hdr.seq_num <= GEMINI_SEQ_SYNC_MAX)) {
          uint8_t rsp[2] = { (uint8_t)(ant_ok ? 1 : 0), (uint8_t)(led_ok ? 1 : 0) };
          sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
        }
      } break;

      case G_CMD_GET_TX_POWER: {
        int8_t pwr = 20;
        esp_zb_lock_acquire(portMAX_DELAY);
        esp_zb_get_tx_power(&pwr);
        esp_zb_lock_release();
        sendFrame(G_RSP_TX_POWER, &pwr, sizeof(pwr), item.hdr.seq_num);
      } break;

      case G_CMD_IC_ADD: {
        const auto *req = reinterpret_cast<const G_PktIcAdd *>(p);
        esp_zb_ieee_addr_t ieee;
        uint8_t ic[18];
        memcpy(ieee, req->ieee_addr, 8);
        memcpy(ic, req->ic_data, 18);
        esp_zb_lock_acquire(portMAX_DELAY);
        esp_zb_secur_ic_add(ieee, (esp_zb_secur_ic_type_t)req->ic_type, ic);
        esp_zb_lock_release();
      } break;

      case G_CMD_IC_REMOVE_ALL: {
        esp_zb_lock_acquire(portMAX_DELAY);
        esp_zb_secur_ic_remove_all_req();
        esp_zb_lock_release();
      } break;

      case G_CMD_FIND_ENDPOINT: {
        uint16_t short_addr = 0;
        memcpy(&short_addr, p, sizeof(uint16_t));
        esp_zb_zdo_match_desc_req_param_t cmd_req = {};
        cmd_req.dst_nwk_addr     = short_addr;
        cmd_req.addr_of_interest = short_addr;
        zbGateway.findEndpoint(&cmd_req);
      } break;

      case G_CMD_ACTIVE_EP_DISC: {
        uint16_t short_addr = 0;
        memcpy(&short_addr, p, sizeof(uint16_t));
        zbg_device_params_t dev = {};
        dev.short_addr = short_addr;
        zbGateway.zbPrintDeviceDiscovery(&dev);
      } break;

      case G_CMD_SIMPLE_DESC_REQ: {
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        uint32_t app_dev_id = 0;
        zbGateway.sendSimpleDescriptorRequestCmd(req->short_addr, req->dst_endpoint, &app_dev_id);
        sendFrame(G_RSP_SIMPLE_DESC, &app_dev_id, sizeof(app_dev_id), item.hdr.seq_num);
      } break;

      case G_CMD_IEEE_ADDR_REQ: {
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        zbGateway.sendIEEEAddrReqCmd(&dev, req->flag1 != 0);
      } break;

      case G_CMD_CLEAR_LOCAL_BINDINGS: {
        zbGateway.clearLocalBindings();
      } break;

      case G_CMD_QUERY_BASIC: {
        const auto *req = reinterpret_cast<const G_PktQueryBasicReq *>(p);
        zbg_device_params_t dev = req->device;
        zbGateway.clearQueryBasicClusterData();
        bool ok = zbGateway.zbQueryDeviceBasicCluster(&dev, req->single_attribute != 0, req->attribute_id);
        G_PktQueryBasicRsp rsp = {};
        rsp.success = ok ? 1 : 0;
        memcpy(&rsp.data, zbGateway.getQueryBasicClusterData(), sizeof(query_basic_cluster_data_t));
        sendFrame(G_RSP_QUERY_BASIC, &rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_READ_ATTR: {
        if (item.hdr.payload_len < sizeof(G_PktReadAttrReq)) break;
        const auto *req = reinterpret_cast<const G_PktReadAttrReq *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);

        bool ok = zbGateway.sendAttributeRead(
          &dev, req->cluster_id, req->attribute_id, req->ack != 0,
          req->direction, req->dis_default_resp, req->manuf_specific,
          req->manuf_code, req->src_endpoint);

        if (req->ack) {
          G_PktReadAttrRsp rsp = {};
          rsp.success   = ok ? 1 : 0;
          rsp.status    = *zbGateway.getReadAttrStatusLastResult();
          auto *attr    = zbGateway.getReadAttrLastResult();
          rsp.attr_id   = attr->id;
          rsp.attr_type = attr->data.type;
          rsp.data_size = (attr->data.value && attr->data.size <= 256) ? attr->data.size : 0;
          if (rsp.data_size > 0) {
            memcpy(rsp.data, attr->data.value, rsp.data_size);
          }
          uint16_t tx_len = (uint16_t)(offsetof(G_PktReadAttrRsp, data) + rsp.data_size);
          sendFrame(G_RSP_READ_ATTR, &rsp, tx_len, item.hdr.seq_num);
        }
      } break;

      case G_CMD_READ_ATTR_MULT: {
        constexpr uint16_t hdr_sz = offsetof(G_PktReadAttrMultReq, attr_ids);
        if (item.hdr.payload_len < hdr_sz) break;
        const auto *req = reinterpret_cast<const G_PktReadAttrMultReq *>(p);
        uint8_t max_count = (uint8_t)((item.hdr.payload_len - hdr_sz) / sizeof(uint16_t));
        uint8_t count = (req->attr_number <= 32) ? req->attr_number : 32;
        if (count > max_count) count = max_count;
        if (count == 0) break;

        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);

        alignas(4) uint16_t aligned_ids[32];
        memcpy(aligned_ids, req->attr_ids, count * sizeof(uint16_t));
        zbGateway.sendAttributesRead(&dev, req->cluster_id, count, aligned_ids);
      } break;

      case G_CMD_WRITE_ATTR: {
        constexpr uint16_t hdr_sz = offsetof(G_PktWriteAttrReq, value);
        if (item.hdr.payload_len < hdr_sz) break;
        const auto *req = reinterpret_cast<const G_PktWriteAttrReq *>(p);
        uint16_t max_val  = item.hdr.payload_len - hdr_sz;
        uint16_t val_size = (req->attribute_size <= sizeof(G_PktWriteAttrReq::value))
                            ? req->attribute_size : sizeof(G_PktWriteAttrReq::value);
        if (val_size > max_val) val_size = max_val;

        alignas(4) uint8_t aligned_val[sizeof(G_PktWriteAttrReq::value)] = {};
        if (val_size > 0) {
          memcpy(aligned_val, req->value, val_size);
        }

        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);

        bool ok = false;
        if (req->is_ext) {
          ok = zbGateway.sendAttributeWriteExt(
            &dev, req->cluster_id, req->attribute_id,
            (esp_zb_zcl_attr_type_t)req->attribute_type, val_size,
            (void *)aligned_val, req->ack != 0, req->manuf_specific,
            req->manuf_code, req->dis_default_resp != 0, req->profile_id);
        } else {
          ok = zbGateway.sendAttributeWrite(
            &dev, req->cluster_id, req->attribute_id,
            (esp_zb_zcl_attr_type_t)req->attribute_type, val_size,
            (void *)aligned_val, req->ack != 0, req->manuf_specific,
            req->manuf_code, req->dis_default_resp != 0, req->src_endpoint);
        }
        if (req->ack) {
          G_PktWriteAttrRsp rsp = {
            .success = (uint8_t)(ok ? 1 : 0),
            .status  = (uint8_t)(*zbGateway.getWriteAttrStatusLastResult()),
            .attr_id = *zbGateway.getWriteAttrAttributeIdLastResult()
          };
          sendFrame(G_RSP_WRITE_ATTR, &rsp, sizeof(rsp), item.hdr.seq_num);
        }
      } break;

      case G_CMD_CONFIG_REPORT: {
        if (item.hdr.payload_len < sizeof(G_PktConfigReportReq)) break;
        const auto *req = reinterpret_cast<const G_PktConfigReportReq *>(p);
        zbg_device_params_t dev = req->device;
        alignas(4) uint8_t aligned_delta[8];
        memcpy(aligned_delta, req->delta_bytes, sizeof(aligned_delta));
        bool ok = zbGateway.setClusterReportingExt(
          &dev, req->cluster_id, req->attribute_id, req->attribute_type,
          req->min_interval, req->max_interval, (void *)aligned_delta,
          req->ack != 0, req->direction, req->dis_default_resp,
          req->manuf_specific, req->manuf_code);
        if (req->ack) {
          uint8_t rsp[2] = { (uint8_t)(ok ? 1 : 0), (uint8_t)(*zbGateway.getConfigReportStatusLastResult()) };
          sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
        }
      } break;

      case G_CMD_READ_REPORT_CFG: {
        const auto *req = reinterpret_cast<const G_PktConfigReportReq *>(p);
        zbg_device_params_t dev = req->device;
        bool ok = zbGateway.readClusterReportCfgCmd(
          &dev, req->cluster_id, req->attribute_id, req->ack != 0,
          req->direction, req->dis_default_resp, req->manuf_specific, req->manuf_code);
        if (req->ack) {
          G_PktReadReportCfgRsp rsp = {};
          rsp.success  = ok ? 1 : 0;
          rsp.variable = *zbGateway.getReportConfigRespVariableLastResult();
          sendFrame(G_RSP_READ_REPORT_CFG, &rsp, sizeof(rsp), item.hdr.seq_num);
        }
      } break;

      case G_CMD_READ_REPORT_CMD: {
        const auto *req = reinterpret_cast<const G_PktConfigReportReq *>(p);
        zbg_device_params_t dev = req->device;
        zbGateway.readClusterReportCmd(
          &dev, req->cluster_id, req->attribute_id, req->ack != 0,
          req->direction, req->dis_default_resp, req->manuf_specific, req->manuf_code);
        if (req->ack) {
          uint8_t rsp[2] = { 1, 0 };
          sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
        }
      } break;

      case G_CMD_CUSTOM_CLUSTER_REQ: {
        constexpr uint16_t hdr_sz = offsetof(G_PktCustomClusterReq, data);
        if (item.hdr.payload_len < hdr_sz) break;
        const auto *req = reinterpret_cast<const G_PktCustomClusterReq *>(p);
        uint16_t max_data  = item.hdr.payload_len - hdr_sz;
        uint16_t data_size = (req->data_size <= sizeof(G_PktCustomClusterReq::data))
                             ? req->data_size : sizeof(G_PktCustomClusterReq::data);
        if (data_size > max_data) data_size = max_data;

        alignas(4) uint8_t aligned_data[sizeof(G_PktCustomClusterReq::data)] = {};
        if (data_size > 0) {
          memcpy(aligned_data, req->data, data_size);
        }

        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);

        bool ok = zbGateway.sendCustomClusterCmd(
          &dev, req->custom_cluster_id, req->custom_command_id,
          (esp_zb_zcl_attr_type_t)req->data_type, data_size,
          aligned_data, req->ack != 0, req->direction,
          req->dis_default_resp, req->manuf_specific, req->manuf_code);

        if (req->ack) {
          uint8_t rsp[3] = {
            (uint8_t)(ok ? 1 : 0),
            (uint8_t)(*zbGateway.getCustomCmdStatusLastResult()),
            *zbGateway.getCustomCmdRespToCmdLastResult()
          };
          sendFrame(G_RSP_CUSTOM_CMD, rsp, sizeof(rsp), item.hdr.seq_num);
        }
      } break;

      case G_CMD_APSDE_RAW_REQ: {
        constexpr uint16_t hdr_sz = offsetof(G_PktApsdeRawReq, payload);
        if (item.hdr.payload_len < hdr_sz) break;
        const auto *req = reinterpret_cast<const G_PktApsdeRawReq *>(p);
        uint16_t max_payload = item.hdr.payload_len - hdr_sz;
        uint8_t payload_size = (req->payload_size <= sizeof(G_PktApsdeRawReq::payload))
                               ? req->payload_size : sizeof(G_PktApsdeRawReq::payload);
        if (payload_size > max_payload) payload_size = (uint8_t)max_payload;

        alignas(4) uint8_t aligned_payload[sizeof(G_PktApsdeRawReq::payload)] = {};
        if (payload_size > 0) {
          memcpy(aligned_payload, req->payload, payload_size);
        }

        zbGateway.sendAPSDEDataRequestCmd(
          req->short_addr, req->tsn, req->dst_endpoint, req->cluster_id,
          req->command_id, payload_size, aligned_payload,
          req->direction, req->dis_default_resp, req->manuf_specific,
          req->manuf_code, req->is_global != 0, req->profile_id);
      } break;

      case G_CMD_BIND_CLUSTER: {
        const auto *req = reinterpret_cast<const G_PktBindClusterReq *>(p);
        zbg_device_params_t dev = req->device;
        zbGateway._last_bind_success = false;
        zbGateway._last_bind_status  = ESP_ZB_ZDP_STATUS_INV_REQUESTTYPE;
        if (req->mode == 0)      zbGateway.bindDeviceCluster(&dev, req->cluster_id, req->groupcast_flag);
        else if (req->mode == 1) zbGateway.bindDeviceCluster2(&dev, req->cluster_id);
        else if (req->mode == 2) zbGateway.unbindLocalDeviceCluster(&dev, req->cluster_id);
        uint8_t rsp[2] = {
          (uint8_t)(zbGateway._last_bind_success ? 1 : 0),
          (uint8_t)zbGateway._last_bind_status
        };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_BIND_DIRECT: {
        const auto *req = reinterpret_cast<const G_PktBindDirectReq *>(p);
        esp_zb_ieee_addr_t src_ieee, dst_ieee;
        memcpy(src_ieee, req->src_ieee, 8);
        memcpy(dst_ieee, req->dst_ieee, 8);
        zbGateway.bindDevices(
          src_ieee, dst_ieee, req->dst_short_addr, req->src_ep, req->dst_ep,
          req->cluster_id, req->unbind != 0);
      } break;

      case G_CMD_LEAVE_REQ: {
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        esp_zb_ieee_addr_t ieee;
        memcpy(ieee, req->ieee_addr, 8);
        zbGateway.sendDeviceLeaveRequest(ieee, req->short_addr, req->param1 != 0, req->flag1 != 0);
      } break;

      case G_CMD_DEV_FACTORY_RESET: {
        const auto *req = reinterpret_cast<const G_PktSimpleCmd *>(p);
        zbg_device_params_t dev = {};
        dev.short_addr = req->short_addr;
        dev.endpoint   = req->dst_endpoint;
        memcpy(dev.ieee_addr, req->ieee_addr, 8);
        zbGateway.sendDeviceFactoryReset(&dev, req->flag1 != 0);
      } break;

      case G_CMD_OTA_NOTIFY_START: {
        const auto *req = reinterpret_cast<const G_PktOtaNotifyStart *>(p);
        esp_zb_ieee_addr_t ieee;
        memcpy(ieee, req->ieee_addr, 8);
        esp_err_t err = zbGateway.sendOTAUpgradeServerNotifyRequest(
          ieee, (uint8_t *)req->header_raw, nullptr);
        uint8_t rsp[2] = { (uint8_t)(err == ESP_OK ? 1 : 0), (uint8_t)err };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;
      
      case G_CMD_NCP_OTA_BEGIN: {
        if (Update.isRunning()) {
          // a previous OTA was abandoned by the host - start over
          log_w("C6 NCP OTA Begin: dropping stale Update session");
          Update.abort();
        }
        uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
        bool ok = Update.begin(maxSketchSpace, U_FLASH);
        log_i("C6 NCP OTA Begin (max=%lu): %s", maxSketchSpace, ok ? "OK" : "FAIL");
        uint8_t rsp[2] = { (uint8_t)(ok ? 1 : 0), (uint8_t)Update.getError() };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_NCP_OTA_WRITE: {
        const auto *req = reinterpret_cast<const G_PktNcpOtaWrite *>(p);
        uint16_t chunk_len = (req->len <= 256) ? req->len : 256;
        size_t written = Update.write((uint8_t *)req->data, chunk_len);
        bool ok = (written == chunk_len);
        uint8_t rsp[2] = { (uint8_t)(ok ? 1 : 0), (uint8_t)Update.getError() };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_NCP_OTA_END: {
        bool ok = Update.end(true);
        bool pins_refused = false;
        if (ok) {
          // An image for other link pins would cut the link to the S3: keep
          // booting the running firmware (Update set the new one to boot).
          int img_tx = 0, img_rx = 0;
          ncpOtaImagePins(&img_tx, &img_rx);
          if ((img_tx != GEMINI_PIN_TX) || (img_rx != GEMINI_PIN_RX)) {
            log_e("C6 NCP OTA: image is for link pins TX%d/RX%d, this C6 uses "
                  "TX%d/RX%d - refused", img_tx, img_rx,
                  (int)GEMINI_PIN_TX, (int)GEMINI_PIN_RX);
            esp_ota_set_boot_partition(esp_ota_get_running_partition());
            ok = false;
            pins_refused = true;
          }
        }
        log_i("C6 NCP OTA End: %s", ok ? "SUCCESS! Rebooting C6..." : "FAIL");
        uint8_t rsp[2] = { (uint8_t)(ok ? 1 : 0),
                           pins_refused ? (uint8_t)GEMINI_OTA_ERR_LINK_PINS :
                                          (uint8_t)Update.getError() };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
        if (ok) {
          uart_wait_tx_done(GEMINI_UART_NUM, pdMS_TO_TICKS(100));
          vTaskDelay(pdMS_TO_TICKS(250));
          esp_restart();
        }
      } break;

      case G_CMD_NCP_OTA_ABORT: {
        bool was_running = Update.isRunning();
        if (was_running) Update.abort();
        log_i("C6 NCP OTA Abort (%s)", was_running ? "session dropped" : "no session");
        uint8_t rsp[2] = { 1, (uint8_t)(was_running ? 1 : 0) };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_NCP_RESTART: {
        log_i("C6 NCP restart requested by host");
        if (Update.isRunning()) Update.abort();
        uint8_t rsp[2] = { 1, 0 };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
        uart_wait_tx_done(GEMINI_UART_NUM, pdMS_TO_TICKS(100));
        // don't cut ZBOSS in the middle of an NVRAM write
        if (Zigbee.started()) esp_zb_lock_acquire(pdMS_TO_TICKS(1000));
        vTaskDelay(pdMS_TO_TICKS(250));
        esp_restart();
      } break;

      case G_CMD_ZB_STORAGE_BEGIN: {
        s_zb_stage_offset = 0;
        s_zb_stage_error  = true;
        s_zb_stage_part   = esp_partition_find_first(
          ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "reserved");

        esp_err_t err = ESP_ERR_NOT_FOUND;
        if (s_zb_stage_part && s_zb_stage_part->size >= ZB_STORAGE_SIZE_64K) {
          err = esp_partition_erase_range(s_zb_stage_part, 0, ZB_STORAGE_SIZE_64K);
          if (err == ESP_OK) {
            s_zb_stage_error = false;
          }
        }
        log_i("C6 zb_storage Stage Begin: %s", !s_zb_stage_error ? "OK" : "FAIL");
        uint8_t rsp[2] = { (uint8_t)(!s_zb_stage_error ? 1 : 0), (uint8_t)err };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_ZB_STORAGE_WRITE: {
        const auto *req = reinterpret_cast<const G_PktNcpOtaWrite *>(p);
        uint16_t chunk_len = (req->len <= 256) ? req->len : 256;
        esp_err_t err = ESP_FAIL;

        if (!s_zb_stage_error && s_zb_stage_part &&
            (s_zb_stage_offset + chunk_len <= ZB_STORAGE_SIZE_64K)) {
          err = esp_partition_write(s_zb_stage_part, s_zb_stage_offset, req->data, chunk_len);
          if (err == ESP_OK) {
            s_zb_stage_offset += chunk_len;
          } else {
            s_zb_stage_error = true;
          }
        } else {
          s_zb_stage_error = true;
        }

        uint8_t rsp[2] = { (uint8_t)(!s_zb_stage_error ? 1 : 0), (uint8_t)err };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);
      } break;

      case G_CMD_ZB_STORAGE_END: {
        bool ok        = false;
        bool zb_locked = false;
        uint8_t err_code = 0xFF;

        const esp_partition_t *zb_part = esp_partition_find_first(
          ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "zb_storage");

        // Validate staged upload size is exactly 16 KB (16384) or 64 KB (65536)
        if (!s_zb_stage_error && s_zb_stage_part && zb_part &&
            (s_zb_stage_offset == ZB_STORAGE_SIZE_16K || s_zb_stage_offset == ZB_STORAGE_SIZE_64K) &&
            s_zb_stage_offset <= zb_part->size) {

          // Freeze ZBOSS task so it cannot write to zb_storage during flash update
          if (Zigbee.started()) {
            esp_zb_lock_acquire(portMAX_DELAY);
            zb_locked = true;
          }

          if (esp_partition_erase_range(zb_part, 0, zb_part->size) == ESP_OK) {
            if (s_zb_stage_offset == ZB_STORAGE_SIZE_16K && zb_part->size == ZB_STORAGE_SIZE_64K) {
              log_i("C6 zb_storage: Auto-upgrading 16KB image to 64KB layout...");
              ok = copyStageToZbStorage(s_zb_stage_part, zb_part, 0x0000, 0x0000, ZB_PAGE_OFFSET_16K) &&
                   copyStageToZbStorage(s_zb_stage_part, zb_part, ZB_PAGE_OFFSET_16K, ZB_PAGE_OFFSET_64K, ZB_PAGE_OFFSET_16K);
            } else {
              log_i("C6 zb_storage: Restoring %lu-byte image 1:1...", (unsigned long)s_zb_stage_offset);
              ok = copyStageToZbStorage(s_zb_stage_part, zb_part, 0x0000, 0x0000, s_zb_stage_offset);
            }
          }
          err_code = ok ? 0 : 1;
        } else {
          log_e("C6 zb_storage End rejected: written=%lu, err=%d",
                (unsigned long)s_zb_stage_offset, (int)s_zb_stage_error);
        }

        uint8_t rsp[2] = { (uint8_t)(ok ? 1 : 0), err_code };
        sendFrame(G_RSP_STATUS, rsp, sizeof(rsp), item.hdr.seq_num);

        if (ok || zb_locked) {
          uart_wait_tx_done(GEMINI_UART_NUM, pdMS_TO_TICKS(100));
          vTaskDelay(pdMS_TO_TICKS(250));
          esp_restart();
        }
      } break;

      case G_CMD_ZB_STORAGE_INFO: {
        const esp_partition_t *zb_part = esp_partition_find_first(
          ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "zb_storage");
        uint32_t part_size = zb_part ? (uint32_t)zb_part->size : 0;
        sendFrame(G_RSP_ZB_STORAGE_INFO, &part_size, sizeof(part_size), item.hdr.seq_num);
      } break;

      case G_CMD_ZB_STORAGE_READ: {
        const auto *req = reinterpret_cast<const G_PktZbStorageReadReq *>(p);
        G_PktZbStorageReadRsp rsp = {};
        uint16_t rlen = (req->len <= 256) ? req->len : 256;

        const esp_partition_t *zb_part = esp_partition_find_first(
          ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "zb_storage");

        if (zb_part && (req->offset + rlen <= zb_part->size)) {
          if (Zigbee.started()) esp_zb_lock_acquire(portMAX_DELAY);
          esp_err_t err = esp_partition_read(zb_part, req->offset, rsp.data, rlen);
          if (Zigbee.started()) esp_zb_lock_release();

          if (err == ESP_OK) {
            rsp.success = 1;
            rsp.len     = rlen;
          } 
        }
        // Only send the active header + requested bytes (3 + rlen) to minimize UART airtime
        sendFrame(G_RSP_ZB_STORAGE_READ, &rsp, 3 + rsp.len, item.hdr.seq_num);
      } break;
    }
    #endif
  }
}

#endif // USE_GEMINI_PROTOCOL
