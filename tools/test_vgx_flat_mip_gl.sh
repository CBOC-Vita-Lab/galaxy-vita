#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-c++}" -std=c++20 -O2 -Iplatform/vgx/src -Iplatform/include \
  -Iplatform/vgx/third_party -I"${KHR_INCLUDE:-/usr/include}" tests/vgx_flat_mip_gl.cpp \
  platform/vgx/host/vgx_host_egl.cpp platform/vgx/src/vgx_shadergen.cpp -lEGL -lGLESv2 -o "$out/flat-mip"
"$out/flat-mip"
