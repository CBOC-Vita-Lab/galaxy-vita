#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/Game/Animation" "$tmp/Game/Effect" "$tmp/Game/Util"
touch "$tmp/Game/Animation/XanimePlayer.hpp" "$tmp/Game/Effect/SyncBckEffectInfo.hpp" "$tmp/Game/Util/MathUtil.hpp"
cxx="${CXX:-c++}"
"$cxx" -std=c++17 -DTARGET_PC=1 -Wall -Wextra -Werror -include tests/glibc_fabs_shim.h \
    -I"$tmp" -Iplatform/include -Idecomp/include -Idecomp/libs/RVL_SDK/include tests/bck_checker.cpp -o "$tmp/bck_checker"
"$tmp/bck_checker"
echo "test_bck_checker: PASS (production checker matches pre-refactor decisions)"
