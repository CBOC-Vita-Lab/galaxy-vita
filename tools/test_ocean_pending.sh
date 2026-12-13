#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -f "$out/ocean" "$out/plain"; rmdir "$out"' EXIT
d=$root/decomp
flags=(-std=gnu++20 -O2 -DTARGET_PC=1 -DVERSION=0 -fshort-wchar -fsigned-char -fms-extensions
       -fno-strict-aliasing -fwrapv -fno-exceptions -fno-rtti -w -Wno-register
       -include string -include "$root/platform/include/port/compat.h"
       -I"$root/platform/include" -I"$d/include" -I"$d/libs/JSystem/include" -I"$d/libs/RVL_SDK/include"
       -I"$d/libs/nw4r/include" -I"$d/libs/RVLFaceLib/include"
       -fsanitize=address,undefined -fno-sanitize-recover=all)
units=("$root/tests/ocean_pending.cpp" "$d/src/Game/Map/OceanBowlPoint.cpp" "$d/src/JSystem/JMath/JMATrigonometric.cpp")
"${CXX:-clang++}" "${flags[@]}" -fsyntax-only "$d/src/Game/Map/OceanBowl.cpp" "$d/src/Game/Map/OceanBowlBloomDrawer.cpp"
"${CXX:-clang++}" "${flags[@]}" "${units[@]}" -o "$out/ocean"
env -u GXV_OCEAN_DEFER "$out/ocean" 0
GXV_OCEAN_DEFER=1 "$out/ocean" 1
GXV_OCEAN_DEFER=0 "$out/ocean" 0
GXV_OCEAN_DEFER=10 "$out/ocean" 0
if [[ $(uname -s) == Darwin ]]; then
    flags+=(-Wl,-U,_port_drawpipe_mode,-U,_port_turn_skipped_raw,-U,_port_vgx_pace_divisor)
fi
"${CXX:-clang++}" "${flags[@]}" -DNO_PACER "${units[@]}" -o "$out/plain"
GXV_OCEAN_DEFER=1 "$out/plain" 1
echo "PASS: ocean pending, real points and fixed-30 pacer"
