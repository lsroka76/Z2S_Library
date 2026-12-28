#include "z2s_memcheck.h"

#if Z2S_MEMCHECK_ENABLED

#include <Arduino.h>

#include <memory>
#include <new>
#include <stdarg.h>

#include <esp_core_dump.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/element.h>

#include "z2s_memcheck_core.h"

using namespace Z2S_MemCheck;

// linker script: constants in flash, vtables included. PSRAM is mapped right
// after them, so esp_ptr_in_drom() would accept PSRAM addresses too.
extern "C" int _rodata_reserved_start, _rodata_reserved_end;

namespace {

constexpr size_t   MAX_ELEMENTS   = 256;
constexpr uint32_t HEAP_PERIOD_MS = 5000;
// A wrong finding would restart the gateway again and again. This leaves time
// to install another firmware.
constexpr int64_t  LIST_START_US  = 180LL * 1000LL * 1000LL;
constexpr uint8_t  MAX_HEAP_LINES = 5;

// SDK calls: vtable entries of onTimer() and onFastTimer()
constexpr size_t VTABLE_ON_TIMER = 19;
constexpr size_t VTABLE_ON_FAST  = 20;

/*****************************************************************************/

struct DeviceMemory {
  bool isObject(uintptr_t p) const {
    return !(p & 3) && (esp_ptr_in_dram((const void *)p) ||
                        esp_ptr_external_ram((const void *)p)) &&
           !isConstant(p);
  }
  bool isVtable(uintptr_t v) const {
    if ((v & 3) || !isConstant(v) || !isConstant(v + (VTABLE_ON_FAST + 1) * 4))
      return false;
    const uint32_t *slots = (const uint32_t *)v;
    return esp_ptr_executable((const void *)slots[VTABLE_ON_TIMER]) &&
           esp_ptr_executable((const void *)slots[VTABLE_ON_FAST]);
  }
  uintptr_t vtableOf(uintptr_t p) const { return *(volatile uint32_t *)p; }
  uintptr_t nextOf(uintptr_t p) const {
    return (uintptr_t)((Supla::Element *)p)->next();
  }

