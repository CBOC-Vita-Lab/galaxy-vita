#!/usr/bin/env bash
# The over-aligned and nothrow global `new` forms (platform/include/port/new_overloads.h): host hooks, refusal handling, matching deletes.
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/../tests/mp/tmproot.sh"
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-$MP_TMP/new_overloads}
mkdir -p "$out"
cd "$root"
${CXX:-g++} -std=c++20 -O1 -Wall -Wextra -Iplatform/include tests/new_overloads.cpp -o "$out/t"
"$out/t"
echo "new_overloads: PASS"
