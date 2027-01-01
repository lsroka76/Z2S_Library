#include "tft_remote.h"

#if defined(USE_TFT_DISPLAY)

#include <atomic>
#include <new>
#include <string.h>

#include "../../z2s_share_core.h"
#include "tft_driver.h"

using namespace z2s_share;

static_assert(TFT_REMOTE_MAX == MAX_GATEWAYS, "one place per gateway");
static_assert(TFT_REMOTE_BROWSE_MAX == MAX_CHANNELS, "as many as one display gets");
static_assert(int(TFT_ACT_TOGGLE) == int(CTL_SWITCH) && int(TFT_ACT_SET_VALUE) == int(CTL_VALUE) &&
              int(TFT_ACT_SET_HVAC_TEMP) == int(CTL_HVAC_TEMP) &&
              int(TFT_ACT_SET_HVAC_MODE) == int(CTL_HVAC_MODE) &&
              int(TFT_ACT_SET_COLOR) == int(CTL_COLOR) && int(TFT_ACT_SET_WHITE) == int(CTL_WHITE),
              "the actions of a tap are sent as they are");

// ---------------------------------------------------------------------------
// Platform
// ---------------------------------------------------------------------------
#if defined(TFT_HOST_SIM)

#include <stdlib.h>

// sim_main.cpp
uint32_t tftSimMs();
bool     tftSimLinkSend(const char* to, const uint8_t* data, size_t len, uint16_t id);
void     tftSimLinkCancel(uint16_t id);
extern bool g_sim_link_key;

typedef char HostList[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN];
#define REM_LOCK()   do {} while (0)
#define REM_UNLOCK() do {} while (0)
static uint32_t msNow() { return tftSimMs(); }
static void* psAlloc(size_t n) { return calloc(1, n); }
static uint16_t random16() { return static_cast<uint16_t>(rand()); }
static bool linkSend(const char* to, const uint8_t* d, size_t n, uint16_t id) {
  return tftSimLinkSend(to, d, n, id);
}
static void linkCancel(uint16_t id) { tftSimLinkCancel(id); }
static bool linkKey() { return g_sim_link_key; }
static void loadHosts(HostList& h) { memset(h, 0, sizeof(h)); }
static void saveHosts(const HostList&) {}

#else

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "../../z2s_link.h"

typedef char HostList[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN];
static SemaphoreHandle_t remMutex() {
  static StaticSemaphore_t buf;
  static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
  return m;
}
#define REM_LOCK()   xSemaphoreTake(remMutex(), portMAX_DELAY)
#define REM_UNLOCK() xSemaphoreGive(remMutex())
static uint32_t msNow() { return millis(); }
static void* psAlloc(size_t n) { return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM); }
static uint16_t random16() { return static_cast<uint16_t>(esp_random()); }
static bool linkSend(const char* to, const uint8_t* d, size_t n, uint16_t id) {
  return Z2S_linkCommand(to, d, n, id);
}
static void linkCancel(uint16_t id) { Z2S_linkCancel(id); }
static bool linkKey() { return Z2S_linkHasKey(); }

static constexpr const char* NVS_NS  = "z2s_tft";
static constexpr const char* NVS_KEY = "gateways";
static void loadHosts(HostList& h) {
  memset(h, 0, sizeof(h));
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/true)) return;
  if (prefs.isKey(NVS_KEY) && prefs.getBytesLength(NVS_KEY) == sizeof(h))
    prefs.getBytes(NVS_KEY, h, sizeof(h));
  prefs.end();
  for (auto& s : h) s[sizeof(s) - 1] = '\0';
}
static void saveHosts(const HostList& h) {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false) ||
      prefs.putBytes(NVS_KEY, h, sizeof(h)) != sizeof(h))
    log_e("[TFT] storing the other gateways failed");
  prefs.end();
}

#endif

// ---------------------------------------------------------------------------
// Data, PSRAM
// ---------------------------------------------------------------------------
struct Entry {
  bool      known;                         // a state has arrived
  uint8_t   ch;
  bool      waiting;                       // tapped, until the state changes
  uint32_t  wait_ms;                       // or until then
  TftChSnap snap;
  char      name[TFT_NAME_LEN];
};
struct Channels {                          // of one gateway
  uint8_t count;
  Entry   e[MAX_CHANNELS];
};
struct ListData {
  uint16_t      count;
  TftRemoteItem item[255];
};

