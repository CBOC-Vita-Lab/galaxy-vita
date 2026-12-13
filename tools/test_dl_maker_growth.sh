#!/usr/bin/env bash
# Bee Mushroom crash, the material-count half: tests/dl_maker_growth.cpp with the real DisplayListMaker.cpp, MaterialAnmBuffer.cpp and
# J3DPacket.cpp under AddressSanitizer. The last step is the negative control: the same test against the files as they were before the
# fix (git HEAD of the first fix commit's parent, or OLD_REV=<rev>); it must fail.   CXX=g++ bash tools/test_dl_maker_growth.sh
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-$(mktemp -d)}
CXX=${CXX:-clang++}
CC=${CC:-clang}
build() {  # build <srcroot> <outdir> [extra defs]
    local src=$1 o=$2; shift 2
    mkdir -p "$o"
    local common=(-g -O1 -Wno-register -DTARGET_PC=1 -fno-strict-aliasing -w -fsanitize=address -fno-omit-frame-pointer -ffunction-sections -fdata-sections -include stdint.h
        -include "$root/tests/glibc_fabs_shim.h" -I"$src/platform/include" -I"$src/decomp/libs/JSystem/include"
        -I"$src/decomp/libs/RVL_SDK/include" -I"$src/decomp/libs/nw4r/include" -I"$src/decomp/include" "$@")
    "$CC" -x c -Wno-implicit-function-declaration "${common[@]}" -c "$src/decomp/src/RVL_SDK/gd/GDBase.c" -o "$o/gdbase.o"
    for f in JSystem/J3DGraphBase/J3DPacket Game/LiveActor/DisplayListMaker Game/Animation/MaterialAnmBuffer; do
        # (the host libstdc++ has no std::mem_fun: the game's own adaptors, platform/include/port/msl_ext.hpp)
        "$CXX" -std=c++20 -fms-extensions -include cfloat -include "$src/platform/include/port/msl_ext.hpp" "${common[@]}" \
            -c "$src/decomp/src/$f.cpp" -o "$o/$(basename "$f").o"
    done
    "$CXX" -std=c++20 -fms-extensions -include cfloat -include "$src/platform/include/port/msl_ext.hpp" "${common[@]}" "$root/tests/dl_maker_growth.cpp" \
        "$o"/J3DPacket.o "$o"/DisplayListMaker.o "$o"/MaterialAnmBuffer.o "$o"/gdbase.o \
        -fsanitize=address ${ASAN_LINK:--fno-sanitize-link-runtime -l:libasan.so.8} -Wl,--gc-sections -o "$o/dl_maker_growth"
}
build "$root" "$out/new"
for c in exact anmbuf retarget regrow worker; do
    ASAN_OPTIONS=detect_leaks=0 "$out/new/dl_maker_growth" "$c" | tail -1
done
if [ -n "${OLD_REV:-}" ] || git -C "$root" rev-parse --verify -q "${OLD_REV:-HEAD}~0" >/dev/null; then
    old=$out/oldsrc
    mkdir -p "$old"
    rev=${OLD_REV:-}
    if [ -z "$rev" ]; then rev=$(git -C "$root" log --format=%H -n1 --diff-filter=M -- decomp/src/Game/Animation/MaterialAnmBuffer.cpp | head -1)~1; fi
    git -C "$root" archive "$rev" decomp/src decomp/include decomp/libs platform/include | tar -x -C "$old"
    build "$old" "$out/old" -DOLD_CODE=1
    fail=0
    for c in anmbuf retarget regrow; do
        if ASAN_OPTIONS=detect_leaks=0 "$out/old/dl_maker_growth" "$c" > "$out/old_$c.txt" 2>&1; then
            echo "negative control $c: the old code PASSED (it must not)"; fail=1
        else
            echo "negative control $c: fails on the old code as it must: $(grep -m1 -o 'Assertion.*\|heap-buffer-overflow.*' "$out/old_$c.txt" | head -1)"
        fi
    done
    exit $fail
fi
