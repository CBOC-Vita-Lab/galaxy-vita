#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/direct-boot-warm.XXXXXX")
trap 'rm -rf "$out"' EXIT
cd "$root"
src=platform/vgx/src
extra=()
if [[ $(uname -s) == Darwin ]]; then extra+=(-Wl,-undefined,dynamic_lookup); fi
sed -n '/^extern "C" int port_vgx_vita_direct_boot_fading(void) {/,/^}/p' platform/vgx/vita/vgx_host_galaxy_vita.cpp > "$out/direct_boot_fade.inc"
"${CXX:-clang++}" -std=c++17 -O1 -DNDEBUG -D__VGX_VITA__=1 -Iarmhf/glstub -Itests -Itests/autoq_clock_stubs -Iplatform/include \
    -I"$src" -Iplatform/vgx/third_party -I"$out" tests/vgx_direct_boot_warm.cpp "$src/vgx_shadergen.cpp" "$src/vgx_autoq.cpp" \
    -lpthread ${extra[@]+"${extra[@]}"} -o "$out/test"
cd "$out"
./test
