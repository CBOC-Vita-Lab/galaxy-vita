#!/usr/bin/env bash
# Host test of the pure logic of GXV_TILESAVE (gpu-beach): the scan, the tripwire, the census and the log line (tests/vgx_tilesave_test.cpp), plain and under ASan + UBSan
# where the sanitizer runtimes exist. No GL, no SDK.
#   tools/test_vgx_tilesave.sh [output-dir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
inc=(-I"$root/platform/vgx/src" -I"$root/platform/include" -I"$root/platform/vgx/third_party")
nice -n 10 "${CXX:-g++}" -std=gnu++20 -O1 -g -Wall -Wextra "${inc[@]}" "$root/tests/vgx_tilesave_test.cpp" -o "$out/vgx_tilesave_test"
"$out/vgx_tilesave_test"
if nice -n 10 "${CXX:-g++}" -std=gnu++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra "${inc[@]}" "$root/tests/vgx_tilesave_test.cpp" -o "$out/vgx_tilesave_test_asan" 2>"$out/asan-build.log"; then
  "$out/vgx_tilesave_test_asan" | tail -1
else
  echo "note: no sanitizer build on this host (see $out/asan-build.log)"
fi
