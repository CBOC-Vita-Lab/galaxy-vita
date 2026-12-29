#!/usr/bin/env bash
# GXV_GLARE_BISECT's schedule (platform/include/port/glare_bisect.h).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
${CXX:-g++} -std=c++17 -O1 -Wall -Wextra -I"$root/platform/include" "$root/tests/glare_bisect_test.cpp" -o "$out/glare_bisect_test"
env -u GXV_GLARE_BISECT "$out/glare_bisect_test"
GXV_GLARE_BISECT=4 "$out/glare_bisect_test" on
