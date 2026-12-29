#!/usr/bin/env bash
# Host tests of GXV_DATA_FIND: where the game files are and why they cannot be used (tests/data_probe.cpp), and the texts of the actual disc layer and
# bootstrap for the same folders (tests/data_problem.cpp). Needs only g++ and clang++ on the host (no Docker, no game data). Usage: bash tools/test_data_probe.sh
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
export TMPDIR="$out"
nice g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -Iplatform/include tests/data_probe.cpp -o "$out/data_probe"
"$out/data_probe"
nice clang++ -std=c++20 -O1 -g -fms-extensions -DTARGET_PC=1 -DPORT_PLATFORM_CODE=1 -DPORT_RUNTIME_DIAGNOSTICS=0 -DPORT_LOGGING=1 -w \
  -Dport_vsnprintf=vsnprintf -Iplatform/include -Idecomp/libs/RVL_SDK/include tests/data_problem.cpp -lpthread -Wl,--unresolved-symbols=ignore-all -static -o "$out/data_problem" 2>/dev/null
"$out/data_problem"
