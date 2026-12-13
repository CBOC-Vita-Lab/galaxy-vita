#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-c++}" -std=c++20 -O2 -DVGX_WATER_PIPE_TEST -Iplatform/vgx/src -Iplatform/include \
  -Iplatform/vgx/third_party -I"${KHR_INCLUDE:-/usr/include}" tests/vgx_water_pipe_gl.cpp \
  platform/vgx/host/vgx_host_egl.cpp platform/vgx/src/vgx_shadergen.cpp -lEGL -lGLESv2 -o "$out/water"
"$out/water"
GXV_FS_ATEARLY=1 GXV_FS_ATFAST=1 GXV_FS_HALF=1 GXV_FS_TRIM=1 GXV_FS_TRIM_PARTS=47 \
  GXV_FS_FINCLAMP=1 GXV_FS_TEXREUSE=1 GXV_FS_PROJ=1 GXV_TEVIN_CANON=2 GXV_FIX_INDPREV=1 "$out/water"
