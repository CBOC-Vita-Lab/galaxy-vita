#!/usr/bin/env bash
# GXV_EFBSWAP2_ADEAD: the cold-water put-back and the raster scroll (the game's own MarioActor::drawColdWaterDamage / drawRasterScroll, decomp GX library)
# through the production GX front end and GLES back end on Mesa (tests/vgx_coldwater_gl.cpp + vgx_coldwater_game.cpp). In every run (640x456, 960x544,
# 960x544 with 2x MSAA; the console's shader switches) the pictures must be the same in all four channels with GXV_EFBSWAP2 off, with the rule off and
# on, and a cold picture must have one scene less with the rule on.
#   tools/test_vgx_coldwater_gl.sh [work-dir]    (no game data, no Vita; Khronos headers: KHR_INCLUDE, default /work/khr/include; LDFLAGS as needed)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
khr=${KHR_INCLUDE:-/work/khr/include}
src="$root/platform/vgx/src"
CC=${CC:-clang}; CXX=${CXX:-clang++}
W="-w -Wno-register"
CW="-w -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types"
GINC=(-DNDEBUG=1 -DTARGET_PC=1 -DVERSION=0 -I"$root/vita/include" -I"$root/platform/include" -I"$root/decomp/include" -I"$root/decomp/libs/JSystem/include"
      -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include" -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions -ffunction-sections
      -fdata-sections -include "$root/vita/include/vita_source_prelude.h" -include "$root/platform/include/port/compat.h" -fno-pie)
