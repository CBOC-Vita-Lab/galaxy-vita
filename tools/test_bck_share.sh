#!/usr/bin/env bash
# GXV_BCK_SHARE host proof (anim312): tests/bck_share.cpp. The game's own J3DAnimation.cpp (J3DAnmTransformKey::calcTransform through
# port/bck_share.h) against calcTransformRaw, byte for byte, in modes 0, 1 and 2; then the negative control NEG_EPOCH, which must fail.
# The game unit needs the game's dialect (clang++ as the game build). Run with: bash tools/test_bck_share.sh [rounds] [seed]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/bck-share.XXXXXX")
trap 'rm -rf "$out"' EXIT
D=$root/decomp
rounds=${1:-200}
seed=${2:-12345}
GAMECXX=${GAMECXX:-clang++}
flags=(-std=gnu++17 -O1 -g -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions
       -fno-exceptions -fno-rtti -ffp-contract=on -w -Wno-register -include string -include "$root/platform/include/port/compat.h"
       -I"$root/platform/include" -I"$D/include" -I"$D/libs/JSystem/include" -I"$D/libs/RVL_SDK/include" -I"$D/libs/nw4r/include")
build() {
    local name=$1
    shift
    mkdir -p "$out/$name"
    "$GAMECXX" "${flags[@]}" "$@" -c "$D/src/JSystem/J3DGraphAnimator/J3DAnimation.cpp" -o "$out/$name/anim.o"
    "$GAMECXX" "${flags[@]}" "$@" -c "$root/tests/bck_share.cpp" -o "$out/$name/test.o"
    "${CXX:-g++}" -pthread "$out/$name/anim.o" "$out/$name/test.o" -Wl,--unresolved-symbols=ignore-all -o "$out/$name/run"
}
build main
for m in 0 1 2; do
    GXV_BCK_SHARE=$m "$out/main/run" "$rounds" "$seed"
    GXV_BCK_SHARE=$m "$out/main/run" "$rounds" $((seed + 1))
done
build neg -DNEG_EPOCH
if GXV_BCK_SHARE=1 "$out/neg/run" 60 "$seed" > "$out/neg/log" 2>&1; then
    echo "negative control NEG_EPOCH PASSED: the test cannot see a stale answer"
    exit 1
fi
echo "== negative control NEG_EPOCH: fails, as it must ($(grep -m1 -oE 'mismatches: .*|differs' "$out/neg/log"))"
echo "bck_share: PASS"
