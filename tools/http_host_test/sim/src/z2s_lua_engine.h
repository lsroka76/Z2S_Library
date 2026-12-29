#pragma once
// Host stub of the Lua engine: records HTTP_DONE events
#include <cstdint>
#include <mutex>
#include <vector>
struct Z2S_LuaEvent { uint8_t channel; uint8_t watch_slot; uint16_t event_id; };
struct Z2S_LuaMemSettings { uint16_t arena_kb, guard_free_kb, guard_block_kb; };
class Z2S_LuaEngine {
 public:
  static Z2S_LuaEngine &instance() { static Z2S_LuaEngine e; return e; }
  bool enqueueEvent(const Z2S_LuaEvent &ev) {
    std::lock_guard<std::mutex> l(m);
    if (refuse) return false;
    events.push_back(ev);
    return true;
  }
  void getMemSettings(Z2S_LuaMemSettings &o) { o = {32, 24, 17}; }
  bool takeEvent(Z2S_LuaEvent &ev) {
    std::lock_guard<std::mutex> l(m);
    if (events.empty()) return false;
    ev = events.front(); events.erase(events.begin()); return true;
  }
  std::mutex m;
  std::vector<Z2S_LuaEvent> events;
  bool refuse = false;
  inline static bool small = false;      // S3 with 2 MB of PSRAM
  static bool smallPsram() { return small; }
};
