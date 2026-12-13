#!/usr/bin/env bash
# GXV_MARINE_BATCH, the front end's side (tests/vgx_marine_batch_stream.cpp). The game's side: tools/test_marine_clip.sh.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-/tmp/vgx_marine_batch_stream}
cxx=${CXX:-clang++}
mkdir -p "$out"
cd "$root"
srcs=(tests/vgx_marine_batch_stream.cpp platform/vgx/src/vgx_state.cpp platform/vgx/src/vgx_draw.cpp platform/vgx/src/vgx_fesplit.cpp
      platform/vgx/src/vgx_dlcache.cpp platform/vgx/src/vgx_guestmem.cpp platform/vgx/src/vgx_bpsync.cpp platform/vgx/src/vgx_shadergen.cpp
      platform/vgx/src/vgx_texcache.cpp platform/vgx/src/vgx_texdecode.cpp platform/vgx/src/vgx_stats.cpp platform/vgx/src/vgx_backend_null.cpp
      platform/vgx/src/vgx_texcomp.cpp)
"$cxx" -std=c++17 -O2 -g -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -pthread "${srcs[@]}" -o "$out/marine-batch"
for soft in 32 16 128 0; do
  for split in 0 1; do
    env GXV_SOFTXFORM=$soft GXV_SPLIT=$split GXV_ABSIDX=0 "$out/marine-batch" 2>/dev/null
  done
done
env GXV_SOFTXFORM=32 GXV_SPLIT=0 GXV_ABSIDX=1 "$out/marine-batch" 2>/dev/null
echo "PASS: marine snow batches make the single quads' records"
