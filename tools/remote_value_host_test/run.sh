#!/bin/sh
# Host tests for the values of remote SUPLA channels (SupLAN).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
for SRC in "$HERE"/test_*.cpp; do
  OUT=${TMPDIR:-/tmp}/z2s_remote_$(basename "$SRC" .cpp)
  ${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    "$SRC" -o "$OUT"
  "$OUT"
done
