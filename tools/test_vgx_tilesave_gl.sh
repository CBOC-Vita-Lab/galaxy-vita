#!/usr/bin/env bash
# GXV_TILESAVE (gpu-beach): the simple bloom's corner save / put-back left out when the chain's pass is offscreen, through the PRODUCTION code
# (decomp BloomEffectSimple.cpp / ImageEffectLocalUtil.cpp, the console's GX library, the vgx front end and the GLES back end on Mesa: the harness of
# tools/test_vgx_bloomfold.sh, tests/bloom_fast_gl_{game,main,gx}.*).
#   tools/test_vgx_tilesave_gl.sh [out-dir]      env: KHR_INCLUDE (/work/khr/include), TS_BUILD_ONLY=1
# Checks, for the simple bloom at GXV_BLOOM_FOLD 1 / 2 / 3 and GXV_BLOOM_FAST=1, at 960x544, 720x404 and 608x346:
#   GXV_TILESAVE=0 and =2 (count only): pictures and scene counts as without the switch; =1: IDENTICAL pictures, one texture scene and one copy fewer in
#   every eligible chain picture, except the initial target setup; with PETARI_BLOOM_HALFRATE the reuse pictures are untouched;
#   the normal bloom (no marked copy) is untouched; the original chain (GXV_BLOOM_FAST=0 GXV_BLOOM_FOLD=0: the tile is drawn in the EFB) is refused.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
khr=${KHR_INCLUDE:-/work/khr/include}
src="$root/platform/vgx/src"
W="-w -Wno-register"
CW="-w -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types"
GINC=(-DNDEBUG=1 -DTARGET_PC=1 -DVERSION=0 -I"$root/vita/include" -I"$root/platform/include" -I"$root/decomp/include" -I"$root/decomp/libs/JSystem/include"
      -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include" -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions -ffunction-sections
      -fdata-sections -include "$root/vita/include/vita_source_prelude.h" -include "$root/platform/include/port/compat.h" -fno-pie)
