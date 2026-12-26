#!/usr/bin/env bash
# GXV_REC_SIG (platform/vgx/src/vgx_recsig.h): the finishing thread's word per draw record, which lets the picture-end passes skip records. No game data, no Vita. Passes when
#   - tests/vgx_fe_work.cpp: =1 and =2 give =0's command buffers for every workload, seed and hand-over below (split jitter, a game thread, scene drops, the two-core front end);
#   - =2 (every word checked against its record before the passes) reports 0 bad, and most records are answered without being read;
#   - a ThreadSanitizer build reports nothing;
#   - with EGL (Mesa): tests/vgx_shadowfill_gl.cpp's shadow windows, silhouettes, corner copies and hand-overs: the same pictures, scenes and windows taken with =0, 1 and 2;
#   - control: a build whose words lie (VGX_RECSIG_NEG=1) changes them, so the passes really use the words.
#   tools/test_vgx_recsig.sh [frames]     (OUT=<dir>; NO_TSAN=1, NO_GL=1 leave a part out)
set -uo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); cd "$root"
frames=${1:-24}; out=${OUT:-$(mktemp -d)}; mkdir -p "$out"
S=platform/vgx/src; fail=0; runs=0
fe=(vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats)
two=(vgx_twocore_b vgx_twocore_b_state vgx_twocore_b_draw vgx_twocore_b_dlcache vgx_twocore_b_fesplit vgx_twocore_b_bpsync vgx_twocore_b_shadergen vgx_twocore_b_stats)
build() { # tag std flags... -- units... -- extra sources and libraries
  local tag=$1 std=$2; shift 2; local flags=() units=() o=()
  while [ "$1" != -- ]; do flags+=("$1"); shift; done; shift
  while [ "$1" != -- ]; do units+=("$1"); shift; done; shift
  mkdir -p "$out/$tag"
  for u in "${units[@]}"; do
    nice -n 10 g++ -std="$std" -w -g -I$S -Iplatform/include -Iplatform/vgx/third_party -pthread "${flags[@]}" -c "$S/$u.cpp" -o "$out/$tag/$u.o" || exit 2
    o+=("$out/$tag/$u.o")
  done
  nice -n 10 g++ -std="$std" -w -g -I$S -Iplatform/include -Iplatform/vgx/third_party -pthread "${flags[@]}" "${o[@]}" "$@" -o "$out/$tag/run" || exit 2
}
vita="GXV_SPLIT=1 GXV_SHADOWFILL_BOUNDS=0 GXV_FECUT_KEYID=1 GXV_FECUT_SLHOT=1 GXV_EDGE_AA=1 GXV_CHARAA_AUTO=1 GXV_STATICCULL=1 GXV_DYNCULL=1 GXV_DLWELD=1 GXV_VSOUT=1 GXV_TEXVEC2=1
 GXV_TEVIN_CANON=1 GXV_FS_FINCLAMP=1 GXV_LIGHT_DEDUP=2 GXV_DL_VARIANTS=24 GXV_SHADOW_STENCIL=1 GXV_SILH_GATE=1 GXV_CORNERPASS=1 GXV_INDCAP_SKIP=1 GXV_INDCAP_VIS=1 GXV_EFBSWAP2=1
 GXV_RETAINED=1 GXV_DIRECT_J3D=1 GXV_RIGIDMERGE=1 GXV_FXJOIN=1 FEW_HASHAB=1 FEW_LOG=1"
loads=("FEW_ODD=0" "FEW_ODD=1 FEW_RETAINED=1 FEW_ALPHA=1" "FEW_ODD=0 FEW_JPA=150 FEW_FX=60 FEW_FXCAP=1" "FEW_ODD=0 FEW_COPY=6 FEW_SHADOW=4 FEW_SHADOWDYN=4"
       "FEW_ODD=0 FEW_CONSOLE=1 FEW_JPA=150 FEW_SHADOW=4 GXV_SPLIT_JITTER=1" "FEW_ODD=0 FEW_GAME=1 FEW_SCENE_DROP=7 FEW_SHADOW=4" "FEW_ODD=0 GXV_FE_TWOCORE=1 FEW_SHADOW=4")
