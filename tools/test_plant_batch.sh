#!/usr/bin/env bash
# tests/plant_batch.cpp
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -I"$root/platform/include" "$root/tests/plant_batch.cpp" -o "$out/t"
"$out/t"
