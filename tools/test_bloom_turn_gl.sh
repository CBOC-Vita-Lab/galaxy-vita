#!/usr/bin/env bash
# GXV_BLOOM_TURN (port/bloom_turn.h): the simple bloom's kept glow while the camera turns 1-2 degrees a game turn, through the production bloom, front end and back end
# (the harness of tools/test_vgx_tilesave_gl.sh) on Mesa.     tools/test_bloom_turn_gl.sh [out-dir]     env: KHR_INCLUDE
# Checks: the switch off = as before; on, a turning camera gets one chain in two pictures with the scenes of a reuse picture; over the limit every picture makes its
# glow; and the glow's place is no worse than the rule before allows (1 degree a turn, not moved), for a far source and for one the camera goes round.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
clang++ -std=c++20 -O1 -I"$root/platform/include" "$root/tests/bloom_turn_test.cpp" -o "$out/turn" && "$out/turn"
TS_BUILD_ONLY=1 "$root/tools/test_vgx_tilesave_gl.sh" "$out"
fail=0
run() { # run <tag> env...
  local tag=$1; shift
  rm -rf "$out/d-$tag"; mkdir -p "$out/d-$tag"
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_AUTOQ=0 BF_FRAMES=6 BF_RW=960 BF_RH=544 BF_SIMPLE=1 BF_ONE=14 GXV_BLOOM_FAST=1 GXV_BLOOM_FOLD=4 GXV_TILESAVE=1 GXV_ATLAS_NOCHAIN=1 \
    PETARI_BLOOM_HALFRATE=1 "$@" BF_DUMPDIR="$out/d-$tag" "$out/tilesave_gl" > "$out/d-$tag/log" 2>&1 || { echo "FAILED: run $tag"; tail -3 "$out/d-$tag/log"; fail=1; }
}
scenes() { grep -E '^frame[3-6] ' "$out/d-$1/log" | sed -E 's/.* scenes=([0-9]+).*/\1/' | tr '\n' ' '; }
pics() { grep -E '^frame[0-9]+ ' "$out/d-$1/log" | sed -E 's/ scenes=.*//'; }
run still0; run still1 GXV_BLOOM_TURN=1
[[ -n "$(pics still0)" && "$(pics still0)" == "$(pics still1)" ]] && echo "ok   camera not turning hard: identical pictures" || { echo "FAILED: still camera: pictures differ"; fail=1; }
for t in 1 2; do for ax in YAW PITCH; do
  for o in 0 4 8 12; do  # (four places on the glow's 16 pixel grid: its 8 taps weigh a source differently at each)
    T="BF_TURNS=$t BF_OFF=$o"
    run lf$t$ax-$o $T BF_FAR=1 BF_$ax=0.99 BF_HARD=1; run lr$t$ax-$o $T BF_FAR=1 BF_$ax=0.99      # (the rule before, just under its limit: fresh / kept)
    for far in "" BF_FAR=1; do
      k=$t$ax${far:+f}-$o
      run f$k $T $far BF_$ax=1.9 BF_HARD=1; run m$k $T $far BF_$ax=1.9 BF_HARD=1 GXV_BLOOM_TURN=1   # (1.9 degrees a turn: fresh / kept and moved)
      run u$k $T $far BF_$ax=1.9                                                                    # (kept, not moved: what the move is for)
    done
  done
  read -r a b <<< "$(scenes f$t$ax-0 | awk '{print $1+$2+$3+$4}') $(scenes m$t$ax-0 | awk '{print $1+$2+$3+$4}')"
  [[ $b -lt $a ]] && echo "ok   $ax 1.9 degrees x$t: scenes in 4 pictures $a -> $b ($(scenes m$t$ax-0))" || { echo "FAILED: $ax x$t: scenes $a -> $b"; fail=1; }
  python3 -I - "$out" "$t$ax" <<'PY' || fail=1
import glob, sys
import numpy as np
out, k = sys.argv[1:]
def pics(t):
    fs = sorted(glob.glob(f'{out}/d-{t}/f*.rgba'))[2:]
    assert len(fs) == 4, t
    return [np.fromfile(f, np.uint8).reshape(544, 960, 4)[:, :, :3].astype(int) for f in fs]
def err(a, b):  # over the four places: the largest difference, the mean over the pictures of the summed difference
    d = [np.abs(x - y) for o in (0, 4, 8, 12) for x, y in zip(pics(f'{a}-{o}'), pics(f'{b}-{o}'))]
    return max(int(x.max()) for x in d), sum(float(x.sum()) for x in d) / len(d)
lim, bad = err('lf' + k, 'lr' + k), 0
for far in ('', 'f'):
    m, u = err('f' + k + far, 'm' + k + far), err('f' + k + far, 'u' + k + far)
    ok = m[0] <= lim[0] * 1.15 and m[1] <= lim[1] * 1.10
    print(('ok   ' if ok else 'FAILED: ') + f'{k[0]} turn(s) {k[1:]}, {"far source" if far else "source at the pivot"}: kept and moved {m[0]} levels, sum {m[1]:.0f}; '
          f'kept, not moved {u[0]}, {u[1]:.0f}; the rule before at 0.99 degrees {lim[0]}, {lim[1]:.0f}')
    bad |= not ok
sys.exit(bad)
PY
done; done
run ov0 BF_YAW=2.2 BF_HARD=1; run ov1 BF_YAW=2.2 BF_HARD=1 GXV_BLOOM_TURN=1
[[ "$(pics ov0)" == "$(pics ov1)" && "$(scenes ov0)" == "$(scenes ov1)" ]] && echo "ok   2.2 degrees a turn: every picture makes its glow, as before" || { echo "FAILED: over the limit"; fail=1; }
[[ $fail == 0 ]] && echo "PASSED" || { echo "FAILURES"; exit 1; }
