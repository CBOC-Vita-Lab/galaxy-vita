#!/usr/bin/env bash
# Host unit test for Melee 8bc19e2 NEON 16-bit indexed DecodeAttr + FEGX-O1 0x5D FxMergeRun parity + q30lock build stamp.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
cxx="${CXX:-clang++}"
srcs=(
  platform/vgx/src/vgx_draw.cpp
  platform/vgx/src/vgx_fesplit.cpp
  platform/vgx/src/vgx_dlcache.cpp
  platform/vgx/src/vgx_guestmem.cpp
  platform/vgx/src/vgx_bpsync.cpp
  platform/vgx/src/vgx_shadergen.cpp
  platform/vgx/src/vgx_texcache.cpp
  platform/vgx/src/vgx_texdecode.cpp
  platform/vgx/src/vgx_texcomp.cpp
  platform/vgx/src/vgx_stats.cpp
  platform/vgx/src/vgx_backend_null.cpp
)
common=(-std=c++20 -O2 -DPORT_LOGGING=0 -DPORT_RUNTIME_DIAGNOSTICS=1 -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party -pthread)
if [ "$(uname -s)" = "Darwin" ]; then common+=(-Wl,-undefined,dynamic_lookup); fi
cd "$root"
"$cxx" "${common[@]}" tests/vgx_decode_idx16_neon.cpp "${srcs[@]}" -o "$out/idx16-neon"
"$out/idx16-neon"
"$cxx" "${common[@]}" -DVGX_NO_NEON tests/vgx_decode_idx16_neon.cpp "${srcs[@]}" -o "$out/idx16-scalar"
"$out/idx16-scalar"
