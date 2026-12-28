#include "z2s_diag.h"

#if Z2S_DIAG_ENABLED

#include <Arduino.h>
#include <LittleFS.h>
#include <ESPAsyncWebServer.h>

#include <memory>
#include <new>
#include <sys/time.h>
#include <time.h>

#include <esp_app_desc.h>
#include <esp_core_dump.h>
#include <esp_log.h>
#include <esp_system.h>
#include <nvs.h>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/element.h>
#include <supla/debug/debug_log.h>
#include <supla/storage/config.h>
#include <supla/storage/storage.h>

#include <Z2S_common.h>

#include "z2s_channels_export.h"
#include "z2s_devices_table.h"
#include "z2s_diag_core.h"
#include "z2s_little_fs.h"
#include "z2s_memcheck.h"
#include "z2s_telnet_server.h"
#include "z2s_version_info.h"

#if !SUPLA_INSECURE_DEBUG_INTERFACE
#error "SUPLA_INSECURE_DEBUG_INTERFACE=1 is missing (build_opt.h): the report would have no Supla lines"
#endif

// linker script: program code in flash
extern "C" int _text_start, _text_end;

using namespace Z2S_Diag;

namespace {

/*****************************************************************************/

constexpr char FILE_NEW[]  = "/z2s_gateway/diag_0.log";
constexpr char FILE_OLD[]  = "/z2s_gateway/diag_1.log";
constexpr char FILE_HEAD[] = "/z2s_gateway/diag_head.txt";

constexpr char NVS_NAMESPACE[] = "z2s_diag";

constexpr size_t   MIN_FREE_FS     = 100 * 1024;   // left for the gateway
constexpr size_t   FREE_CHECK_STEP = 32 * 1024;
constexpr uint32_t FLUSH_MS        = 30UL * 1000UL;
constexpr size_t   FLUSH_BYTES     = 2048;
constexpr uint32_t SAVE_PERIOD_S   = 600;          // elapsed time, time mark
constexpr uint32_t WRITER_STACK    = 5 * 1024;
// A log line keeps its task busy until the serial port has sent it (about
// 6 ms at 115200 baud). A burst from the Zigbee task (priority 15) leaves the
// single core of the C6 to nobody below it, and fills the ring in 0.3 s: the
// writer has to be above it.
constexpr UBaseType_t WRITER_PRIORITY     = 16;
constexpr UBaseType_t WRITER_PRIORITY_LOW = 1;     // slow work that can wait
constexpr uint32_t CRASH_LOOP_S    = 60;
constexpr uint32_t CRASH_LOOP_MAX  = 3;

// Kept free by log lines, so that a restart mark always fits
constexpr size_t RING_RESERVE = 256;

constexpr time_t CLOCK_VALID = 1704067200;         // 2024-01-01

enum State : uint8_t {
  IDLE = 0,
  RECORDING,
  STOPPING,   // the writer saves the last lines
  HEADER      // the loop task writes the report header
};

enum Reason : uint8_t {
  REASON_NONE = 0,
  REASON_USER,
  REASON_TIME,
  REASON_CRASHES,
  REASON_SPACE,
  REASON_ERROR
};

const char *reasonText(uint8_t reason) {
  switch (reason) {
    case REASON_USER:    return "stopped by the user";
    case REASON_TIME:    return "time limit reached";
    case REASON_CRASHES: return "stopped after 3 crashes in a row";
    case REASON_SPACE:   return "stopped, not enough free space in flash";
    case REASON_ERROR:   return "stopped by an error (memory or file system)";
    default:             return "unknown";
  }
}

// Exists only while recording
struct Context {
  Secrets secrets;
  char    text[400];
  char    out[512];
};

RTC_NOINIT_ATTR Ring s_ring;

SemaphoreHandle_t s_mutex   = nullptr;  // s_ctx and the producer side
Context          *s_ctx     = nullptr;
SemaphoreHandle_t s_wake    = nullptr;  // wakes the writer; never deleted
vprintf_like_t    s_prev_vprintf = nullptr;

volatile uint8_t  s_state        = IDLE;
volatile bool     s_flush_now    = false;
volatile bool     s_report_ready = false;
volatile uint32_t s_epoch        = 1;   // changes when the files are replaced
volatile uint32_t s_saved_bytes  = 0;
volatile uint32_t s_lost_lines   = 0;   // whole recording since the restart
uint32_t          s_lost_pending = 0;   // not yet noted in the log
uint8_t           s_reason       = REASON_NONE;
uint32_t          s_duration_s   = 0;
size_t            s_limit        = 0;
bool              s_crash_details = false;
bool              s_resumed      = false;
bool              s_stop_asked   = false;

/*****************************************************************************/

void saveSettings(bool active) {
  nvs_handle_t nvs;
  if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) return;
  nvs_set_u8(nvs, "active", active ? 1 : 0);
  nvs_set_u8(nvs, "reason", s_reason);
  nvs_set_u32(nvs, "duration", s_duration_s);
  nvs_set_u32(nvs, "elapsed", s_ring.h.elapsed_s);
  nvs_commit(nvs);
  nvs_close(nvs);
}

