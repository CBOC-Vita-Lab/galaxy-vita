#!/usr/bin/env bash
# Mid-scene stream writeback, cache invalidation, and two incomplete vitaGL builds.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -f "$out/be" "$out/shader.o" "$out/autoq.o"; rmdir "$out"' EXIT
cd "$root"
flags=(-std=c++17 -O0 -DNDEBUG -w -D__VGX_VITA__=1 -DPORT_RUNTIME_DIAGNOSTICS=0
       -include tests/dma31_glshim.h -Iarmhf/glstub -Itests/autoq_clock_stubs
       -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party -Itests)
link=(-lpthread)
# Mach-O weak, absent optional Vita APIs are resolved at load time.
if [[ $(uname -s) == Darwin ]]; then link+=(-Wl,-undefined,dynamic_lookup); fi
cxx=${CXX_BACKEND:-clang++}
"$cxx" "${flags[@]}" -c platform/vgx/src/vgx_shadergen.cpp -o "$out/shader.o"
"$cxx" "${flags[@]}" -c platform/vgx/src/vgx_autoq.cpp -o "$out/autoq.o"
build() {
    "$cxx" "${flags[@]}" "$@" tests/midflush31_backend.cpp "$out/shader.o" "$out/autoq.o" "${link[@]}" -o "$out/be"
}
run() {
    local want=$1 result identity
    shift
    result=$(GXV_LOG=0 "$out/be" "$@")
    identity=$(printf '%s\n' "$result" | awk '/^RESULT / {print $3, $4, $14}')
    [[ -n "$identity" ]]
    if [[ -z "${baseline:-}" ]]; then baseline=$identity; fi
    [[ "$identity" == "$baseline" ]]
    printf '%s\n' "$result" | grep -E "^RESULT .* $want"
}
build
run 'flushes=0 stubcalls=0 .* on=0' 0
for mode in 16 10064 10016 20002 30003 30001; do
    run 'flushes=[1-9][0-9]* .* failed=0 .* on=1' "$mode"
done
run 'flushes=0 stubcalls=0 .* failed=1 .* on=0' 16 fail
for hook in MFT_NO_STREAM_FLUSH MFT_NO_STREAM_CACHE; do
    build "-D$hook"
    run 'flushes=0 stubcalls=0 .* failed=0 .* on=0' 30001
done
printf 'midflush stream: PASS\n'
