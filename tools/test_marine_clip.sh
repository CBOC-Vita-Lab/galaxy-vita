#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
dialect=gnu++17
if [[ $(uname -s) == Darwin ]]; then dialect=gnu++20; fi
flags=(-O2)
if [[ ${SAN:-0} == 1 ]]; then flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all); fi
"${CC:-clang}" "${flags[@]}" -Iplatform/include -Idecomp/libs/RVL_SDK/include -include stdint.h -include tests/glibc_fabs_shim.h -w -c platform/src/sdk/mtx.c -o "$out/mtx.o"
"${GAMECXX:-clang++}" "${flags[@]}" -std="$dialect" -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions \
  -fno-exceptions -fno-rtti -w -Wno-register -include string -include platform/include/port/compat.h \
  -Iplatform/include -Idecomp/include -Idecomp/libs/JSystem/include -Idecomp/libs/RVL_SDK/include -Idecomp/libs/nw4r/include \
  decomp/src/Game/Player/MarineSnow.cpp tests/marine_clip.cpp "$out/mtx.o" -o "$out/test"
for mode in 0 1 2; do
  GXV_MARINE_CULL=$mode "$out/test" >"$out/$mode.out" 2>"$out/$mode.err" || { tail "$out/$mode.err"; exit 1; }
  tail -3 "$out/$mode.err"
  if grep -Eq 'differ [1-9]' "$out/$mode.err"; then exit 1; fi
  if ((mode)); then
    grep -Eq "mode $mode .*outside [1-9].* empty cells [1-9]" "$out/$mode.err"
    diff -u "$out/0.out" "$out/$mode.out"
  fi
done
# GXV_MARINE_BATCH: the same quads, UVs and state in the same order, in fewer primitives; never above the CPU-transform limit.
for mode in 0 1 2; do
  for soft in 32 16 128; do
    GXV_MARINE_CULL=$mode GXV_MARINE_BATCH=1 GXV_SOFTXFORM=$soft "$out/test" >"$out/b.out" 2>"$out/b.err" || { tail "$out/b.err"; exit 1; }
    grep -q '^primitives batched' "$out/b.out"
    diff <(grep -v '^primitives\|^channels' "$out/0.out") <(grep -v '^primitives\|^channels' "$out/b.out")
    diff <(grep '^sent' "$out/$mode.err") <(grep '^sent' "$out/b.err")
    echo "batch: cull $mode, limit $soft: $(grep '^primitives' "$out/b.err") for $(grep '^sent' "$out/b.err")"
  done
done
GXV_MARINE_CULL=1 GXV_MARINE_BATCH=1 GXV_SOFTXFORM=4 "$out/test" 2>/dev/null | grep -q '^primitives single'
# GXV_MARINE_FOLD: the same quads, UVs and matrix / colour state, every quad with no colour channel, one channel again afterwards.
for mode in 0 1; do
  GXV_MARINE_CULL=$mode GXV_MARINE_FOLD=1 GXV_MARINE_BATCH=$mode "$out/test" >"$out/f.out" 2>"$out/f.err" || { tail "$out/f.err"; exit 1; }
  grep -q '^channels none' "$out/f.out"
  diff <(grep -v '^primitives\|^channels' "$out/0.out") <(grep -v '^primitives\|^channels' "$out/f.out")
done
GXV_MARINE_CULL=0 GXV_MARINE_FOLD=1 GXV_DRAWPIPE=1 "$out/test" 2>/dev/null | grep -q '^channels one'
GXV_MARINE_CULL=0 GXV_MARINE_BATCH=1 GXV_DRAWPIPE=1 "$out/test" 2>/dev/null | grep -q '^primitives single'
GXV_OVERSCAN=1 GXV_MARINE_CULL=1 "$out/test" >"$out/wide.out" 2>"$out/wide.err"
diff -u <(grep -v '^primitives' "$out/0.err") <(grep -v '^primitives' "$out/wide.err")
diff -u "$out/0.out" "$out/wide.out"
echo "Marine snow: 400 poses, visible quads, UVs and final state match (culled, batched)"
