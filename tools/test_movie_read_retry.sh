#!/usr/bin/env bash
# The game's own movie player on a drive whose reads fail, with GXV_MOVIE_RETRY on and off.
#   tools/test_movie_read_retry.sh [output-dir]     (clang++; host only)
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
printf '#include <string>\n#include <iterator>\n#include <cstdarg>\n' > "$out/pre.h"  # (before compat.h: it renames the wide printf functions)
clang++ -std=c++20 -g -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -DPORT_RUNTIME_DIAGNOSTICS=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fms-extensions -w -Wno-register -fno-exceptions \
  -include "$out/pre.h" -include platform/include/port/compat.h -Iplatform/include -Idecomp/include -Idecomp/libs/JSystem/include -Idecomp/libs/RVL_SDK/include \
  -Idecomp/libs/nw4r/include -Idecomp/libs/RVLFaceLib/include \
  decomp/src/Game/Screen/THPSimplePlayerWrapper.cpp decomp/src/Game/System/NerveExecutor.cpp decomp/src/Game/LiveActor/{Spine,Nerve,ActorStateKeeper}.cpp tests/movie_read_retry.cpp -o "$out/movie"
GXV_MOVIE_RETRY=1 "$out/movie" on
GXV_MOVIE_RETRY=0 "$out/movie" off
