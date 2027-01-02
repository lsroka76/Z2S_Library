#pragma once

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <multi_heap.h>

#include <Z2S_Lua_API.h>
#include "z2s_lua_bindings.h"
#include "z2s_lua_library.h"

/*****************************************************************************/

enum class Z2S_LuaState : uint8_t {
  UNINITIALIZED = 0,
  NO_SCRIPT,
  RUNNING,
  ERROR,
  SAFE_MODE,
  STOPPED
};

struct Z2S_LuaStatus {
  Z2S_LuaState state;
  bool         safe_mode;
  bool         autostart_enabled;
  uint8_t      crash_count;
  size_t       arena_bytes;
  size_t       used_bytes;
  size_t       peak_bytes;
  size_t       largest_free_block;
  size_t       script_size;        // of all running scripts
  uint8_t      scripts;            // how many of them
  size_t       stack_free_min;     // worker task stack high-water mark (B)
  uint32_t     events_processed;
  uint32_t     events_dropped;
  uint32_t     watchdog_trips;
  // instructions are counted in steps of HOOK_STEP_INSTR
  uint32_t     load_instr, load_ms;     // top level of the script
  uint32_t     max_instr, max_ms;       // the largest and the longest since the start
  char         max_instr_what[24];      // and which events those were
  char         max_ms_what[24];
  char         last_error[128];
  char         set_note[112];      // why a merged script doesn't run ("" = all do)
  char         auto_note[72];      // lean: heap-guard auto-restart status ("" = none)
};

// Lean (no PSRAM) memory settings, stored in NVS ("z2s_lua"), set from the Lua tab
struct Z2S_LuaMemSettings {
  uint16_t arena_kb;        // VM arena; applies on the next start of the VM
  uint16_t guard_free_kb;   // stop Lua below this gateway free heap...
  uint16_t guard_block_kb;  // ...or below this largest free block (3 s)
};

/*****************************************************************************/

class Z2S_LuaEngine {
 public:
  static constexpr bool     LEAN                     = (Z2S_LUA_LEAN != 0);
  static constexpr size_t   ARENA_BYTES              = Z2S_LUA_ARENA_KB * 1024;
  // headroom kept free inside the arena for TLSF block headers
  static constexpr size_t   SOFT_LIMIT_BYTES         = ARENA_BYTES - (LEAN ? 3 : 16) * 1024;
  // lean: byte cap of the temporary syntax-check VM (internal heap, freed after)
  // S3 (PSRAM, freed after): the parser needs 4-4.5 x the script size, so it
  // gets 6 x the size of the script, but at least SYNTAX_CHECK_ARENA_BYTES
  static constexpr size_t   SYNTAX_CHECK_ARENA_BYTES = (LEAN ? 24 : 192) * 1024;
  // The largest script: C6 12 KB, S3 with 2 MB of PSRAM 64 KB, with 8 MB 256 KB.
  // The arena goes with it (Z2S_LUA_ARENA_KB / Z2S_LUA_ARENA_SMALL_KB).
  static constexpr size_t   MAX_SCRIPT_BYTES         = (LEAN ? 12 : 256) * 1024;
  static constexpr size_t   MAX_SCRIPT_BYTES_SMALL   = (LEAN ? 12 : 64) * 1024;
  static bool   smallPsram();      // S3 with less than 4 MB of PSRAM
  static size_t maxScriptBytes() { // the limit of this board; use this one
    return smallPsram() ? MAX_SCRIPT_BYTES_SMALL : MAX_SCRIPT_BYTES;
  }
  // how long a save waits for the syntax check
  static constexpr uint32_t SYNTAX_WAIT_MS           = 2000;
  static constexpr uint32_t SYNTAX_WAIT_BIG_MS       = 4000;  // over 64 KB
  static constexpr uint32_t SYNTAX_WAIT_HUGE_MS      = 8000;  // over 128 KB
  static constexpr size_t   MSG_QUEUE_DEPTH          = LEAN ? 16 : 32;
  static constexpr size_t   CONSOLE_BUF_SIZE         = LEAN ? 768 : 1024;
  // S3 scripts used 2.4-4 KB of 12 KB; LUAI_MAXCCALLS 32 bounds C recursion
  static constexpr uint32_t TASK_STACK_BYTES         = LEAN ? 6144 : 12288;
  static constexpr uint32_t TASK_STACK_DEPTH         = TASK_STACK_BYTES / sizeof(StackType_t);

