#pragma once

// ============================================================================
// Z2S TFT - scenes: a name, an icon and up to 32 channels of this gateway with
// the state each of them gets. Made in the /tft editor, started by a button of
// a "Panel: scenes" page (or by "Test scene" in the editor).
//
// loopTask: loads and stores the file, sends one command at a time
// UI task:  names and icons for the buttons, progress; starts a scene with
//           TFT_ACT_SCENE
// Web task: reads the file, hands over a new one or a scene to test
// ============================================================================

#include <stddef.h>
#include <stdint.h>
#include <type_traits>
#include "tft_config.h"

struct TftChSnap;

static constexpr uint32_t TFT_SCENE_MAGIC    = 0x31435354UL;   // "TSC1"
static constexpr uint16_t TFT_SCENE_VERSION  = 1;
static constexpr uint8_t  TFT_SCENES_MAX     = 18;
static constexpr uint8_t  TFT_SCENE_ROWS     = 32;
static constexpr size_t   TFT_SCENE_NAME_LEN = 32;             // 31 UTF-8 bytes + '\0'
static constexpr uint8_t  TFT_SCENE_ICONS    = 31;             // 0 = none, see SCENE_ICONS

static constexpr const char TFT_SCENE_FILE[]     = "tft_scenes_v1.z2s";
static constexpr const char TFT_SCENE_BAK_FILE[] = "tft_scenes_v1.bak";

enum TftSceneAction : uint8_t {
  TFT_SC_NONE = 0,
  TFT_SC_OFF,                   // relay, light, thermostat; valve: closed
  TFT_SC_ON,                    // relay; valve: open; thermostat: on, as it was set
  TFT_SC_LEVEL,                 // blind: level = % closed
  TFT_SC_WHITE,                 // light: level = brightness %, cct
  TFT_SC_COLOR,                 // light: level = brightness %, rgb
  TFT_SC_TEMP,                  // thermostat: on, temp = heating setpoint
  TFT_SC_SCHEDULE,              // thermostat: weekly schedule
  TFT_SC_COUNT
};

static constexpr uint8_t TFT_SCENE_FLAG_ASK = (1U << 0);       // a second tap starts it

// ----------------------------------------------------------------------------
// The file, little-endian. The web editor reads and writes this exact layout:
// change it only together with TFT_SCENE_VERSION.
// ----------------------------------------------------------------------------
struct TftSceneRow {            // 12 bytes
  uint8_t  ch;                  // 0:  Supla channel
  uint8_t  kind;                // 1:  TftChKind when it was chosen: another one now = skipped
  uint8_t  action;              // 2:  TftSceneAction
  uint8_t  level;               // 3:  0..100 %
  uint8_t  cct;                 // 4:  0 = warm .. 100 = cool, 255 = leave it
  uint8_t  reserved;            // 5
  int16_t  temp;                // 6:  0.01 degrees
  uint32_t rgb;                 // 8:  0xRRGGBB
};

struct TftScene {               // 424 bytes
  char        name[TFT_SCENE_NAME_LEN];   // 0:  empty and count 0 = free place
  uint8_t     icon;                       // 32: 1..30, 0 = none
  uint8_t     color_id;                   // 33: as TftSlotConfig::color_id
  uint8_t     flags;                      // 34: TFT_SCENE_FLAG_*
  uint8_t     count;                      // 35: rows in use
  uint8_t     reserved[4];                // 36
  TftSceneRow rows[TFT_SCENE_ROWS];       // 40: in the order they are sent
  bool used() const { return name[0] || count; }
};

struct TftSceneFile {           // 7648 bytes (stored with CRC + .bak by z2s_little_fs)
  uint32_t magic;               // 0
  uint16_t version;             // 4
  uint8_t  reserved[10];        // 6
  TftScene scenes[TFT_SCENES_MAX];        // 16: pages refer to them by number
};

static_assert(sizeof(TftSceneRow) == 12, "TftSceneRow size mismatch");
static_assert(sizeof(TftScene) == 424, "TftScene size mismatch");
static_assert(sizeof(TftSceneFile) == 7648, "TftSceneFile size mismatch");
static_assert(std::is_trivially_copyable<TftSceneFile>::value, "Must be POD-copyable");

// What became of a row
enum TftSceneResult : uint8_t {
  TFT_SR_TODO = 0,
  TFT_SR_WAIT,                  // sent, the device hasn't been heard yet
  TFT_SR_OK,                    // sent; a Zigbee device has been heard since
  TFT_SR_OFFLINE,               // not sent
  TFT_SR_NO_ANSWER,
  TFT_SR_SKIPPED                // the channel is gone, is another one now, or can't do it
};

enum TftSceneState : uint8_t { TFT_SS_IDLE = 0, TFT_SS_SENDING, TFT_SS_WAITING, TFT_SS_DONE };

struct TftSceneRun {            // the last scene started
  uint32_t seq    = 0;          // another number for every start, 0 = none yet
  uint8_t  scene  = 0;          // 1..18, 0 = a test from the editor
  uint8_t  state  = TFT_SS_IDLE;
  uint8_t  total  = 0;
  uint8_t  sent   = 0;          // rows dealt with
  uint8_t  failed = 0;          // when done
  uint32_t done_ms = 0;         // tftScenesRead(): how long ago
  uint8_t  ch[TFT_SCENE_ROWS]     = {};
  uint8_t  result[TFT_SCENE_ROWS] = {};   // TftSceneResult
};

#if defined(USE_TFT_DISPLAY)

// --- any task -----------------------------------------------------------------
// Bit n = TftSceneAction n is possible; 0 = not for scenes (sensors, gates, locks)
uint8_t tftSceneActions(const TftChSnap& s);
// The row that brings the channel back to what it is now, action TFT_SC_NONE = not known
void    tftSceneRowNow(const TftChSnap& s, TftSceneRow& out);
void    tftScenesRead(TftSceneRun& out);
// false = no such scene. rows are not copied.
struct TftSceneInfo { char name[TFT_SCENE_NAME_LEN]; uint8_t icon, color_id, flags, count; };
bool    tftSceneInfo(uint8_t n, TftSceneInfo& out);      // n = 1..18

// Clamps every field, drops rows that make no sense. false = not such a file.
bool    tftScenesSanitize(TftSceneFile& f);
void    tftSceneSanitize(TftScene& s);

// --- web task -----------------------------------------------------------------
bool    tftScenesCopyOut(TftSceneFile& out);             // false = no memory at the start
bool    tftScenesSubmit(const TftSceneFile& f);          // loopTask stores it
enum TftSceneSave : uint8_t { TFT_SCENE_SAVE_IDLE = 0, TFT_SCENE_SAVE_BUSY, TFT_SCENE_SAVE_FAILED };
TftSceneSave tftScenesSaveState();
bool    tftScenesTest(const TftScene& s);                // loopTask runs it

// --- loopTask -----------------------------------------------------------------
void    tftScenesBegin();
void    tftScenesStart(uint8_t n);                       // 1..18; stops the one that runs
void    tftScenesLoop();

#endif  // USE_TFT_DISPLAY
