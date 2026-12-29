#!/bin/bash
# GXV_HALO_CLIP (platform/include/port/halo_clip.h, #56). Prints PASS or FAIL.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/halo-clip.XXXXXX")
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$root/platform/include" "$root/tests/halo_clip_test.cpp" -o "$out/t"
"$out/t"