  // Lean: after the heap guard stopped Lua, start it again by itself once
  // the gateway heap has recovered (free >= arena + guard free + margin and
  // largest block >= arena + guard block, held for AUTO_HOLD_MS), after a
  // backoff of 5 / 15 / 60 min, at most AUTO_MAX restarts in 24 h. Then it
  // stays off until a manual Reload. Never after an abnormal reset while
  // the arena was held (RTC latch).
  static constexpr uint8_t  AUTO_MAX          = 3;
  static constexpr uint32_t AUTO_HOLD_MS      = 3 * 60 * 1000;
  static constexpr uint32_t AUTO_WINDOW_MS    = 24UL * 60 * 60 * 1000;
  static constexpr size_t   AUTO_FREE_MARGIN  = 8 * 1024;

  static constexpr uint8_t  MAX_BOOT_CRASHES  = 2;
  static constexpr uint32_t STABILITY_HEAL_MS = 60000;
  static constexpr int      HOOK_STEP_INSTR   = 512;
  static constexpr uint32_t INIT_MAX_INSTR    = LEAN ? 40000 : 200000;
  // S3: was 30 ms, a 31 KB script that builds 10 TFT pages did not fit (z2s.tft_page()
  // copies up to ~30 KB of PSRAM per page). INIT_MAX_INSTR still stops Lua loops.
  // C6 keeps 30 ms: no TFT, scripts up to 12 KB, one core shared with everything.
  static constexpr int64_t  INIT_MAX_WALL_US  = LEAN ? 30000 : 500000;
  // S3: was 25,000; a script that lays out several TFT pages needs 50,000. The
  // clock below still stops an endless loop.
  static constexpr uint32_t EVENT_MAX_INSTR   = LEAN ? 25000 : 100000;
  // S3: the clock also runs while the TFT task (same core, higher priority)
  // redraws; sending one page takes ~47 ms. C6 has no TFT and keeps 20 ms.
  // 200 ms was just too short for a 126 KB script (216 ms in one event). Nobody
  // waits for the end of an event: the queue takes MSG_QUEUE_DEPTH events
  // meanwhile, and a stop or reload cuts a running handler short (force_abort).
  static constexpr int64_t  EVENT_MAX_WALL_US = LEAN ? 20000 : 400000;

  // the running script; the saved ones are in Z2S_LuaLib
  static constexpr const char* SCRIPT_FILE     = Z2S_LuaLib::RUNNING_FILE;
  static constexpr const char* SCRIPT_BAK_FILE = Z2S_LuaLib::RUNNING_BAK;

  static Z2S_LuaEngine& instance() {
    static Z2S_LuaEngine inst;
    return inst;
  }

  // Lean only: call early in setup(), right after LittleFS is mounted and
  // before channels, Wi-Fi, SuplaDevice.begin() and the GUI. If a script will
  // autostart, the worker stack and the VM arena are allocated now, at the
  // start of the heap, instead of later splitting the large free block that
  // TLS (2 x ~16.7 KB record buffers) and the GUI need. No-op on S3.
  void reserveEarly();

  // True while the VM arena is allocated (lean: from reserve/start until the
  // script is deleted or the heap guard frees it). Safe from any task.
  bool arenaHeld() const {
    return __atomic_load_n(&_ctx.slab_ptr, __ATOMIC_RELAXED) != nullptr;
  }

