#!/usr/bin/env bash
# The slab arena's 16-byte-aligned kind (GXV_HOSTNEW_ARENA): the real vita/vgx-game/vita_rend_arena.cpp on the host, switch on and off.
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/../tests/mp/tmproot.sh"
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-$MP_TMP/arena_align16}
mkdir -p "$out"
cd "$root"
${CXX:-g++} -std=c++20 -O1 -g -fsanitize=undefined -DPORT_ARENA_HOST_TEST -Wall -Wextra tests/vita_arena_align16.cpp -o "$out/t"
"$out/t" on
"$out/t" off
echo "vita_arena_align16: PASS"
