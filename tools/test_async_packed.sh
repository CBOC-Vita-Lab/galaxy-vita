#!/usr/bin/env bash
# GXV_ASYNC_PACKED: the console host's own functions (cut out of vgx_host_galaxy_vita.cpp between two lines each) on stand-ins for the file system, the pack, the seed and vitaGL's
# vglCompileShaderPairToCache (which compiles what a plain open does not find, patch 0020).
#   bash tools/test_async_packed.sh [out-dir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
f="$root/platform/vgx/vita/vgx_host_galaxy_vita.cpp"
{ sed -n '/^static bool AsyncPackedOn()/,/^    if (!g_seedFallbackOn.load/p' "$f"; echo '    return failed; }'
  sed -n '/^static std::atomic<uint32_t> g_asyncInflight\[2\];/,/^extern "C" unsigned vgxvita_asyncShaderSettle_v1/p' "$f" | sed '$d'
  sed -n '/^extern "C" int vgxvita_asyncShaderCompile_v1/,/^}/p' "$f"; } > "$out/async_packed.inc"
"${CXX:-g++}" -std=c++17 -O1 -g -Wall -Wextra -DGXV_SHADER_CACHE_PACK=1 -I"$out" -I"$root/platform/include" -I"$root/platform/vgx/src" -I"$root/platform/vgx/third_party" -I"$root/platform/vgx/vita" \
  "$root/tests/async_packed_test.cpp" -o "$out/async_packed_test" -lpthread
"$out/async_packed_test"
GXV_ASYNC_PACKED=0 "$out/async_packed_test"
