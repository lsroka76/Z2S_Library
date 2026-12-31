#!/bin/bash
# Host test of the certificate check for online updates, see test.cpp.
# Needs g++, python3 with certifi and cryptography, git, the ESP32 Arduino core
# and ESP_SSLClient. mbedTLS and esp_crt_bundle.c are cloned from GitHub.
# Usage: tools/update_tls_host_test/run.sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)
G=$R/examples/Z2S_Gateway
SIM=$R/tools/http_host_test/sim
L=${ARDUINO_LIBS:-$HOME/Arduino/libraries}
CORE=${ESP32_CORE:-$(ls -d "$HOME"/.arduino15/packages/esp32/hardware/esp32/* | tail -1)}
W=${TMPDIR:-/tmp}/z2s_update_tls
mkdir -p "$W/obj/b" "$W/obj/m" "$W/src"
cd "$W"
[ -d mbedtls ] || git clone -q --depth 1 -b v3.6.5 --recurse-submodules --shallow-submodules https://github.com/Mbed-TLS/mbedtls
[ -d idf ] || { git clone -q --depth 1 --filter=blob:none --sparse -b v5.5.1 https://github.com/espressif/esp-idf idf 2>/dev/null
                git -C idf sparse-checkout set components/mbedtls/esp_crt_bundle; }
# like the prebuilt ESP32 library: no dates, TLS 1.2 only
CFG="-DMBEDTLS_ALLOW_PRIVATE_ACCESS -DMBEDTLS_USER_CONFIG_FILE=\"cfg.h\""
printf '#undef MBEDTLS_HAVE_TIME_DATE\n#undef MBEDTLS_SSL_PROTO_TLS1_3\n' > src/cfg.h
jobs4() { while [ "$(jobs -r | wc -l)" -ge 4 ]; do sleep 0.1; done; }
if [ ! -f libm.a ]; then
  for f in mbedtls/library/*.c; do gcc -O1 -w $CFG -Isrc -Imbedtls/include -Imbedtls/library -c $f -o obj/m/$(basename $f .c).o & jobs4; done; wait
  ar rcs libm.a obj/m/*.o
fi
if [ ! -f libb.a ]; then
  for f in "$L"/ESP_SSLClient/src/bssl/*.c; do gcc -O1 -w -DESP32 -I"$SIM/shim" -I"$L/ESP_SSLClient/src/bssl" -c "$f" -o obj/b/$(basename "$f" .c).o & jobs4; done; wait
  ar rcs libb.a obj/b/*.o
fi
[ -f roots.pem ] || python3 -W ignore "$HERE/certs.py" "$R"

cp "$G"/z2s_tls_verify.* "$G"/z2s_tls_anchors.h "$SIM"/src/z2s_clock.h "$SIM"/src/z2s_little_fs.h z2s_tls_roots.h src/
S=$CORE/libraries/NetworkClientSecure/src
cp "$S"/*.h "$S"/*.cpp src/
# the class and the function under test, as they are in the firmware
{ sed -n '/^extern "C" int esp_crt/,/;$/p;/^class GitHubClient/,/^};/p' "$G/z2s_version_info.cpp"
  sed -n '/^static constexpr size_t GH_TLS_RX/,/^}/p' "$G/z2s_version_info.cpp"; } > src/cut.inc
INC="-Isrc -I$HERE/shim -I$SIM/shim -I$R/src -Imbedtls/include -I$L/ESP_SSLClient/src"
O="-g -O1 -w $CFG"
gcc $O $INC -include esp_shims.h -c idf/components/mbedtls/esp_crt_bundle/esp_crt_bundle.c -o obj/bundle.o
for f in ssl_client NetworkClientSecure; do g++ -std=gnu++20 $O $INC -include esp_shims.h -c src/$f.cpp -o obj/$f.o; done
g++ -std=gnu++20 $O -DESP32 $INC -c src/z2s_tls_verify.cpp -o obj/verify.o
g++ -std=gnu++20 $O -DESP32 $INC -c "$HERE/test.cpp" -o obj/test.o
W2=""; for s in getaddrinfo malloc calloc realloc free; do W2="$W2 -Wl,--wrap=$s"; done
g++ obj/{test,verify,ssl_client,NetworkClientSecure,bundle}.o libb.a libm.a $W2 -o test
python3 "$HERE/server.py" 19441 gh.chain gh.key 19442 cdn.chain cdn.key 19443 unknown.chain unknown.key \
  19444 other.chain other.key 19445 self.chain self.key 19446 expired.chain expired.key 19447 full.chain full.key & P=$!
trap 'kill $P' EXIT
sleep 1
./test