bool loadSettings(uint32_t &elapsed_s) {
  nvs_handle_t nvs;
  if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) return false;
  uint8_t active = 0;
  nvs_get_u8(nvs, "active", &active);
  nvs_get_u8(nvs, "reason", &s_reason);
  nvs_get_u32(nvs, "duration", &s_duration_s);
  nvs_get_u32(nvs, "elapsed", &elapsed_s);
  nvs_close(nvs);
  return active != 0;
}

/*****************************************************************************/

void loadSecrets(Secrets &s) {

  auto cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return;

  uint8_t bin[16] = {};
  auto hex = [&bin](char *out) {
    for (size_t i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02X", bin[i]);
  };

  // the buffers are as big as the longest value + 1 (supla-common/proto.h)
  static_assert(sizeof(s.email) >= SUPLA_EMAIL_MAXSIZE, "email buffer");
  static_assert(sizeof(s.ssid) >= MAX_SSID_SIZE, "ssid buffer");
  static_assert(sizeof(s.wifi_password) >= MAX_WIFI_PASSWORD_SIZE, "password buffer");
  static_assert((SUPLA_GUID_SIZE == 16) && (SUPLA_AUTHKEY_SIZE == 16), "key size");

  if (cfg->getGUID(reinterpret_cast<char *>(bin))) hex(s.guid);
  if (cfg->getAuthKey(reinterpret_cast<char *>(bin))) hex(s.auth_key);
  memset(bin, 0, sizeof(bin));
  cfg->getEmail(s.email);
  cfg->getWiFiSSID(s.ssid);
  cfg->getWiFiPassword(s.wifi_password);
}

/*****************************************************************************/
// Producer: any task

bool canLock() {
  return s_mutex && !xPortInIsrContext() && xPortCanYield() &&
         (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
}

bool pushLine(size_t len, size_t reserve) {
  if (len + reserve > RING_SIZE - ringUsed(s_ring)) return false;
  return ringPush(s_ring, s_ctx->out, len);
}

void countLost() {
  __atomic_add_fetch(&s_lost_pending, 1, __ATOMIC_RELAXED);
  s_lost_lines = s_lost_lines + 1;
}

// file == nullptr: a mark of the recorder itself, format is not checked for
// private data. Nothing in here may write to the log.
void capture(char level, const char *file, unsigned line, const char *format,
             va_list arg) {

  if (!canLock() || (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(50)) != pdTRUE)) {
    countLost();
    return;
  }

  Context *c = s_ctx;
  if (c) {
    // the pause was longer than the ring: say so before the next line
    uint32_t lost = __atomic_load_n(&s_lost_pending, __ATOMIC_RELAXED);
    if (lost) {
      int n = snprintf(c->out, sizeof(c->out), "-- %lu line(s) lost here --\r\n",
                       (unsigned long)lost);
      if (pushLine(n, file ? RING_RESERVE : 0))
        __atomic_sub_fetch(&s_lost_pending, lost, __ATOMIC_RELAXED);
    }

    int n = vsnprintf(c->text, sizeof(c->text), format, arg);
    bool cut = (n >= (int)sizeof(c->text));
    if (n < 0) c->text[0] = 0;

    unsigned long ms = (unsigned long)(esp_timer_get_time() / 1000ULL);
    int len;

    if (!file) {
      len = snprintf(c->out, sizeof(c->out), "[%6lu] ---- ", ms);
    } else {
      // print() output of Lua scripts can be anything
      if (strcmp(format, "[LUA] %.*s") == 0)
        strcpy(c->text, "[LUA] (script output hidden)");
      hidePrivateData(c->text, c->secrets, cut);
      len = line ? snprintf(c->out, sizeof(c->out), "[%6lu][%c][%.40s:%u] ", ms,
                            level, file, line)
                 : snprintf(c->out, sizeof(c->out), "[%6lu][%c][%.40s] ", ms,
                            level, file);
    }
    len = appendClean(c->out, sizeof(c->out), len, c->text);
    if (!pushLine(len, file ? RING_RESERVE : 0)) countLost();
  }
  xSemaphoreGive(s_mutex);

  // after the mutex: the writer runs at once, and others may want to log
  if (c && (ringUsed(s_ring) >= FLUSH_BYTES)) xSemaphoreGive(s_wake);
}

void captureText(char level, const char *file, const char *format, ...) {
  va_list arg;
  va_start(arg, format);
  capture(level, file, 0, format, arg);
  va_end(arg);
}

void mark(const char *format, ...) __attribute__((format(printf, 1, 2)));
void mark(const char *format, ...) {
  va_list arg;
  va_start(arg, format);
  capture('I', nullptr, 0, format, arg);
  va_end(arg);
}

/*****************************************************************************/
// The three sources of log lines

class SdkSink : public Supla::Debug::LogSink {
 public:
  void writeLog(int priority, const char *message) override {
    char level = (priority <= LOG_ERR) ? 'E' : (priority == LOG_WARNING) ? 'W'
               : (priority <= LOG_INFO) ? 'I' : (priority == LOG_DEBUG) ? 'D' : 'V';
    captureText(level, "SUPLA", "%s", message);
  }
};
SdkSink s_sdk_sink;

int idfVprintf(const char *format, va_list arg) {
  va_list copy;
  va_copy(copy, arg);
  capture('-', "IDF", 0, format, copy);
  va_end(copy);
  return s_prev_vprintf ? s_prev_vprintf(format, arg) : 0;
}

void hooksOn() {
  z2s_log_hook = capture;
  Supla::Debug::setLogSink(&s_sdk_sink);
  if (!s_prev_vprintf) s_prev_vprintf = esp_log_set_vprintf(idfVprintf);
}

void hooksOff() {
  z2s_log_hook = nullptr;
  Supla::Debug::clearLogSink(&s_sdk_sink);
  // a task may still be inside idfVprintf(): keep s_prev_vprintf set
  if (s_prev_vprintf) esp_log_set_vprintf(s_prev_vprintf);
}

bool createContext() {
  if (!s_mutex) s_mutex = xSemaphoreCreateMutex();
  if (!s_wake) s_wake = xSemaphoreCreateBinary();
  if (!s_mutex || !s_wake) return false;
  auto *c = new (std::nothrow) Context();
  if (!c) return false;
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  s_ctx = c;
  xSemaphoreGive(s_mutex);
  return true;
}

void freeContext() {
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  Context *c = s_ctx;
  s_ctx = nullptr;
  xSemaphoreGive(s_mutex);
  if (c) memset(&c->secrets, 0, sizeof(c->secrets));
  delete c;
}

/*****************************************************************************/

const char *resetReasonText(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON:  return "power on";
    case ESP_RST_EXT:      return "reset pin";
    case ESP_RST_SW:       return "software restart";
    case ESP_RST_PANIC:    return "CRASH (panic)";
    case ESP_RST_INT_WDT:  return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
    case ESP_RST_WDT:      return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "BROWNOUT (supply voltage too low)";
    case ESP_RST_USB:      return "USB";
    default:               return "other";
  }
}