  // Lean memory settings (no-op on S3). set: clamps, stores in NVS; guard
  // thresholds apply at once, the arena size when the VM is next started
  // with no arena held (restart, or Delete script + Save).
  static constexpr uint16_t ARENA_KB_MIN = 24, ARENA_KB_MAX = 48;
  static constexpr uint16_t GUARD_FREE_KB_MIN = 12, GUARD_FREE_KB_MAX = 64;
  static constexpr uint16_t GUARD_BLOCK_KB_MIN = 8, GUARD_BLOCK_KB_MAX = 40;
  void getMemSettings(Z2S_LuaMemSettings& out);
  bool setMemSettings(const Z2S_LuaMemSettings& in);

  // Call once from setup() after Z2S_initSuplaActions() and Z2S_LuaBridge::begin()
  bool begin();

  // Fast-path event ingress called from Z2S_LuaBridge::WatchReceiver (non-blocking)
  bool enqueueEvent(const Z2S_LuaEvent& ev);

  // Web GUI / user API (safe to call from AsyncWebServer or loopTask)
  // Lean: src (heap_caps/malloc block) is parsed in place, without a copy.
  // If the check times out while the worker still reads it, *src_taken is set
  // and the worker frees src; otherwise src stays the caller's. Without
  // src_taken the caller waits until the worker is done with it.
  bool validateSyntax(const char* src, size_t len,
                      char* err_out, size_t err_cap,
                      bool log_to_console = true,
                      bool* src_taken = nullptr);
  // Starts the script that Z2S_LuaLib saved as the running one, ends safe mode
  bool reloadSavedScript() {
    return requestReloadFromFS(/*clear_safe_mode=*/true, /*is_boot=*/false);
  }
  bool requestReloadFromFS(bool clear_safe_mode = false, bool is_boot = false);
  bool stopVM();

  // Merge & Run: starts a script that Z2S_LuaLib::merge() added to the list.
  // S3: next to the running ones, which go on. C6: all of them start again, the
  // compiler needs the arena. A script that fails at its start is taken off the
  // list, and the others run without it.
  bool startMerged(uint8_t slot);
  // The text a library script was started with; false = it doesn't run now
  bool startedText(uint8_t slot, uint32_t& len, uint32_t& fnv);
  void clearSetNote();
  // The settings of a running script were saved: it gets them without a restart.
  // S3 only, for a script with z2s.on_setting(), see Z2S_LuaSettings::live()
  bool settingsChanged(uint8_t slot);
  // Name of the i-th running script (0 = the first), for messages
  void scriptName(uint8_t i, char* out, size_t cap);

  // Lean (C6): before a firmware download, stop the script and free its
  // arena so the update's TLS session gets the memory. Blocks up to wait_ms
  // until the arena is freed (call from a worker task, not the Lua task).
  // Returns true if a script was loaded (resumeAfterUpdate() restarts it if
  // the update fails). No-op on S3 (PSRAM arena).
  bool pauseForUpdate(uint32_t wait_ms = 2000);
  void resumeAfterUpdate();
  bool setAutostart(bool enabled);
  bool deleteScriptAndStop();
  bool clearSafeMode(bool reload_now = false);

  // Read stored script from LittleFS into caller buffer for Web GUI editor
  bool readStoredScript(char* dst, size_t dst_cap, size_t& out_len);
  // Same, into a new buffer of exactly the script's size (+ NUL); the caller
  // frees it with heap_caps_free(). nullptr = no script or no memory (oom).
  char* readStoredScriptAlloc(size_t& out_len, bool* oom = nullptr);

  // Call on STATUS_SOFTWARE_RESET before Z2S_freezeLittleFs() (terminates worker task)
  void requestStop(uint32_t wait_ms = 200);

  // Thread-safe snapshots for Web GUI diagnostics (zero heap, zero multi_heap races)
  void   getStatus(Z2S_LuaStatus& out);
  void getRunMax(uint32_t& instr, uint32_t& ms);   // of one event, since the script started
  size_t copyConsoleLog(char* dst, size_t dst_cap, bool* out_wrapped = nullptr);
  void   clearConsoleLog();

