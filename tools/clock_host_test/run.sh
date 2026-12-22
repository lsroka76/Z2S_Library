#!/bin/sh
# Host test for the time zone rules behind z2s.time("unix").
# Compares every zone of the table with the system's tz database.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${TMPDIR:-/tmp}/z2s_clock_host_test
${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  "$HERE/test_clock.cpp" -o "$OUT"
"$OUT"
