#!/usr/bin/env bash
# Host test of MR::acosEx at and past the end of its table (tests/acos_ex.cpp on the shipped text). Needs only g++. Usage: tools/test_acos_ex.sh [MathUtil.cpp]
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=${1:-decomp/src/Game/Util/MathUtil.cpp}
sed -n '/^    void initAcosTable/,/^    }/p; /^    static inline u32 acosTableIndex/,/^    }/p; /^    f32 acosEx/,/^    }/p' "$src" > "$tmp/acos.inc"
"${CXX:-g++}" -std=c++17 -O1 -g -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -I"$tmp" tests/acos_ex.cpp -o "$tmp/check"
ASAN_OPTIONS=detect_leaks=0 "$tmp/check"
