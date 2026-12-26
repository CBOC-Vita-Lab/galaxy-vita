#!/usr/bin/env bash
# GXV_EVEN30_FLOOR (3.2.4): at an even 30 no picture is up for a single refresh; the real PresentSync in a small closed pipeline.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d "${TMPDIR:-/tmp}/floor30.XXXXXX")}
mkdir -p "$out"
"${CXX:-g++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$root/platform/include" "$root/tests/even30_floor_test.cpp" -o "$out/t"
"$out/t"
"${CXX:-g++}" -std=c++17 -O2 -Wall -Wextra -Werror -I"$root/platform/include" "$root/tests/even30_floor_loop_test.cpp" -o "$out/loop"
"$out/loop"
