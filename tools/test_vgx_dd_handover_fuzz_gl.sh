#!/usr/bin/env bash
# The EFB's buffers between the hand-overs (GXV_EFBSWAP2, GXV_DD_DYN_SWAP) and the direct display (GXV_DD_DYN), by random pictures: tests/vgx_dd_handover_fuzz_gl.cpp, the
# production front end and back end on Mesa with the console's GXV_SEAM68 / GXV_SEAM72. For every seed the shown pictures must be those of a run without them, and no
# buffer may be written or deleted while the (simulated) screen has it. Then a short time without video memory: the direct display must come back after it.
#   tools/test_vgx_dd_handover_fuzz_gl.sh [output-dir]   (KHR_INCLUDE as in test_vgx_direct_display_gl.sh; DD_SEEDS, DD_RUNG_SEEDS, DD_PICTURES)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
obj=${DD_OBJ:-$out/obj}
mkdir -p "$out" "$obj"
src="$root/platform/vgx/src"
flags=(-std=c++20 -O1 -g0 -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$root/tests" -I"${KHR_INCLUDE:-/work/khr/include}")
if [[ "${DD_SKIP_BUILD:-0}" != 1 ]]; then
  objs=()
  for unit in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texdecode vgx_texcomp vgx_stats vgx_backend_gl vgx_autoq; do
    nice -n 10 "${CXX:-g++}" "${flags[@]}" -c "$src/$unit.cpp" -o "$obj/$unit.o"
    objs+=("$obj/$unit.o")
  done
  nice -n 10 "${CXX:-g++}" "${flags[@]}" "$root/tests/vgx_dd_handover_fuzz_gl.cpp" "$root/platform/vgx/host/vgx_host_egl.cpp" "${objs[@]}" -lEGL -lGLESv2 -pthread -ldl -o "$out/vgx_dd_handover_fuzz_gl"
fi
run() { # tag mode [env...]
  local tag=$1 mode=$2; shift 2
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_TEXMEMO=0 GXV_LOG=0 GXV_SPLIT=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 GXV_SOFTXFORM=32 GXV_DIRECT_DISPLAY_BACKOFF=0 \
    GXV_SEAM68=1 GXV_SEAM72=1 GXV_EFBSWAP2_BACKOFF=1 GXV_DIRECT_DISPLAY="$mode" "$@" "$out/vgx_dd_handover_fuzz_gl" > "$out/$tag.log" 2> "$out/$tag.err" || true
  grep '^shown ' "$out/$tag.log" > "$out/$tag.pic" || { echo "FAILED: $tag: no pictures"; tail -5 "$out/$tag.err"; exit 1; }
  grep '^FAIL' "$out/$tag.log" && { echo "FAILED: $tag"; exit 1; }
  grep -E '^(fuzz|recover):' "$out/$tag.log" | sed "s/^/$tag /"
}
off=(GXV_EFBSWAP=0 GXV_EFBSWAP2=0)
on=(GXV_EFBSWAP=1 GXV_EFBSWAP2=1 GXV_HRW=5 GXV_DD_DYN=1)
one() { # tag env... (ref: the run compared with)
  local tag=$1; shift
  run "$tag-off" 0 "${ref[@]}" "$@" > /dev/null
  run "$tag-on" 1 "${on[@]}" "$@"
  cmp "$out/$tag-off.pic" "$out/$tag-on.pic" || { echo "FAILED: $tag: pictures differ"; exit 1; }
}
n=${DD_PICTURES:-400}
ref=("${off[@]}")
for s in ${DD_SEEDS:-1 2 5}; do one "s$s" DD_FUZZ="$s" DD_PICTURES="$n"; done
# (a change of the render size: a capture made before it is resampled when the texture has its own storage, and stays as it is when it holds an EFB buffer: up to some 400 pixels at
# edges inside the shown captures, with the hand-overs alone too. So the reference has the hand-overs here, without the direct display)
ref=(GXV_EFBSWAP=1 GXV_EFBSWAP2=1)
for s in ${DD_RUNG_SEEDS:-4 11}; do one "r$s" DD_FUZZ="$s" DD_PICTURES="$n" DD_RUNGS=1 GXV_AUTOQ=1; done
ref=("${off[@]}")
one recover DD_RECOVER=1
last=$(sed -n 's/^recover: \([0-9]*\) of.*/\1/p' "$out/recover-on.log")
[[ "$last" -ge 75 ]] || { echo "FAILED: after the time without video memory only $last of 100 pictures are shown directly"; exit 1; }
echo "PASS the same pictures, no buffer touched while the screen has it, the direct display is back after a time without video memory"
