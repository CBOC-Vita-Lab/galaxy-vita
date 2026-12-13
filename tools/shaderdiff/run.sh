#!/usr/bin/env bash
# Build and run shaderdiff under the game's picture defaults (the switches of the Performance preset that change fragment text).
#   tools/shaderdiff/run.sh --list vgx_shaderlist.bin [--mode 1] [--dump out/]     or   tools/shaderdiff/run.sh --random 2000
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${TMPDIR:-/tmp}/shaderdiff"
CXX="${CXX:-c++}"
"$CXX" -std=c++20 -O2 -Wall -Wextra -Wno-unused-function -I"$ROOT/platform/vgx/src" -I"$ROOT/platform/vgx/third_party" -I"$ROOT/platform/include" \
  "$ROOT/tools/shaderdiff/shaderdiff.cpp" "$ROOT/platform/vgx/src/vgx_shadergen.cpp" -o "$OUT"
export GXV_FS_ATEARLY=1 GXV_FS_ATFAST=1 GXV_FS_HALF=1 GXV_FS_TRIM=1 GXV_FS_TRIM_PARTS=47 GXV_FS_FINCLAMP=1 GXV_FS_TEXREUSE=1 GXV_FS_PROJ=1
export GXV_TEVIN_CANON=2 GXV_FIX_INDPREV=1 GXV_FS_REGS=1 GXV_FS_ADEAD=1 GXV_FS_NOCOLOR=1 GXV_FS_HALF_FOG=1 GXV_NODISCARD=1 GXV_DISCARD_BLEND=1
export GXV_IND_PRECOMP=1 GXV_IND_VS=1 GXV_TEXVEC2=1 GXV_UNIPACK=1 GXV_TEVWRAP=2 GXV_TEVWRAP_ELIDE=1 GXV_TEVIN_PREWRAP=1 GXV_FIX_TEVIN=1 GXV_FIX_LODBIAS=1
exec "$OUT" "$@"
