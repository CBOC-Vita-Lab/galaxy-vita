#!/usr/bin/env bash
# GXV_AUTOMIP_MIRROR through the real texture cache (native g++, no Docker): tests/vgx_automip_mirror.cpp.
#   tools/test_vgx_automip_mirror.sh [build dir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
s="$root/platform/vgx/src"
${CXX:-g++} -std=c++20 -O1 -g -fsanitize=address,undefined -DVGX_NO_NEON -I"$s" -I"$root/platform/include" -I"$root/platform/vgx/third_party" "$root/tests/vgx_automip_mirror.cpp" \
  "$s"/vgx_{state,draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,texcomp,stats,backend_null}.cpp -o "$out/automip_mirror" -lpthread
export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1
export GXV_TEXMEMO=0 GXV_AUTOMIP=1 GXV_AUTOMIP_ALPHA=1 GXV_AUTOMIP_FILTER=2 # (the values of both modes: platform/include/port/mode_keys.h)
"$out/automip_mirror" fixed
GXV_AUTOMIP_MIRROR=1 "$out/automip_mirror" old
