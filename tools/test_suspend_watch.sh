#!/usr/bin/env bash
# The log lines around the PS button (port/suspend_watch.h). With log files as arguments: how each of those runs ended.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${OUT:-local/suspend-watch}"
mkdir -p "$out"
"${CXX:-g++}" -std=c++20 -O1 -Wall -Wextra -Werror -Iplatform/include tests/suspend_watch.cpp -o "$out/test"
"$out/test" "$@"
