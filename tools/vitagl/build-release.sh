#!/usr/bin/env bash
# Builds the patched libvitaGL.a for the Galaxy port from an upstream Rinnegatamante/vitaGL git clone:
#   upstream vitaGL at 9bf3e3f4e55efd1f4a191b179144f7f9a98cd925 (https://github.com/Rinnegatamante/vitaGL)
#   + tools/vitagl/prepare-source.py (patches/0001..0042, gpu_timers.py, fbo_msaa.py,
#                                     inline option transforms, GXV_SHADER_CACHE_READER hook,
#                                     and patches-post/0038..0061)
#   + tools/vitagl/build-vitagl.sh with the selected variant's compile-time option set.
#
#   VGL_UPSTREAM=<vitaGL git clone> VGL_LIBS=<lib/ + include/ of the other Vita libraries> \
#     tools/vitagl/build-release.sh [variant]
#       -> build/vitagl/<variant>/ (default: vdeps-32), a complete VGL_DEPS folder for tools/vgx_build/build.py.
# The upstream clone is only read (git archive); nothing is downloaded.
#
# Variants:
#   vdeps-32 (default, 3.2 release): full Wave 7 + 3.2 option set (includes LAZY_CLEAR, 24-setter GXM_STATE_CACHE,
#     direct-draw fast stream path, precomp direct draws, global 512 KiB uniform history, VGL_MEM_EXTERNAL D-cache
#     flush, and GXV_SHADER_CACHE_READER). Pass --shader-reader "$VGL_DEPS/lib/libvitaGL.a" to tools/vgx_build/build.py.
#   wave7 (3.1.x option set, WAVE7=1): Wave 7 defines without LAZY_CLEAR.
#   nhustdx (1.2 option set): base + DRAW/INDICES/SAMPLERS_SPEEDHACK + GXM_STATE_CACHE + HAVE_SCRATCH_MEMORY.
#   nhustd (1.0/1.1 option set, FAST=0): base + DEPTH_HINT UNIFORM_PINGPONG ALIGNED_POOL GPU_TIMERS ANISO_SWITCH
#     FBO_MSAA DEPTH_SAMPLE MASK_SKIP MASK_KEEP COLOR_LOAD_FROM.
#
# VGL_EXTRA="OPT1 OPT2" adds more options to any variant (for A/B builds; README.md lists which are not safe).
# VGL_PREPARE_ONLY=1 with VGL_OUT=<dir> prepares the patched source tree without compiling.
# VGL_PGO=GEN|USE and VGL_PGO_DIR=... are forwarded to build-vitagl.sh (off by default).
# Never enable NO_DEBUG / SKIP_ERROR_HANDLING in libvitaGL.a.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
fast=${FAST:-1}
wave7=${WAVE7:-0}
if [ -n "${1:-}" ]; then
  name=$1
elif [ "$wave7" = 1 ]; then
  name=wave7
elif [ "$fast" = 0 ]; then
  name=nhustd
else
  name=vdeps-32
fi

v32=0
case "$name" in
  nhustd)   fast=0; wave7=0; v32=0 ;;
  nhustdx)  fast=1; wave7=0; v32=0 ;;
  wave7)    fast=1; wave7=1; v32=0 ;;
  vdeps-32) fast=1; wave7=1; v32=1 ;;
  *)
    # Custom variant name: default to vdeps-32 feature set unless FAST=0 / WAVE7=0
    if [ "$fast" = 1 ]; then
      wave7=1
      v32=1
    fi
    ;;
esac

# MASK_KEEP (patches/0018) and COLOR_LOAD_FROM (patches/0019) are compiled in and inert until enabled by the host.
options="DEPTH_HINT UNIFORM_PINGPONG ALIGNED_POOL GPU_TIMERS ANISO_SWITCH FBO_MSAA DEPTH_SAMPLE MASK_SKIP MASK_KEEP COLOR_LOAD_FROM"
[ "$fast" = 1 ] && options="$options DRAW_SPEEDHACK INDICES_SPEEDHACK SAMPLERS_SPEEDHACK GXM_STATE_CACHE HAVE_SCRATCH_MEMORY"
[ "$v32" = 1 ] && options="$options LAZY_CLEAR"
[ "$wave7" = 1 ] && options="$options GXV_SHADER_CACHE_READER VP23_F16_FAST VP23_DS_LEAKFIX VP24_NATIVE_COLOR VP24_RT_LASTFRAME VP26_VALID_REGION VP26_SKIP_COLOR VP26_LOADFROM_INIT VP26_SURFACE_RETRY VP27_DISPLAY_MODE VP28_DIRECT_DISPLAY VP29_SLOW24 VP31_FINISH_NOSCENE"
options="$options ${VGL_EXTRA:-}"

upstream=${VGL_UPSTREAM:?set VGL_UPSTREAM to a git clone of https://github.com/Rinnegatamante/vitaGL}
base=9bf3e3f4e55efd1f4a191b179144f7f9a98cd925

if [ "${VGL_PREPARE_ONLY:-0}" = "1" ]; then
  dest=${VGL_OUT:?set VGL_OUT when using VGL_PREPARE_ONLY=1}
  python3 -I "$here/prepare-source.py" --upstream "$upstream" --vitagl-dir "$here" --base "$base" --out "$dest"
  exit 0
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 -I "$here/prepare-source.py" --upstream "$upstream" --vitagl-dir "$here" --base "$base" --out "$work"
VGL_SRC="$work/source" VGL_PGO="${VGL_PGO:-}" VGL_PGO_DIR="${VGL_PGO_DIR:-}" "$here/build-vitagl.sh" "$name" "$options"
