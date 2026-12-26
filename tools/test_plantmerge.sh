#!/usr/bin/env bash
# GXV_PLANT_MERGE: host test of port/plantmerge.h and of the glue in Game/MapObj/PlantGroup.cpp (its text between the PORT_PLANTMERGE markers). See tests/plantmerge_test.cpp.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); out=${OUT:-$(mktemp -d)}; CXX=${CXX:-clang++}; CC=${CC:-clang}
sed -n '/PORT_PLANTMERGE_BEGIN/,/PORT_PLANTMERGE_END/p' "$root/decomp/src/Game/MapObj/PlantGroup.cpp" > "$out/block.inc"
common=(-g -O1 -DTARGET_PC=1 -DVERSION=0 -fno-strict-aliasing -w -fms-extensions -fshort-wchar -fsigned-char -Wno-c++11-narrowing -Wno-microsoft-template -Wno-invalid-offsetof -fsanitize=address,undefined -fno-sanitize=vptr,alignment -fno-sanitize-recover=undefined
        -I"$root/platform/include" -I"$root/decomp/include" -I"$root/decomp/libs/JSystem/include" -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include" -I"$root/decomp/libs/RVLFaceLib/include")
cxx=(-std=gnu++17 -Wno-register -include string -include "$root/platform/include/port/compat.h")
for u in J3DShape J3DGD J3DShapeDraw; do "$CXX" "${cxx[@]}" "${common[@]}" -ffunction-sections -c "$root/decomp/src/JSystem/J3DGraphBase/$u.cpp" -o "$out/$u.o"; done
for u in GDBase GDGeometry; do "$CC" -x c -Wno-implicit-function-declaration "${common[@]}" -c "$root/decomp/src/RVL_SDK/gd/$u.c" -o "$out/$u.o"; done
"$CC" -x c -Wno-implicit-function-declaration "${common[@]}" -c "$root/platform/src/sdk/mtx.c" -o "$out/mtx.o"
"$CXX" "${cxx[@]}" "${common[@]}" -DPLANTMERGE_BLOCK="\"$out/block.inc\"" -c "$root/tests/plantmerge_test.cpp" -o "$out/test.o"
"$CXX" "${common[@]}" "$out"/*.o -Wl,--gc-sections -Wl,--allow-multiple-definition -Wl,--warn-unresolved-symbols -no-pie -lm -o "$out/t"
export ASAN_OPTIONS=detect_leaks=0:alloc_dealloc_mismatch=0
"$out/t"
PLANTMERGE_NEG=1 "$out/t"
