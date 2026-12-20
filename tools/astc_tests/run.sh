#!/usr/bin/env bash
# Run from any directory. Requires a C++20 host compiler (g++ or clang++) with ASan/UBSan support.
# Builds the vendored ARM astc-encoder decode subset plus the Strato wrapper and runs the
# functional tests under the address and undefined behavior sanitizers.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
result=${1:-"$repo/build/astc-tests"}
mkdir -p "$result"
result=$(cd "$result" && pwd)
texture="$repo/app/src/main/cpp/skyline/gpu/texture"
CXX=${CXX:-g++}

# The vendored codec files are third-party code, compile them without strict warnings
for f in "$texture"/astc/astc_*.cpp; do
    "$CXX" -std=c++20 -O1 -g -fsanitize=address,undefined -I"$texture/astc" -c "$f" -o "$result/$(basename "${f%.cpp}").o"
done

# Strato-owned code is held to the project warning level
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$repo/tools/astc_tests/shim" -I"$repo/app/src/main/cpp/skyline" \
    -c "$texture/astc_decoder.cpp" -o "$result/astc_decoder.o"
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$repo/tools/astc_tests/shim" -I"$repo/app/src/main/cpp/skyline" \
    -c "$repo/tools/astc_tests/astc_decoder_test.cpp" -o "$result/astc_decoder_test.o"

"$CXX" "$result"/*.o -pthread -o "$result/astc_decoder_test"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 "$result/astc_decoder_test"
