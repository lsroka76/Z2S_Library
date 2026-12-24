#!/bin/sh
# Host tests for the thermostat logic that has no Arduino dependencies.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
for SRC in "$HERE"/test_*.cpp; do
  OUT=${TMPDIR:-/tmp}/z2s_trv_$(basename "$SRC" .cpp)
  ${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    "$SRC" -o "$OUT"
  "$OUT"
done
