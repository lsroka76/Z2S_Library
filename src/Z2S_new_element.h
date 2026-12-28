#ifndef SRC_Z2S_NEW_ELEMENT_H_
#define SRC_Z2S_NEW_ELEMENT_H_

#include <utility>

#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/element.h>

// Creates a Supla element while the gateway is running (pairing, new local
// channel). The constructor adds the element to the SDK's list, which the
// timer task walks every 1 ms, and Z2S_Core adds it to Z2S_Cores, which other
// tasks read: both need SuplaDevice's timer mutex.
// The mutex is not recursive: don't call this with it already taken.
template <typename T, typename... Args>
T *Z2S_newElement(Args &&...args) {
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  return new T(std::forward<Args>(args)...);
}

#endif  // SRC_Z2S_NEW_ELEMENT_H_
