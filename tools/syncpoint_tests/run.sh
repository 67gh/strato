#!/usr/bin/env bash
# Run from any directory. Requires a C++20 host compiler (g++ or clang++) with ASan/UBSan support.
# Builds the production syncpoint primitive against a minimal common.h shim and runs the
# functional tests, including the TotK incrementWithValue softlock reproduction.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
result=${1:-"$repo/build/syncpoint-tests"}
mkdir -p "$result"
result=$(cd "$result" && pwd)
CXX=${CXX:-g++}

"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$repo/tools/syncpoint_tests/shim" -I"$repo/app/src/main/cpp/skyline" \
    "$repo/tools/syncpoint_tests/syncpoint_test.cpp" \
    "$repo/app/src/main/cpp/skyline/soc/host1x/syncpoint.cpp" \
    -pthread -o "$result/syncpoint_test"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 "$result/syncpoint_test"
