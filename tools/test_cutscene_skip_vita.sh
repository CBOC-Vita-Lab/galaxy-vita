#!/usr/bin/env bash
# 3.0.3 (GitHub #48): cutscene_skip.cpp Vita dialogue hold-X regression + pointer drag-mode bridge.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
OS_FLAGS=""
[ "$(uname -s)" = "Darwin" ] && OS_FLAGS="-Wl,-undefined,dynamic_lookup"
clang++ -std=c++20 -O1 -g $OS_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer \
    -DTARGET_PC -include "$root/platform/include/port/compat.h" -I"$root/platform/include" \
    "$root/tests/cutscene_skip_vita.cpp" "$root/platform/src/port/cutscene_skip.cpp" \
    -o "$out/cutscene_skip_vita"
"$out/cutscene_skip_vita"
# Also test the real #ifdef __vita__ compile-time default (no runtime override call).
clang++ -std=c++20 -O1 -g $OS_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer \
    -DTARGET_PC -D__vita__ -include "$root/platform/include/port/compat.h" -I"$root/platform/include" \
    "$root/tests/cutscene_skip_vita.cpp" "$root/platform/src/port/cutscene_skip.cpp" \
    -o "$out/cutscene_skip_vita_def"
"$out/cutscene_skip_vita_def"
