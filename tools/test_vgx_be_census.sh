#!/usr/bin/env bash
# The back end's per-draw GL call census (tests/vgx_be_census.cpp): the real Draw over the GL stub, a heavy-picture mix (590 draws a
# picture: runs of one program / layout / render state of the lengths the "be-merge:" census saw, 1-2 textures a draw, a new modelview
# per draw). Every state / bind call the back end makes is compared with a model of GL's own state: a call that sets what GL already
# holds is "redundant"; the back end's caches must leave none (exit 1 otherwise). GXV_BE_FAST2 off and on must give one digest.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -f "$out/census"; rmdir "$out"' EXIT
"${CXX_BACKEND:-g++}" -std=c++17 -O0 -DNDEBUG -w -D__VGX_VITA__=1 -DPORT_RUNTIME_DIAGNOSTICS=0 \
    -include tests/asynclink_glshim.h -include psp2/gxm.h -Iarmhf/glstub -Itests/autoq_clock_stubs \
    -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party -Itests -ffunction-sections -fdata-sections \
    tests/vgx_be_census.cpp platform/vgx/src/vgx_shadergen.cpp platform/vgx/src/vgx_autoq.cpp -lpthread -Wl,--gc-sections -o "$out/census"
ref=
for fast in 0 1; do
    result=$(GXV_LOG=0 "$out/census" "$fast" 20)
    printf 'fast2=%s\n%s\n' "$fast" "$result"
    digest=$(awk '/^draws / {print $4}' <<<"$result")
    [[ -n $digest ]]
    if [[ -z $ref ]]; then ref=$digest; fi
    [[ $digest == "$ref" ]]
done
echo "back-end call census: PASS"
