#!/usr/bin/env bash
# GXV_MARINE_BATCH / GXV_MARINE_FOLD as pictures: the snow's GX stream through the production front end and the GLES back end on Mesa
# (tests/vgx_marine_snow_gl.cpp; no game data). Khronos headers: KHR_INCLUDE (default /usr/include).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
src="$root/platform/vgx/src"
khr=${KHR_INCLUDE:-/usr/include}
sources=(vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq vgx_texcomp)
args=()
for unit in "${sources[@]}"; do args+=("$src/$unit.cpp"); done
if [[ "${MARINE_SKIP_BUILD:-0}" != 1 ]]; then
  nice -n 10 "${CXX:-g++}" -std=c++20 -O1 -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" \
    "$root/tests/vgx_marine_snow_gl.cpp" "${args[@]}" "$root/platform/vgx/host/vgx_host_egl.cpp" \
    -lEGL -lGLESv2 -pthread -o "$out/vgx_marine_snow_gl"
fi
for soft in 32 16 128 0; do
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_SPLIT=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 \
    GXV_SOFTXFORM=$soft "$out/vgx_marine_snow_gl" > "$out/snow-$soft.log" 2>&1 || true
  grep -v "^libunwind" "$out/snow-$soft.log" | grep "^info\|^FAIL\|^PASS: GXV" | sed "s/^/[limit $soft] /"
  grep -q "^PASS: no GL error" "$out/snow-$soft.log" || { echo "FAILED: limit $soft did not finish"; exit 1; }
done
grep -q "^FAIL" "$out"/snow-*.log && { echo "FAILED: a check"; exit 1; }
echo "PASS: marine snow pictures equal (single, batched, no colour channel)"