 private:
  static bool isConstant(uintptr_t p) {
    return (p >= (uintptr_t)&_rodata_reserved_start) &&
           (p < (uintptr_t)&_rodata_reserved_end);
  }
};

DeviceMemory s_memory;
ElementList<DeviceMemory, MAX_ELEMENTS> s_list;

/*****************************************************************************/
// Evidence. It lies on the stack of the timer task when the gateway stops:
// a core dump holds the stacks of all tasks, but not the heap.

constexpr uint32_t MAGIC[4] = {0x5A32534D, 0x454D4348, 0x45434B31, 0xC0DEFEED};
constexpr size_t   WORDS_BEFORE = 16;
constexpr size_t   WORDS_AFTER  = 48;

struct MemoryCopy {
  uint32_t start;  // 0 = not readable
  uint32_t words[WORDS_BEFORE + WORDS_AFTER];
};

struct Evidence {
  uint32_t   magic[4];
  uint32_t   size;
  uint32_t   uptime_ms;
  uint32_t   damage;
  uint32_t   index;
  int32_t    channel;
  uint32_t   element;
  uint32_t   vtable;
  uint32_t   expected_element;
  uint32_t   expected_vtable;
  uint32_t   previous;
  uint32_t   count;
  char       other_task[16];  // running on the other core
  MemoryCopy at_element;      // the damaged element, or the expected one
  MemoryCopy at_previous;
};

void copyMemory(MemoryCopy &copy, uint32_t address) {
  copy.start = 0;
  uint32_t start = address - WORDS_BEFORE * 4;
  uint32_t last  = address + WORDS_AFTER * 4 - 4;
  if (!address || !s_memory.isObject(address) || !s_memory.isObject(start) ||
      !s_memory.isObject(last))
    return;
  copy.start = start;
  for (size_t i = 0; i < WORDS_BEFORE + WORDS_AFTER; i++)
    copy.words[i] = ((volatile uint32_t *)start)[i];
}

char s_stop_text[160];

__attribute__((noinline)) void stopWithEvidence(const Finding &f) {

  Evidence e = {};
  e.size             = sizeof(e);
  e.uptime_ms        = (uint32_t)(esp_timer_get_time() / 1000ULL);
  e.damage           = f.damage;
  e.index            = f.index;
  e.channel          = f.channel;
  e.element          = f.element;
  e.vtable           = f.vtable;
  e.expected_element = f.expected.element;
  e.expected_vtable  = f.expected.vtable;
  e.previous         = f.previous;
  e.count            = s_list.count();

  TaskHandle_t other = xTaskGetCurrentTaskHandleForCore(!xPortGetCoreID());
  if (other) strlcpy(e.other_task, pcTaskGetName(other), sizeof(e.other_task));

  copyMemory(e.at_element,
             (f.damage == DAMAGE_VTABLE) ? f.element : f.expected.element);
  copyMemory(e.at_previous, f.previous);
  // last: a half-written copy must not look complete
  for (size_t i = 0; i < 4; i++) e.magic[i] = MAGIC[i];
  // the compiler has to keep it: nothing here reads it
  __asm__ volatile("" : : "r"(&e) : "memory");

  snprintf(s_stop_text, sizeof(s_stop_text),
           "Z2S memory check: element %u (channel %d) at 0x%08lx, vtable "
           "0x%08lx, was 0x%08lx/0x%08lx",
           (unsigned)f.index, (int)f.channel, (unsigned long)f.element,
           (unsigned long)f.vtable, (unsigned long)f.expected.element,
           (unsigned long)f.expected.vtable);
  esp_system_abort(s_stop_text);
  __asm__ volatile("" : : "r"(&e) : "memory");
}

/*****************************************************************************/
// First element of the list: runs before the timer reaches any other one.
// The SDK holds the timer mutex.

class ListGuard : public Supla::Element {
 public:
  void onTimer() override { check(); }
  void onFastTimer() override { check(); }