bool isCrash(esp_reset_reason_t reason) {
  return (reason == ESP_RST_PANIC) || (reason == ESP_RST_INT_WDT) ||
         (reason == ESP_RST_TASK_WDT) || (reason == ESP_RST_WDT);
}

/*****************************************************************************/
// Files. The caller holds the FS lock.

size_t fileSizeLocked(const char *path) {
  if (!LittleFS.exists(path)) return 0;
  File f = LittleFS.open(path, "r");
  if (!f) return 0;
  size_t size = f.size();
  f.close();
  return size;
}

void removeLocked(const char *path) {
  if (LittleFS.exists(path)) LittleFS.remove(path);
}

size_t freeLocked() {
  size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
  return (total > used) ? total - used : 0;
}

void updateLimitLocked() {
  size_t total = LittleFS.totalBytes();
  s_limit = (total < 1024 * 1024) ? 256 * 1024
          : (total < 2560 * 1024) ? 512 * 1024 : 1024 * 1024;
}

/*****************************************************************************/

// Loop or writer task; the first reason counts
void requestStop(Reason reason) {
  if ((s_state != RECORDING) ||
      __atomic_exchange_n(&s_stop_asked, true, __ATOMIC_SEQ_CST))
    return;
  s_reason = reason;
  saveSettings(false);
  s_state = STOPPING;
  xSemaphoreGive(s_wake);
}

/*****************************************************************************/
// Writer task: exists only while recording