  // Internal hook called by extern "C" z2s_lua_write()
  void appendConsole(const char* s, size_t len);

 private:
  Z2S_LuaEngine() = default;

  static constexpr const char* NVS_AUTOSTART_NS  = "z2s_lua";
  static constexpr const char* NVS_AUTOSTART_KEY = "autostart";  // <= 15 chars

  enum class MsgType : uint8_t {
    EVENT = 0,
    RELOAD_FS,
    STOP_VM,
    SET_AUTOSTART,
    VALIDATE_SYNTAX,
    CLEAR_SCRIPT,
    PAUSE_UPDATE,
    MERGE,
    SETTINGS,
    STOP
  };

  struct WorkerMsg {
    MsgType      type;
    uint8_t      flags;        // bit 0: 1 = boot load (respect NVS autostart)
    uint8_t      slot;         // RELOAD_FS, MERGE: a script just merged, 0 = none; SETTINGS
    uint8_t      reserved;
    Z2S_LuaEvent ev;
  };

  struct SandboxCtx {
    multi_heap_handle_t heap             = nullptr;
    void*               slab_ptr         = nullptr;
    size_t              slab_bytes       = 0;
    size_t              soft_limit_bytes = 0;
    size_t              used_bytes       = 0;
    size_t              peak_bytes       = 0;
    size_t              last_fail_bytes  = 0;  // size of the last refused allocation
    // Bytecode cache dump only: blocks the arena can't give may come from
    // the gateway heap (outside the arena, freed by address range).
    bool                spill_ok         = false;
    size_t              spill_bytes      = 0;  // live bytes outside the arena
    size_t              spill_peak       = 0;

    int64_t       deadline_us      = 0;
    uint32_t      instr_executed   = 0;
    uint32_t      instr_limit      = 0;
    volatile bool force_abort      = false;
    bool          watchdog_tripped = false;
  };

  // Queue a control message with force_abort, rolled back on failure
  bool sendControlMsg(const WorkerMsg& msg, bool to_front);

  // Runs fn(light userdata arg) under the watchdog of an event; false = it failed
  // (reported). what: name for the statistics
  bool runProtected(lua_CFunction fn, void* arg, const char* what);
  void noteRun(const char* what, int64_t max_wall_us);   // what = nullptr: top level
  void noteLoad(bool first);                             // the same for each script
  void runTimer();                                       // z2s.after(), at most one

  // Boot-loop crash guard helpers (RTC_NOINIT_ATTR)
  void evaluateRtcGuardOnBoot();
  void markExecEnter();
  void markExecExit();
  void maybeHealCrashCounter();

  // NVS autostart persistence helpers (worker-task serialized)
  bool readAutostartPref();
 public:
  // Master switch "Lua scripting" (Gateway tab, applies after a restart).
  // Off: setup() starts neither the engine nor the bridge, no Lua tab, no
  // HTTP endpoints. Default on S3 (PSRAM) = on, lean C6 = off. Read once.
  static constexpr const char* NVS_ENABLED_KEY = "enabled";  // <= 15 chars
  static constexpr bool ENABLED_DEFAULT = !LEAN;
  bool isEnabled();
  bool setEnabled(bool enabled);
 private:
  void writeAutostartPref(bool enabled);

