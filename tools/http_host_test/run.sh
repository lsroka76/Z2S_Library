#!/bin/sh
# Host tests for the z2s.http core (URL, response parser, JSON paths).
# Usage: tools/http_host_test/run.sh [fuzz iterations]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
AJ=${ARDUINOJSON_SRC:-$HOME/Arduino/libraries/ArduinoJson/src}
OUT=${TMPDIR:-/tmp}/z2s_http_host_test
${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -I"$AJ" "$HERE/test_http_core.cpp" -o "$OUT"
"$OUT" "$@"
