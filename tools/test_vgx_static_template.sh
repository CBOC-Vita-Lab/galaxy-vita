#!/usr/bin/env bash
# Run against the production frontend fixture built by test_vgx_drawmemo.sh.
set -euo pipefail
few=${1:?path to the few test binary}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for split in 0 1 2; do
  for pack in 0 1; do
    for memo in 0 1 2; do
      env FEW_RETAINED=1 FEW_S16=1 FEW_SCENE=73 FEW_SCENE_REUSE=1 FEW_LIGHT=3 FEW_FOG=7 \
        GXV_DRAW_MEMO=0 GXV_STATIC_MEMO=$memo GXV_VTXPACK=$pack GXV_SPLIT=$split \
        "$few" 180 7 > "$out/$memo.hash" 2> "$out/$memo.log"
      [[ -s "$out/$memo.hash" ]]
      if [[ $memo != 0 ]]; then
        cmp "$out/0.hash" "$out/$memo.hash"
        grep -Eq 'static-memo: .*hits=[1-9]' "$out/$memo.log"
        if grep -Eq 'static-memo: .*mismatches=[1-9]' "$out/$memo.log"; then exit 1; fi
        if [[ $memo == 2 ]]; then
          grep -Eq 'static-memo: .*checked=[1-9]' "$out/$memo.log"
          printf 'split=%s pack=%s ' "$split" "$pack"
          grep 'static-memo:' "$out/$memo.log" | tail -1
        fi
      fi
    done
  done
done
echo "PASS: static memo, moving matrices and replaced scenes: identical command streams"
