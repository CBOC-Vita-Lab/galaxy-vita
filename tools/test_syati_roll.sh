#!/usr/bin/env bash
# Host test of Guppy's first roll on its rail (tests/syati_roll.cpp on the shipped updatePoseByRail). Needs only g++.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=${1:-decomp/src/Game/NPC/Syati.cpp}
sed -n '/^Syati::Syati/,/^}/p' "$src" | grep '_9C' > "$tmp/ctor.inc" || true
sed -n '/^void Syati::updatePoseByRail/,/^}/p' "$src" > "$tmp/pose.inc"
"${CXX:-g++}" -std=c++17 -O0 -w -I"$tmp" tests/syati_roll.cpp -o "$tmp/check"
"$tmp/check"
