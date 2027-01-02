#pragma once

// ============================================================================
// Z2S TFT - the Lua script library on the display: the "Scripts" tab starts and
// stops scripts, and the gateway goes back to the main script by itself when
// nobody has touched the display for a while.
//
// UI task:  tftScriptsRead() and the commands TFT_ACT_LUA_*
// loopTask: tftScriptsExecute() writes flash, and the return timer
// Web task: the main script and its time (Lua tab), kept in NVS
// ============================================================================

#include <stddef.h>
#include <stdint.h>
#include "tft_config.h"
#include "../../z2s_lua_fields.h"

// When to go back to the main script. Plain numbers, tested in the simulator.
// The time starts again with every touch and whenever other scripts run.
class TftReturnTimer {
 public:
  // away: the main script doesn't run, something else does
  // touch_ms: time of the last touch; sig: changes with the running scripts
  // Returns the seconds left, NONE = nothing to wait for, 0 = now
  static constexpr uint32_t NONE = 0xFFFFFFFFu;
  uint32_t step(uint32_t now_ms, uint32_t touch_ms, uint32_t sig, uint16_t minutes, bool away) {
    if (!away || !minutes) { _on = false; return NONE; }
    if (!_on || sig != _sig || touch_ms != _touch) {
      _on    = true;
      _sig   = sig;
      _touch = touch_ms;
      _since = now_ms;
    }
    const uint32_t all = minutes * 60000UL, gone = now_ms - _since;
    return gone >= all ? 0 : (all - gone + 999) / 1000;
  }
  void again() { _on = false; }        // the same time once more

 private:
  bool     _on = false;
  uint32_t _sig = 0, _touch = 0, _since = 0;
};

static constexpr uint16_t TFT_RETURN_MAX_MIN = 1440;

#if defined(USE_TFT_DISPLAY)

static constexpr uint8_t TFT_SCRIPTS_MAX = 17;   // the library and one that is not in it

struct TftScript {
  uint8_t  slot;            // 0 = the running script, not in the library
  bool     current;         // one of those that run, or would if Lua were not stopped
  bool     merged;          // together with others
  bool     failed;          // of a set: this one doesn't run
  bool     damaged;
  bool     main;
  bool     settings;        // some of its settings are for the display
  uint32_t size;
  char     name[32];
};

struct TftScripts {
  uint8_t   count;
  uint8_t   state;          // Z2S_LuaState
  uint32_t  return_s;       // until the main script starts, TftReturnTimer::NONE = no
  TftScript item[TFT_SCRIPTS_MAX];
};

// --- UI task ----------------------------------------------------------------
// false = the library is busy (a script is being written): keep the old list
bool tftScriptsRead(TftScripts& out);
// What became of the last command, once; nullptr = nothing new
const char* tftScriptsMessage();

// Settings of a script (fields with tft = true of its z2s.settings). One form at
// a time goes back and forth; loopTask reads and writes the files.
//   Ask, then send TFT_ACT_LUA_FORM; Take is true once the fields are there.
//   Put, then send TFT_ACT_LUA_FORM_SAVE; Saved tells the end, the text comes
//   from tftScriptsMessage().
// false = loopTask is still busy with the one before. Cancel: nothing was sent.
enum TftFormSaved : uint8_t { TFT_FORM_WAIT = 0, TFT_FORM_SAVED, TFT_FORM_FAILED };
bool tftSettingsAsk(uint8_t slot);
bool tftSettingsTake(LuaForm& out);
bool tftSettingsPut(const LuaForm& form);
void tftSettingsCancel();
TftFormSaved tftSettingsSaved();

// --- loopTask ---------------------------------------------------------------
void tftScriptsBegin();
void tftScriptsExecute(uint8_t action, uint8_t slot);   // TFT_ACT_LUA_*
void tftScriptsLoop();

// --- any task ---------------------------------------------------------------
uint8_t  tftScriptsMain();                              // slot, 0 = none
uint16_t tftScriptsReturnMin();                         // 0 = never
bool     tftScriptsSetMain(uint8_t slot, uint16_t minutes);

#endif  // USE_TFT_DISPLAY
