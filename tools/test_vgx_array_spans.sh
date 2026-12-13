#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -f "$out/spans"; rmdir "$out"' EXIT
flags=(-O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
if [[ ${1:-} == bench ]]; then flags=(-O3 -DNDEBUG); fi
link=(-Wl,--gc-sections)
if [[ $(uname -s) == Darwin ]]; then link=(-Wl,-dead_strip); fi
"${CXX:-clang++}" -std=c++17 "${flags[@]}" -DPORT_RUNTIME_DIAGNOSTICS=0 -DPORT_LOGGING=0 \
    -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -ffunction-sections -fdata-sections \
    tests/vgx_array_spans.cpp "${link[@]}" -o "$out/spans"
UBSAN_OPTIONS=halt_on_error=1 "$out/spans" "$@"
