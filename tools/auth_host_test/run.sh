#!/bin/sh
# Host test for the gateway password rules (z2s_auth_core.h): login cookie,
# lockout after wrong passwords, allowed passwords.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${TMPDIR:-/tmp}/z2s_auth_host_test
${CXX:-g++} -std=c++17 -O1 -g -Wall -Wextra \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  "$HERE/test_auth.cpp" -o "$OUT"
"$OUT"
