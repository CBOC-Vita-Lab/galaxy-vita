#!/usr/bin/env bash
# GXV_INDCAP_COVER (#60) on Mesa: tests/vgx_indcap_cover_gl.cpp.   tools/test_vgx_indcap_cover_gl.sh [output-dir]     env: KHR_INCLUDE, COVER_SKIP_BUILD=1
# A reader over the whole picture: with the switch at 0 (3.2.4), or in a stage
# without the key indcap_cover, every 2nd capture is left out and those pictures are not the full rate's; at 15 (Beach Bowl, Sea Slide) none is, and every picture is.
# Small readers keep the half rate; several small ones, or a large one that comes before the capture, do not.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
src="$root/platform/vgx/src"
khr=${KHR_INCLUDE:-/work/khr/include}
args=()
for unit in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq; do args+=("$src/$unit.cpp"); done
if [[ "${COVER_SKIP_BUILD:-0}" != 1 ]]; then
  nice -n 10 "${CXX:-g++}" -std=c++20 -O1 -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" \
    "$root/tests/vgx_indcap_cover_gl.cpp" "${args[@]}" "$root/platform/vgx/host/vgx_host_egl.cpp" -lEGL -lGLESv2 -pthread -o "$out/cover"
fi
run() { # run <tag> env...
  local t=$1; shift
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_SPLIT=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 GXV_INDCAP_CAMGATE=1 GXV_INDCAP_SKIP=1 "$@" "$out/cover" > "$out/$t.log" 2>&1 ||
    { echo "FAILED: run $t"; grep -h FAIL "$out/$t.log" || true; exit 1; }
}
fail=0
left() { sed -nE 's/^info left out by the half rate ([0-9]+).*/\1/p' "$out/$1.log"; }
wrong() { diff <(grep ^picture "$out/$1.log") <(grep ^picture "$out/$2.log") | grep -c '^>' || true; }
for k in large small many early; do
  run full-$k TEST_READER=$k GXV_INDCAP_HALFRATE=0
  run old-$k TEST_READER=$k GXV_INDCAP_HALFRATE=1 GXV_INDCAP_COVER=0
  run new-$k TEST_READER=$k GXV_INDCAP_HALFRATE=1 GXV_INDCAP_COVER=15
  run none-$k TEST_READER=$k GXV_INDCAP_HALFRATE=1
  [[ $(wrong old-$k none-$k) == 0 && $(left old-$k) == $(left none-$k) ]] || { echo "FAILED: $k: a stage without the key is not as 3.2.4"; fail=1; }
  echo "$k: captures left out of 24: 3.2.4 $(left old-$k), now $(left new-$k); pictures not as at the full rate: 3.2.4 $(wrong full-$k old-$k), now $(wrong full-$k new-$k)"
  want=1; [[ $k == large ]] && want=11 # (a small reader shows it only while something moves behind it)
  [[ $(left old-$k) -ge 11 && $(wrong full-$k old-$k) -ge $want ]] || { echo "FAILED: $k: the old rule should leave every 2nd capture out and show it"; fail=1; }
  if [[ $k == small ]]; then
    [[ $(left new-$k) == $(left old-$k) ]] || { echo "FAILED: a small reader should keep the half rate"; fail=1; }
  else
    [[ $(left new-$k) == 0 && $(wrong full-$k new-$k) == 0 ]] || { echo "FAILED: $k: a capture was left out"; fail=1; }
  fi
done
[[ $fail == 0 ]] && echo "PASS: indcap cover" || exit 1
