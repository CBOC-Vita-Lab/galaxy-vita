#!/usr/bin/env bash
# GXV_HUDRETAIN host check (hudretain): tests/hud_retain.cpp with the real nw4r lyt_animation.cpp, lyt_pane.cpp, lyt_material.cpp, lyt_drawInfo.cpp
# and ut_LinkList.cpp; random animation resources, panes and materials; the same state hash with the switch at 0, 1 and 2, and mode 2 logging no
# mismatch. Prints the time per mode.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
[ -n "${KEEP:-}" ] || trap 'rm -rf "$out"' EXIT
D=$root/decomp
flags=(-std=gnu++17 -O1 -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -DPORT_LOGGING=1 -fshort-wchar -fsigned-char -fno-strict-aliasing -fwrapv
       -fms-extensions -fno-exceptions -fno-rtti -w -Wno-register -include string -include cstdarg -include "$root/platform/include/port/compat.h"
       -I"$root/platform/include" -I"$D/include" -I"$D/libs/JSystem/include" -I"$D/libs/RVL_SDK/include" -I"$D/libs/nw4r/include")
if [[ $(uname -s) == Darwin ]]; then flags[0]=-std=gnu++14; flags+=(-D__GLIBCXX__); fi
for f in lyt/lyt_pane lyt/lyt_animation lyt/lyt_material lyt/lyt_drawInfo ut/ut_LinkList; do
    "${GAMECXX:-clang++}" "${flags[@]}" -c "$D/src/nw4r/$f.cpp" -o "$out/${f#*/}.o"
done
"${GAMECXX:-clang++}" "${flags[@]}" -c "$root/tests/hud_retain.cpp" -o "$out/drv.o"
# (GX, the layout allocator and the rest of the SDK are never reached on the animation path; the driver supplies the allocator and the log)
"${CC:-gcc}" -O1 -I"$root/platform/include" -I"$D/libs/RVL_SDK/include" -include stdint.h -include "$root/tests/glibc_fabs_shim.h" -w \
    -c "$root/platform/src/sdk/mtx.c" -o "$out/mtx.o"
if [[ $(uname -s) == Darwin ]]; then
    "${CXX:-clang++}" "$out"/*.o -o "$out/t" -lm -Wl,-undefined,dynamic_lookup
else
    "${CXX:-g++}" "$out"/*.o -o "$out/t" -lm -Wl,--unresolved-symbols=ignore-all
fi
if [ -n "${BENCH:-}" ]; then for m in 0 1; do s=$(date +%s%N); HR_BENCH=1 GXV_HUDRETAIN=$m "$out/t" >/dev/null; echo "bench GXV_HUDRETAIN=$m: $(( ($(date +%s%N) - s) / 1000000 )) ms"; done; exit 0; fi
for m in 0 1 2; do
    s=$(date +%s%N); h=$(GXV_HUDRETAIN=$m "$out/t"); e=$(( ($(date +%s%N) - s) / 1000000 ))
    echo "GXV_HUDRETAIN=$m: $h  (${e} ms)"; eval "h$m=\$h"
done
fallback=$(HR_FORCE_FALLBACK=1 GXV_HUDRETAIN=1 "$out/t")
[ "$h0" = "$h1" ] && [ "$h0" = "$h2" ] && [ "$h0" = "$fallback" ] && echo "PASS incl. size-preserving allocation fallback" || { echo FAIL; exit 1; }