// a tap on its way from the UI task to loopTask
struct Tap {
  uint8_t gw, ch, action, part;
  int32_t value;
};
constexpr uint32_t SETTLE_MS = 2000;       // done there, but the state is still the old one

static Tap        s_tap[MAX_CONTROLS];            // under the lock
static uint8_t    s_taps = 0;                     // under the lock
static std::atomic<const char*> s_message{nullptr};
static Channels*  s_ch[TFT_REMOTE_MAX] = {};      // under the lock
static ListData*  s_list = nullptr;               // under the lock
static HostList   s_hosts = {};                   // under the lock
static HostList   s_new_hosts = {};               // under the lock
static uint8_t    s_browse_gw = 0, s_browse_n = 0;   // under the lock
static uint8_t    s_browse_ch[MAX_CHANNELS];      // under the lock
static std::atomic<bool> s_browse_changed{false};
static std::atomic<uint8_t> s_contact[TFT_REMOTE_MAX] = {};
static std::atomic<uint8_t> s_list_gw{0};         // the gateway s_list is about
static std::atomic<uint8_t> s_list_state{TFT_REMOTE_LIST_NONE};
static std::atomic<uint8_t> s_want_list{0};
static std::atomic<bool>    s_hosts_changed{false};
static bool                 s_layout_changed = false;   // loopTask

static Entry* findEntry(uint8_t gw, uint8_t ch) {
  Channels* c = (gw >= 1 && gw <= TFT_REMOTE_MAX) ? s_ch[gw - 1] : nullptr;
  if (!c) return nullptr;
  for (uint8_t i = 0; i < c->count; ++i)
    if (c->e[i].ch == ch) return &c->e[i];
  return nullptr;
}

// A new state that a tap can have caused
static bool changed(const TftChSnap& a, const TftChSnap& b) {
  return a.on != b.on || a.v_valid != b.v_valid || memcmp(a.v, b.v, sizeof(a.v)) != 0 ||
         a.hvac_mode != b.hvac_mode || a.hvac_schedule != b.hvac_schedule ||
         a.rgb != b.rgb || a.cct != b.cct;
}

static const char* failText(z2s_link::Result r, Reply reply) {
  if (r == Result::BAD) return "Old firmware there: display only";
  if (r != Result::OK)  return "No answer from the other gateway";
  switch (reply) {
    case Reply::NOT_ALLOWED: return "Control is not allowed on that gateway";
    case Reply::NOT_READY:   return "Gateway not ready - try again";
    default:                 return "Not possible with this channel";
  }
}

// ---------------------------------------------------------------------------
// loopTask
// ---------------------------------------------------------------------------
class RemotePort : public ViewerPort {
 public:
  bool send(const char* to, const uint8_t* data, size_t len, uint16_t id) override {
    return linkSend(to, data, len, id);
  }
  uint16_t random() override { return random16(); }
  void state(uint8_t gw, const Record& r) override {
    REM_LOCK();
    if (Entry* e = findEntry(gw + 1, r.snap.ch)) {
      if (changed(e->snap, r.snap)) e->waiting = false;
      e->snap = r.snap;
      if (r.has_name) memcpy(e->name, r.name, sizeof(e->name));
      e->known = true;
    }
    REM_UNLOCK();
  }
  void cancel(uint16_t id) override { linkCancel(id); }
  void controlDone(uint8_t gw, uint8_t ch, Result r, Reply reply) override {
    const bool done = r == Result::OK && reply == Reply::DONE;
    REM_LOCK();
    if (Entry* e = findEntry(gw + 1, ch)) {
      if (done) e->wait_ms = msNow() + SETTLE_MS;
      else      e->waiting = false;
    }
    REM_UNLOCK();
    if (!done) s_message.store(failText(r, reply), std::memory_order_release);
  }
  void contact(uint8_t gw, Contact c) override {
    s_contact[gw].store(static_cast<uint8_t>(c), std::memory_order_relaxed);
  }
  void listItem(uint8_t gw, uint8_t ch, uint8_t kind, const char* name) override {
    REM_LOCK();
    if (current(gw) && s_list && s_list->count < 255) {
      TftRemoteItem& i = s_list->item[s_list->count++];
      i.ch   = ch;
      i.kind = kind;
      strncpy(i.name, name, sizeof(i.name) - 1);
      i.name[sizeof(i.name) - 1] = '\0';
    }
    REM_UNLOCK();
  }
  void listDone(uint8_t gw, bool ok) override {
    if (!current(gw)) return;
    s_list_state.store(ok ? TFT_REMOTE_LIST_READY : TFT_REMOTE_LIST_FAILED,
                       std::memory_order_release);
  }

