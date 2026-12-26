#!/bin/bash
# assist324: host test of GXV_PAIR_CONFIRM (platform/include/port/pose_phase.h PairConfirm), ASan + UBSan.
set -u
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$(mktemp -d)"; trap 'rm -rf "$out"' EXIT
"${CXX:-clang++}" -std=gnu++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$root/platform/include" "$root/tests/pair_confirm_test.cpp" -o "$out/t" || exit 2
"$out/t"
