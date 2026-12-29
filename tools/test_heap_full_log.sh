#!/usr/bin/env bash
# Host test of the lines a full game heap and an ending scene leave in the player's log (tests/heap_full_log.cpp). Needs only g++.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^void HeapMemoryWatcher::memoryErrorCallback/,/^}/p' decomp/src/Game/System/HeapMemoryWatcher.cpp > "$tmp/callback.inc"
sed -n '/^void portLogSceneHeaps/,/^}/p' decomp/src/Game/System/GameSystemSceneController.cpp > "$tmp/sceneheaps.inc"
"${CXX:-g++}" -std=c++17 -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=all -I"$tmp" tests/heap_full_log.cpp -o "$tmp/check"
"$tmp/check"
