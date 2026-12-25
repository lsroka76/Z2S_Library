#!/bin/bash
# Host tests of the gateway link: the protocol on a simulated bad network,
# then three gateways as processes with real Lua, BearSSL and UDP.
# Needs g++/gcc with ASan; ESP_SSLClient and supla-device in $ARDUINO_LIBS.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)
G=$R/examples/Z2S_Gateway
S=$R/tools/http_host_test/sim
A=${ARDUINO_LIBS:-$HOME/Arduino/libraries}
L=$A/ESP_SSLClient/src
W=${TMPDIR:-/tmp}/z2s_link_test
SAN="-O1 -g -fsanitize=address,undefined"
mkdir -p "$W/o" "$W/src"
for f in sha2small hmac dec32be enc32be ccopy; do
  gcc $SAN -w -DESP32 -c "$L/bssl/$f.c" -I"$S/shim" -I"$L/bssl" -o "$W/o/$f.o" &
done
for f in lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib lstrlib ltablib lmathlib; do
  [ -f "$W/o/$f.o" ] || gcc $SAN -w -c "$R/extras/lua55/$f.c" -I"$R/extras/lua55" -o "$W/o/$f.o" &
  while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.1; done
done
wait
g++ -std=gnu++17 $SAN -w -DESP32 -I"$S/shim" -I"$L" -I"$G" "$HERE/test_link_core.cpp" \
  "$W"/o/{sha2small,hmac,dec32be,enc32be,ccopy}.o -o "$W/core"
echo "== protocol"
"$W/core" & C=$!
g++ -std=gnu++17 $SAN -w -DESP32 -I"$S/shim" -I"$L" -I"$G" "$HERE/test_remote_core.cpp" \
  "$W"/o/{sha2small,hmac,dec32be,enc32be,ccopy}.o -o "$W/remote_core"
wait $C
echo "== remote channels"
"$W/remote_core"
g++ -std=gnu++17 $SAN -Wall -Wextra -I"$G" "$HERE/test_share_core.cpp" -o "$W/share_core"
echo "== channels on the display of another gateway"
"$W/share_core"

cp "$G"/z2s_link.{h,cpp} "$G"/z2s_link_core.h "$G"/z2s_lua_link.{h,cpp} "$S"/src/z2s_lua_engine.h "$HERE"/sim/gateway.cpp "$W/src/"
g++ -std=gnu++17 $SAN -w -DESP32 -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=1 -I"$W/src" -I"$HERE/shim" -I"$S/shim" \
  -I"$R/src" -I"$L" -I"$A/supla-device/src" "$W"/src/*.cpp "$W"/o/*.o -lpthread -o "$W/gateway"
# remote relays and temperature: two gateways and an older one
rm -rf "$W/src2"; mkdir -p "$W/src2"
cp "$G"/z2s_link.{h,cpp} "$G"/z2s_link_core.h "$G"/z2s_remote_link.{h,cpp} "$G"/z2s_remote_core.h \
  "$R"/src/Z2S_remote_link.{h,cpp} "$G"/z2s_share.h "$HERE"/sim/remote.cpp "$W/src2/"
g++ -std=gnu++17 $SAN -w -DESP32 -I"$W/src2" -I"$HERE/shim" -I"$S/shim" -I"$L" -I"$A/supla-device/src" \
  "$W"/src2/*.cpp "$W"/o/{sha2small,hmac,dec32be,enc32be,ccopy}.o -lpthread -o "$W/remote"
echo "== remote channels between processes"
python3 "$HERE/sim/old_gateway.py" 15.5 & O=$!
sleep 0.5
"$W/remote" peer & P=$!
"$W/remote" main
wait $P; wait $O
echo "== three gateways"
"$W/gateway" 22 beta "same key for all" "$HERE/sim/beta.lua" 13500 > "$W/beta.txt" 2>&1 & P=$!
"$W/gateway" 23 gamma - "$HERE/sim/gamma.lua" 13500 > "$W/gamma.txt" 2>&1 & Q=$!
"$W/gateway" 21 alpha "same key for all" "$HERE/sim/alpha.lua" 13000 > "$W/alpha.txt" 2>&1
wait $P; wait $Q
python3 "$HERE/check.py" "$W/alpha.txt" "$W/beta.txt" "$W/gamma.txt"
