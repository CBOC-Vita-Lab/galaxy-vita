#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
src=platform/vgx/src
extra=()
if [[ $(uname -s) == Darwin ]]; then extra+=(-Wl,-undefined,dynamic_lookup); fi
for diagnostics in 0 1; do
    "${CXX:-clang++}" -std=c++17 -O1 -DNDEBUG -D__VGX_VITA__=1 -DPORT_RUNTIME_DIAGNOSTICS=$diagnostics \
        -Iarmhf/glstub -Itests -Itests/autoq_clock_stubs -Iplatform/include -I"$src" -Iplatform/vgx/third_party \
        tests/vgx_flat_mip.cpp "$src/vgx_shadergen.cpp" "$src/vgx_autoq.cpp" -lpthread ${extra[@]+"${extra[@]}"} -o "$out/test"
    (
        cd "$out"
        ./test
        ./test flat
        ./test compact
        ./test flat compact
    )
done
