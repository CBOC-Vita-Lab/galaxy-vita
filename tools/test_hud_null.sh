#!/usr/bin/env bash
# GXV_HUD_NULL host check: tests/hud_null.cpp with the real nw4r lyt_material, lyt_picture, lyt_window, lyt_common, lyt_pane.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
[ -n "${KEEP:-}" ] && echo "$out" || trap 'rm -rf "$out"' EXIT
D=$root/decomp
flags=(-std=gnu++17 -O1 -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -DPORT_LOGGING=1 -fshort-wchar -fsigned-char -fno-strict-aliasing -fwrapv
       -fms-extensions -fno-exceptions -fno-rtti -w -Wno-register -include string -include cstdarg -include "$root/platform/include/port/compat.h"
       -I"$root/platform/include" -I"$D/include" -I"$D/libs/JSystem/include" -I"$D/libs/RVL_SDK/include" -I"$D/libs/nw4r/include")
[ "${SAN:-0}" = 0 ] || flags+=(-fsanitize=address,undefined -fno-sanitize=vptr,function,alignment)
for f in lyt/lyt_pane lyt/lyt_material lyt/lyt_drawInfo lyt/lyt_picture lyt/lyt_window lyt/lyt_common lyt/lyt_animation ut/ut_LinkList; do
    "${GAMECXX:-clang++}" "${flags[@]}" -c "$D/src/nw4r/$f.cpp" -o "$out/${f#*/}.o"
done
"${CC:-gcc}" -O1 -I"$root/platform/include" -I"$D/libs/RVL_SDK/include" -include stdint.h -include "$root/tests/glibc_fabs_shim.h" -w \
    -c "$root/platform/src/sdk/mtx.c" -o "$out/mtx.o"
"${GAMECXX:-clang++}" "${flags[@]}" -c "$root/tests/hud_null.cpp" -o "$out/drv.o"
"${GAMECXX:-clang++}" ${SAN:+-fsanitize=address,undefined} "$out"/*.o -no-pie -o "$out/t" -lm -Wl,--unresolved-symbols=ignore-all
ASAN_OPTIONS=detect_leaks=0 "$out/t"  # (the test never frees its random materials)
