#!/bin/sh
# Host test of the element list check, no ESP32 needed
set -e
cd "$(dirname "$0")"
g++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined test_memcheck.cpp -o /tmp/memcheck_test
/tmp/memcheck_test
