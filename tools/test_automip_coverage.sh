#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
bin=$(mktemp "${TMPDIR:-/tmp}/automip_coverage_test.XXXXXX")
trap 'rm -f "$bin"' EXIT
"${CXX:-g++}" -std=c++20 -O1 -Wall -Wextra \
    -I"$root/platform/vgx/src" \
    -I"$root/platform/vgx/third_party" \
    -I"$root/platform/include" \
    "$root/tests/automip_coverage_test.cpp" \
    "$root/platform/vgx/src/vgx_texdecode.cpp" \
    -o "$bin"
"$bin"
