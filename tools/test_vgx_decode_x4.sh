#!/usr/bin/env bash
# Run without arguments for differential sanitizer checks, or with bench for host CPU timing.
set -euo pipefail
cd "$(dirname "$0")/.."
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
link=(-Wl,--gc-sections)
if [[ $(uname -s) == Darwin ]]; then link=(-Wl,-dead_strip); fi
flags=(-std=c++17 -ffunction-sections -fdata-sections -DVGX_NO_NEON -DPORT_LOGGING=0
       -DPORT_RUNTIME_DIAGNOSTICS=0 -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party)
if [[ ${1:-} == bench ]]; then
    flags+=(-O3)
else
    flags+=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
fi
"${CXX:-clang++}" "${flags[@]}" tests/vgx_decode_x4.cpp "${link[@]}" -o "$d/check"
if [[ ${1:-} == bench ]]; then GXV_DECODE_X4=1 "$d/check" bench; exit; fi
# The invalid-input cases intentionally trip the ordinary array bounds checks.
{
    env -u GXV_DECODE_X4 "$d/check"
    for mode in 1 2 3; do GXV_DECODE_X4=$mode "$d/check"; done
} 2>&1 | sed '/^\[vgx\] vertex array read out of range:/d'
