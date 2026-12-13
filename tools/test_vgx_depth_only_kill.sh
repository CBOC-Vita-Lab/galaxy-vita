#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I"$root/platform/vgx/src" \
  "$root/tests/vgx_depth_only_kill.cpp" -o "$out/vgx_depth_only_kill"
"$out/vgx_depth_only_kill"
