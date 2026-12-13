#!/usr/bin/env bash
# Host check of the arithmetic behind compact vertex formats (GXV_VTXPACK): decode, round trip and matrix fold over every 16-bit value.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I"$root/platform/vgx/src" "$root/tests/vgx_vtxconv_exact.cpp" -o "$out/vgx_vtxconv_exact"
"$out/vgx_vtxconv_exact"
