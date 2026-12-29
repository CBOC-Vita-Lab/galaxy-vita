#!/usr/bin/env bash
# Host test of the rename guard (vita/vgx-game/rename_guard.c) and of the save and settings writers on a rename that removes its destination first
# (tests/rename_guard.cpp). Needs only gcc / g++. Usage: tools/test_rename_guard.sh [old]   (old: without the guard, must fail)
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
def=
if [ "${1:-}" = old ]; then def=-DOLD; else gcc -O1 -g -Wall -Wextra -D__real_rename=console_rename -c vita/vgx-game/rename_guard.c -o "$tmp/guard.o"; fi
nice g++ -std=c++20 -O1 -g $def -Iplatform/include -Iplatform/src/mp -Idecomp/include tests/rename_guard.cpp $(ls "$tmp"/guard.o 2>/dev/null) \
    platform/src/mp/mp_savefile.cpp platform/src/mp/mp_savecheck.cpp platform/src/mp/mp_config.cpp platform/src/mp/mp_core_sys.cpp platform/src/mp/mp_core_vita.cpp \
    -Wl,--wrap=rename,--wrap=stat -pthread -o "$tmp/check"
"$tmp/check"
# The console's link has it.
grep -q -- '-Wl,--wrap=rename"' vita/vgx-game/CMakeLists.txt && grep -q 'rename_guard\.c' vita/vgx-game/CMakeLists.txt || { echo "FAIL: vita/vgx-game/CMakeLists.txt does not link the guard"; exit 1; }
