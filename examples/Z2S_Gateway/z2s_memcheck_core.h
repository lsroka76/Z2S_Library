#pragma once

// Checks of the Supla element list, without any ESP32 or Supla dependency:
// host test in tools/memcheck_host_test.
//
// The timer task calls check() before the SDK walks the same list. An element
// is known by its address and its vtable pointer. A changed one is accepted
// when it still looks like an element (added, deleted, being constructed),
// anything else is damage.

#include <stddef.h>
#include <stdint.h>

namespace Z2S_MemCheck {

constexpr int16_t NO_CHANNEL = -1;

struct Entry {
  uintptr_t element;
  uintptr_t vtable;
  int16_t   channel;
};

enum Damage : uint8_t {
  DAMAGE_NONE = 0,
  DAMAGE_POINTER,  // "next" of the previous element points to no object
  DAMAGE_VTABLE    // the element's vtable pointer is not a vtable
};

struct Finding {
  Damage    damage   = DAMAGE_NONE;
  uint16_t  index    = 0;
  int16_t   channel  = NO_CHANNEL;
  uintptr_t element  = 0;       // address found in the list
  uintptr_t vtable   = 0;       // found there, 0 with DAMAGE_POINTER
  Entry     expected = {0, 0, NO_CHANNEL};  // what was at this place before
  uintptr_t previous = 0;       // element before it, 0 = first
};

// Memory: bool isObject(uintptr_t), bool isVtable(uintptr_t),
//         uintptr_t vtableOf(uintptr_t), uintptr_t nextOf(uintptr_t)
template <typename Memory, size_t SIZE>
class ElementList {
 public:
  // true = the list can be walked safely
  bool check(const Memory &memory, uintptr_t first, Finding &finding) {
    size_t    i        = 0;
    uintptr_t previous = 0;

    for (uintptr_t element = first; element && (i < SIZE); i++) {
      bool known = (i < count_) && (entries_[i].element == element);

      if (!known && !memory.isObject(element)) {
        report(finding, DAMAGE_POINTER, i, element, 0, previous);
        return false;
      }
      uintptr_t vtable = memory.vtableOf(element);
      if (!known || (entries_[i].vtable != vtable)) {
        if (!memory.isVtable(vtable)) {
          report(finding, DAMAGE_VTABLE, i, element, vtable, previous);
          return false;
        }
        entries_[i] = {element, vtable, known ? entries_[i].channel : NO_CHANNEL};
        changes_++;
      }
      previous = element;
      element  = memory.nextOf(element);
    }
    count_ = i;
    return true;
  }

  size_t       count() const { return count_; }
  uint32_t     changes() const { return changes_; }
  const Entry &at(size_t i) const { return entries_[i]; }
  void         setChannel(size_t i, int16_t channel) { entries_[i].channel = channel; }

 private:
  void report(Finding &f, Damage damage, size_t i, uintptr_t element,
              uintptr_t vtable, uintptr_t previous) const {
    f.damage   = damage;
    f.index    = (uint16_t)i;
    f.element  = element;
    f.vtable   = vtable;
    f.previous = previous;
    if (i < count_) {
      f.expected = entries_[i];
      f.channel  = entries_[i].channel;
    }
  }

  Entry    entries_[SIZE] = {};
  size_t   count_         = 0;
  uint32_t changes_       = 0;
};

}  // namespace Z2S_MemCheck
