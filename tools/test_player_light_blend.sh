#!/bin/bash
# #56, Mario's light after a demo: the real light controller with GXV_OC_LIGHTFIND off and on, turn by turn the same. Prints PASS or FAIL.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/player-light.XXXXXX")
trap 'rm -rf "$out"' EXIT
D=$root/decomp
flags=(-std=gnu++17 -O1 -DPORT_MTX_DEFINE=1 -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions
       -fno-exceptions -fno-rtti -w -Wno-register -include string -include "$root/platform/include/port/compat.h"
       -I"$root/platform/include" -I"$D/include" -I"$D/libs/JSystem/include" -I"$D/libs/RVL_SDK/include" -I"$D/libs/nw4r/include")
for f in AreaObj/LightAreaHolder AreaObj/AreaObj AreaObj/AreaForm AreaObj/LightArea LiveActor/ActorLightCtrl; do
  "${GAMECXX:-clang++}" "${flags[@]}" -c "$D/src/Game/$f.cpp" -o "$out/$(basename $f).o"
done
"${GAMECXX:-clang++}" "${flags[@]}" -c "$root/tests/player_light_blend.cpp" -o "$out/test.o"
"${GAMECXX:-clang++}" "$out"/*.o -no-pie -Wl,--unresolved-symbols=ignore-all -o "$out/t"
"$out/t" 0 > "$out/walk.txt" || { tail -3 "$out/walk.txt"; exit 1; }
"$out/t" 1 > "$out/memo.txt" || { tail -3 "$out/memo.txt"; exit 1; }
cmp "$out/walk.txt" "$out/memo.txt" || { echo "FAIL: the memo changes the light"; exit 1; }
grep -E "^Interpolate|^player-light" "$out/memo.txt"
echo "PASS ($(wc -l < "$out/memo.txt") turns the same with and without the memo)"
