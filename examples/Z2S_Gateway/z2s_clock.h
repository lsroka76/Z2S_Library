#pragma once

#include <ctime>

#include <supla/clock/clock.h>

// Supla::Clock writes the user's local time into the system clock, so
// time(nullptr) is local time everywhere in the gateway. This clock also keeps
// the UTC offset: the server sends the time zone name with every sync.
class Z2S_Clock : public Supla::Clock {
 public:
  Z2S_Clock();

  void parseLocaltimeFromServer(TSDC_UserLocalTimeResult* result) override;
  bool iterateConnected() override;

  // One consistent reading: local = time(nullptr), utc = Unix time.
  // Callable from any task.
  static void now(time_t& local, time_t& utc);
};