 private:
  // false = the display has asked for another list meanwhile
  static bool current(uint8_t gw) { return s_list_gw.load() == gw + 1 && !s_want_list.load(); }
};

struct Running {
  RemotePort port;
  Viewer     viewer;
  Running() : viewer(port) {}
};
static Running* s_run = nullptr;

// Channel numbers of the layout and the Devices page, per gateway
static void applyLayout() {
  TftConfigFile* cfg = tftConfigAlloc();
  if (!cfg) return;
  tftConfigCopyOut(*cfg);
  for (uint8_t k = 0; k < TFT_REMOTE_MAX; ++k) {
    uint8_t ch[MAX_CHANNELS];
    uint8_t n = 0;
    auto add = [&](uint8_t c) {
      if (c != TFT_CH_NONE && n < MAX_CHANNELS && !memchr(ch, c, n)) ch[n++] = c;
    };
    REM_LOCK();
    if (s_browse_gw == k + 1)
      for (uint8_t i = 0; i < s_browse_n; ++i) add(s_browse_ch[i]);
    REM_UNLOCK();
    for (const TftPageConfig& pg : cfg->pages) {
      for (uint8_t s = 0; s < tftTemplateSlotCount(pg.template_id); ++s) {
        const TftSlotConfig& sl = pg.slots[s];
        if (sl.gateway != k + 1 || sl.tile_kind == TFT_TILE_CLOCK ||
            sl.tile_kind == TFT_TILE_SYS_ACTION || sl.primary_ch == TFT_CH_NONE)
          continue;
        add(sl.primary_ch);
        add(sl.secondary_ch);
      }
    }
    if (!s_hosts[k][0]) n = 0;             // (written by loopTask only)

    REM_LOCK();
    if (n && !s_ch[k]) s_ch[k] = static_cast<Channels*>(psAlloc(sizeof(Channels)));
    Channels* c = s_ch[k];
    if (!c) n = 0;
    if (c) {
      // keep what is known of the channels that stay
      for (uint8_t i = 0; i < n; ++i) {
        uint8_t j = i;
        while (j < c->count && c->e[j].ch != ch[i]) ++j;
        if (j < c->count) {
          if (j != i) { const Entry t = c->e[i]; c->e[i] = c->e[j]; c->e[j] = t; }
        } else {
          if (i < c->count && c->count < MAX_CHANNELS) c->e[c->count++] = c->e[i];
          c->e[i] = Entry();
          c->e[i].ch = ch[i];
          if (c->count <= i) c->count = i + 1;
        }
      }
      c->count = n;
    }
    REM_UNLOCK();
    s_run->viewer.watch(k, s_hosts[k], ch, n, msNow());
  }
  tftConfigFree(cfg);
}

void tftRemoteBegin() {
  loadHosts(s_hosts);
  s_layout_changed = true;
}

void tftRemoteLayoutChanged() { s_layout_changed = true; }

static bool anyHost() {
  for (const auto& h : s_hosts) if (h[0]) return true;
  return false;
}