class Writer {
 public:
  void run() {

    if (Z2S_lockFs(5000)) {
      updateLimitLocked();
      size_new_ = fileSizeLocked(FILE_NEW);
      size_old_ = fileSizeLocked(FILE_OLD);
      s_saved_bytes = size_new_ + size_old_;
      Z2S_unlockFs();
    }

    flush();
    vTaskPrioritySet(nullptr, WRITER_PRIORITY_LOW);
    checkFreeSpace();
    if (s_crash_details) writeCrashDetails();
    vTaskPrioritySet(nullptr, WRITER_PRIORITY);

    last_flush_ms_ = millis();
    last_s_        = nowSeconds();
    saved_s_       = s_ring.h.elapsed_s;

    while (s_state == RECORDING) {
      xSemaphoreTake(s_wake, pdMS_TO_TICKS(500));
      updateTime();

      size_t used = ringUsed(s_ring);
      if (s_flush_now || (used >= FLUSH_BYTES) ||
          (used && (millis() - last_flush_ms_ >= FLUSH_MS))) {
        bool ok = flush();
        if (ok) last_flush_ms_ = millis();
        s_flush_now = false;
        if (!ok) vTaskDelay(pdMS_TO_TICKS(200));
        if (unchecked_ >= FREE_CHECK_STEP) {
          vTaskPrioritySet(nullptr, WRITER_PRIORITY_LOW);
          checkFreeSpace();
          vTaskPrioritySet(nullptr, WRITER_PRIORITY);
        }
      }
    }

    hooksOff();
    mark("recording ended: %s (writer stack: %u B never used)",
         reasonText(s_reason), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    for (int i = 0; (i < 5) && !flush(); i++) vTaskDelay(pdMS_TO_TICKS(200));
    saveSettings(false);  // after a periodic save at the same moment
    freeContext();

    log_i("Diagnostic mode: %s, %lu B saved", reasonText(s_reason),
          (unsigned long)s_saved_bytes);
  }

 private:
  size_t   size_new_ = 0, size_old_ = 0, unchecked_ = 0;
  uint32_t last_flush_ms_ = 0, last_s_ = 0, saved_s_ = 0;
  bool     clock_ok_ = false;

  static uint32_t nowSeconds() {
    return (uint32_t)(esp_timer_get_time() / 1000000ULL);
  }

  void updateTime() {
    uint32_t now = nowSeconds();
    s_ring.h.elapsed_s += now - last_s_;
    s_ring.h.uptime_s   = now;
    last_s_             = now;

    time_t t   = time(nullptr);
    bool   ok  = (t > CLOCK_VALID);
    bool   due = (s_ring.h.elapsed_s - saved_s_ >= SAVE_PERIOD_S);

    if ((ok && !clock_ok_) || due) {
      char when[32] = "not set yet";
      struct tm tm_info;
      if (ok) {
        localtime_r(&t, &tm_info);
        strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm_info);
      }
      mark("local time %s, uptime %lu s, free heap %u (largest block %u)", when,
           (unsigned long)now, (unsigned)ESP.getFreeHeap(),
           (unsigned)ESP.getMaxAllocHeap());
      clock_ok_ = ok;
    }
    if (due) {
      saved_s_ = s_ring.h.elapsed_s;
      saveSettings(s_state == RECORDING);
    }
    if (s_ring.h.elapsed_s >= s_duration_s) requestStop(REASON_TIME);
  }

  bool append(const char *a, size_t a_len, const char *b, size_t b_len) {

    if (!Z2S_lockFs()) return false;

    if (size_new_ + a_len + b_len > s_limit / 2) {
      removeLocked(FILE_OLD);
      if (LittleFS.rename(FILE_NEW, FILE_OLD)) {
        size_old_ = size_new_;
        size_new_ = 0;
      }
    }

    bool ok = false;
    File f  = LittleFS.open(FILE_NEW, "a");
    if (f) {
      ok = (f.write((const uint8_t *)a, a_len) == a_len) &&
           (!b_len || (f.write((const uint8_t *)b, b_len) == b_len));
      f.close();
    }
    Z2S_unlockFs();

    if (ok) {
      size_new_  += a_len + b_len;
      unchecked_ += a_len + b_len;
      s_saved_bytes = size_new_ + size_old_;
    }
    return ok;
  }

  // walks through the whole file system: slow
  void checkFreeSpace() {
    if (!Z2S_lockFs()) return;
    bool space = (freeLocked() >= MIN_FREE_FS);
    Z2S_unlockFs();
    unchecked_ = 0;
    if (!space) requestStop(REASON_SPACE);
  }

  bool flush() {
    const char *first;
    size_t used  = ringUsed(s_ring);
    size_t n     = ringPeek(s_ring, first);
    if (!used) return true;
    if (n > used) n = used;
    // dropped from the ring only when saved: a crash here may repeat lines
    // in the report, but never loses them
    if (!append(first, n, s_ring.data, used - n)) return false;
    ringDrop(s_ring, used);
    return true;
  }

  /***************************************************************************/

