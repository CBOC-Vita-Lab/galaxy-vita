#!/usr/bin/env bash
# GXV_FE_KEEP (platform/vgx/src/vgx_fe_shapekeep.inc) and GXV_SPLIT_CHUNK (vgx_fesplit.cpp) on the host, no game data. Passes when
#   - tests/vgx_fe_work.cpp gives the command buffers of GXV_FE_KEEP=0 GXV_SPLIT_CHUNK=64 (the code paths as they were) frame for frame with every setting below, for every
#     workload, seed and hand-over (split off / on / verified, jitter, a game thread, scene drops, shadow batches);  REF=<a built fixture of a tree without the change>: its too;
#   - =2 finds no wrong card, and =1 keeps most of the calls;
#   - controls: a build whose cards do not look at the vertex arrays' addresses (GXV_FE_KEEP_MUTANT=1: another instance's shape), and one that does not look at what the game wrote since (=2), are both caught;
#   - AddressSanitizer / UBSan and ThreadSanitizer builds report nothing.
#   tools/test_vgx_fe_keep.sh [frames]     (OUT=<dir>; NO_SAN=1 leaves the sanitizers out)
set -uo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); cd "$root"
frames=${1:-60}; out=${OUT:-$(mktemp -d)}; S=platform/vgx/src; fail=0; runs=0
units="vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats vgx_backend_null"
F="-std=c++17 -w -g -I$S -Iplatform/include -Iplatform/vgx/third_party -pthread"
build() { # tag flags [units compiled anew; the others are few's]
  local t=$1 fl=$2 anew=${3:-$units} o=(); mkdir -p "$out/$t"
  for u in $anew; do [ -n "${KEEP_OBJ:-}" ] && [ "$out/$t/$u.o" -nt "$S/$u.cpp" ] || nice g++ $F $fl -c $S/$u.cpp -o "$out/$t/$u.o" || exit 2; done
  for u in $units; do [ -f "$out/$t/$u.o" ] && o+=("$out/$t/$u.o") || o+=("$out/few/$u.o"); done
  nice g++ $F $fl tests/vgx_fe_work.cpp "${o[@]}" -o "$out/$t/run" || exit 2
}
vita="GXV_SHADOWFILL_BOUNDS=0 GXV_FECUT_KEYID=1 GXV_FECUT_SLHOT=1 GXV_FECUT_HINT=1 GXV_EDGE_AA=1 GXV_CHARAA_AUTO=1 GXV_STATICCULL=1 GXV_STATICCULL_PAL=1 GXV_DYNCULL=1 GXV_DLWELD=1 GXV_VSOUT=1
 GXV_TEXVEC2=1 GXV_TEVIN_CANON=1 GXV_LIGHT_DEDUP=2 GXV_DL_VARIANTS=24 GXV_RETAINED=1 GXV_DIRECT_J3D=1 GXV_RIGIDMERGE=1 GXV_ABSIDX=0 GXV_SOFTXFORM=32 GXV_FXJOIN=1 GXV_FEPLAN=1 GXV_SLPOOL=1
 FEW_RETAINED=1 FEW_J3DFMT=1 FEW_CONSOLE=1 FEW_LIGHT=8 FEW_PACKETS=120 FEW_HASHAB=1 FEW_LOG=1"
loads=("FEW_ODD=0" "FEW_ODD=1 FEW_ALPHA=1" "FEW_ODD=0 FEW_JPA=150 FEW_FX=60" "FEW_ODD=0 FEW_FURN=6 FEW_FUR=10 FEW_PLANTS=60" "FEW_ODD=0 FEW_SHADOW=6 FEW_SHADOWDYN=4 GXV_SHV_REPEAT=1 GXV_SHV_JOIN=1 FEW_SHBATCH=1"
       "FEW_ODD=0 FEW_GAME=1 FEW_SCENE_DROP=7 GXV_SL_SCENEDROP=1" "FEW_ODD=0 FEW_GAME=1 FEW_SCENE_DROP=5 GXV_SL_SCENEDROP=2 FEW_SCENE_REUSE=1" "FEW_ODD=0 FEW_CULL=1 FEW_S16=1" "FEW_ODD=0 GXV_DIRECT_J3D=2"
       "FEW_ODD=0 FEW_BIG=4 FEW_MIXED=4" "FEW_ODD=0 FEW_RETAINED=2" "FEW_ODD=0 FEW_INST=6" "FEW_ODD=0 FEW_INST=6 FEW_INSTGEO=60" "FEW_ODD=0 FEW_INST=1 FEW_INSTGEO=60")
