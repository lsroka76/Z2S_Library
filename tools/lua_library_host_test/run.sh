#!/bin/sh
# Host test for the Lua script library (z2s_lua_library.cpp with the real
# z2s_little_fs.cpp) on a file system in RAM: normal use, damaged files, a full
# file system, and a power cut at every single write of every operation.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)
OUT=${TMPDIR:-/tmp}/z2s_lua_library_host_test
for lean in 0 1; do
  ${CXX:-g++} -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-function \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -DZ2S_LOG_CORE_FORMAT -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=$lean \
    -I"$HERE/shim" -I"$R/src" -I"$R/examples/Z2S_Gateway" \
    "$HERE/test_lua_library.cpp" "$R/examples/Z2S_Gateway/z2s_lua_storage.cpp" \
    "$R/examples/Z2S_Gateway/z2s_lua_settings.cpp" "$R/src/z2s_little_fs.cpp" -o "$OUT"
  echo "== Z2S_LUA_LEAN=$lean"
  "$OUT"
done
