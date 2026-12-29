#!/usr/bin/env bash
# The sea and the view under water (#60; GXV_INDCAP_COVER, GXV_OCEAN_LIVE=2, GXV_WATERCAM_BLEND, GXV_WATER_GLOW) through the production game code, GX library, front end and GLES back
# end on Mesa (tests/water_view_gl_game.cpp), under the console's switches (tools/pgo/vita_env.sh).
# Checks, for Beach Bowl's and Sea Slide's surface, camera turning, a swimmer behind the water:
#   above the water: with the switches at 3.2.4's values every 2nd picture shows what is behind the water one picture late; GXV_INDCAP_COVER alone gives the full rate's pictures; the
#     sea in two draws gives them within rounding, with no copy of the picture and no more scenes than 3.2.4's cheap pictures; with the game's own waves and a low camera, where the
#     sea lies over itself, it goes back to the copy and gives them exactly, as does an ocean ring of any other stage;
#   under water: the filter without its copy gives the same picture with a scene less; the glow goes with the camera (steps from picture to picture even, 3.2.4's one large, one small);
#   no program that 3.2.4 does not use in the same views (the shader pack stays valid); a mask of a format not known: as before.
#   tools/test_water_view_gl.sh [out-dir]     env: KHR_INCLUDE (/work/khr/include), CC / CXX, WV_BUILD_ONLY=1, WV_SKIP_BUILD=1
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out/o"
khr=${KHR_INCLUDE:-/work/khr/include}
src="$root/platform/vgx/src"
CW="-w -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types"
GINC=(-DNDEBUG=1 -DTARGET_PC=1 -DVERSION=0 -I"$root/vita/include" -I"$root/platform/include" -I"$root/decomp/include" -I"$root/decomp/libs/JSystem/include"
      -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include" -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions -ffunction-sections
      -fdata-sections -include "$root/vita/include/vita_source_prelude.h" -include "$root/platform/include/port/compat.h" -fno-pie)
