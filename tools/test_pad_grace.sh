#!/usr/bin/env bash
# GXV_PAD_GRACE_MS: the real vita/runtime/input.cpp with stub system calls that stop answering (tests/pad_grace_test.cpp). Needs clang++ and the SDK's headers.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
sdk=${VITASDK:-/opt/vitasdk}
out=$(mktemp -d "${TMPDIR:-/tmp}/pad-grace.XXXXXX")
trap 'rm -rf "$out"' EXIT
mkdir -p "$out/inc"
for d in psp2 psp2common vitasdk vitasdk.h; do [ ! -e "$sdk/arm-vita-eabi/include/$d" ] || ln -s "$sdk/arm-vita-eabi/include/$d" "$out/inc/$d"; done
"${CXX:-clang++}" -std=c++20 -O1 -g -fno-short-enums -DPORT_RUNTIME_DIAGNOSTICS=0 -DTARGET_PC -isystem "$out/inc" -I"$root/platform/include" -I"$root/vita/runtime" -I"$root/decomp/libs/RVL_SDK/include" \
    "$root/tests/pad_grace_test.cpp" "$root/vita/runtime/input.cpp" "$root/platform/src/input/control_bindings.cpp" -o "$out/check"
for remap in 0 1; do for grace in 600 0; do echo "remap $remap, grace $grace"; GXV_REMAP=$remap GXV_PAD_GRACE_MS=$grace "$out/check"; done; done
