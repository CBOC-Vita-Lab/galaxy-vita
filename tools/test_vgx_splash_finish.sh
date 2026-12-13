#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/splash-finish.XXXXXX")
trap 'rm -rf "$out"' EXIT
cd "$root"
sed -n -e '/^void RenderTickerPicture(/,/^}/p' -e '/^void TickerDelay(/,/^}/p' -e '/^bool DirectBlockIdle(/,/^}/p' \
    -e '/^void SaveTimes(/,/^}/p' -e '/^void Finish(const char\* why/,/^}/p' \
    platform/vgx/vita/vgx_host_galaxy_vita.cpp > "$out/splash_finish.inc"
"${CXX:-clang++}" -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -Iplatform/vgx/src -Iplatform/vgx/vita -I"$out" tests/vgx_splash_finish.cpp -o "$out/test"
cd "$out"
./test
