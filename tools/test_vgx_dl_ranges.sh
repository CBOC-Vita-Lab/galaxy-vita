#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
link=(-Wl,--gc-sections)
if [[ $(uname -s) == Darwin ]]; then link=(-Wl,-dead_strip); fi
flags=(-std=c++17 -ffunction-sections -fdata-sections -DPORT_LOGGING=0 -DPORT_RUNTIME_DIAGNOSTICS=0
       -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party)
if [[ ${1:-} == bench ]]; then
    flags+=(-O3)
else
    flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
fi
if [[ ${2:-} == scalar ]]; then flags+=(-DVGX_NO_NEON); fi
"${CXX:-clang++}" "${flags[@]}" tests/vgx_dl_ranges.cpp platform/vgx/src/vgx_{state,guestmem}.cpp "${link[@]}" -o "$d/check"
if [[ ${1:-} == bench ]]; then GXV_DECODE_X4=1 "$d/check" bench; exit; fi
for mode in 0 1 2; do GXV_DECODE_X4=$mode "$d/check"; done
