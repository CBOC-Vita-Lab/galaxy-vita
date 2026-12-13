#!/usr/bin/env bash
# Host test for GXV_FS_MIXFOLD (matcomp312): fold rules against every mix code form (fp32 / fp16), and generated texts rendered with the fold off / on.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/vgx_mixfold_gl"
CXX="${CXX:-c++}"

inc=()
[[ -n "${KHR_INCLUDE:-}" ]] && inc=(-I"$KHR_INCLUDE")
"$CXX" -std=c++20 -O2 -Wall -Wextra -Wno-unused-function ${inc[@]+"${inc[@]}"} \
  -I"$ROOT/platform/vgx/src" -I"$ROOT/platform/vgx/third_party" -I"$ROOT/platform/include" -I"$ROOT/tests" \
  "$ROOT/tests/vgx_mixfold_gl.cpp" "$ROOT/platform/vgx/host/vgx_host_egl.cpp" "$ROOT/platform/vgx/src/vgx_shadergen.cpp" \
  -lEGL -lGLESv2 -o "$OUT"

echo "=== default flags (classic generator) ==="
"$OUT"
echo "=== release flags (REGS + ATEARLY + ATFAST + HALF + TRIM + FINCLAMP + TEXREUSE + PROJ + CANON) ==="
GXV_FS_REGS=1 GXV_FS_ATEARLY=1 GXV_FS_ATFAST=1 GXV_FS_HALF=1 GXV_FS_HALF_FOG=1 GXV_FS_TRIM=1 GXV_FS_TRIM_PARTS=47 GXV_FS_FINCLAMP=1 \
  GXV_FS_TEXREUSE=1 GXV_FS_PROJ=1 GXV_TEVIN_CANON=2 GXV_FS_ADEAD=1 GXV_FS_NOCOLOR=1 GXV_TEVIN_PREWRAP=1 GXV_FIX_TEVIN=1 "$OUT"
echo "=== REGS only ==="
GXV_FS_REGS=1 "$OUT"