if [[ "${CW_SKIP_BUILD:-0}" != 1 ]]; then
  c() { nice "$CC" -std=gnu11 -O1 -c "${GINC[@]}" $CW "$root/$1" -o "$out/$2.o"; }
  cxx() { nice "$CXX" -std=gnu++20 -O1 -c "${GINC[@]}" $W "$root/$1" -o "$out/$2.o"; }
  host() { nice g++ -std=c++20 -O1 -g0 -w -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$root/$1" -o "$out/$2.o"; }
  for u in GXAttr GXBump GXDisplayList GXFrameBuf GXGeometry GXInit GXLight GXMisc GXPixel GXTev GXTexture GXTransform; do c decomp/src/RVL_SDK/gx/$u.c gx_$u; done
  c platform/src/sdk/mtx.c g_mtx; c tests/bloom_fast_gl_gx.c g_stub; c tests/bloom_skip_gxcap_stubs.c g_cap
  cxx decomp/src/JSystem/JMath/JMATrigonometric.cpp g_jma; cxx decomp/src/Game/Util/DirectDraw.cpp g_dd
  cxx decomp/src/Game/Player/MarioActorSpecialDraw.cpp g_special; cxx tests/vgx_coldwater_game.cpp g_game
  for u in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq; do host platform/vgx/src/$u.cpp r_$u; done
  host platform/vgx/host/vgx_host_egl.cpp r_egl; host tests/vgx_coldwater_gl.cpp r_main
  # (MarioActorSpecialDraw.cpp's other functions call half the game: dropped by --gc-sections, or left unresolved and never called)
  g++ -no-pie "$out"/r_*.o "$out"/g_*.o "$out"/gx_*.o -Wl,--gc-sections -Wl,--allow-multiple-definition -Wl,--unresolved-symbols=ignore-in-object-files \
    ${LDFLAGS:-} -lEGL -lGLESv2 -pthread -lm -o "$out/vgx_coldwater_gl"
fi
# the console's shader switches (vita/vgx-game/entry.cpp); the picture is the same without them, the shader texts are then not the pack's
PROFILE="GXV_DISCARD_BLEND=1 GXV_FIX_INDPREV=1 GXV_FIX_LODBIAS=1 GXV_FIX_TEVIN=1 GXV_FOGVTX=2 GXV_FOG_BIND=2 GXV_FOG_SLOT=7 GXV_FS_ADEAD=1 GXV_FS_ATEARLY=1 GXV_FS_ATFAST=1
  GXV_FS_FINCLAMP=1 GXV_FS_HALF=1 GXV_FS_HALF_FOG=1 GXV_FS_HALF_MINOR=0 GXV_FS_NOCOLOR=1 GXV_FS_PROJ=1 GXV_FS_REGS=1 GXV_FS_TEXREUSE=1 GXV_FS_TRIM=1 GXV_FS_TRIM_PARTS=47
  GXV_IND_PRECOMP=1 GXV_IND_VS=1 GXV_LTMERGE=1 GXV_NODISCARD=1 GXV_PALIDX=1 GXV_PALROWS=1 GXV_TEVIN_CANON=2 GXV_TEVIN_PREWRAP=1 GXV_TEVWRAP=2 GXV_TEVWRAP_ELIDE=1 GXV_TEXVEC2=1
  GXV_UNIPACK=1 GXV_VSOUT=1 GXV_VS_LTSKIP=0 GXV_VS_NOBRANCH=1 GXV_VS_TRIM=1"
fail=0
run() { # run <tag> env...
  local tag=$1; shift
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_SPLIT=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 GXV_EFBSWAP=1 GXV_PREWARM312=1 $PROFILE "$@" \
    "$out/vgx_coldwater_gl" > "$out/$tag.log" 2>"$out/$tag.err" || { echo "FAILED: run $tag"; grep ^FAIL "$out/$tag.log" || tail -2 "$out/$tag.err"; fail=1; }
}
pics() { grep -E '^picture [0-9]+ .*hash=' "$out/$1.log" | sed -E 's/scenes=[0-9]+ //'; }
scenes() { grep -E '^picture 5 cold ' "$out/$1.log" | sed -E 's/.*scenes=([0-9]+).*/\1/'; }
for size in "guest:CW_W=640 CW_H=456" "game:CW_W=960 CW_H=544" "msaa:CW_W=960 CW_H=544 CW_RUNG=7 GXV_AUTOQ=1 GXV_AUTOQ_MSAA=1 GXV_AUTOQ_MIN=6 GXV_AUTOQ_MAX=8"; do
  t=${size%%:*}; S=${size#*:}
  run $t-0 $S GXV_EFBSWAP2=0
  run $t-old $S GXV_EFBSWAP2_ADEAD=0
  run $t-new $S GXV_EFBSWAP2_ADEAD=1
  [[ -n "$(pics $t-0)" ]] || { echo "FAILED: $t: no pictures"; fail=1; }
  for v in old new; do [[ "$(pics $t-0)" == "$(pics $t-$v)" ]] || { echo "FAILED: $t: pictures differ (GXV_EFBSWAP2=0 / $v)"; fail=1; }; done
  [[ $(scenes $t-new) == $(($(scenes $t-old) - 1)) ]] || { echo "FAILED: $t: scenes of a cold picture $(scenes $t-old) -> $(scenes $t-new) (expected one less)"; fail=1; }
  echo "$t: scenes of a cold picture: GXV_EFBSWAP2_ADEAD=0 $(scenes $t-old), 1 $(scenes $t-new); $(grep ^samples "$out/$t-new.log")"
done
# GXV_COLD_WARM: the warm-up draws leave no shader for the dive (without them it is the first to use some), and change no picture
run warm CW_W=960 CW_H=544 CW_WARM=1
[[ "$(pics warm)" == "$(pics game-new)" ]] || { echo "FAILED: the warm-up changes a picture"; fail=1; }
grep -q "^first cold picture: 0 shaders" "$out/game-new.log" && { echo "FAILED: the dive brings no shader without the warm-up either (the check proves nothing)"; fail=1; }
echo "warm-up: $(grep "^first cold" "$out/game-new.log" | cut -d: -f2) without it,$(grep "^first cold" "$out/warm.log" | cut -d: -f2) with it"
[[ $fail == 0 ]] && echo "PASS: the same pictures, one scene less in cold water" || { echo FAILED; exit 1; }
