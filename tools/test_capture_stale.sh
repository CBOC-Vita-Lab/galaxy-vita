#!/usr/bin/env bash
# The screen-capture texture across a scene change and across a 60 Assist partial draw (GXV_CAPTURE_FRESH, GXV_HRW_COPY_CARRY): the game's own director and camera cover against stubs.
#   tools/test_capture_stale.sh [output-dir]     (clang++; host only)
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
printf '#include <string>\n#include <iterator>\n#include <cstdarg>\n' > "$out/pre.h"  # (before compat.h: it renames the wide printf functions)
clang++ -std=c++20 -I platform/vgx/src -I platform/include tests/hrw_copy_carry_test.cpp -o "$out/carry"
"$out/carry"
clang++ -std=c++20 -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fms-extensions -w -Wno-register -fno-exceptions \
  -include "$out/pre.h" -include platform/include/port/compat.h -Iplatform/include -Idecomp/include -Idecomp/libs/JSystem/include -Idecomp/libs/RVL_SDK/include \
  -Idecomp/libs/nw4r/include -Idecomp/libs/RVLFaceLib/include \
  decomp/src/Game/Screen/CaptureScreenDirector.cpp decomp/src/Game/Camera/CameraCover.cpp tests/capture_stale_test.cpp -o "$out/stale"
GXV_CAPTURE_FRESH=0 "$out/stale"
GXV_CAPTURE_FRESH=1 "$out/stale"
