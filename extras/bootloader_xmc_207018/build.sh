#!/usr/bin/env bash
# Rebuilds S3_bootloader.XMC_0x207018.bin from the ESP-IDF sources.
# Usage: ./build.sh [work dir]   (needs git, cmake, ninja, python3; ~2 GB of disk)
set -euo pipefail

# ESP-IDF commit behind arduino-esp32 3.3.6 (libs idf-release_v5.5-f56bea3d)
IDF_COMMIT=f56bea3d1f42f7ad30bb2fa6ff1f64341f0d938c
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-$(mktemp -d)}"
mkdir -p "$WORK"
WORK="$(cd "$WORK" && pwd)"

if [ ! -d "$WORK/esp-idf" ]; then
  git init -q "$WORK/esp-idf"
  git -C "$WORK/esp-idf" fetch -q --depth 1 https://github.com/espressif/esp-idf.git "$IDF_COMMIT"
  git -C "$WORK/esp-idf" checkout -q FETCH_HEAD
  git -C "$WORK/esp-idf" remote add origin https://github.com/espressif/esp-idf.git
  git -C "$WORK/esp-idf" submodule update --init --depth 1 \
    components/bootloader/subproject/components/micro-ecc/micro-ecc \
    components/mbedtls/mbedtls components/heap/tlsf
  git -C "$WORK/esp-idf" apply "$HERE/xmc_207018.patch"
fi

"$WORK/esp-idf/install.sh" esp32s3
set +u
. "$WORK/esp-idf/export.sh"
set -u

# Empty project: only its bootloader is built
P="$WORK/project"
rm -rf "$P"
mkdir -p "$P/main"
cp "$HERE/sdkconfig.defaults" "$P/"
echo 'void app_main(void) {}' > "$P/main/main.c"
echo 'idf_component_register(SRCS main.c)' > "$P/main/CMakeLists.txt"
cat > "$P/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(COMPONENTS main)
project(xmc_bootloader)
EOF
(cd "$P" && IDF_COMPONENT_MANAGER=0 idf.py bootloader)

cp "$P/build/bootloader/bootloader.bin" "$HERE/S3_bootloader.XMC_0x207018.bin"
sha256sum "$HERE/S3_bootloader.XMC_0x207018.bin"
