#!/bin/sh
# Host test for the diagnostic mode helpers (z2s_diag_core.h): log ring,
# hiding of private data, line clean-up.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${TMPDIR:-/tmp}/z2s_diag_host_test
${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  "$HERE/test_diag.cpp" -o "$OUT"
"$OUT"
