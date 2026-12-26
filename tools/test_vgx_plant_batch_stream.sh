#!/usr/bin/env bash
# GXV_WATERPLANT_BATCH, the front end's side (tests/vgx_plant_batch_stream.cpp). The game's side: tools/test_plant_batch.sh.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-/tmp/vgx_plant_batch_stream}
cxx=${CXX:-clang++}
mkdir -p "$out"
cd "$root"
srcs=(tests/vgx_plant_batch_stream.cpp platform/vgx/src/vgx_state.cpp platform/vgx/src/vgx_draw.cpp platform/vgx/src/vgx_fesplit.cpp
      platform/vgx/src/vgx_dlcache.cpp platform/vgx/src/vgx_guestmem.cpp platform/vgx/src/vgx_bpsync.cpp platform/vgx/src/vgx_shadergen.cpp
      platform/vgx/src/vgx_texcache.cpp platform/vgx/src/vgx_texdecode.cpp platform/vgx/src/vgx_stats.cpp platform/vgx/src/vgx_backend_null.cpp
      platform/vgx/src/vgx_texcomp.cpp)
"$cxx" -std=c++17 -O2 -g -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -pthread "${srcs[@]}" -o "$out/plant-batch"
for soft in 0 32; do
  env GXV_SOFTXFORM=$soft GXV_SPLIT=0 GXV_ABSIDX=0 "$out/plant-batch" 2>/dev/null
done
echo "PASS: sea grass batches make the strips' triangles"
