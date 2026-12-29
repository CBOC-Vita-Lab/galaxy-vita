#!/usr/bin/env bash
# GXV_WATER_GLOW=2: the move of the kept glow (tests/water_glow_test.cpp). Host compiler only.   tools/test_water_glow.sh [output-dir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-g++}" -std=c++20 -O1 -Wall -I"$root/platform/include" "$root/tests/water_glow_test.cpp" -o "$out/water_glow_test"
"$out/water_glow_test"