CC=${CC:-clang}; CXX=${CXX:-clang++}
build() { # build <objdir> <exe>
  local o=$1 exe=$2
  mkdir -p "$o" "$out/gx" "$out/vgx"
  local objs=()
  for u in GXAttr GXBump GXDisplayList GXFrameBuf GXGeometry GXInit GXLight GXMisc GXPixel GXTev GXTexture GXTransform; do
    [[ -f "$out/gx/$u.o" ]] || nice "$CC" -std=gnu11 -O1 -c "${GINC[@]}" $CW "$root/decomp/src/RVL_SDK/gx/$u.c" -o "$out/gx/$u.o"
    objs+=("$out/gx/$u.o")
  done
  [[ -f "$out/gx/mtx.o" ]] || nice "$CC" -std=gnu11 -O1 -c "${GINC[@]}" $CW "$root/platform/src/sdk/mtx.c" -o "$out/gx/mtx.o"
  objs+=("$out/gx/mtx.o")
  [[ -f "$out/gx/gxcap.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" -DPORT_PLATFORM_CODE=1 -DPORT_GX_VGX_ONLY=1 -DPORT_RUNTIME_DIAGNOSTICS=1 -DPORT_LOGGING=1 -I"$root/platform/src/gx" -Wno-register -w -include string -include vector "$root/platform/src/gx/gx_capture.cpp" -o "$out/gx/gxcap.o"
  objs+=("$out/gx/gxcap.o")
  [[ -f "$out/gx/stub.o" ]] || nice "$CC" -std=gnu11 -O1 -c "${GINC[@]}" $CW "$root/tests/bloom_fast_gl_gx.c" -o "$out/gx/stub.o"
  [[ -f "$out/gx/jma.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W "$root/decomp/src/JSystem/JMath/JMATrigonometric.cpp" -o "$out/gx/jma.o"
  [[ -f "$out/gx/cfn.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W "$root/decomp/src/Game/Screen/CopyFilterNegater.cpp" -o "$out/gx/cfn.o"
  objs+=("$out/gx/stub.o" "$out/gx/jma.o" "$out/gx/cfn.o")
  [[ -f "$o/bloom.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W -I"$root/decomp/include" "$root/decomp/src/Game/Screen/BloomEffect.cpp" -o "$o/bloom.o"
  [[ -f "$o/ieu.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W "$root/decomp/src/Game/Screen/ImageEffectLocalUtil.cpp" -o "$o/ieu.o"
  [[ -f "$o/simple.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W "$root/decomp/src/Game/Screen/BloomEffectSimple.cpp" -o "$o/simple.o"
  [[ -f "$o/game.o" ]] || nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W "$root/tests/bloom_fast_gl_game.cpp" -o "$o/game.o"
  for u in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq vgx_texcomp; do
    [[ -f "$src/$u.cpp" ]] || continue
    [[ -f "$out/vgx/$u.o" ]] || nice "$CXX" -std=c++20 -O1 -g0 -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$src/$u.cpp" -o "$out/vgx/$u.o"
    objs+=("$out/vgx/$u.o")
  done
  [[ -f "$out/vgx/host.o" ]] || nice "$CXX" -std=c++20 -O1 -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$root/platform/vgx/host/vgx_host_egl.cpp" -o "$out/vgx/host.o"
  [[ -f "$o/main.o" ]] || nice "$CXX" -std=c++20 -O1 -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$root/tests/bloom_fast_gl_main.cpp" -o "$o/main.o"
  "$CXX" -no-pie "$o/main.o" "$o/game.o" "$o/bloom.o" "$o/ieu.o" "$o/simple.o" "${objs[@]}" "$out/vgx/host.o" -Wl,--gc-sections -Wl,--allow-multiple-definition -lEGL -lGLESv2 -pthread -lm -o "$exe"
}
export CPLUS_INCLUDE_PATH="$root/platform/include${CPLUS_INCLUDE_PATH:+:$CPLUS_INCLUDE_PATH}"
build "$out/new" "$out/tilesave_gl"
echo "built $out/tilesave_gl"
[[ "${TS_BUILD_ONLY:-0}" == 1 ]] && exit 0
fail=0
run() { # run <tag> env...
  local tag=$1; shift
  rm -rf "$out/d-$tag"; mkdir -p "$out/d-$tag"
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_AUTOQ=0 BF_FRAMES=${TS_FRAMES:-6} GXV_BLOOM_FAST=1 GXV_ATLAS_NOCHAIN=1 GXV_TILESAVE_LOG=1 "$@" BF_DUMPDIR="$out/d-$tag" "$out/tilesave_gl" > "$out/d-$tag/log" 2> "$out/d-$tag/err" ||
    { echo "FAILED: run $tag"; grep -hE "FAIL" "$out/d-$tag/log" "$out/d-$tag/log" "$out/d-$tag/err" | head -3; fail=1; }
}
field() { grep -E "^frame$2 " "$out/d-$1/log" | sed -E "s/.* $3=([0-9]+).*/\1/"; }
pics() { grep -E '^frame[0-9]+ ' "$out/d-$1/log" | sed -E 's/ scenes=.*//'; }
lines() { cat "$out/d-$1/log" "$out/d-$1/err" | grep -c "tilesave: GXV_TILESAVE=$2: 1 pictures with a marked save, 1 saves, 1 $3" || true; }  # (the vgx lines go to stderr here: no port_log_summary)
frames=${TS_FRAMES:-6}
for size in "960 544" "720 404" "896 512" "848 480"; do
  set -- $size; W=$1; H=$2; S="BF_RW=$W BF_RH=$H BF_SIMPLE=1"
  for chain in "GXV_BLOOM_FOLD=2" "GXV_BLOOM_FOLD=3" "GXV_BLOOM_FOLD=1" "GXV_BLOOM_FOLD=0"; do
    t=${W}-${chain##*=}
    run a$t $S $chain GXV_TILESAVE=0
    run b$t $S $chain GXV_TILESAVE=1
    run c$t $S $chain GXV_TILESAVE=2
    [[ -n "$(pics a$t)" ]] || { echo "FAILED: ${W}x$H $chain: no pictures"; fail=1; continue; }
    [[ "$(pics a$t)" == "$(pics b$t)" ]] && echo "ok   ${W}x$H $chain: GXV_TILESAVE=1 pictures identical to =0 ($frames pictures)" || { echo "FAILED: ${W}x$H $chain: pictures differ with GXV_TILESAVE=1"; (diff <(pics a$t) <(pics b$t) || true) | head -4; fail=1; }
    [[ "$(pics a$t)" == "$(pics c$t)" ]] || { echo "FAILED: ${W}x$H $chain: pictures differ with GXV_TILESAVE=2"; fail=1; }
    for f in 2 3 4; do
      sa=$(field a$t $f scenes); sb=$(field b$t $f scenes); sc=$(field c$t $f scenes); ca=$(field a$t $f copy); cb=$(field b$t $f copy); ea=$(field a$t $f efb); eb=$(field b$t $f efb)
      [[ $sb == $((sa - 1)) && $cb == $((ca - 1)) && $eb == $ea ]] || { echo "FAILED: ${W}x$H $chain frame $f: scenes $sa -> $sb, copy scenes $ca -> $cb, EFB $ea -> $eb (expected one copy scene fewer, the same EFB scenes)"; fail=1; }
      [[ $sc == $sa ]] || { echo "FAILED: ${W}x$H $chain frame $f: =2 changed the scenes ($sa -> $sc)"; fail=1; }
    done
    nb=$(lines b$t 1 "left out"); nc=$(lines c$t 2 "would be left out")
    [[ $nb == $((frames-1)) && $nc == $((frames-1)) ]] || { echo "FAILED: ${W}x$H $chain: tilesave lines: =1 $nb, =2 $nc of $frames pictures"; fail=1; }
    [[ $(field a$t 1 scenes) == $(field b$t 1 scenes) && $(field a$t 1 copy) == $(field b$t 1 copy) ]] ||
      { echo "FAILED: first target change did not keep the copy"; fail=1; }
    grep -q "tilesave: GXV_TILESAVE=1: first tile save left out" "$out/d-b$t/log" "$out/d-b$t/err" || { echo "FAILED: ${W}x$H $chain: no 'first tile save left out' line"; fail=1; }
    if grep -h "tilesave:" "$out/d-b$t/log" "$out/d-b$t/err" "$out/d-c$t/log" "$out/d-c$t/err" | grep -v "stale reads 0 (must be 0)" | grep -v "first tile save" | grep -q .; then echo "FAILED: ${W}x$H $chain: a stale read or a kept save"; fail=1; fi
    ! grep -qh "tilesave" "$out/d-a$t/log" "$out/d-a$t/err" || { echo "FAILED: ${W}x$H $chain: a tilesave line with the switch off"; fail=1; }
    echo "     ${W}x$H $chain: scenes a picture $(field a$t 3 scenes) -> $(field b$t 3 scenes) (EFB $(field b$t 3 efb), copy scenes $(field a$t 3 copy) -> $(field b$t 3 copy))"
  done
done
G="BF_RW=960 BF_RH=544 BF_SIMPLE=1 GXV_BLOOM_FOLD=3"
# Switch MSAA on after one steady single-sampled frame, then off again.
# The optimization must follow this frame's actual target on both edges.
M="GXV_AUTOQ=1 GXV_AUTOQ_START=6 GXV_AUTOQ_MIN=6 GXV_AUTOQ_MAX=7 GXV_AUTOQ_MSAA=1 BF_SWITCH_SAMPLES=1"
run ms0 $G $M GXV_TILESAVE=0
run ms1 $G $M GXV_TILESAVE=1
[[ -n "$(pics ms0)" && "$(pics ms0)" == "$(pics ms1)" ]] || { echo "FAILED: sample change affected pixels"; fail=1; }
for f in 1 2 3 4 5 6; do
  kept=1
  if [[ $f == 2 || $f -ge 5 ]]; then kept=0; fi
  before=$(field ms0 $f copy); after=$(field ms1 $f copy)
  [[ -n "$before" && -n "$after" && $after == $((before-1+kept)) ]] ||
    { echo "FAILED: wrong decision on sample change $f: $before -> $after"; fail=1; }
done
# A fractional quarter-tile resamples the original, so the renderer must keep the copy.
run o0 BF_RW=608 BF_RH=346 BF_SIMPLE=1 GXV_BLOOM_FOLD=3 GXV_TILESAVE=0; run o1 BF_RW=608 BF_RH=346 BF_SIMPLE=1 GXV_BLOOM_FOLD=3 GXV_TILESAVE=1
[[ -n "$(pics o0)" && "$(pics o0)" == "$(pics o1)" && "$(field o0 3 scenes)" == "$(field o1 3 scenes)" ]] &&
  echo "ok   608x346: fractional tile kept, identical pictures and scene counts" ||
  { echo "FAILED: fractional tile should never be dropped"; fail=1; }
# PETARI_BLOOM_HALFRATE: the reuse pictures have no save and are untouched; the chain pictures lose the scene
run h0 $G PETARI_BLOOM_HALFRATE=1 GXV_TILESAVE=0; run h1 $G PETARI_BLOOM_HALFRATE=1 GXV_TILESAVE=1
[[ "$(pics h0)" == "$(pics h1)" ]] && echo "ok   PETARI_BLOOM_HALFRATE=1: identical pictures" || { echo "FAILED: HALFRATE: pictures differ"; fail=1; }
a=0; b=0; for f in $(seq 1 $frames); do a=$((a + $(field h0 $f scenes))); b=$((b + $(field h1 $f scenes))); done
[[ $b -lt $a ]] && echo "     PETARI_BLOOM_HALFRATE=1: scenes over $frames pictures $a -> $b" || { echo "FAILED: HALFRATE: no scene fewer ($a -> $b)"; fail=1; }
grep -h "tilesave:" "$out/d-h1/log" "$out/d-h1/err" | grep -v "first tile save" | grep -v "stale reads 0 (must be 0)" | grep -q . && { echo "FAILED: HALFRATE: a stale read"; fail=1; }
# the passes not isolated (GXV_PASSISO=0): the chain is drawn in the EFB's tile, the save is needed and kept ("tile drawn into")
run p0 $G GXV_PASSISO=0 GXV_TILESAVE=0; run p1 $G GXV_PASSISO=0 GXV_TILESAVE=1
[[ "$(pics p0)" == "$(pics p1)" && "$(field p0 3 scenes)" == "$(field p1 3 scenes)" ]] && echo "ok   GXV_PASSISO=0 (chain drawn in the EFB): the save is kept, identical pictures and scenes ($(field p1 3 scenes))" || { echo "FAILED: GXV_PASSISO=0: pictures or scenes differ"; fail=1; }
grep -q "0 left out with their put-back .* kept: tile drawn into 1" "$out/d-p1/log" "$out/d-p1/err" || { echo "FAILED: GXV_PASSISO=0: expected 'kept: tile drawn into'"; grep -h tilesave "$out/d-p1/log" "$out/d-p1/err" | head -2; fail=1; }
# the fast chain without the fold (GXV_BLOOM_FAST=1 GXV_BLOOM_FOLD=0 is in the loop above); the original chain (GXV_BLOOM_FAST=0): not marked, untouched
run q0 BF_RW=960 BF_RH=544 BF_SIMPLE=1 GXV_BLOOM_FOLD=0 GXV_BLOOM_FAST=0 GXV_TILESAVE=0; run q1 BF_RW=960 BF_RH=544 BF_SIMPLE=1 GXV_BLOOM_FOLD=0 GXV_BLOOM_FAST=0 GXV_TILESAVE=1
[[ "$(pics q0)" == "$(pics q1)" && "$(field q0 3 scenes)" == "$(field q1 3 scenes)" ]] && echo "ok   the original chain (GXV_BLOOM_FAST=0): untouched" || { echo "FAILED: original chain: pictures or scenes differ"; fail=1; }
# the normal bloom (no tile save): untouched, no line
run n0 BF_RW=960 BF_RH=544 GXV_BLOOM_FOLD=3 GXV_TILESAVE=0; run n1 BF_RW=960 BF_RH=544 GXV_BLOOM_FOLD=3 GXV_TILESAVE=1
[[ "$(pics n0)" == "$(pics n1)" && "$(field n0 3 scenes)" == "$(field n1 3 scenes)" ]] && echo "ok   the normal bloom: untouched" || { echo "FAILED: normal bloom: pictures or scenes differ"; fail=1; }
! grep -q "tilesave" "$out/d-n1/log" "$out/d-n1/err" || { echo "FAILED: normal bloom: a tilesave line"; fail=1; }
# the front-end split (the console's finishing thread) on
run s0 $G GXV_SPLIT=1 GXV_TILESAVE=0; run s1 $G GXV_SPLIT=1 GXV_TILESAVE=1
[[ "$(pics s0)" == "$(pics s1)" && "$(field s1 3 scenes)" == "$(( $(field s0 3 scenes) - 1 ))" ]] && echo "ok   GXV_SPLIT=1 (front-end split): identical pictures, one scene fewer" || { echo "FAILED: GXV_SPLIT=1: pictures differ or no scene fewer ($(field s0 3 scenes) -> $(field s1 3 scenes))"; fail=1; }
# the console's own switches: every GXV_* default of vita/vgx-game/entry.cpp (as tools/test_bloom_fast_gl.sh takes them), then Performance mode's keys with the half rates
GAME=$(python3 - "$root/vita/vgx-game/entry.cpp" <<'PY'
import re, sys
s = open(sys.argv[1], errors='replace').read()
env = {}
for m in re.finditer(r'setenv\("([A-Z0-9_]+)",\s*"([^"]*)",\s*0\)', s): env.setdefault(m.group(1), m.group(2))
for m in re.finditer(r'for \(const char\* name : \{([^}]*)\}\) setenv\(name, "([^"]*)", 0\)', s):
    for n in re.findall(r'"([A-Z0-9_]+)"', m.group(1)): env.setdefault(n, m.group(2))
skip = ('GXV_AUTOQ', 'GXV_VITA', 'GXV_FPS', 'GXV_RENDER', 'GXV_SPLIT', 'GXV_CORE', 'GXV_FE_', 'GXV_LOG', 'GXV_BLOOM_FAST', 'GXV_BLOOM_FOLD', 'GXV_TILESAVE')
print(' '.join('%s=%s' % kv for kv in sorted(env.items()) if kv[0].startswith('GXV_') and not kv[0].startswith(skip) and kv[1] != '' and ' ' not in kv[1]))
PY
)
PERF="GXV_FIRSTCLEAR=1 GXV_TAILDEPTH=1 GXV_HOIST_GRID=1 GXV_VGL_VALIDREGION=1 GXV_IND_FLAT=1 GXV_INDCAP_SKIP=1 GXV_SHADOW_STENCIL=1 GXV_CORNERPASS=1 GXV_CORNERPASS_ALT=1 GXV_CLEARQ=1
      GXV_INDCAP_PEEK=1 GXV_INDCAP_VIS=1 GXV_BE_MERGE=1 GXV_BE_USEPROG=1 GXV_PIX_ZERO=3 GXV_SS_TILEBOUND=1 GXV_SS_NOMASK=1 GXV_HUDN_NODEPTH=1 GXV_DIRECT_DISPLAY=1 GXV_DD_DYN=1 GXV_AUTOQ_TARGET=60
      PETARI_BLOOM_HALFRATE=2 PETARI_SHADOWTEX_HALFRATE=2"
run g0 $GAME $G GXV_TILESAVE=0; run g1 $GAME $G GXV_TILESAVE=1
[[ -n "$(pics g0)" && "$(pics g0)" == "$(pics g1)" && "$(field g1 3 scenes)" == "$(( $(field g0 3 scenes) - 1 ))" ]] && echo "ok   the console's default switches: identical pictures, scenes $(field g0 3 scenes) -> $(field g1 3 scenes)" || { echo "FAILED: console defaults: pictures differ or no scene fewer"; fail=1; }
run m0 $GAME $PERF $G GXV_TILESAVE=0; run m1 $GAME $PERF $G GXV_TILESAVE=1
a=0; b=0; for f in $(seq 1 $frames); do a=$((a + $(field m0 $f scenes))); b=$((b + $(field m1 $f scenes))); done
[[ -n "$(pics m0)" && "$(pics m0)" == "$(pics m1)" && $b -lt $a ]] && echo "ok   Performance mode's keys with the half rates: identical pictures, scenes over $frames pictures $a -> $b" || { echo "FAILED: Performance keys: pictures differ or no scene fewer ($a -> $b)"; fail=1; }
[[ $fail == 0 ]] && echo "PASS" || { echo "FAILED"; exit 1; }
