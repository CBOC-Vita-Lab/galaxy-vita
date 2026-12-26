#!/usr/bin/env bash
# GXV_TURN_ELASTIC / GXV_PENDING_PAY on the host model (with the Honeyhive restart window of the console) and the "turn-cost:" line. bash tools/test_turn_elastic.sh
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/turn-elastic.XXXXXX")
for t in turn_elastic_model turn_cost_test; do
    "${CXX:-g++}" -std=c++17 -O2 -Wall -Wextra -I"$root/platform/include" "$root/tests/$t.cpp" -o "$out/$t"
    "$out/$t"
done