 private:
  void check() {
    if (esp_timer_get_time() < LIST_START_US) return;
    Finding finding;
    if (!s_list.check(s_memory, (uintptr_t)begin(), finding))
      stopWithEvidence(finding);
  }
};

/*****************************************************************************/
// Heap: the ESP-IDF puts a mark before and after every block
// (CONFIG_HEAP_POISONING_LIGHT)

constexpr uint32_t HEAD_MARK = 0xABBA1234;
constexpr uint32_t TAIL_MARK = 0xBAAD5678;

struct HeapScan {
  uint32_t used    = 0;
  uint32_t damaged = 0;
  uint32_t address = 0;  // first damaged block
  uint32_t size    = 0;
  uint32_t head[8] = {};
  uint32_t tail    = 0;
  uint32_t before  = 0;  // the block in front of it: a likely writer
  uint32_t before_size = 0;
  uint32_t last      = 0;
  uint32_t last_size = 0;
};

// inside a critical section: no log lines
bool scanBlock(walker_heap_into_t, walker_block_info_t block, void *user) {

  HeapScan *scan = (HeapScan *)user;
  if (block.used && (block.size >= 12)) {
    scan->used++;
    const uint32_t *head = (const uint32_t *)block.ptr;
    uint32_t length = head[1];
    uint32_t tail   = 0;
    bool ok = (head[0] == HEAD_MARK) && (length <= block.size - 12);
    if (ok) {
      memcpy(&tail, (const uint8_t *)block.ptr + 8 + length, 4);
      ok = (tail == TAIL_MARK);
    }
    if (!ok && !scan->damaged++) {
      scan->address = (uint32_t)block.ptr;
      scan->size    = block.size;
      scan->tail    = tail;
      for (size_t i = 0; (i < 8) && (i * 4 < block.size); i++)
        scan->head[i] = head[i];
      scan->before      = scan->last;
      scan->before_size = scan->last_size;
    }
  }
  scan->last      = (uint32_t)block.ptr;
  scan->last_size = block.size;
  return true;
}

enum HeapState : uint8_t { HEAP_FIRST, HEAP_ON, HEAP_UNUSABLE };

HeapState s_heap_state  = HEAP_FIRST;
uint32_t  s_heap_checks = 0;
uint32_t  s_heap_longest_us = 0;
uint32_t  s_heap_bad    = 0;   // checks that found damage
uint32_t  s_heap_last   = 0;   // address in the last log line
uint8_t   s_heap_lines  = 0;

void checkHeap(uint32_t caps, const char *name) {

  HeapScan scan;
  int64_t start = esp_timer_get_time();
  heap_caps_walk(caps | MALLOC_CAP_8BIT, scanBlock, &scan);
  uint32_t us = (uint32_t)(esp_timer_get_time() - start);
  if (us > s_heap_longest_us) s_heap_longest_us = us;
  s_heap_checks++;
  if (!scan.damaged) return;

  // another heap layout than expected: every block looks damaged
  if ((s_heap_state == HEAP_FIRST) && (scan.damaged > scan.used / 2)) {
    s_heap_state = HEAP_UNUSABLE;
    log_e("Memory check: heap blocks can't be checked in this build");
    return;
  }

  s_heap_bad++;
  if ((scan.address == s_heap_last) || (s_heap_lines >= MAX_HEAP_LINES)) return;
  s_heap_last = scan.address;
  s_heap_lines++;
  log_e("Memory check: %lu damaged block(s) in %s heap, first at 0x%08lx, "
        "%lu B, end mark 0x%08lx, block before at 0x%08lx, %lu B",
        (unsigned long)scan.damaged, name, (unsigned long)scan.address,
        (unsigned long)scan.size, (unsigned long)scan.tail,
        (unsigned long)scan.before, (unsigned long)scan.before_size);
  log_e("Memory check: it starts with %08lx %08lx %08lx %08lx %08lx %08lx "
        "%08lx %08lx",
        (unsigned long)scan.head[0], (unsigned long)scan.head[1],
        (unsigned long)scan.head[2], (unsigned long)scan.head[3],
        (unsigned long)scan.head[4], (unsigned long)scan.head[5],
        (unsigned long)scan.head[6], (unsigned long)scan.head[7]);
}

/*****************************************************************************/

// The timer task must not call into elements more than the SDK does, so the
// channel numbers are read here
void readChannels() {
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  size_t i = 0;
  for (auto element = Supla::Element::begin();
       element && (i < s_list.count()); element = element->next(), i++) {
    if (s_list.at(i).element == (uintptr_t)element)
      s_list.setChannel(i, (int16_t)element->getChannelNumber());
  }
}

/*****************************************************************************/

struct Text {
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