  void writeCrashDetails() {

#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
    if (esp_core_dump_image_check() != ESP_OK) return;

    constexpr size_t kSize = 1024;
    std::unique_ptr<esp_core_dump_summary_t> sum(
      new (std::nothrow) esp_core_dump_summary_t());
    std::unique_ptr<char[]> buf(new (std::nothrow) char[kSize]);
    if (!sum || !buf || (esp_core_dump_get_summary(sum.get()) != ESP_OK)) return;

    size_t len = 0;
    auto put = [&](const char *format, ...) {
      if (len + 1 >= kSize) return;
      va_list arg;
      va_start(arg, format);
      int n = vsnprintf(buf.get() + len, kSize - len, format, arg);
      va_end(arg);
      if (n > 0) len = ((size_t)n < kSize - len) ? len + n : kSize - 1;
    };

    char own_sha[sizeof(sum->app_elf_sha256)] = {};
    esp_app_get_elf_sha256(own_sha, sizeof(own_sha));
    sum->app_elf_sha256[sizeof(sum->app_elf_sha256) - 1] = 0;
    sum->exc_task[sizeof(sum->exc_task) - 1] = 0;
    const char *dump_sha = (const char *)sum->app_elf_sha256;

    put("==== Crash dump in flash%s ====\r\n",
        s_resumed ? "" : " (from before this recording)");
    put("firmware: %s\r\n", strcmp(own_sha, dump_sha) ?
        "ANOTHER build than the running one" : "same as the running one");
    char why[160] = {};
    if (esp_core_dump_get_panic_reason(why, sizeof(why)) == ESP_OK)
      put("reason: %s\r\n", why);
    put("task: %s, pc 0x%08lx", sum->exc_task, (unsigned long)sum->exc_pc);

#if CONFIG_IDF_TARGET_ARCH_RISCV
    put(", ra 0x%08lx, sp 0x%08lx, mcause 0x%lx, mtval 0x%08lx\r\n",
        (unsigned long)sum->ex_info.ra, (unsigned long)sum->ex_info.sp,
        (unsigned long)sum->ex_info.mcause, (unsigned long)sum->ex_info.mtval);
    // no backtrace on RISC-V: values on the stack that point into the code
    put("code addresses on the stack:");
    int found = 0;
    size_t size = sum->exc_bt_info.dump_size;
    if (size > sizeof(sum->exc_bt_info.stackdump))
      size = sizeof(sum->exc_bt_info.stackdump);
    for (size_t i = 0; (i + 4 <= size) && (found < 32); i += 4) {
      uint32_t v;
      memcpy(&v, sum->exc_bt_info.stackdump + i, 4);
      if ((v >= (uint32_t)&_text_start) && (v < (uint32_t)&_text_end)) {
        put(" 0x%08lx", (unsigned long)v);
        found++;
      }
    }
#else
    put(", cause %lu, address 0x%08lx\r\n",
        (unsigned long)sum->ex_info.exc_cause,
        (unsigned long)sum->ex_info.exc_vaddr);
    put("backtrace%s:", sum->exc_bt_info.corrupted ? " (corrupted)" : "");
    for (uint32_t i = 0; (i < sum->exc_bt_info.depth) && (i < 16); i++)
      put(" 0x%08lx", (unsigned long)sum->exc_bt_info.bt[i]);
#endif
    put("\r\n====\r\n");
    append(buf.get(), len, nullptr, 0);

#if Z2S_MEMCHECK_ENABLED
    constexpr size_t kEvidence = 2560;
    buf.reset(new (std::nothrow) char[kEvidence]);
    if (buf && (len = Z2S_memcheckCrashText(buf.get(), kEvidence)))
      append(buf.get(), len, nullptr, 0);
#endif
#endif
  }
};

void writerTask(void *) {
  {
    Writer writer;
    writer.run();
  }
  s_state = HEADER;
  vTaskDelete(nullptr);
}

bool startWriterTask() {
  return xTaskCreate(writerTask, "z2s_diag", WRITER_STACK, nullptr,
                     WRITER_PRIORITY, nullptr) == pdPASS;
}

/*****************************************************************************/
// Report header (loop task: reads the Supla device and the Zigbee devices)

struct TextWriter {
  char  *buf;
  size_t size;
  size_t len;

  void put(const char *format, ...) __attribute__((format(printf, 2, 3))) {
    if (len + 1 >= size) return;
    va_list arg;
    va_start(arg, format);
    int n = vsnprintf(buf + len, size - len, format, arg);
    va_end(arg);
    if (n > 0) len = ((size_t)n < size - len) ? len + n : size - 1;
  }
};

void putDevices(TextWriter &w) {

  Z2S_DevicesLock lock(pdMS_TO_TICKS(1000));
  if (!lock.isLocked()) {
    w.put("Zigbee devices: list is busy\r\n");
    return;
  }

  w.put("Zigbee devices: %u\r\n"
        "  no, short address, IEEE address, RSSI, battery, seen, manufacturer, "
        "model, name\r\n", (unsigned)Z2S_Devices.size());

  uint32_t now = z2s_millis();
  for (Z2S_Device *device : Z2S_Devices) {
    if (!device) continue;
    char ieee[24] = {};
    ieee_addr_to_str(ieee, device->getDeviceIeeeAddress());
    const char *manufacturer = device->getManufacturerName();
    const char *model        = device->getModelName();

    w.put("  %d, 0x%04X, %s, %d dBm, ", (int)device->getDeviceIndex(),
          device->getDeviceShortAddress(), ieee, (int)device->getRssi());
    if (device->getBatteryPercentage() == 0xFF)
      w.put("-, ");
    else
      w.put("%u%%, ", device->getBatteryPercentage());
    uint32_t seen = device->getLastSeenMs();
    if (seen)
      w.put("%lu s ago", (unsigned long)((now - seen) / 1000));
    else
      w.put("not since start");
    w.put(", %s, %s, %.32s\r\n", manufacturer ? manufacturer : "?",
          model ? model : "?", device->getDeviceLocalName());
  }
}

