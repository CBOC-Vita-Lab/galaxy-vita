#!/usr/bin/env bash
# GXV_DECODE_NEON: NEON decode of 16-/8-bit fixed-point attributes + fused position defaults vs the general loops, on an emulated
# Cortex-A9 (qemu-arm; the host x86 build only runs the scalar loops). Knob 0, 1 and 2; also GXV_DECODE=2 under knob 1 through the test.
set -euo pipefail
cd "$(dirname "$0")/.."
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
srcs=(platform/vgx/src/vgx_draw.cpp platform/vgx/src/vgx_fesplit.cpp platform/vgx/src/vgx_dlcache.cpp platform/vgx/src/vgx_guestmem.cpp
      platform/vgx/src/vgx_bpsync.cpp platform/vgx/src/vgx_shadergen.cpp platform/vgx/src/vgx_texcache.cpp platform/vgx/src/vgx_texdecode.cpp
      platform/vgx/src/vgx_texcomp.cpp platform/vgx/src/vgx_stats.cpp platform/vgx/src/vgx_backend_null.cpp)
common=(-std=c++17 -O2 -DPORT_LOGGING=0 -DPORT_RUNTIME_DIAGNOSTICS=1 -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party)
"${CXX:-clang++}" --target=arm-linux-gnueabihf --gcc-toolchain=/usr -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard "${common[@]}" \
  tests/vgx_decode_neon.cpp "${srcs[@]}" -o "$d/arm"
for k in 0 1 2; do GXV_DECODE=1 "${QEMU_ARM:-qemu-arm-static}" -cpu cortex-a9 -L "${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}" "$d/arm" $k; done
"${CXX:-clang++}" "${common[@]}" -DVGX_NO_NEON tests/vgx_decode_neon.cpp "${srcs[@]}" -o "$d/host"
"$d/host" 1
GXV_DECODE=2 "${QEMU_ARM:-qemu-arm-static}" -cpu cortex-a9 -L "${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}" "$d/arm" 1
GXV_DECODE=0 "${QEMU_ARM:-qemu-arm-static}" -cpu cortex-a9 -L "${ARM_SYSROOT:-/usr/arm-linux-gnueabihf}" "$d/arm" 1
