#!/usr/bin/env bash
# GXV_J3D_MATMERGE / GXV_J3D_MERGEHEAP on the host: tests/draw_matmerge.cpp with the production draw buffers and list objects. Passes when
#   - with solid scene heaps (the console's) GXV_J3D_MERGEHEAP=0 (default) merges nothing (3.2.4) and =1 does, in fewer list calls;
#   - the BP / XF registers at every shape, read one picture behind, are those of GXV_J3D_MATMERGE=0 in every setting;
#   - a first packet left out of the picture brings no differed list with it, and versions that wrap change nothing;
#   - without room in the heap nothing is merged; 2 finds no list changed under an unchanged version, and finds one that is (negative control).
#   bash tools/test_draw_matmerge.sh [pictures] [seeds]       (OUT: build directory, default a temporary one)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
frames=${1:-400}
seeds=${2:-"1 2 3"}
out=${OUT:-$(mktemp -d)}
CXX=${CXX:-clang++}
CC=${CC:-clang}
units=(JSystem/J3DGraphBase/J3DShape JSystem/J3DGraphBase/J3DShapeMtx JSystem/J3DGraphBase/J3DShapeDraw JSystem/J3DGraphBase/J3DPacket
       JSystem/J3DGraphBase/J3DGD JSystem/J3DGraphBase/J3DTransform JSystem/J3DGraphBase/J3DStruct JSystem/J3DGraphBase/J3DMaterial
       JSystem/J3DGraphBase/J3DMatBlock JSystem/J3DGraphBase/J3DTevs JSystem/JMath/JMATrigonometric Game/System/DrawBuffer Game/LiveActor/ActorLightCtrl)
common=(-g -O1 -Wno-register -DTARGET_PC=1 -fno-strict-aliasing -w -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize=vptr,alignment
        -fno-sanitize-recover=undefined -include stdint.h -include "$root/tests/glibc_fabs_shim.h" -I"$root/platform/include"
        -I"$root/decomp/libs/JSystem/include" -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include"
        -I"$root/decomp/libs/RVLFaceLib/include" -I"$root/decomp/include")
cxx=(-std=c++20 -fms-extensions -include cfloat -include "$root/platform/include/port/msl_ext.hpp")
objs=()
for u in "${units[@]}"; do
    o="$out/$(basename "$u").o"
    "$CXX" "${cxx[@]}" "${common[@]}" -c "$root/decomp/src/$u.cpp" -o "$o"
    objs+=("$o")
done
"$CC" -x c -Wno-implicit-function-declaration "${common[@]}" -c "$root/decomp/src/RVL_SDK/gd/GDBase.c" -o "$out/gdbase.o"
"$CC" -x c -Wno-implicit-function-declaration "${common[@]}" -c "$root/platform/src/sdk/mtx.c" -o "$out/mtx.o"
"$CXX" "${cxx[@]}" "${common[@]}" -c "$root/tests/draw_matmerge.cpp" -o "$out/test.o"
RTLINK=""
if ! echo 'int main(){}' | "$CXX" -x c++ -fsanitize=address - -o "$out/rt-probe" 2>/dev/null; then
    RTLINK="-fno-sanitize-link-runtime -l:libasan.so.8 -l:libubsan.so.1"
fi
"$CXX" "${common[@]}" "$out/test.o" "${objs[@]}" "$out/gdbase.o" "$out/mtx.o" -pthread -lm $RTLINK -o "$out/draw_matmerge"
export ASAN_OPTIONS=detect_leaks=0:verify_asan_link_order=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
fail=0
run() {  # $1 name, $2 seed, then the environment
    local name=$1 seed=$2; shift 2
    env "$@" "$out/draw_matmerge" "$frames" "$seed" > "$out/$name.txt" 2> "$out/$name.err" || { echo "FAIL: $name seed $seed: $(tail -3 "$out/$name.err")"; fail=1; }
}
num() { grep "^matmerge:" "$out/$1.err" | sed "s/.* $2 \([0-9]*\).*/\1/"; }
want() {  # $1 name, $2 field, $3 test, $4 value
    local v; v=$(num "$1" "$2")
    [ "$v" "$3" "$4" ] || { echo "FAIL: seed $seed $1: $2 is $v, not $3 $4"; fail=1; }
}
equal() { cmp -s "$out/off.txt" "$out/$1.txt" || { echo "FAIL: seed $seed $1: the registers at a shape differ from GXV_J3D_MATMERGE=0's"; diff "$out/off.txt" "$out/$1.txt" | head -2; fail=1; }; }
for seed in $seeds; do
    for skip in 1 0; do
        export GXV_J3D_DIFFSKIP=$skip
        run off "$seed" GXV_J3D_MATMERGE=0
        run was324 "$seed" GXV_J3D_MATMERGE=1;  equal was324;  want was324 merged -eq 0;  want was324 made -eq 0
        run on "$seed" GXV_J3D_MATMERGE=1 GXV_J3D_MERGEHEAP=1;                          equal on;      want on merged -gt 0;  want on firstout -gt 0;  want on calls -lt "$(num off calls)"
        run check "$seed" GXV_J3D_MATMERGE=2 GXV_J3D_MERGEHEAP=1;                       equal check;   want check merged -gt 0;   want check wrong -eq 0
        run wrap "$seed" GXV_J3D_MATMERGE=2 GXV_J3D_MERGEHEAP=1 T_VER=4294967290;        equal wrap;    want wrap merged -gt 0;    want wrap wrong -eq 0
        run full "$seed" GXV_J3D_MATMERGE=1 GXV_J3D_MERGEHEAP=1 T_FREE=2097152;          equal full;    want full merged -eq 0;    want full noroom -gt 0
        run exp "$seed" GXV_J3D_MATMERGE=1 GXV_J3D_MERGEHEAP=0 T_HEAP=exp; equal exp; want exp merged -gt 0
        for n in off was324 on check full; do echo "seed $seed DIFFSKIP=$skip $n: $(grep '^matmerge:' "$out/$n.err")"; done
        run off "$seed" GXV_J3D_MATMERGE=0 T_MUT=raw
        run stale "$seed" GXV_J3D_MATMERGE=1 GXV_J3D_MERGEHEAP=1 T_MUT=raw
        run found "$seed" GXV_J3D_MATMERGE=2 GXV_J3D_MERGEHEAP=1 T_MUT=raw; equal found; want found wrong -gt 0
        cmp -s "$out/off.txt" "$out/stale.txt" && { echo "FAIL: seed $seed: the negative control was not seen"; fail=1; }
    done
done
[ $fail = 0 ] && echo "test_draw_matmerge: PASS" || { echo "test_draw_matmerge: FAIL"; exit 1; }