bool writeHeader() {

  size_t size = 2048 + Z2S_Devices.size() * 160;
#if Z2S_MEMCHECK_ENABLED
  size += Z2S_memcheckReportSize();
#endif
  std::unique_ptr<char[]> buf(new (std::nothrow) char[size]);
  std::unique_ptr<Secrets> secrets(new (std::nothrow) Secrets());
  if (!buf || !secrets) return false;

  TextWriter w{buf.get(), size, 0};

  char when[32] = "not set";
  time_t t = time(nullptr);
  if (t > CLOCK_VALID) {
    struct tm tm_info;
    localtime_r(&t, &tm_info);
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm_info);
  }
  char sha[24] = {};
  esp_app_get_elf_sha256(sha, sizeof(sha));

  w.put("Z2S gateway report\r\n"
        "firmware: %s, %s, logs, build %s\r\n"
        "gateway: %s, %s rev %u, flash %lu KB, PSRAM %lu KB\r\n",
        Z2S_VERSION,
#if defined(USE_GEMINI_PROTOCOL_HOST)
        "ESP32-S3 host",
#else
        "standalone",
#endif
        sha, GatewayMDNSLocalName, ESP.getChipModel(),
        (unsigned)ESP.getChipRevision(),
        (unsigned long)(ESP.getFlashChipSize() / 1024),
        (unsigned long)(ESP.getPsramSize() / 1024));

  w.put("recording: %s after %lu min, %lu B, %lu line(s) lost\r\n",
        reasonText(s_reason), (unsigned long)(s_ring.h.elapsed_s / 60),
        (unsigned long)s_saved_bytes, (unsigned long)s_lost_lines);

  w.put("state when the recording ended:\r\n"
        "  local time: %s, uptime %lu s, last restart: %s\r\n"
        "  heap: free %u, largest block %u, lowest free %u B\r\n",
        when, (unsigned long)(esp_timer_get_time() / 1000000ULL),
        resetReasonText(esp_reset_reason()), (unsigned)ESP.getFreeHeap(),
        (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap());

  w.put("  Supla status: %d, last states:", (int)SuplaDevice.getCurrentStatus());
  if (SuplaDevice.prepareLastStateLog()) {
    // read up to the end: the last call gives back the log's mutex
    while (char *state = SuplaDevice.getLastStateLog()) w.put(" %s;", state);
  }
  w.put("\r\n  Zigbee: %s", Zigbee.started() ? "running" : "not running");
  if (Zigbee.started()) w.put(", channel %u", (unsigned)esp_zb_get_current_channel());
  w.put("\r\n");

  putDevices(w);
#if Z2S_MEMCHECK_ENABLED
  w.len += Z2S_memcheckReport(w.buf + w.len, w.size - w.len);
#endif

  w.put("\r\nLog, oldest lines first. [ms since start][level][source]. Supla "
        "keys, e-mail, Wi-Fi names and script output are hidden.\r\n\r\n");

  loadSecrets(*secrets);
  hidePrivateData(buf.get(), *secrets, false);
  memset(secrets.get(), 0, sizeof(Secrets));

  size_t len = strlen(buf.get());
  if (!Z2S_lockFs()) return false;
  File f  = LittleFS.open(FILE_HEAD, "w");
  bool ok = f && (f.write((const uint8_t *)buf.get(), len) == len);
  if (f) f.close();
  Z2S_unlockFs();
  return ok;
}

/*****************************************************************************/

struct TelnetReport {
  Z2S_DiagReader reader;
  uint8_t        buf[1024];
};
TelnetReport *s_telnet = nullptr;

void telnetLoop() {

  if (!s_telnet) return;
  if (!telnet.isConnected()) {
    Z2S_diagTelnetCancel();
    return;
  }
  int n = s_telnet->reader.read(s_telnet->buf, sizeof(s_telnet->buf));
  if (n < 0) return;
  if (n && (telnet.write(s_telnet->buf, n) == (size_t)n)) return;

  Z2S_diagTelnetCancel();
  telnet.printf("%s", "\r\n==== end of report ====\n\r>");
}

}  // namespace

/*****************************************************************************/

