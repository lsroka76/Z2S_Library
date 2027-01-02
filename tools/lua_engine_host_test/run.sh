#!/bin/sh
# Host test for the Lua engine with several scripts (Merge & Run): the real
# engine, script library, file system code, prelude, timers, storage and settings; the
# rest of the gateway is replaced by the test. S3 and C6 (lean) variants.
# M32=1: also with 32-bit pointers (needs g++-multilib), as on the gateway.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)
G=$R/examples/Z2S_Gateway
OUT=${TMPDIR:-/tmp}/z2s_lua_engine_host_test
INC="-I$HERE/shim -I$R/tools/lua_library_host_test/shim -I$R/src -I$G"
one() {   # lean, more flags, KB of the lean arena
  O=$OUT.$1$2
  mkdir -p "$O"
  F="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-sanitize=alignment $2 \
     -DZ2S_LOG_CORE_FORMAT -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=$1 $INC"
  if [ $1 = 1 ]; then F="$F -DZ2S_LUA_ARENA_KB=$3"; else F="$F -DCONFIG_SPIRAM=1 -DUSE_TFT_DISPLAY=1 -DTFT_HOST_SIM=1"; fi
  rm -f "$O"/*.o "$O/test"
  ${CC:-gcc} $F -w -c "$R/src/Z2S_Lua_Unity.c" -o "$O/lua.o" &
  for f in "$HERE/test_lua_engine.cpp" "$G/z2s_lua_engine.cpp" "$G/z2s_lua_library.cpp" \
           "$G/z2s_lua_storage.cpp" "$G/z2s_lua_data.cpp" "$G/z2s_lua_timers.cpp" \
           "$G/z2s_lua_settings.cpp" "$G/z2s_lua_settings_api.cpp" "$G/z2s_lua_fields.cpp" "$G/z2s_lua_scripts.cpp" \
           "$G/z2s_lua_tft.cpp" "$G/src/tft/tft_pages.cpp" "$R/src/z2s_little_fs.cpp"; do
    ${CXX:-g++} -std=gnu++17 $F -w -c "$f" -o "$O/$(basename "$f").o" &
  done
  wait
  ${CXX:-g++} $F "$O"/*.o -lm -o "$O/test"
  echo "== Z2S_LUA_LEAN=$1 $2"
  "$O/test"
}
one 0 "" > "$OUT.log1" 2>&1 & A=$!
one 1 "" 64 > "$OUT.log2" 2>&1 & B=$!
E=0
wait $A || E=1
wait $B || E=1
cat "$OUT.log1" "$OUT.log2"
if [ -n "$M32" ]; then one 0 -m32; one 1 -m32 48; fi
exit $E
