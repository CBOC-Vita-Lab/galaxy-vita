#!/usr/bin/env bash
# GXV_FIX_SUSCALE: an indirect lookup sharing its coordinate with a colour texture of another size, against GX's integer path, on real generated shaders (Mesa).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
src="$root/platform/vgx/src"
# (the null back end has a stub of the context's maker as well: renamed here)
"${CXX:-clang++}" -std=c++20 -O1 -g0 -DCreateContext=NullCreateContext -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -c "$src/vgx_backend_null.cpp" -o "$out/null.o"
"${CXX:-clang++}" -std=c++20 -O1 -g0 -DVGX_NO_NEON -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" "$root/tests/vgx_suscale_gl.cpp" \
  "$src/vgx_state.cpp" "$src/vgx_fesplit.cpp" "$src/vgx_dlcache.cpp" "$src/vgx_guestmem.cpp" "$src/vgx_bpsync.cpp" "$src/vgx_shadergen.cpp" \
  "$src/vgx_texcache.cpp" "$src/vgx_texcomp.cpp" "$src/vgx_texdecode.cpp" "$out/null.o" "$root/platform/vgx/host/vgx_host_egl.cpp" -lEGL -lGLESv2 -pthread -o "$out/vgx_suscale_gl"
export LIBGL_ALWAYS_SOFTWARE=1 GXV_NO_SHADERLIST=1 GXV_SPLIT=0
for texts in "" "GXV_TEVWRAP=2 GXV_FIX_TEVIN=1 GXV_FS_HALF=1 GXV_FS_TRIM=1 GXV_IND_PRECOMP=1 GXV_IND_VS=1 GXV_FS_REGS=1"; do
  echo "== [$texts] GXV_FIX_SUSCALE=1"; env $texts GXV_FIX_SUSCALE=1 "$out/vgx_suscale_gl" 1
  echo "== [$texts] GXV_FIX_SUSCALE=0 (as before: the unequal cases must be wrong)"; env $texts GXV_FIX_SUSCALE=0 "$out/vgx_suscale_gl" 0
done