void tftRemoteLoop() {
  if (s_hosts_changed.exchange(false, std::memory_order_acquire)) {
    REM_LOCK();
    for (uint8_t k = 0; k < TFT_REMOTE_MAX; ++k) {
      if (strcmp(s_hosts[k], s_new_hosts[k]) == 0) continue;
      memcpy(s_hosts[k], s_new_hosts[k], sizeof(s_hosts[k]));
      if (s_ch[k]) s_ch[k]->count = 0;     // states of the old one
    }
    REM_UNLOCK();
    saveHosts(s_hosts);
    s_layout_changed = true;
  }
  if (s_browse_changed.exchange(false, std::memory_order_acquire)) s_layout_changed = true;
  if (!s_run) {
    if (!anyHost()) { s_layout_changed = false; s_want_list.store(0); return; }
    s_run = new (std::nothrow) Running();
    if (!s_run) return;
    s_layout_changed = true;
  }
  if (s_layout_changed) {
    s_layout_changed = false;
    applyLayout();
  }
  Tap tap[MAX_CONTROLS];
  REM_LOCK();
  const uint8_t taps = s_taps;
  memcpy(tap, s_tap, sizeof(tap));
  s_taps = 0;
  REM_UNLOCK();
  for (uint8_t k = 0; k < taps; ++k) {
    const Tap& t = tap[k];
    if (!s_run->viewer.control(t.gw - 1, t.ch, static_cast<Control>(t.action), t.part, t.value, msNow()))
      s_run->port.controlDone(t.gw - 1, t.ch, Result::BUSY, Reply::NONE);
  }
  const uint8_t want = s_want_list.exchange(0, std::memory_order_acquire);
  if (want) {
    REM_LOCK();
    if (!s_list) s_list = static_cast<ListData*>(psAlloc(sizeof(ListData)));
    if (s_list) s_list->count = 0;
    REM_UNLOCK();
    if (s_list && s_hosts[want - 1][0]) s_run->viewer.list(want - 1, msNow());
    else s_list_state.store(TFT_REMOTE_LIST_FAILED);
  }
  s_run->viewer.loop(msNow());
}

z2s_link::Status tftRemoteReceived(const uint8_t* data, size_t len) {
  return s_run ? s_run->viewer.received(data, len, msNow()) : z2s_link::Status::NO_CHANNEL;
}

void tftRemoteFinished(uint16_t id, z2s_link::Result r, uint32_t extra) {
  if (s_run) s_run->viewer.finished(id, r, extra, msNow());
}

// ---------------------------------------------------------------------------
// Any task
// ---------------------------------------------------------------------------
bool tftRemoteRead(uint8_t gw, uint8_t ch, TftChSnap& out) {
  REM_LOCK();
  const Entry* e = findEntry(gw, ch);
  const bool known = e && e->known;
  if (known) out = e->snap;
  REM_UNLOCK();
  if (!known) { out = TftChSnap(); out.ch = ch; }
  return known;
}

bool tftRemoteName(uint8_t gw, uint8_t ch, char* buf, size_t cap) {
  if (!buf || !cap) return false;
  buf[0] = '\0';
  REM_LOCK();
  const Entry* e = findEntry(gw, ch);
  if (e && e->known) Z2S_copyUtf8(buf, cap, e->name);
  REM_UNLOCK();
  return buf[0] != '\0';
}

bool tftRemoteHasKey() { return linkKey(); }

bool tftRemoteInUse(uint8_t gw) {
  return gw >= 1 && gw <= TFT_REMOTE_MAX &&
         s_contact[gw - 1].load(std::memory_order_relaxed) != static_cast<uint8_t>(Contact::NONE);
}

const char* tftRemoteTrouble(uint8_t gw) {
  if (gw < 1 || gw > TFT_REMOTE_MAX) return nullptr;
  if (!linkKey()) return "no link key";
  switch (static_cast<Contact>(s_contact[gw - 1].load(std::memory_order_relaxed))) {
    case Contact::OK:           return nullptr;
    case Contact::NONE:         return "gateway not set";
    case Contact::WAITING:      return "connecting";
    case Contact::NO_HOST:      return "gateway not found";
    case Contact::OLD_FIRMWARE: return "old firmware there";
    case Contact::BUSY:         return "gateway busy";
    default:                    return "no connection";
  }
}