  void putMemory(const char *title, const MemoryCopy &copy) {
    if (!copy.start) {
      put("%s: not readable\r\n", title);
      return;
    }
    put("%s:\r\n", title);
    for (size_t i = 0; i < WORDS_BEFORE + WORDS_AFTER; i++) {
      if (i % 8 == 0) put("  0x%08lx:", (unsigned long)(copy.start + i * 4));
      put(" %08lx", (unsigned long)copy.words[i]);
      if (i % 8 == 7) put("\r\n");
    }
  }
};

bool findEvidence(Evidence &evidence) {

  const esp_partition_t *part = esp_partition_find_first(
    ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
  // a longer, older dump can still lie behind the current one
  size_t dump_address = 0, dump_size = 0;
  if (!part || (esp_core_dump_image_get(&dump_address, &dump_size) != ESP_OK) ||
      (dump_size > part->size))
    return false;

  constexpr size_t kWords = 128;
  uint32_t block[kWords + 3];  // the magic can cross a block border
  for (size_t at = 0; (at < dump_size) && (at + sizeof(block) <= part->size); at += kWords * 4) {
    if (esp_partition_read(part, at, block, sizeof(block)) != ESP_OK)
      return false;
    for (size_t i = 0; i < kWords; i++) {
      if (memcmp(&block[i], MAGIC, sizeof(MAGIC)) != 0) continue;
      size_t offset = at + i * 4;
      if (offset + sizeof(evidence) > dump_size) return false;
      if ((esp_partition_read(part, offset, &evidence, sizeof(evidence)) ==
           ESP_OK) && (evidence.size == sizeof(evidence)))
        return true;
    }
  }
  return false;
}

}  // namespace

/*****************************************************************************/

void Z2S_memcheckBegin() {
  static ListGuard guard;
}

void Z2S_memcheckLoop() {

  static uint32_t last_ms  = 0;
  static bool     internal = false;

  if (millis() - last_ms < HEAP_PERIOD_MS) return;
  last_ms = millis();

  readChannels();
  if (s_heap_state == HEAP_UNUSABLE) return;
  if (internal)
    checkHeap(MALLOC_CAP_INTERNAL, "internal");
  else
    checkHeap(MALLOC_CAP_SPIRAM, "PSRAM");
  if (internal && (s_heap_state == HEAP_FIRST)) s_heap_state = HEAP_ON;
  internal = !internal;
}

/*****************************************************************************/

size_t Z2S_memcheckReportSize() { return 512 + s_list.count() * 48; }

size_t Z2S_memcheckReport(char *buf, size_t size) {

  if (!size) return 0;
  Text text{buf, size, 0};
  buf[0] = 0;
  text.put("Memory check: %u Supla elements, %lu list changes, heap %s, "
           "%lu checks, %lu with damage, longest %lu us\r\n",
           (unsigned)s_list.count(), (unsigned long)s_list.changes(),
           (s_heap_state == HEAP_UNUSABLE) ? "not checked" : "checked",
           (unsigned long)s_heap_checks, (unsigned long)s_heap_bad,
           (unsigned long)s_heap_longest_us);
  text.put("  no, address, vtable, channel\r\n");

  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  for (size_t i = 0; i < s_list.count(); i++) {
    const Entry &entry = s_list.at(i);
    text.put("  %u, %08lx, %08lx, %d\r\n", (unsigned)i,
             (unsigned long)entry.element, (unsigned long)entry.vtable,
             (int)entry.channel);
  }
  return text.len;
}

/*****************************************************************************/

size_t Z2S_memcheckCrashText(char *buf, size_t size) {

  std::unique_ptr<Evidence> e(new (std::nothrow) Evidence());
  if (!size || !e || !findEvidence(*e)) return 0;
  e->other_task[sizeof(e->other_task) - 1] = 0;

  Text text{buf, size, 0};
  text.put("==== Memory check: damaged Supla element ====\r\n"
           "uptime %lu ms, %s, element %lu of %lu, channel %ld\r\n"
           "found: 0x%08lx, vtable 0x%08lx\r\n"
           "expected: 0x%08lx, vtable 0x%08lx, previous element 0x%08lx\r\n"
           "task on the other core: %s\r\n",
           (unsigned long)e->uptime_ms,
           (e->damage == DAMAGE_POINTER) ? "bad pointer in the list"
                                         : "bad vtable pointer",
           (unsigned long)e->index, (unsigned long)e->count, (long)e->channel,
           (unsigned long)e->element, (unsigned long)e->vtable,
           (unsigned long)e->expected_element,
           (unsigned long)e->expected_vtable, (unsigned long)e->previous,
           e->other_task);
  text.putMemory("memory at the element", e->at_element);
  text.putMemory("memory at the previous element", e->at_previous);
  text.put("====\r\n");
  return text.len;
}

#endif  // Z2S_MEMCHECK_ENABLED
