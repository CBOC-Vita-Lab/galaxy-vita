#!/usr/bin/env bash
# The "@cold" / "@water" test legs' parsing and clock (platform/include/port/water_leg.h, tests/water_leg_test.cpp).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
"${CXX:-g++}" -std=c++20 -Wall -Wextra -Werror -I"$root/platform/include" "$root/tests/water_leg_test.cpp" -o "$out/t"
"$out/t"
