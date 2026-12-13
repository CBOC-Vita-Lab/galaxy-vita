#!/usr/bin/env bash
# Compare the modeled GPU-visible uniform bytes across the real backend's upload paths.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -f "$out/uni"; rmdir "$out"' EXIT
link=(-lpthread)
if [[ $(uname -s) == Darwin ]]; then
    link+=(-Wl,-dead_strip,-undefined,dynamic_lookup)
else
    link+=(-Wl,--gc-sections)
fi
"${CXX_BACKEND:-clang++}" -std=c++17 -O0 -DNDEBUG -w -D__VGX_VITA__=1 -DPORT_RUNTIME_DIAGNOSTICS=0 \
    -include tests/asynclink_glshim.h -include psp2/gxm.h -Iarmhf/glstub -Itests/autoq_clock_stubs \
    -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party -Itests -ffunction-sections -fdata-sections \
    tests/vgx_uni_shadow.cpp platform/vgx/src/vgx_shadergen.cpp platform/vgx/src/vgx_autoq.cpp "${link[@]}" -o "$out/uni"
reference=
for fast in 0 1; do
    for mode in off 0 1 2; do
        shadow=1
        small=$mode
        if [[ $mode == off ]]; then shadow=0; small=0; fi
        result=$(GXV_LOG=0 "$out/uni" "$shadow" "$fast" "$small")
        printf 'small=%s %s\n' "$small" "$result"
        digest=$(awk '/^digest / {print}' <<<"$result")
        [[ -n $digest ]]
        if [[ -z $reference ]]; then reference=$digest; fi
        [[ $digest == "$reference" ]]
    done
done
echo "uniform shadow: PASS"
