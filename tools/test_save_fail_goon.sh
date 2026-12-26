#!/usr/bin/env bash
# GXV_SAVE_FAIL_GOON: the game's own save and error sequences after a save that failed, with the switch on and off.
#   tools/test_save_fail_goon.sh [output-dir]     (clang++; host only)
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
printf '#include <string>\n#include <iterator>\n#include <cstdarg>\n' > "$out/pre.h"  # (before compat.h: it renames the wide printf functions)
clang++ -std=c++20 -g -fno-access-control -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fms-extensions -w -Wno-register -fno-exceptions \
  -ffunction-sections -Wl,--gc-sections -include "$out/pre.h" -include platform/include/port/compat.h -Iplatform/include -Idecomp/include -Idecomp/libs/JSystem/include \
  -Idecomp/libs/RVL_SDK/include -Idecomp/libs/nw4r/include -Idecomp/libs/RVLFaceLib/include \
  decomp/src/Game/System/{NANDErrorSequence,SaveDataHandleSequence,NANDManager,NerveExecutor}.cpp decomp/src/Game/LiveActor/{Spine,Nerve,ActorStateKeeper,ActorStateBase}.cpp \
  tests/save_fail_goon.cpp -o "$out/goon"
GXV_SAVE_FAIL_GOON=1 "$out/goon" on
GXV_SAVE_FAIL_GOON=0 "$out/goon" off
