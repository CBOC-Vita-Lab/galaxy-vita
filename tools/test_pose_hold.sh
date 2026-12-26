#!/usr/bin/env bash
# GXV_POSE_HOLD (hold324): host check of port/pose_hold.h (tests/pose_hold.cpp) and its negative control. bash tools/test_pose_hold.sh
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/pose-hold.XXXXXX")
"${CXX:-g++}" -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I"$root/platform/include" "$root/tests/pose_hold.cpp" -o "$out/pose_hold"
"$out/pose_hold"
if "$out/pose_hold" neg; then echo "the negative control did not fail"; exit 1; fi
echo "negative control fails as it must"
