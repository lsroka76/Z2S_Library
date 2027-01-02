#!/bin/sh
# Host test for the settings of a Lua script on the display: which fields are
# read from the script's text, the - / + steps, and the saved values.
# With node: the browser's form (web/lua_library.js) has to agree,
# and the settings of a C6 have to survive in the text.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)
G=$R/examples/Z2S_Gateway
AJ=${ARDUINOJSON_SRC:-$HOME/Arduino/libraries/ArduinoJson/src}
OUT=${TMPDIR:-/tmp}/z2s_lua_fields_host_test
${CXX:-g++} -std=gnu++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=0 -I"$R/src" -I"$G" -isystem "$AJ" \
  "$HERE/test_lua_fields.cpp" "$G/z2s_lua_fields.cpp" "$G/z2s_lua_fields_json.cpp" -o "$OUT"
"$OUT"
if command -v node > /dev/null; then
  mkdir -p "$OUT.d"
  "$OUT" "$OUT.d" && node "$HERE/same_as_browser.js" "$G/web/lua_library.js" "$OUT.d"
  node "$HERE/c6_values_in_text.js" "$G/web/lua_library.js"
fi
