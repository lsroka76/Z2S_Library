#!/bin/sh
# Host test for z2s.json and z2s.storage (z2s_lua_data.cpp, z2s_lua_storage.cpp)
# with the gateway's Lua, script library and file system code; the files are in
# RAM (shims of ../lua_library_host_test).
# Usage: tools/lua_data_host_test/run.sh [fuzz iterations]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)
G=$R/examples/Z2S_Gateway
OUT=${TMPDIR:-/tmp}/z2s_lua_data_host_test
SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
DEF="-DZ2S_LOG_CORE_FORMAT -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=0"
INC="-I$R/tools/lua_library_host_test/shim -I$R/src -I$G"
${CC:-gcc} $SAN $DEF $INC -w -c "$R/src/Z2S_Lua_Unity.c" -o "$OUT.lua.o"

${CXX:-g++} -std=gnu++17 $SAN -Wall -Wextra -Wno-unused-function $DEF $INC \
  "$HERE/test_lua_data.cpp" "$G/z2s_lua_data.cpp" "$G/z2s_lua_library.cpp" \
  "$G/z2s_lua_settings.cpp" "$G/z2s_lua_settings_api.cpp" \
  "$R/src/z2s_little_fs.cpp" "$OUT.lua.o" -lm -o "$OUT"
"$OUT" "$@"
