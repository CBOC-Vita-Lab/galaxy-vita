#!/usr/bin/env bash
# GXV_NPOT_MIRROR through the real texture cache (native g++, no Docker): tests/vgx_npot_mirror.cpp.
#   tools/test_vgx_npot_mirror.sh [build dir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
s="$root/platform/vgx/src"
${CXX:-g++} -std=c++20 -O1 -g -fsanitize=address,undefined -DVGX_NO_NEON -I"$s" -I"$root/platform/include" -I"$root/platform/vgx/third_party" "$root/tests/vgx_npot_mirror.cpp" \
  "$s"/vgx_{state,draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,texcomp,stats,backend_null}.cpp -o "$out/npot_mirror" -lpthread
export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1
export GXV_TEXMEMO=0 # (the test writes the texture slots, not the registers the memo is keyed on)
for la in 2 1 0; do
  GXV_LA88=$la GXV_NPOT_MIRROR=1 "$out/npot_mirror" on
  GXV_LA88=$la GXV_NPOT_MIRROR=0 "$out/npot_mirror" off
  GXV_LA88=$la GXV_NPOT_MIRROR=1 GXV_NPOT_WRAP=0 "$out/npot_mirror" on # (3.2.4: a repeat is clamped)
done
