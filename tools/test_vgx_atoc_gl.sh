#!/usr/bin/env bash
# aa312 host test for GXV_ATOC (tests/vgx_atoc_gl.cpp): the generated atoc text, and alpha-to-coverage on a 2x multisampled renderbuffer (Mesa llvmpipe).
#   tools/test_vgx_atoc_gl.sh        (KHR_INCLUDE for the Khronos headers if they are not in the system path)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/vgx_atoc_gl"
CXX="${CXX:-c++}"
inc=()
[[ -n "${KHR_INCLUDE:-}" ]] && inc=(-I"$KHR_INCLUDE")
"$CXX" -std=c++20 -O1 -w ${inc[@]+"${inc[@]}"} \
  -I"$ROOT/platform/vgx/src" -I"$ROOT/platform/vgx/third_party" -I"$ROOT/platform/include" -I"$ROOT/tests" \
  "$ROOT/tests/vgx_atoc_gl.cpp" "$ROOT/platform/vgx/host/vgx_host_egl.cpp" "$ROOT/platform/vgx/src/vgx_shadergen.cpp" \
  -lEGL -lGLESv2 -o "$OUT"
export LIBGL_ALWAYS_SOFTWARE=1
echo "=== float shaders ==="
GXV_FS_HALF=0 "$OUT"
echo "=== half shaders (GXV_FS_HALF=1) ==="
GXV_FS_HALF=1 "$OUT"