  // Worker-task-only methods (single owner of _lua and _ctx.heap)
  static void workerEntry(void* arg);
  void        workerLoop();
  bool        resetVM(bool bare = false);   // bare: only to compile, no libraries
  void        closeVM(bool keep_arena = false);
  void        handleReloadFromFS(bool is_boot, bool is_auto = false, uint8_t new_slot = 0);
  void        handleMerge(uint8_t slot);
  void        handleSettings(uint8_t slot);
  void        handleStopVM();
  void        handlePauseForUpdate();
  void        handleSetAutostart(bool enabled);
  void        handleValidateSyntax();
  bool        allocArena(bool check_heap = false);
  void        checkHeapGuard();
  void        freeArena();
  // lean heap-guard auto-restart (worker task only)
  void        armAutoRestart();
  void        disarmAutoRestart(const char* note = "");
  void        checkAutoRestart();
  uint8_t     autoCount();          // restarts in the current 24 h window (RTC)
  void        setAutoCount(uint8_t n);
  void        setAutoNote(const char* fmt, ...);
  bool        runValidateSyntax(
    const char* src, size_t len, char* err_out, size_t err_cap,
    bool log_to_console);
  void        handleClearScript();
  void        handleEvent(const Z2S_LuaEvent& ev);
  void        flushStaleEvents();
  void        publishHeapSnapshot();

  // The scripts that run together, the first one is Z2S_LuaLib::running().
  // Written by the worker task only, under _stats_mux.
  struct Script {
    uint8_t  slot;
    uint8_t  state;          // IDLE, RUNS, FAILED
    uint32_t len, fnv;       // the text it was started with
  };
  static constexpr uint8_t IDLE = 0, RUNS = 1, FAILED = 2;
  Script  _set[Z2S_LuaLib::SLOTS + 1] = {};
  uint8_t _set_n   = 0;
  uint8_t _idx     = 0;      // the script being loaded
  bool    _own_env = false;  // every script has its own global variables
  char    _set_note[112] = {};

  uint8_t _only_script = 0;  // sendStarted(): for one script only
  int     _from_route  = 0;
  // free Lua memory that a merged script must leave on a C6
  static constexpr size_t MERGE_KEEP_FREE = 3 * 1024;

  enum class Load : uint8_t { OK, NOT_RUN, FAILED };   // NOT_RUN: nothing of it was executed
  void readSet();
  void setState(uint8_t i, uint8_t state);
  bool startSet(uint8_t new_slot);
  void forgetFailed(uint8_t slot);
  Load loadScript(uint8_t i);
  bool identify(uint8_t i);
  bool prepareCaches();      // lean: compile each script alone
  void chunkName(uint8_t i, char (&out)[Z2S_LuaLib::NAME_CAP + 1]);
  const char* cacheFile(uint8_t i);
  void noteFailure(uint8_t i);
  void sendStarted(uint8_t only, int from_route);
  void publishRunning();

  int  compileScript(uint8_t i, bool save);
  // The stored script being loaded. Lean keeps only its size and hash (enough
  // for the bytecode cache) and reads the text when it has to be compiled.
  bool        identifyStoredScript();
  const char* scriptSource();
  void        releaseScriptBuf();
  char*       _lib_block = nullptr;   // text of a merged script, while it is compiled
  size_t      _src_len = 0;
  uint32_t    _src_fnv = 0;
  bool        _src_oom = false;

  void        captureLuaError(const char* stage);
  void        collectIfHigh(bool force);
  void        setErrorStatus(Z2S_LuaState st, const char* msg);
  void        publishState(Z2S_LuaState st);

  static void* luaArenaAlloc(void* ud, void* ptr, size_t osize, size_t nsize);
  static void  luaWatchdogHook(lua_State* L, lua_Debug* ar);
  static void  armWatchdog(lua_State* L, SandboxCtx& ctx,
                           uint32_t max_instr, int64_t max_us);
  static void  openSafeStdlib(lua_State* L);

