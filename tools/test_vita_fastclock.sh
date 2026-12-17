#!/usr/bin/env bash
# Host test for platform/include/port/vita_fastclock.h (SteadyNow 32->64-bit extension & resume reseed).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cxx=${CXX:-clang++}
"$cxx" -std=c++17 -O2 -Wall -Wextra -pthread -I"$root/platform/include" "$root/tests/vita_fastclock_test.cpp" -o "$out/fc"
"$out/fc"
if [[ ${SAN:-1} == 1 ]]; then
  "$cxx" -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -pthread -I"$root/platform/include" "$root/tests/vita_fastclock_test.cpp" -o "$out/fc-asan"
  "$out/fc-asan"
  "$cxx" -std=c++17 -O1 -g -fsanitize=thread -pthread -I"$root/platform/include" "$root/tests/vita_fastclock_test.cpp" -o "$out/fc-tsan"
  "$out/fc-tsan"
fi