CC=${CC:-clang}; CXX=${CXX:-clang++}
export CPLUS_INCLUDE_PATH="$root/platform/include${CPLUS_INCLUDE_PATH:+:$CPLUS_INCLUDE_PATH}"
if [[ "${WV_SKIP_BUILD:-0}" != 1 ]]; then
  objs=()
  c() { nice $CC -std=gnu11 -O1 -c "${GINC[@]}" $CW "$1" -o "$out/o/$2.o"; objs+=("$out/o/$2.o"); }
  g() { nice $CXX -std=gnu++20 -O1 -c "${GINC[@]}" -w -Wno-register "${@:3}" "$1" -o "$out/o/$2.o"; objs+=("$out/o/$2.o"); }
  v() { nice $CXX -std=c++20 -O1 -g0 -w -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$1" -o "$out/o/$2.o"; objs+=("$out/o/$2.o"); }
  for u in GXAttr GXBump GXDisplayList GXFrameBuf GXGeometry GXInit GXLight GXMisc GXPixel GXTev GXTexture GXTransform; do c "$root/decomp/src/RVL_SDK/gx/$u.c" $u; done
  for u in GDBase GDGeometry; do c "$root/decomp/src/RVL_SDK/gd/$u.c" $u; done
  c "$root/platform/src/sdk/mtx.c" mtx
  c "$root/tests/bloom_fast_gl_gx.c" stub
  g "$root/platform/src/gx/gx_capture.cpp" gxcap -DPORT_PLATFORM_CODE=1 -DPORT_GX_VGX_ONLY=1 -DPORT_RUNTIME_DIAGNOSTICS=1 -DPORT_LOGGING=1 -I"$root/platform/src/gx" -include string -include vector
  g "$root/decomp/src/JSystem/JMath/JMATrigonometric.cpp" jma
  for u in Screen/CopyFilterNegater Screen/BloomEffect Screen/ImageEffectLocalUtil Screen/WaterCameraFilter Map/OceanBowl Map/OceanBowlBloomDrawer Map/OceanRingDrawer; do
    g "$root/decomp/src/Game/$u.cpp" game-$(basename $u)
  done
  g "$root/tests/water_view_gl_game.cpp" game
  for u in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq vgx_texcomp; do v "$src/$u.cpp" $u; done
  v "$root/platform/vgx/host/vgx_host_egl.cpp" host
  v "$root/tests/bloom_fast_gl_main.cpp" main
  # (the units' other functions want the rest of the game: sections nothing calls go, what they name stays unresolved)
  $CXX -no-pie "$out/o/game.o" "${objs[@]/$out\/o\/game.o/}" -Wl,--gc-sections -Wl,--allow-multiple-definition -Wl,--unresolved-symbols=ignore-all -lEGL -lGLESv2 -pthread -lm -o "$out/water_view"
fi
[[ "${WV_BUILD_ONLY:-0}" == 1 ]] && exit 0
. "$root/tools/pgo/vita_env.sh"
OLD="GXV_OCEAN_LIVE=0 GXV_INDCAP_COVER=0 GXV_WATERCAM_BLEND=0 GXV_WATER_GLOW=0"
NEW="GXV_INDCAP_COVER=15"  # (the console has it from the two stages' rows: stage key indcap_cover)
FULL="GXV_OCEAN_LIVE=0 GXV_INDCAP_HALFRATE=0 GXV_WATERCAM_BLEND=0 GXV_WATER_GLOW=1"
run() { # run <tag> env...   (the class of Beach Bowl and Sea Slide: indcap_half, camgate; past the stage's warm-up)
  local t=$1; shift
  rm -rf "$out/d-$t"; mkdir -p "$out/d-$t"
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 $VITA_ENV GXV_LOG=0 GXV_AUTOQ=0 GXV_SPLIT=0 GXV_FE_TWOCORE=0 GXV_SOFTXFORM=32 GXV_IND_FLAT=1 GXV_INDCAP_HALFRATE=1 GXV_INDCAP_CAMGATE=1 \
    GXV_INDCAP_WARMUP=0 BF_FRAMES=8 BF_RW=960 BF_RH=544 BF_SHADERS=1 WV_YAW=0.6 WV_SWIM=9 "$@" BF_DUMPDIR="$out/d-$t" "$out/water_view" > "$out/d-$t/log" 2> "$out/d-$t/err" ||
    { echo "FAILED: run $t"; tail -3 "$out/d-$t/err"; exit 1; }
}
for sea in bowl ring; do
  S="WV_SEA=$sea"
  run $sea-full $S $FULL; run $sea-old $S $OLD; run $sea-cover $S $OLD GXV_INDCAP_COVER=15; run $sea-new $S $NEW
  H="$S WV_WAVES=1 WV_EYE=1200"; run $sea-hfull $H $FULL; run $sea-hnew $H $NEW
  L="$S WV_WAVES=1 WV_EYE=250 WV_DOWN=8"; run $sea-lfull $L $FULL; run $sea-lold $L $OLD; run $sea-lnew $L $NEW
  W="$S WV_WET=1"
  run $sea-wfull $W $FULL; run $sea-wold $W $OLD; run $sea-wnew $W; run $sea-wblend $W $FULL GXV_WATERCAM_BLEND=1
  run $sea-w30old $W $OLD WV_STEP=2; run $sea-w30new $W WV_STEP=2; run $sea-w30full $W $FULL WV_STEP=2
  run $sea-ffull $W $FULL WV_ALPHA=128; run $sea-fblend $W $FULL WV_ALPHA=128 GXV_WATERCAM_BLEND=1
done
run mask-old WV_MASK_OTHER=1 $OLD GXV_INDCAP_COVER=15; run mask-new WV_MASK_OTHER=1 $NEW
O="WV_SEA=ring WV_AHEAD=1 WV_RING=9000 WV_WAVES=1 WV_OTHER_STAGE=1"; run other-full $O $FULL; run other-new $O $NEW
python3 -I - "$out" <<'PY'
import glob, re, sys
import numpy as np
out, fail = sys.argv[1], 0
def pics(t):
    fs = sorted(glob.glob(f'{out}/d-{t}/f*.rgba'), key=lambda f: int(re.search(r'/f(\d+)-', f)[1]))
    assert len(fs) == 8, t
    return [np.fromfile(f, np.uint8).reshape(544, 960, 4)[:, :, :3].astype(int) for f in fs]
def scenes(t): return [int(x) for x in re.findall(r'^frame\d+ .*?scenes=(\d+)', open(f'{out}/d-{t}/log').read(), re.M)]
def programs(t): return set(re.findall(r'^shader (\S+)', open(f'{out}/d-{t}/log').read(), re.M))
def diff(a, b): return [np.abs(x - y) for x, y in zip(pics(a), pics(b))]
def check(ok, text):
    global fail
    print(('ok   ' if ok else 'FAILED: ') + text)
    fail |= not ok
late = lambda d: 100 * float((d.max(axis=2) > 8).mean())
steps = lambda t: [float(np.abs(b - a).mean()) for a, b in zip(pics(t)[1:], pics(t)[2:])]
uneven = lambda v: max(max(v[i], v[i + 1]) / min(v[i], v[i + 1]) for i in range(len(v) - 1))
for sea in ('bowl', 'ring'):
    old, cov, new = (diff(f'{sea}-full', f'{sea}-{k}') for k in ('old', 'cover', 'new'))
    check(all(late(d) > 2 for d in old[1::2]) and all(d.max() == 0 for d in old[0::2]), f'{sea}: 3.2.4: every 2nd picture off, {late(old[3]):.1f} % of it by more than 8 levels')
    check(all(d.max() == 0 for d in cov), f'{sea}: GXV_INDCAP_COVER alone: the pictures of the full rate')
    check(all(d.mean() < 0.4 and late(d) < 0.2 for d in new), f'{sea}: GXV_OCEAN_LIVE=2: {max(d.mean() for d in new):.2f} levels on average, {max(late(d) for d in new):.2f} % over 8')
    check(max(scenes(f'{sea}-new')[1:]) <= min(scenes(f'{sea}-old')[1:]), f'{sea}: scenes a picture: 3.2.4 {scenes(f"{sea}-old")[1:]}, now {scenes(f"{sea}-new")[1:]}')
    high = diff(f'{sea}-hfull', f'{sea}-hnew')
    check(all(d.mean() < 0.4 and late(d) < 0.2 for d in high) and max(scenes(f'{sea}-hnew')[1:]) == 2, f'{sea}: the game\'s waves from 1,200 units above, no copy: {max(late(d) for d in high):.2f} % over 8')
    low, was = diff(f'{sea}-lfull', f'{sea}-lnew'), diff(f'{sea}-lfull', f'{sea}-lold')
    check(all(d.max() == 0 for d in low) and max(late(d) for d in was) > 1, f'{sea}: ... from 250 units (the sea lies over itself): the pictures of the full rate, by the copy; 3.2.4 {max(late(d) for d in was):.1f} % over 8')
    b = diff(f'{sea}-wfull', f'{sea}-wblend')
    s = scenes(f'{sea}-wfull')[-1], scenes(f'{sea}-wblend')[-1]
    check(all(d.max() == 0 for d in b) and s[1] == s[0] - 1, f'{sea}: under water, GXV_WATERCAM_BLEND: the same pictures, scenes {s[0]} -> {s[1]}')
    f = diff(f'{sea}-ffull', f'{sea}-fblend')
    check(all(d.max() <= 9 and d.mean() < 0.3 for d in f), f'{sea}: ... in the half-way fade: at most {max(d.max() for d in f)} levels off, {max(d.mean() for d in f):.2f} on average')
    for rate, k in ((60, 'w'), (30, 'w30')):
        o, n, r = uneven(steps(f'{sea}-{k}old')), uneven(steps(f'{sea}-{k}new')), uneven(steps(f'{sea}-{k}full'))
        check(o > 2.2 and n < 1.6, f'{sea}: under water at {rate}: a step from picture to picture against the next: 3.2.4 1 : {o:.1f}, now 1 : {n:.2f} (glow made in every picture 1 : {r:.2f})')
    was = set().union(*(programs(f'{sea}-{k}') for k in ('old', 'wold', 'ffull', 'w30old')))
    now = set().union(*(programs(f'{sea}-{k}') for k in ('new', 'wnew', 'fblend', 'w30new')))
    check(now and not now - was, f'{sea}: {len(now)} programs, {len(now - was)} that 3.2.4 does not use in these views')
check(all(d.max() == 0 for d in diff('mask-old', 'mask-new')), 'a mask texture of a format not known: the copy as before')
check(all(d.max() == 0 for d in diff('other-full', 'other-new')), 'an ocean ring of another stage: by the copy, the pictures of the full rate')
print('FAILURES' if fail else 'PASS: water view')
sys.exit(fail)
PY
