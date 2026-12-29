#!/usr/bin/env bash
# Host test of GXV_DVD_GIVEUP_S: the game's loader on the real disc layer when a file is gone or cannot be read (tests/load_giveup.cpp). Needs only clang++.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^namespace {$/,$p' decomp/src/Game/System/FileRipper.cpp > "$tmp/ripper.inc"
nice clang++ -std=c++20 -O1 -g -fms-extensions -DTARGET_PC=1 -DPORT_PLATFORM_CODE=1 -DPORT_RUNTIME_DIAGNOSTICS=0 -DPORT_LOGGING=1 -w \
  -I"$tmp" -Iplatform/include -Idecomp/libs/RVL_SDK/include tests/load_giveup.cpp -lpthread -Wl,--unresolved-symbols=ignore-all -static -o "$tmp/check"
"$tmp/check"
