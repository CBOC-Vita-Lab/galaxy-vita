#!/usr/bin/env bash
# GXV_ZOOMBLUR_FIX (#56, the streaks at the switch to first person): the production FullScreenBlur.cpp and DirectDraw.cpp, the console's GX library, the vgx front end and the
# GLES back end on Mesa (tests/zoomblur_gl_game.cpp, tests/clipblur_gl_main.cpp).   tools/test_zoomblur_gl.sh [out-dir]   env: KHR_INCLUDE, GL_LIBS, CC / CXX, ZB_PREBUILT (*.o of vgx)
# The reference is the game's own drawing with the EFB rows and the offset wrap of the console. PASS: with the fix the picture is near it and nothing is left of the smeared last row.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out/o" "$out/hw" "$out/old" "$out/new" "$out/off"
khr=${KHR_INCLUDE:-/work/khr/include}
src="$root/platform/vgx/src"
CW="-w -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types"
GINC=(-DNDEBUG=1 -DTARGET_PC=1 -DVERSION=0 -I"$root/vita/include" -I"$root/platform/include" -I"$root/decomp/include" -I"$root/decomp/libs/JSystem/include"
      -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include" -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions -ffunction-sections
      -fdata-sections -include "$root/vita/include/vita_source_prelude.h" -include "$root/platform/include/port/compat.h" -fno-pie)
CC=${CC:-clang}; CXX=${CXX:-clang++}
objs=()
c() { nice $CC -std=gnu11 -O1 -c "${GINC[@]}" $CW "$1" -o "$out/o/$2.o"; objs+=("$out/o/$2.o"); }
g() { nice $CXX -std=gnu++20 -O1 -c "${GINC[@]}" -w -Wno-register "${@:3}" "$1" -o "$out/o/$2.o"; objs+=("$out/o/$2.o"); }
v() { if [[ -f "${ZB_PREBUILT:-/none}/$2.o" ]]; then objs+=("$ZB_PREBUILT/$2.o"); return; fi
      nice $CXX -std=c++20 -O1 -g0 -w -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$1" -o "$out/o/$2.o"; objs+=("$out/o/$2.o"); }
g "$root/tests/zoomblur_gl_game.cpp" game
g "$root/decomp/src/Game/Screen/FullScreenBlur.cpp" blur -DGXSetScissorBoxOffset=zbScissorBoxOffset
g "$root/decomp/src/Game/Util/DirectDraw.cpp" direct
for u in GXAttr GXBump GXDisplayList GXFrameBuf GXGeometry GXInit GXLight GXMisc GXPixel GXTev GXTexture GXTransform; do c "$root/decomp/src/RVL_SDK/gx/$u.c" $u; done
c "$root/platform/src/sdk/mtx.c" mtx
c "$root/tests/bloom_fast_gl_gx.c" stub
c "$root/tests/clipblur_gl_stubs.c" stubs2
g "$root/platform/src/gx/gx_capture.cpp" cap
g "$root/decomp/src/JSystem/JMath/JMATrigonometric.cpp" jma
for u in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq vgx_texcomp; do v "$src/$u.cpp" $u; done
nice $CXX -std=c++20 -O1 -w -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$root/platform/vgx/host/vgx_host_egl.cpp" -o "$out/o/host.o"
nice $CXX -std=c++20 -O1 -w -fno-pie -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" -c "$root/tests/clipblur_gl_main.cpp" -o "$out/o/main.o"
$CXX -no-pie "$out/o/main.o" "$out/o/host.o" "${objs[@]}" -Wl,--gc-sections -Wl,--allow-multiple-definition -Wl,--unresolved-symbols=ignore-all ${GL_LIBS:-} -lEGL -lGLESv2 -pthread -lm -o "$out/zoomblur"
run() { env CB_RW=640 CB_FRAMES=10 CB_DUMPDIR="$out/$1" "${@:2}" "$out/zoomblur" > "$out/$1.txt" || { tail -5 "$out/$1.txt"; exit 1; }; }
run hw ZB_HW=1 CB_EFBH=528 CB_RH=528 GXV_ZOOMBLUR_FIX=0
run old CB_RH=456 GXV_ZOOMBLUR_FIX=0
run new CB_RH=456
run off CB_RH=456 ZB_OFF=1
python3 "$root/tools/zoomblur_cmp.py" "$out"
