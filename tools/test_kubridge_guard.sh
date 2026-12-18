#!/usr/bin/env bash
# Host test of vita/vgx-game/kubridge_guard.cpp (3.2.1: the kubridge imports are called only when their import stubs are linked).
# Mode A: the three wrappers against counting functions; mode B: the stub decoder and Linked() against ARM words held as data.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cxx=${CXX:-c++}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -I"$root/tests")
"$cxx" "${flags[@]}" "$root/tests/kubridge_guard_test.cpp" -o "$out/guard_a"
"$cxx" "${flags[@]}" -DSTUBS_AS_DATA "$root/tests/kubridge_guard_test.cpp" "$root/tests/kubridge_guard_stubs_data.cpp" -o "$out/guard_b"
"$out/guard_a"
"$out/guard_b"
