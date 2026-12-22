#pragma once

#if defined(__has_include)
  #if __has_include(<sdkconfig.h>)
    #include <sdkconfig.h>
  #endif
#endif

/*
 * Enable/disable explicitly via compiler flags (-DZ2S_ENABLE_LUA=1 or 0),
 * or auto-enable only on ESP32-S3 builds with PSRAM configured.
 * 4MB / ESP32-C6 builds default cleanly to 0 (zero Flash/RAM cost).
 */
#ifndef Z2S_ENABLE_LUA
  #if defined(CONFIG_IDF_TARGET_ESP32S3) && (defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM))
    #define Z2S_ENABLE_LUA 1
  #else
    #define Z2S_ENABLE_LUA 0
  #endif
#endif

#if Z2S_ENABLE_LUA
/*
 * Lean mode: no PSRAM (ESP32-C6, S3 without PSRAM). The VM arena, the
 * worker stack and the staging buffers come from internal RAM, are smaller,
 * and the arena is only allocated while a script is running.
 */
  #ifndef Z2S_LUA_LEAN
    #if defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM)
      #define Z2S_LUA_LEAN 0
    #else
      #define Z2S_LUA_LEAN 1
    #endif
  #endif
  /* VM arena size in KB (S3 512, or 384 with less than 4 MB of PSRAM - the
   * parser needs up to 4.5 x the script size in it; lean default 32 with the precompiled
   * prelude, changeable in the Lua tab, stored in NVS) */
  #ifndef Z2S_LUA_ARENA_KB
    #if Z2S_LUA_LEAN
      #define Z2S_LUA_ARENA_KB 32   /* default; Lua tab setting 24..48 */
    #else
      #define Z2S_LUA_ARENA_KB 512
    #endif
  #endif
  #ifndef Z2S_LUA_ARENA_SMALL_KB
    #define Z2S_LUA_ARENA_SMALL_KB 384   /* S3 with 2 MB of PSRAM */
  #endif
  /* Lean low-heap guard: Lua stops and frees its arena when the gateway's
   * internal heap stays below these for 3 s (TLS needs ~16.7 KB blocks). */
  #ifndef Z2S_LUA_GUARD_MIN_FREE
    #define Z2S_LUA_GUARD_MIN_FREE  (24 * 1024)
  #endif
  #ifndef Z2S_LUA_GUARD_MIN_BLOCK
    #define Z2S_LUA_GUARD_MIN_BLOCK (17 * 1024)
  #endif
  /* Library tables (base, table, string, math, z2s) resolved from flash
   * on use instead of copied into the VM heap: ~4.5 KB less per VM. */
  #ifndef Z2S_LUA_LAZY_LIBS
    #define Z2S_LUA_LAZY_LIBS 1
  #endif
  /* Compiled script kept in LittleFS (lua_script_v1.bc): later starts skip
   * the parser and its load peak (several KB on larger scripts). */
  #ifndef Z2S_LUA_BYTECODE_CACHE
    #define Z2S_LUA_BYTECODE_CACHE 1
  #endif
  #if Z2S_LUA_LEAN
    #define Z2S_LUA_MALLOC_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
  #else
    #define Z2S_LUA_MALLOC_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  #endif
#endif
