#!/usr/bin/env bash
# GXV_EFBSWAP2_ADEAD: the texture channels FsTexChannels lists for alpha-dead keys against the generated shaders themselves, drawn on Mesa (tests/vgx_alphalive_gl.cpp).
# Once with the console's shader switches (the list of tools/test_vgx_coldwater_gl.sh), once with none.
#   tools/test_vgx_alphalive_gl.sh [keys] [seed]    (no game data; Khronos headers: KHR_INCLUDE; LDFLAGS as needed)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
src="$root/platform/vgx/src"
nice "${CXX:-g++}" -std=c++20 -O1 -g0 -w -I"${KHR_INCLUDE:-/work/khr/include}" -I"$src" -I"$root/platform/vgx/third_party" -I"$root/platform/include" -I"$root/tests" \
  "$root/tests/vgx_alphalive_gl.cpp" "$root/platform/vgx/host/vgx_host_egl.cpp" "$src/vgx_shadergen.cpp" ${LDFLAGS:-} -lEGL -lGLESv2 -o "$out/t"
export LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1
profile=$(sed -n '/^PROFILE="/,/"$/p' "$root/tools/test_vgx_coldwater_gl.sh" | tr '\n' ' ' | sed 's/^PROFILE="//; s/" *$//')
[[ $profile == *GXV_FS_ADEAD=1* ]] || { echo "FAILED: no switch list"; exit 1; }
echo "== the console's switches"; env $profile "$out/t" "${1:-600}" "${2:-1228}"
echo "== none"; "$out/t" "${1:-600}" "${2:-1228}"
