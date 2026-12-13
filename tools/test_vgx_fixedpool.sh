#!/usr/bin/env bash
# platform/vgx/src/vgx_fixedpool.h (GXV_SLPOOL's pool) on the host.
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/../tests/mp/tmproot.sh"
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-$MP_TMP/vgx_fixedpool}
mkdir -p "$out"
cd "$root"
${CXX:-g++} -std=c++17 -O1 -g -fsanitize=undefined -Wall -Wextra -Iplatform/vgx/src tests/vgx_fixedpool.cpp -o "$out/t"
"$out/t"
echo "vgx_fixedpool: PASS"