void Z2S_diagEarlyBegin() {

  uint32_t elapsed_s = 0;
  if (!loadSettings(elapsed_s)) return;

  esp_reset_reason_t reset = esp_reset_reason();
  uint32_t ran_s = 0;

  if (ringValid(s_ring)) {
    ran_s = s_ring.h.uptime_s;
    s_ring.h.crashes = (isCrash(reset) && (ran_s < CRASH_LOOP_S))
                       ? s_ring.h.crashes + 1 : 0;
  } else {
    // power loss: count a minute, so that many short runs reach the limit
    ringReset(s_ring);
    s_ring.h.elapsed_s = elapsed_s + 60;
  }
  s_ring.h.uptime_s = 0;

  if (!createContext()) {
    s_reason = REASON_ERROR;
    saveSettings(false);
    return;
  }
  s_resumed       = true;
  s_crash_details = isCrash(reset);
  s_state         = RECORDING;

  if (ran_s)
    mark("GATEWAY STARTED: %s, it ran for about %lu s before",
         resetReasonText(reset), (unsigned long)ran_s);
  else
    mark("GATEWAY STARTED: %s", resetReasonText(reset));
  hooksOn();
}

void Z2S_diagStartWriter() {

  if (s_state == RECORDING) {

    if (s_ring.h.crashes >= CRASH_LOOP_MAX) requestStop(REASON_CRASHES);

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    loadSecrets(s_ctx->secrets);
    xSemaphoreGive(s_mutex);

    Z2S_initLittleFs();
    if (startWriterTask()) {
      log_i("Diagnostic mode: recording goes on (%lu of %lu min)",
            (unsigned long)(s_ring.h.elapsed_s / 60),
            (unsigned long)(s_duration_s / 60));
      return;
    }
    hooksOff();
    freeContext();
    s_reason = REASON_ERROR;
    saveSettings(false);
    s_state = IDLE;
    log_e("Diagnostic mode: no memory for the writer task");
  }

  // a report from an earlier recording
  if (!Z2S_initLittleFs() || !Z2S_lockFs()) return;
  s_saved_bytes = fileSizeLocked(FILE_NEW) + fileSizeLocked(FILE_OLD);
  bool has_head = LittleFS.exists(FILE_HEAD);
  Z2S_unlockFs();

  if (!s_saved_bytes) return;
  if (has_head)
    s_report_ready = true;
  else
    s_state = HEADER;  // the power went off before it was written
}

/*****************************************************************************/

bool Z2S_diagLoop() {

  static uint8_t  last_state    = IDLE;
  static uint8_t  header_tries  = 0;
  static uint32_t header_try_ms = 0;

  if ((s_state == HEADER) &&
      (!header_tries || (millis() - header_try_ms >= 2000))) {
    header_try_ms = millis();
    if (writeHeader() || (++header_tries >= 5)) {  // then without a header
      header_tries   = 0;
      s_report_ready = true;
      s_state        = IDLE;
    }
  }

  telnetLoop();

  uint8_t state = s_state;
  if (state == last_state) return false;
  last_state = state;
  return true;
}

void Z2S_diagFlushForRestart() {

  if (s_state != RECORDING) return;
  // what doesn't make it stays in RTC memory
  s_flush_now = true;
  xSemaphoreGive(s_wake);
  for (int i = 0; (i < 100) && s_flush_now; i++) delay(10);
}

/*****************************************************************************/

const char *Z2S_diagStart(uint32_t hours) {

  if (s_state != IDLE) return "Recording is already on.";
  if (!hours || (hours > Z2S_DIAG_HOURS_MAX)) return "Wrong recording time.";

  if (!Z2S_initLittleFs() || !Z2S_lockFs())
    return "The file system is busy - try again.";

  s_report_ready = false;
  s_epoch        = s_epoch + 1;  // ends a download that is still running
  Z2S_diagTelnetCancel();

  if (!LittleFS.exists("/z2s_gateway")) LittleFS.mkdir("/z2s_gateway");
  removeLocked(FILE_HEAD);
  removeLocked(FILE_OLD);
  removeLocked(FILE_NEW);
  updateLimitLocked();
  bool space = (freeLocked() >= MIN_FREE_FS + 64 * 1024);
  Z2S_unlockFs();

  s_saved_bytes = 0;
  s_lost_lines  = 0;
  __atomic_store_n(&s_lost_pending, 0, __ATOMIC_RELAXED);
  if (!space) return "Not enough free space in flash.";

  ringReset(s_ring);
  s_ring.h.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000ULL);
  s_duration_s      = hours * 3600UL;
  s_reason          = REASON_NONE;

  if (!createContext()) return "Not enough memory.";
  loadSecrets(s_ctx->secrets);
  s_resumed       = false;
  s_stop_asked    = false;
  s_crash_details = true;
  s_state         = RECORDING;

  mark("RECORDING STARTED for %lu h: %s, uptime %lu s, last restart: %s",
       (unsigned long)hours, Z2S_VERSION, (unsigned long)s_ring.h.uptime_s,
       resetReasonText(esp_reset_reason()));
  hooksOn();

  saveSettings(true);  // first: the writer may end the recording at once
  if (!startWriterTask()) {
    hooksOff();
    freeContext();
    s_state = IDLE;
    saveSettings(false);
    return "Not enough memory.";
  }
  log_i("Diagnostic mode: recording for %lu h, up to %u KB",
        (unsigned long)hours, (unsigned)(s_limit / 1024));
  return nullptr;
}

