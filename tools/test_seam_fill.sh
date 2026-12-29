#!/bin/bash
# GXV_SEAM_FILL (platform/include/port/seam_fill.h, #56 Rosalina's dress). Prints PASS or FAIL.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/seam-fill.XXXXXX")
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$root/platform/include" "$root/tests/seam_fill_test.cpp" -o "$out/t"
"$out/t"
