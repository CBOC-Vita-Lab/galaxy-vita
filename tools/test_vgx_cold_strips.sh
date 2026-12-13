#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -z ${OUT:-} ]]; then
  out=$(mktemp -d)
  trap 'rm -rf "$out"' EXIT
else
  out=$OUT
fi
mkdir -p "$out"
src=platform/vgx/src
flags=(-O2)
if [[ ${SAN:-0} == 1 ]]; then
  flags=(-O1 -DVGX_NATIVE_HOST_HEAP -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
  if [[ $(uname -s) == Darwin ]]; then flags+=(-Wl,-undefined,dynamic_lookup); fi
fi
"${CXX:-clang++}" -std=c++17 "${flags[@]}" -g -include tests/vgx_drawmemo_host_compat.h -I"$src" -Iplatform/include -Iplatform/vgx/third_party -pthread \
    tests/vgx_cold_strips.cpp tests/vgx_drawmemo_link_stubs.cpp "$src"/vgx_{state,draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,stats,backend_null,texcomp}.cpp -o "$out/test"
export GXV_DLCACHE=1 GXV_STATICBUF=1 GXV_SOFTXFORM=32 GXV_FOLDREGS=0 GXV_DYNCULL=1 GXV_RETAINED=1 GXV_ATLAS=0 GXV_RIGIDMERGE=1 GXV_DECODE_X4=1
for split in 0 1 2; do
  for abs in 0 1; do
    for mode in visible mixed clipped skin alpha zero constant untracked hud; do
      bounds=1
      if [[ $mode == untracked ]]; then bounds=0; fi
      f="$out/$split-$abs-$mode"
      for on in 0 1; do
        GXV_DLCACHE_BOUNDS_GUARD=1 GXV_DECODE_X4=$on GXV_SHADOWFILL_BOUNDS=$bounds GXV_SHADOW_RECT=0 GXV_FIX_DSTA=1 \
          GXV_ABSIDX=$abs GXV_SPLIT=$split GXV_DL_STRIP_RUN=$on "$out/test" "$mode" > "$f-$on.out" 2> "$f-$on.err"
        if grep -E "MISMATCH|[1-9][0-9]* frames with mismatches|[1-9][0-9]* differ" "$f-$on.err"; then exit 1; fi
        if [[ $split == 2 ]]; then grep -q '0 frames with mismatches' "$f-$on.err"; fi
      done
      diff -u "$f-0.out" "$f-1.out"
      if [[ $mode == visible || $mode == clipped || $mode == mixed || $mode == zero || $mode == untracked ]]; then
        grep -Eq 'grouped [1-9][0-9]* in [1-9]' "$f-1.err" || { echo "No cold batch: $f"; exit 1; }
      elif grep -Eq 'grouped [1-9]' "$f-1.err"; then echo "Unexpected cold batch: $f"; exit 1; fi
    done
  done
done
echo "PASS: 54 cold strip pairs (winding, state, culling, alpha bounds, absolute/relative, split 0/1/2, negative controls)"