void Z2S_diagStop() { requestStop(REASON_USER); }

const char *Z2S_diagDelete() {

  if (s_state != IDLE) return "Stop the recording first.";
  if (!Z2S_initLittleFs() || !Z2S_lockFs())
    return "The file system is busy - try again.";
  s_report_ready = false;
  s_epoch        = s_epoch + 1;
  Z2S_diagTelnetCancel();
  removeLocked(FILE_HEAD);
  removeLocked(FILE_OLD);
  removeLocked(FILE_NEW);
  Z2S_unlockFs();
  s_saved_bytes = 0;
  return nullptr;
}

bool Z2S_diagIsRecording() { return s_state == RECORDING; }

bool Z2S_diagHasReport() { return (s_state == IDLE) && s_report_ready; }

size_t Z2S_diagStatus(char *buf, size_t size, bool html) {

  TextWriter w{buf, size, 0};
  if (size) buf[0] = 0;
  const char *br = html ? "<br>" : "\n\r";

  switch (s_state) {
    case RECORDING:
      w.put("%sRecording%s: %lu of %lu min, %lu KB saved (newest %lu KB are kept)",
            html ? "<span style='color:#f87171'><b>" : "",
            html ? "</b></span>" : "",
            (unsigned long)(s_ring.h.elapsed_s / 60),
            (unsigned long)(s_duration_s / 60),
            (unsigned long)(s_saved_bytes / 1024), (unsigned long)(s_limit / 1024));
      if (s_lost_lines)
        w.put(", %lu line(s) lost", (unsigned long)s_lost_lines);
      w.put(".%sRepeat the problem, then stop the recording.", br);
      break;
    case STOPPING:
    case HEADER:
      w.put("Finishing the report...");
      break;
    default:
      if (s_report_ready)
        w.put("Report ready: %lu KB, %s.", (unsigned long)(s_saved_bytes / 1024),
              reasonText(s_reason));
      else
        w.put("Off. Nothing is recorded.");
      break;
  }
  return w.len;
}

/*****************************************************************************/

bool Z2S_DiagReader::open() {
  part  = 0;
  pos   = 0;
  epoch = Z2S_diagHasReport() ? s_epoch : 0;
  return epoch != 0;
}

int Z2S_DiagReader::read(uint8_t *buf, size_t size) {

  static const char *const kParts[] = {FILE_HEAD, FILE_OLD, FILE_NEW};

  if (!Z2S_lockFs(20)) return -1;

  int n = 0;
  // the files don't change until the next start or delete
  while (!n && (part < 3) && (epoch == s_epoch)) {
    if (LittleFS.exists(kParts[part])) {
      File f = LittleFS.open(kParts[part], "r");
      if (f && (!pos || f.seek(pos))) n = f.read(buf, size);
      if (f) f.close();
    }
    if (n > 0) {
      pos += n;
    } else {
      n   = 0;
      pos = 0;
      part++;
    }
  }
  Z2S_unlockFs();
  return n;
}

/*****************************************************************************/

void Z2S_registerDiagRoute(AsyncWebServer *server) {

  server->on("/diag/report", HTTP_GET, [](AsyncWebServerRequest *request) {

    auto reader = std::make_shared<Z2S_DiagReader>();

    if (!reader->open()) {
      request->send(409, "text/plain",
                    (s_state == IDLE) ? "There is no report. Start a recording first."
                                      : "Stop the recording first.");
      return;
    }

    AsyncWebServerResponse *response = request->beginChunkedResponse(
      "text/plain; charset=utf-8",
      [reader](uint8_t *buffer, size_t max_len, size_t index) -> size_t {
        (void)index;
        // short reads: the network task must not block for long
        int n = reader->read(buffer, (max_len > 2048) ? 2048 : max_len);
        return (n < 0) ? RESPONSE_TRY_AGAIN : (size_t)n;
      });

    Z2S_addDownloadName(response, "z2s_report_", ".txt");
    request->send(response);
  });
}

/*****************************************************************************/

bool Z2S_diagTelnetReport() {

  Z2S_diagTelnetCancel();
  s_telnet = new (std::nothrow) TelnetReport();
  if (s_telnet && !s_telnet->reader.open()) Z2S_diagTelnetCancel();
  return s_telnet != nullptr;
}

void Z2S_diagTelnetCancel() {
  delete s_telnet;
  s_telnet = nullptr;
}

#endif  // Z2S_DIAG_ENABLED