  // Worker-owned VM state
  lua_State* _lua        = nullptr;
  SandboxCtx _ctx        = {};
  size_t     _gc_live_bytes = 0;
  bool       _syntax_stopped_vm = false;
  size_t     _arena_bytes     = ARENA_BYTES;  // lean: from NVS (loadMemSettings), S3: by PSRAM size (begin)
  volatile size_t _guard_min_free  = Z2S_LUA_GUARD_MIN_FREE;
  volatile size_t _guard_min_block = Z2S_LUA_GUARD_MIN_BLOCK;
  bool       _mem_loaded      = false;
  void       loadMemSettings();
  size_t     softLimitFor(size_t arena) const {
    return arena - (LEAN ? 3 : 16) * 1024;
  }
  uint32_t   _guard_last_ms   = 0;      // lean low-heap guard: last sample
  uint8_t    _guard_low_count = 0;
  volatile bool _paused_for_update = false;  // pauseForUpdate() stopped a loaded script
  bool       _auto_armed       = false;  // waiting for the heap to recover
  uint32_t   _auto_armed_ms    = 0;      // when the wait started
  uint32_t   _auto_wait_ms     = 0;      // backoff for this attempt
  uint32_t   _auto_ok_since_ms = 0;      // heap good since (0 = not good)
  uint32_t   _auto_window_ms   = 0;      // start of the 24 h window (0 = none)
  uint32_t   _auto_last_ms     = 0;      // last sample      // consecutive low samples  // lean: syntax check closed the VM   // VM heap right after the last full collect
  char*      _script_buf = nullptr;  // S3: 64 or 256 KB + 1 in PSRAM, allocated once; lean: script size + 1, only while compiling

  // Synchronized status & console telemetry
  portMUX_TYPE  _stats_mux          = portMUX_INITIALIZER_UNLOCKED;
  Z2S_LuaState  _state              = Z2S_LuaState::UNINITIALIZED;
  bool          _safe_mode          = false;
  bool          _autostart_enabled  = true;
  uint8_t       _crash_count        = 0;
  size_t        _used_bytes_pub     = 0;
  size_t        _peak_bytes_pub     = 0;
  size_t        _largest_free_pub   = 0;
  size_t        _stack_free_min_pub = 0;
  size_t        _script_size        = 0;
  uint32_t      _script_loaded_ms   = 0;
  uint32_t      _events_processed   = 0;
  uint32_t      _events_dropped     = 0;
  uint32_t      _watchdog_trips     = 0;
  struct RunStats {
    uint32_t load_instr = 0, load_ms = 0, max_instr = 0, max_ms = 0;
    char     max_instr_what[24] = {}, max_ms_what[24] = {};
  }             _runs               = {};
  char          _last_error[128]    = {};
  char          _auto_note[72]      = {};

  char          _console_buf[CONSOLE_BUF_SIZE] = {};
  size_t        _console_head       = 0;
  size_t        _console_len        = 0;
  bool          _console_wrapped    = false;

  volatile bool _worker_stopped     = false;
  volatile bool _started            = false;

  // Static FreeRTOS primitives (internal DRAM)
  QueueHandle_t _msg_queue          = nullptr;
  StaticQueue_t _msg_queue_struct   = {};
  uint8_t       _msg_queue_storage[MSG_QUEUE_DEPTH * sizeof(WorkerMsg)] = {};

  TaskHandle_t  _task               = nullptr;
  StaticTask_t  _task_tcb           = {};
#if Z2S_LUA_LEAN
  StackType_t*  _task_stack         = nullptr;  // internal heap, allocated in begin()
#else
  StackType_t   _task_stack[TASK_STACK_DEPTH] = {};
#endif

  struct SyntaxReq {
    char*  src_copy       = nullptr;  // S3: PSRAM copy owned & freed by worker task; lean: the caller's buffer
    size_t len            = 0;
    bool   log_to_console = true;
  };

  StaticSemaphore_t _syntax_mtx_buf  = {};
  StaticSemaphore_t _syntax_done_buf = {};
  SemaphoreHandle_t _syntax_mtx      = nullptr;
  SemaphoreHandle_t _syntax_done_sem = nullptr;
  SyntaxReq         _syntax_req      = {};
  bool              _syntax_busy     = false;
  bool              _syntax_reading  = false;  // lean: worker is reading the caller's buffer
  bool              _syntax_orphaned = false;  // lean: caller gave up, worker frees the buffer
  bool              _syntax_ok       = false;
  char              _syntax_err[192] = {};
};

#endif  // Z2S_ENABLE_LUA