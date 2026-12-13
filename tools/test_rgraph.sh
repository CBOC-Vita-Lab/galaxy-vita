#!/usr/bin/env bash
# rgraph: the pure planner (platform/vgx/src/vgx_rgraph.h) against a brute-force model of the console's depth / stencil memory, and the logged
# pictures' shapes (tests/rgraph_test.cpp). The back end's use of it: tools/test_rgraph_backend.sh.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/rgraph.XXXXXX")
trap 'rm -rf "$out"' EXIT
${CXX:-g++} -std=c++17 -O2 -Wall -Wextra -Werror "$root/tests/rgraph_test.cpp" -o "$out/t"
"$out/t"
echo "rgraph: PASS"
