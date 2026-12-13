#!/usr/bin/env bash
# rgraph: GXV_RG_ZCLEAR in the real back end on the GL stub (tests/rgraph_backend.cpp), built as the console builds it (__VGX_VITA__,
# PORT_RUNTIME_DIAGNOSTICS=0; tools/test_keepdepth31_backend.sh's harness), against a model of the console's depth memory. One process a case.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/rgraph-be.XXXXXX")
trap 'rm -rf "$out"' EXIT
cxx=${CXX_BACKEND:-clang++}
flags=(-std=c++17 -O1 -DNDEBUG -w -D__VGX_VITA__=1 -DPORT_RUNTIME_DIAGNOSTICS=0 -include "$root/tests/dma31_glshim.h" -I"$root/armhf/glstub"
       -I"$root/tests/autoq_clock_stubs" -I"$root/platform/include" -I"$root/platform/vgx/src" -I"$root/platform/vgx/third_party" -I"$root/tests")
nice -n 10 "$cxx" "${flags[@]}" "$root/tests/rgraph_backend.cpp" "$root/platform/vgx/src/vgx_shadergen.cpp" "$root/platform/vgx/src/vgx_autoq.cpp" \
    -o "$out/be" -lpthread
fail=0
for t in off on census drop drop-off drop-ctl inpass stencil; do
    GXV_LOG=0 "$out/be" "$t" || { echo "rgraph back end case $t: FAIL"; fail=1; }
done
[[ $fail -eq 0 ]] || exit 1
echo "rgraph back end: PASS"
