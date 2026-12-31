#!/bin/bash
# Host simulation of z2s.http: z2s_http.cpp + z2s_lua_http.cpp with the real
# BearSSL from ESP_SSLClient and real Lua 5.5 (32-bit), against local servers:
#   plain HTTP (Python), HTTPS with MFL (Python/OpenSSL, RSA and EC certs),
#   HTTPS without MFL (Go crypto/tls, like many big clouds).
# Needs: g++/gcc with ASan, python3, openssl, go; Arduino libraries
# ESP_SSLClient, ArduinoJson, supla-device in $ARDUINO_LIBS.
# Usage: tools/http_host_test/sim/run_sim.sh [soak rounds]
# DEVICE_CRYPTO=1: BearSSL with the 32-bit code paths the ESP32 uses
# (poly1305_ctmul, chacha20_ct, no SSE2/AES-NI/int128), own work dir.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../../.." && pwd)
G=$R/examples/Z2S_Gateway
L=${ARDUINO_LIBS:-$HOME/Arduino/libraries}
W=${TMPDIR:-/tmp}/z2s_http_sim${DEVICE_CRYPTO:+_dev}
BSSL_DEF=""
[ -n "$DEVICE_CRYPTO" ] && BSSL_DEF="-DBR_INT128=0 -DBR_UMUL128=0 -DBR_SSE2=0 -DBR_AES_X86NI=0 -DBR_POWER8=0 -DBR_64=0"
SOAK=${1:-50}
mkdir -p "$W/obj/lua" "$W/srv" "$W/src"
cp "$HERE"/src/* "$W/src/"
cp "$G"/z2s_http.cpp "$G"/z2s_http.h "$G"/z2s_http_core.h "$G"/z2s_lua_http.cpp "$G"/z2s_lua_http.h "$G"/z2s_lua_data.h "$G"/z2s_tls_*.h "$G"/z2s_tls_verify.cpp "$G"/z2s_secrets* "$W/src/"
SAN="-O1 -g -fsanitize=address,undefined"

if [ ! -f "$W/obj/libbssl.a" ]; then
  echo "building BearSSL..."
  for f in "$L"/ESP_SSLClient/src/bssl/*.c; do
    gcc $SAN -DESP32 $BSSL_DEF -c "$f" -I"$HERE/shim" -I"$L/ESP_SSLClient/src/bssl" -o "$W/obj/$(basename "$f" .c).o" &
    while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.2; done
  done; wait
  ar rcs "$W/obj/libbssl.a" "$W"/obj/*.o
fi
if [ ! -f "$W/obj/liblua.a" ]; then
  echo "building Lua..."
  for f in lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib lstrlib ltablib lmathlib; do
    gcc $SAN -c "$R/extras/lua55/$f.c" -I"$R/extras/lua55" -o "$W/obj/lua/$f.o"
  done
  ar rcs "$W/obj/liblua.a" "$W"/obj/lua/*.o
fi
INC="-I$W/src -I$HERE/shim -I$R/src -I$L/supla-device/src -I$L/ArduinoJson/src -I$L/ESP_SSLClient/src"
DEF="-DESP32 -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=1"
g++ -std=gnu++17 $SAN -w $DEF $INC "$W/src/sim.cpp" "$W/src/z2s_http.cpp" "$W/src/z2s_tls_verify.cpp" "$W/src/z2s_secrets.cpp" "$W/obj/libbssl.a" -lpthread -o "$W/sim"
g++ -std=gnu++17 $SAN -w $DEF $INC "$W/src/luasim.cpp" "$W/src/z2s_lua_http.cpp" "$W/src/z2s_http.cpp" "$W/src/z2s_tls_verify.cpp" "$W/src/z2s_secrets.cpp" \
  "$W/obj/liblua.a" "$W/obj/libbssl.a" -lpthread -o "$W/luasim"
g++ -std=gnu++17 $SAN -w $DEF $INC "$W/src/verify.cpp" "$W/src/z2s_http.cpp" "$W/src/z2s_tls_verify.cpp" "$W/src/z2s_secrets.cpp" "$W/obj/libbssl.a" -lpthread -o "$W/verify"
# S3 (PSRAM): bigger answers with max_body
g++ -std=gnu++17 $SAN -w -DESP32 -DZ2S_ENABLE_LUA=1 -DZ2S_LUA_LEAN=0 -DCONFIG_SPIRAM=1 $INC "$W/src/bigsim.cpp" "$W/src/z2s_lua_http.cpp" "$W/src/z2s_http.cpp" "$W/src/z2s_tls_verify.cpp" "$W/src/z2s_secrets.cpp" \
  "$W/obj/liblua.a" "$W/obj/libbssl.a" -lpthread -o "$W/bigsim"

cd "$W/srv"
[ -f rsa.crt ] || openssl req -x509 -newkey rsa:2048 -nodes -keyout rsa.key -out rsa.crt -days 30 -subj "/CN=localhost" 2>/dev/null
[ -f ec.crt ] || openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout ec.key -out ec.crt -days 30 -subj "/CN=localhost" 2>/dev/null
# A private CA (RSA and EC) with an intermediate, for verify = true
ca() {  # name, key options...
  local n=$1; shift
  openssl req -x509 -newkey "$@" -nodes -keyout ca$n.key -out ca$n.crt -days 3650 -subj "/CN=Test CA$n" 2>/dev/null
  openssl req -newkey "$@" -nodes -keyout sub$n.key -out sub$n.csr -subj "/CN=Test intermediate$n" 2>/dev/null
  printf 'basicConstraints=critical,CA:TRUE\n' > sub.ext
  openssl x509 -req -in sub$n.csr -CA ca$n.crt -CAkey ca$n.key -CAcreateserial -days 3650 -extfile sub.ext -out sub$n.crt 2>/dev/null
}
leaf() {  # name, host, CA name, key options...
  local n=$1 host=$2 c=$3; shift 3
  openssl req -newkey "$@" -nodes -keyout $n.key -out $n.csr -subj "/CN=$host" 2>/dev/null
  printf 'subjectAltName=DNS:%s\n' "$host" > leaf.ext
  openssl x509 -req -in $n.csr -CA sub$c.crt -CAkey sub$c.key -CAcreateserial -days 30 -extfile leaf.ext -out $n.crt 2>/dev/null
  cat $n.crt sub$c.crt > $n.chain
}
if [ ! -f other.chain ]; then
  ca "" rsa:2048
  ca ec ec -pkeyopt ec_paramgen_curve:P-384
  leaf good localhost "" rsa:2048
  leaf goodec localhost ec ec -pkeyopt ec_paramgen_curve:P-256
  leaf other other.example "" rsa:2048
fi
{ cmp -s "$HERE/srv/tlsproxy.go" tlsproxy.go && [ -f tlsproxy ]; } || (cp "$HERE/srv/tlsproxy.go" . && go build -o tlsproxy tlsproxy.go)
python3 "$HERE/srv/server.py" 18080 & P1=$!
python3 "$HERE/srv/server.py" 18443 rsa.crt rsa.key & P2=$!
python3 "$HERE/srv/server.py" 18444 ec.crt ec.key & P3=$!
./tlsproxy 18445 rsa.crt rsa.key 18080 & P4=$!
./tlsproxy 18446 rsa.crt rsa.key rst & P5=$!
python3 "$HERE/srv/server.py" 18447 rsa.crt rsa.key ECDHE+CHACHA20 & P6=$!
python3 "$HERE/srv/server.py" 18450 good.chain good.key & P7=$!
python3 "$HERE/srv/server.py" 18451 goodec.chain goodec.key & P8=$!
python3 "$HERE/srv/server.py" 18452 other.chain other.key & P9=$!
./tlsproxy 18453 good.chain good.key 18080 & P10=$!
trap 'kill $P1 $P2 $P3 $P4 $P5 $P6 $P7 $P8 $P9 $P10 2>/dev/null' EXIT
sleep 1
export UBSAN_OPTIONS=suppressions=$HERE/ubsan.supp
echo "== certificate check (verify)"
"$W/verify" $(python3 -c 'import certifi; print(certifi.where())' 2>/dev/null)
echo "== transport (sim)"
"$W/sim" 18080 18443 18445 18444 "$SOAK"
echo "== Lua API (luasim)"
"$W/luasim" 18080 18443
echo "== big answers (bigsim)"
"$W/bigsim" 18080 18443 18445 18450 18453
