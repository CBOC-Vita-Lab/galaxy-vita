#!/usr/bin/env bash
# GXV_DLVCACHE_EXACT's proof (vgx_tiefree.h) and the 16-bit vertex arithmetic, host only.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I"$root/platform/vgx/src" "$root/tests/vgx_tiefree.cpp" -o "$out/vgx_tiefree"
"$out/vgx_tiefree" | tail -1
bash "$root/tools/test_vgx_vtxconv_exact.sh" "$out"