// ---------------------------------------------------------------------------
// UI task
// ---------------------------------------------------------------------------
bool tftRemoteControl(uint8_t gw, uint8_t ch, uint8_t action, uint8_t part, int32_t value) {
  REM_LOCK();
  Entry* e = findEntry(gw, ch);
  const bool ok = e && s_taps < MAX_CONTROLS;
  if (ok) {
    s_tap[s_taps++] = {gw, ch, action, part, value};
    e->waiting = true;
    e->wait_ms = msNow() + CONTROL_MS + SETTLE_MS;
  }
  REM_UNLOCK();
  return ok;
}

bool tftRemoteWaiting(uint8_t gw, uint8_t ch) {
  REM_LOCK();
  Entry* e = findEntry(gw, ch);
  if (e && e->waiting && static_cast<int32_t>(msNow() - e->wait_ms) >= 0) e->waiting = false;
  const bool waiting = e && e->waiting;
  REM_UNLOCK();
  return waiting;
}

void tftRemoteBrowse(uint8_t gw, const uint8_t* ch, uint8_t n) {
  if (!gw || n > MAX_CHANNELS) n = 0;
  if (!n) gw = 0;
  REM_LOCK();
  const bool same = s_browse_gw == gw && s_browse_n == n && (!n || memcmp(s_browse_ch, ch, n) == 0);
  s_browse_gw = gw;
  s_browse_n  = n;
  if (n) memcpy(s_browse_ch, ch, n);
  REM_UNLOCK();
  if (!same) s_browse_changed.store(true, std::memory_order_release);
}

const char* tftRemoteMessage() { return s_message.exchange(nullptr, std::memory_order_acquire); }

// ---------------------------------------------------------------------------
// UI task and web editor
// ---------------------------------------------------------------------------
void tftRemoteHost(uint8_t gw, char* buf, size_t cap) {
  REM_LOCK();
  Z2S_copyUtf8(buf, cap, (gw >= 1 && gw <= TFT_REMOTE_MAX) ? s_hosts[gw - 1] : "");
  REM_UNLOCK();
}

bool tftRemoteCleanHost(char (&dst)[TFT_REMOTE_HOST_LEN], const char* text) {
  memset(dst, 0, sizeof(dst));
  while (*text == ' ') ++text;
  if (strncmp(text, "mdns://", 7) == 0) text += 7;
  size_t n = strlen(text);
  while (n && text[n - 1] == ' ') --n;
  if (n > 6 && strncmp(text + n - 6, ".local", 6) == 0) n -= 6;
  if (n >= sizeof(dst)) return false;
  for (size_t k = 0; k < n; ++k) {
    const uint8_t c = static_cast<uint8_t>(text[k]);
    if (c <= ' ' || c == 0x7F || strchr("/:\\\"'<>&", c)) return false;
  }
  memcpy(dst, text, n);
  return true;
}

void tftRemoteSetHosts(const char (&hosts)[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN]) {
  REM_LOCK();
  memcpy(s_new_hosts, hosts, sizeof(s_new_hosts));
  REM_UNLOCK();
  s_hosts_changed.store(true, std::memory_order_release);
}

void tftRemoteRequestList(uint8_t gw) {
  if (gw < 1 || gw > TFT_REMOTE_MAX) return;
  s_list_state.store(TFT_REMOTE_LIST_LOADING);
  s_list_gw.store(gw);
  s_want_list.store(gw, std::memory_order_release);
}

uint8_t tftRemoteListState(uint8_t gw) {
  return s_list_gw.load() == gw ? s_list_state.load(std::memory_order_acquire)
                                : static_cast<uint8_t>(TFT_REMOTE_LIST_NONE);
}

uint16_t tftRemoteListCount(uint8_t gw) {
  REM_LOCK();
  const uint16_t n = s_list && s_list_gw.load() == gw ? s_list->count : 0;
  REM_UNLOCK();
  return n;
}

bool tftRemoteListItem(uint8_t gw, uint16_t index, TftRemoteItem& out) {
  bool ok = false;
  REM_LOCK();
  if (s_list && s_list_gw.load() == gw && index < s_list->count) {
    out = s_list->item[index];
    ok = true;
  }
  REM_UNLOCK();
  return ok;
}

#endif  // USE_TFT_DISPLAY
