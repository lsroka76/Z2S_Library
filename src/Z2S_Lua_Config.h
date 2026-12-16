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
  /* VM arena size in KB (S3 default 128; lean default 40, try 32..48) */
  #ifndef Z2S_LUA_ARENA_KB
    #if Z2S_LUA_LEAN
      #define Z2S_LUA_ARENA_KB 40
    #else
      #define Z2S_LUA_ARENA_KB 128
    #endif
  #endif
  #if Z2S_LUA_LEAN
    #define Z2S_LUA_MALLOC_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
  #else
    #define Z2S_LUA_MALLOC_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  #endif
#endif