hash() { env $vita $2 "$1" "$3" "$4" 2>"$out/err" | grep '^frame' | md5sum; } # binary settings frames seed
sweep() { # tag frames seeds
  for w in "${loads[@]}"; do for sp in 0 1 2; do for s in $3; do
    ref=$(hash "$out/$1/run" "$w GXV_SPLIT=$sp GXV_FE_KEEP=0 GXV_SPLIT_CHUNK=64" "$2" "$s")
    [ -z "${REF:-}" ] || [[ "$w" == *INSTGEO* ]] || [ "$ref" = "$(hash "$REF" "$w GXV_SPLIT=$sp" "$2" "$s")" ] || { echo "FAIL $1: the switches off differ from REF: $w split $sp"; fail=1; }
    for c in "GXV_FE_KEEP=1 GXV_SPLIT_CHUNK=8" "GXV_FE_KEEP=2 GXV_SPLIT_CHUNK=4" "GXV_FE_KEEP=1 GXV_SPLIT_CHUNK=4 GXV_SPLIT_JITTER=1"; do
      runs=$((runs+1)); [ "$ref" = "$(hash "$out/$1/run" "$w GXV_SPLIT=$sp $c" "$2" "$s")" ] || { echo "FAIL $1: differs: $w split $sp seed $s: $c"; fail=1; }
      grep -E "Sanitizer|runtime error" "$out/err" | head -3 | grep . && fail=1
      case "$c" in GXV_FE_KEEP=2*) grep -q "checked [0-9]*, wrong 0" "$out/err" || { echo "FAIL $1: $(grep 'kept shapes' "$out/err") ($w)"; fail=1; };; esac
    done
  done; done; done
}
build few -O2; sweep few "$frames" "1 2"
env $vita FEW_ODD=0 GXV_FE_KEEP=2 "$out/few/run" 200 1 2>&1 | grep "kept shapes"
env $vita FEW_ODD=0 GXV_FE_KEEP=1 "$out/few/run" 200 1 2>&1 | grep "kept shapes" | awk '{print; for(i=1;i<=NF;i++){if($i=="calls,")c=$(i-1); if($i=="kept,")k=$(i-1)} exit !(k*2>c)}' || { echo "FAIL: fewer than half of the calls are kept"; fail=1; }
for m in 1 2; do
  build mut$m "-O2 -DGXV_FE_KEEP_MUTANT=$m" vgx_dlcache; caught=0
  for w in "${loads[@]}"; do for s in 1 2; do
    a=$(hash "$out/mut$m/run" "$w GXV_SPLIT=1 GXV_FE_KEEP=0" "$frames" $s); b=$(hash "$out/mut$m/run" "$w GXV_SPLIT=1 GXV_FE_KEEP=1" "$frames" $s); [ "$a" = "$b" ] || caught=$((caught+1))
    hash "$out/mut$m/run" "$w GXV_SPLIT=1 GXV_FE_KEEP=2" "$frames" $s >/dev/null; grep "kept shapes" "$out/err" | grep -q "wrong 0" || caught=$((caught+100))
  done; done
  echo "control $m: pictures differ in $((caught%100)) runs, =2 reports wrong cards in $((caught/100))"; [ $caught -ge 100 ] && [ $((caught%100)) -gt 0 ] || { echo "FAIL: control $m was not caught both ways"; fail=1; }
done
if [ -z "${NO_SAN:-}" ]; then
  export ASAN_OPTIONS=detect_leaks=0 TSAN_OPTIONS=halt_on_error=0
  build asan "-O1 -fsanitize=address,undefined"; sweep asan 24 1
  build tsan "-O1 -fsanitize=thread"; sweep tsan 16 1
fi
[ $fail = 0 ] && echo "PASS: $runs runs"; exit $fail
