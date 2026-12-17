#!/usr/bin/env bash
# GXV_OCEAN_MESH / GXV_OCEAN_VIS, the game's side (tests/ocean_mesh.cpp). The front end's side: tools/test_vgx_ocean_grid_stream.sh.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++17 -O2 -fno-strict-aliasing -DTARGET_PC=1 -include "$root/tests/glibc_fabs_shim.h")
if [ "$(uname -s)" = "Darwin" ]; then flags+=(-Wl,-undefined,dynamic_lookup); fi
if [[ ${SAN:-1} == 1 ]]; then flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all); fi
"${CXX:-clang++}" "${flags[@]}" -I"$root/platform/include" -I"$root/decomp/libs/RVL_SDK/include" "$root/tests/ocean_mesh.cpp" -o "$out/mesh"
env -u GXV_OCEAN_MESH -u GXV_OCEAN_VIS "$out/mesh"
GXV_OCEAN_MESH=2 "$out/mesh" 2>/dev/null
GXV_OCEAN_MESH=1 GXV_OVERSCAN=1 "$out/mesh"
GXV_OCEAN_MESH=1 GXV_SOFTXFORM=32 "$out/mesh" 2>/dev/null
GXV_OCEAN_MESH=1 GXV_OCEAN_VIS=2 GXV_SOFTXFORM=32 "$out/mesh" 2>/dev/null
GXV_OCEAN_MESH=1 GXV_OCEAN_VIS=1 GXV_SOFTXFORM=32 "$out/mesh" 2>/dev/null
GXV_OCEAN_MESH=1 GXV_OCEAN_VIS=1 GXV_SOFTXFORM=128 "$out/mesh" 2>/dev/null
echo "PASS: ocean mesh, game side"
