#include "z2s_pushover.h"

#include <ctime>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <WiFi.h>

// Must match Z2S_local_action_handlers.cpp: these macros change the layout of
// ESP_SSLClient's classes, and two layouts in one program corrupt memory.
#define SSLCLIENT_INSECURE_ONLY
#define SSLCLIENT_HALF_DUPLEX
#include <ESP_SSLClient.h>
#include <supla/network/network.h>

#include "z2s_devices_table.h"
#include "z2s_channel_value.h"
#include "z2s_pushover_format.h"

/*****************************************************************************/

namespace {

constexpr const char *PUSHOVER_HOST   = "api.pushover.net";
constexpr uint32_t    RESPONSE_TIMEOUT_MS = 10000;
constexpr uint32_t    RETRY_DELAY_MS  = 3000;
constexpr uint32_t    WORKER_STACK    = 8192;
constexpr size_t      RENDER_SIZE     = 1280;
constexpr uint16_t    FREE_TEXT_INDEX = 0xFFFF;
constexpr time_t      MIN_VALID_TIME  = 1704067200;  // 2024-01-01

struct Request {
  uint16_t index;   // message index, or FREE_TEXT_INDEX
  char    *text;    // free text (heap), nullptr for indexed messages
};

struct SendItem {
  uint16_t index;
  char     api[32];
  char     user[32];
  char     text[1];  // allocated longer
};

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

Request   s_requests[Z2S_PUSHOVER_QUEUE_SIZE];
uint8_t   s_req_head = 0, s_req_count = 0;

SendItem *s_send[Z2S_PUSHOVER_QUEUE_SIZE];
uint8_t   s_send_head = 0, s_send_count = 0;
bool      s_worker_running = false;

struct LastSent { uint16_t index; uint32_t ms; };
LastSent  s_last_sent[8];
uint8_t   s_last_sent_next = 0;

void *poAlloc(size_t n) {
#if CONFIG_SPIRAM
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
#endif
  return malloc(n);
}

/*****************************************************************************/
// Template callbacks

z2s_po::Val readValue(uint8_t ch, const char *field, int32_t phase) {

  Z2S_ValSnapshot s = Z2S_readChannelValue(ch, field, phase);
  z2s_po::Val v;
  switch (s.kind) {
    case Z2S_ValKind::BOOL:   v.kind = z2s_po::ValKind::BOOL;   v.b = s.u.b; break;
    case Z2S_ValKind::INT:    v.kind = z2s_po::ValKind::INT;    v.i = s.u.i; break;
    case Z2S_ValKind::NUMBER: v.kind = z2s_po::ValKind::NUMBER; v.f = s.u.f; break;
    default: break;
  }
  return v;
}

bool readTime(bool date, char *out, size_t out_size) {

  time_t now = time(nullptr);
  if (now < MIN_VALID_TIME) return false;
  struct tm t{};
  if (!localtime_r(&now, &t)) return false;
  if (date)
    snprintf(out, out_size, "%04d-%02d-%02d",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  else
    snprintf(out, out_size, "%02d:%02d", t.tm_hour, t.tm_min);
  return true;
}

/*****************************************************************************/
// Rate limit (main loop only)

bool rateLimited(uint16_t index) {

  if (index == FREE_TEXT_INDEX) return false;

  uint32_t now = millis();
  for (auto &e : s_last_sent) {
    if (e.ms && e.index == index) {
      if (now - e.ms < Z2S_PUSHOVER_MIN_INTERVAL_MS) return true;
      e.ms = now;
      return false;
    }
  }
  s_last_sent[s_last_sent_next] = {index, now ? now : 1};
  s_last_sent_next = (s_last_sent_next + 1) % 8;
  return false;
}

/*****************************************************************************/
// Sender task

struct ClientWriter : z2s_po::Writer {
  Client *client;
  char    buf[256];
  size_t  len = 0;
  bool    failed = false;

  explicit ClientWriter(Client *c) : client(c) {}

  void write(const char *s, size_t n) override {
    while (n) {
      size_t chunk = sizeof(buf) - len;
      if (chunk > n) chunk = n;
      memcpy(buf + len, s, chunk);
      len += chunk; s += chunk; n -= chunk;
      if (len == sizeof(buf)) flush();
    }
  }
  void flush() {
    if (len && client->write((const uint8_t *)buf, len) != len) failed = true;
    len = 0;
  }
};

// Returns the HTTP status, 0 = connection or write failure (worth a retry).
int sendOnce(const SendItem *item) {

  WiFiClient    *basic = new WiFiClient();
  ESP_SSLClient *ssl   = new ESP_SSLClient();
  int status = 0;

  ssl->setInsecure();
  ssl->setBufferSizes(1024 /* rx */, 512 /* tx */);
  ssl->setDebugLevel(1);
  ssl->setClient(basic);

  if (!ssl->connect(PUSHOVER_HOST, 443)) {
    log_e("Pushover: connection to %s failed", PUSHOVER_HOST);
  } else {
    z2s_po::CountWriter counter;
    size_t body_len = z2s_po::buildBody(counter, item->api, item->user, item->text);

    ClientWriter w(ssl);
    char header[192];
    int header_len = snprintf(
      header, sizeof(header),
      "POST /1/messages.json HTTP/1.1\r\nHost: %s\r\n"
      "Content-Type: application/x-www-form-urlencoded\r\n"
      "Content-Length: %u\r\nConnection: close\r\n\r\n",
      PUSHOVER_HOST, (unsigned)body_len);
    w.put(header, (size_t)header_len);
    z2s_po::buildBody(w, item->api, item->user, item->text);
    w.flush();
    ssl->flush();

    if (w.failed) {
      log_e("Pushover: sending the request failed");
    } else {
      // Status line, e.g. "HTTP/1.1 200 OK"
      char line[160];
      size_t n = 0;
      uint32_t start = millis();
      while (millis() - start < RESPONSE_TIMEOUT_MS && n < sizeof(line) - 1) {
        if (ssl->available()) {
          int c = ssl->read();
          if (c < 0) break;
          if (c == '\n') break;
          if (c != '\r') line[n++] = (char)c;
        } else if (!ssl->connected()) {
          break;
        } else {
          vTaskDelay(pdMS_TO_TICKS(10));
        }
      }
      line[n] = '\0';
      if (sscanf(line, "HTTP/%*d.%*d %d", &status) != 1) status = 0;

      if (status != 200) {
        // Skip headers, keep the first part of the body (Pushover's JSON
        // error, it never contains the tokens)
        char body[200];
        size_t b = 0;
        bool in_body = false;
        int prev[3] = {0, 0, 0};
        start = millis();
        while (millis() - start < 2000 && b < sizeof(body) - 1) {
          if (!ssl->available()) {
            if (!ssl->connected()) break;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
          }
          int c = ssl->read();
          if (c < 0) break;
          if (in_body) {
            body[b++] = (char)c;
          } else if (c == '\n' && prev[0] == '\r' && prev[1] == '\n') {
            in_body = true;
          }
          prev[2] = prev[1]; prev[1] = prev[0]; prev[0] = c;
        }
        body[b] = '\0';
        log_e("Pushover: HTTP %d: %s", status, b ? body : line);
      }
    }
  }
  ssl->stop();
  delete ssl;
  delete basic;
  return status;
}

void sendItem(const SendItem *item) {

  int status = sendOnce(item);
  if (status == 0 || status >= 500) {
    vTaskDelay(pdMS_TO_TICKS(RETRY_DELAY_MS));
    status = sendOnce(item);
  }
  if (status == 200) {
    if (item->index == FREE_TEXT_INDEX)
      log_i("Pushover: notification sent");
    else
      log_i("Pushover: message #%u sent", item->index);
  } else {
    log_e("Pushover: notification dropped (HTTP %d)", status);
  }
}

SendItem *popSend() {

  SendItem *item = nullptr;
  taskENTER_CRITICAL(&s_mux);
  if (s_send_count) {
    item = s_send[s_send_head];
    s_send_head = (s_send_head + 1) % Z2S_PUSHOVER_QUEUE_SIZE;
    s_send_count--;
  } else {
    s_worker_running = false;  // decided under the same lock as the push
  }
  taskEXIT_CRITICAL(&s_mux);
  return item;
}

void worker(void *) {

  while (SendItem *item = popSend()) {
    if (WiFi.status() == WL_CONNECTED)
      sendItem(item);
    else
      log_e("Pushover: no Wi-Fi, notification dropped");
    free(item);
  }
  vTaskDelete(nullptr);
}

void startWorkerIfNeeded() {

  bool start = false;
  taskENTER_CRITICAL(&s_mux);
  if (s_send_count && !s_worker_running) {
    s_worker_running = true;
    start = true;
  }
  taskEXIT_CRITICAL(&s_mux);

  if (start &&
      xTaskCreate(worker, "z2s_pushover", WORKER_STACK, nullptr, 1, nullptr)
        != pdPASS) {
    log_e("Pushover: sender task could not be started");
    taskENTER_CRITICAL(&s_mux);
    s_worker_running = false;
    taskEXIT_CRITICAL(&s_mux);
  }
}

void pushSend(SendItem *item) {

  SendItem *dropped = nullptr;
  taskENTER_CRITICAL(&s_mux);
  if (s_send_count == Z2S_PUSHOVER_QUEUE_SIZE) {
    dropped = s_send[s_send_head];
    s_send_head = (s_send_head + 1) % Z2S_PUSHOVER_QUEUE_SIZE;
    s_send_count--;
  }
  s_send[(s_send_head + s_send_count) % Z2S_PUSHOVER_QUEUE_SIZE] = item;
  s_send_count++;
  taskEXIT_CRITICAL(&s_mux);

  if (dropped) {
    log_w("Pushover: queue full, oldest notification dropped");
    free(dropped);
  }
}

bool pushRequest(uint16_t index, char *text) {

  bool ok = false;
  taskENTER_CRITICAL(&s_mux);
  if (s_req_count < Z2S_PUSHOVER_QUEUE_SIZE) {
    s_requests[(s_req_head + s_req_count) % Z2S_PUSHOVER_QUEUE_SIZE] =
      {index, text};
    s_req_count++;
    ok = true;
  }
  taskEXIT_CRITICAL(&s_mux);
  return ok;
}

bool popRequest(Request &r) {

  bool ok = false;
  taskENTER_CRITICAL(&s_mux);
  if (s_req_count) {
    r = s_requests[s_req_head];
    s_req_head = (s_req_head + 1) % Z2S_PUSHOVER_QUEUE_SIZE;
    s_req_count--;
    ok = true;
  }
  taskEXIT_CRITICAL(&s_mux);
  return ok;
}

void prepareWith(const Request &r, z2s_pushover_message_t &message,
                 char *rendered, size_t rendered_size);

// Main loop: template + tokens -> SendItem
void prepare(const Request &r) {

  // Work buffers (~2.3 KB) only while a notification is prepared
  struct Work {
    z2s_pushover_message_t message;
    char rendered[RENDER_SIZE];
  };
  Work *work = static_cast<Work *>(poAlloc(sizeof(Work)));
  if (!work) {
    log_e("Pushover: out of memory");
    return;
  }
  prepareWith(r, work->message, work->rendered, sizeof(work->rendered));
  free(work);
}

void prepareWith(const Request &r, z2s_pushover_message_t &message,
                 char *rendered, size_t rendered_size) {

  const char *source = r.text;

  if (r.index != FREE_TEXT_INDEX) {
    if (rateLimited(r.index)) {
      log_w("Pushover: message #%u skipped (sent less than %lu s ago)",
            r.index, Z2S_PUSHOVER_MIN_INTERVAL_MS / 1000);
      return;
    }
    memset(&message, 0, sizeof(message));
    if (!Z2S_loadPushoverMessage(r.index, message)) {
      log_e("Pushover: message #%u not found", r.index);
      return;
    }
    message.pushover_message_text[PUSHOVER_MESSAGE_TEXT_MAX_SIZE - 1] = '\0';
    source = message.pushover_message_text;
  }

  char api[32] = {}, user[32] = {};
  Z2S_GatewayPreferences.getString("PUSHOVER_API", api, 31);
  Z2S_GatewayPreferences.getString("PUSHOVER_USER", user, 31);
  if (!api[0] || !user[0]) {
    log_e("Pushover: API or user token not set");
    return;
  }

  size_t len = z2s_po::render(source, rendered, rendered_size,
                              readValue, readTime);

  auto *item = static_cast<SendItem *>(poAlloc(sizeof(SendItem) + len));
  if (!item) {
    log_e("Pushover: out of memory");
    return;
  }
  item->index = r.index;
  memcpy(item->api, api, sizeof(api));
  memcpy(item->user, user, sizeof(user));
  memcpy(item->text, rendered, len + 1);
  pushSend(item);
}

}  // namespace

/*****************************************************************************/

void Z2S_pushoverRequest(uint16_t message_index) {

  if (!pushRequest(message_index, nullptr))
    log_w("Pushover: request queue full, message #%u dropped", message_index);
}

bool Z2S_pushoverNotify(const char *text, const char *title, int priority) {

  if (!text) return false;

  size_t text_len  = strnlen(text, PUSHOVER_MESSAGE_TEXT_MAX_SIZE - 1);
  size_t title_len = title ? strnlen(title, 250) : 0;
  size_t size = text_len + (title_len ? title_len + 7 : 0) + 16;

  char *buf = static_cast<char *>(poAlloc(size));
  if (!buf) return false;

  memcpy(buf, text, text_len);
  size_t n = text_len;
  if (title_len) {
    memcpy(buf + n, "&title=", 7);
    n += 7;
    for (size_t k = 0; k < title_len; k++)  // '&' would start a new field
      buf[n++] = (title[k] == '&') ? ' ' : title[k];
  }
  if (priority >= -2 && priority <= 2)
    n += snprintf(buf + n, size - n, "&priority=%d", priority);
  buf[n] = '\0';

  if (!pushRequest(FREE_TEXT_INDEX, buf)) {
    free(buf);
    return false;
  }
  return true;
}

void Z2S_pushoverLoop() {

  Request r;
  for (int k = 0; k < Z2S_PUSHOVER_QUEUE_SIZE && popRequest(r); k++) {
    prepare(r);
    if (r.text) free(r.text);
  }

  if (Supla::Network::IsReady())
    startWorkerIfNeeded();
}

size_t Z2S_pushoverRenderTemplate(const char *in, char *out, size_t out_size) {

  return z2s_po::render(in, out, out_size, readValue, readTime);
}
