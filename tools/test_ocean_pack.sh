#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++17 -O2 -fno-strict-aliasing -DTARGET_PC=1 -fsanitize=address,undefined -fno-sanitize-recover=all)
if [ "$(uname -s)" = "Darwin" ]; then flags+=(-Wl,-undefined,dynamic_lookup); fi
"${CXX:-clang++}" "${flags[@]}" \
    -I"$root/platform/include" -I"$root/decomp/libs/RVL_SDK/include" \
    "$root/tests/ocean_pack.cpp" -o "$out/ocean"
env -u GXV_OCEAN_PACK "$out/ocean" 0
GXV_OCEAN_PACK=1 "$out/ocean" 1
GXV_OCEAN_PACK=2 "$out/ocean" 2
GXV_OCEAN_PACK=10 "$out/ocean" 0
