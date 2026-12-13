#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I"$root/platform/vgx/src" \
  "$root/tests/vgx_hsr_layered.cpp" -o "$out/vgx_hsr_layered"
"$out/vgx_hsr_layered"
