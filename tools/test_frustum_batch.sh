#!/usr/bin/env bash
# cull312: port/frustum_batch.h (four spheres against the six frustum planes) == the original loop, plain and with Advanced SIMD's denormal flush emulated.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
for def in "" "-DPORT_FRUSTUM_BATCH_FTZ_EMU"; do
    "${CXX:-g++}" -std=c++17 -O2 -ffp-contract=off $def -I"$root/platform/include" "$root/tests/frustum_batch_test.cpp" -o "$out/fbt"
    "$out/fbt"
done
echo PASS