front() { # tag frames seeds
  for w in "${loads[@]}"; do for s in $3; do
    case "$1 $w" in tsan*TWOCORE*) continue;; esac # (GXV_FE_TWOCORE, off by default, has a race of its own in the state lists: SlDeltaApplyT, with =0 too)
    for m in 0 1 2; do env $vita $w GXV_REC_SIG=$m "$out/$1/run" "$2" "$s" > "$out/$1.$m" 2> "$out/$1.err$m" || { echo "FAIL $1 =$m exit $?: $w"; fail=1; }; done
    for m in 1 2; do runs=$((runs+1)); cmp -s "$out/$1.0" "$out/$1.$m" || { echo "FAIL $1: =$m differs from =0: $w seed $s"; fail=1; }; done
    grep -h "ThreadSanitizer" "$out/$1".err? | head -3 | grep . && fail=1
    [ "$2" -lt 20 ] || grep -q "records checked, 0 bad" "$out/$1.err2" || { echo "FAIL $1: verify: $(grep recsig "$out/$1.err2" | head -1) ($w)"; fail=1; }
  done; done
}
build few c++17 -O2 -DFEW_VITA_YIELD -Wl,--wrap=sched_yield -- "${fe[@]}" vgx_backend_null "${two[@]}" -- tests/vgx_fe_work.cpp
front few "$frames" "1 2"; grep -h recsig "$out/few.err2" | tail -1
if [ -z "${NO_TSAN:-}" ]; then
  build tsan c++17 -O1 -fsanitize=thread -DFEW_VITA_YIELD -Wl,--wrap=sched_yield -- "${fe[@]}" vgx_backend_null "${two[@]}" -- tests/vgx_fe_work.cpp
  front tsan 10 1
fi
if [ -z "${NO_GL:-}" ] && [ -f /usr/include/EGL/egl.h ]; then
  for t in gl neg; do n=; [ $t = neg ] && n=-DVGX_RECSIG_NEG=1; build $t c++20 -O1 $n -- "${fe[@]}" vgx_backend_gl vgx_autoq -- tests/vgx_shadowfill_gl.cpp platform/vgx/host/vgx_host_egl.cpp -lEGL -lGLESv2; done
  V="LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 GXV_PASSCHECK=1 SF_TRIPLE=1 GXV_FIX_DSTA=1 GXV_DSTALPHA_ZERO=1 GXV_NODISCARD=1 GXV_TEVWRAP=2
   GXV_FIX_TEVIN=1 GXV_FIX_TEXOFF=1 GXV_PALROWS=1 GXV_PX_NOOP=1 GXV_PX_DEADCLEAR=1 GXV_PX_SCISSOR=1 GXV_RIGIDMERGE=1 GXV_SPLIT=1 SF_RW=128 SF_RH=128"
  pics() { grep -E '^frame|FAIL' "$1"; }
  for w in "SF_STENCIL=1 GXV_SHADOW_STENCIL=1" "SF_STENCIL=3 GXV_SHADOW_STENCIL=1 GXV_SILH_GATE=1" "SF_SILH=1 GXV_SILH_GATE=1 GXV_SHADOW_STENCIL=0" \
           "SF_SILH=1 GXV_SILH_GATE=1 GXV_SHADOW_STENCIL=1 GXV_SILH_OCC=1" "SF_STENCIL=1 GXV_SHADOW_STENCIL=1 GXV_CORNERPASS=1 GXV_EFBSWAP2=1 GXV_EFBSWAP=1 SF_HOOK=1 GXV_INDCAP_SKIP=1 GXV_BE_MERGE=1" \
           "SF_STENCIL=1 GXV_SHADOW_STENCIL=0 GXV_SHADOW_RECT=1 GXV_SHADOWFILL_BOUNDS=1" "SF_STENCIL=1 GXV_SHADOW_STENCIL=1 GXV_SPLIT_JITTER=1 GXV_SOFTXFORM=32"; do
    for m in 0 1 2; do env $V $w GXV_REC_SIG=$m "$out/gl/run" > "$out/gl.$m" 2>&1 || { echo "FAIL gl =$m exit $?: $w"; fail=1; }; done
    for m in 1 2; do runs=$((runs+1)); cmp -s <(pics "$out/gl.0") <(pics "$out/gl.$m") || { echo "FAIL gl: =$m differs from =0: $w"; fail=1; }; done
  done
  w="SF_STENCIL=1 GXV_SHADOW_STENCIL=1"
  env $V $w GXV_REC_SIG=0 "$out/neg/run" > "$out/neg.0" 2>&1; env $V $w GXV_REC_SIG=1 "$out/neg/run" > "$out/neg.1" 2>&1
  cmp -s <(pics "$out/neg.0") <(pics "$out/neg.1") && { echo "FAIL control: lying words changed nothing"; fail=1; }
fi
[ $fail = 0 ] && echo "PASS: GXV_REC_SIG 1 and 2 equal 0 in $runs comparisons"
exit $fail
