#!/usr/bin/env bash
# copy49: host test of platform/include/port/smallcopy.h and vita/vgx-game/smallcopy_wrap.cpp (GXV_SMALLCOPY) under
# AddressSanitizer + UBSan across -O1 and -O3 on both macOS clang++ and Linux g++, plus optional ARM VitaSDK checks
# (smallcopy_wrap.cpp NEON codegen + smallcopy_aeabi.S Thumb-2 integer assembly).
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-/tmp/copy49-test}
mkdir -p "$out"

. tools/host_san.sh
cxx=${CXX:-}
if [[ -z "$cxx" ]]; then
  cxx=$(host_pick_cxx)
fi

is_gcc=0
if "$cxx" --version 2>&1 | grep -qiE 'gcc|g\+\+|free software foundation' && ! "$cxx" --version 2>&1 | grep -qi 'clang'; then
  is_gcc=1
fi
wrap_extra=()
if [[ "$is_gcc" = 1 ]]; then
  wrap_extra+=(-fno-tree-loop-distribute-patterns)
fi

san=($(host_san "$cxx" -fsanitize=address,undefined -fno-sanitize-recover=undefined))
san_c=()
for f in ${san[@]+"${san[@]}"}; do
  case "$f" in
    -Wl,*|-l*) ;;
    *) san_c+=("$f") ;;
  esac
done
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
export UBSAN_OPTIONS=${UBSAN_OPTIONS:-halt_on_error=1}

for opt in -O1 -O3; do
  # The wrapper unit is compiled -fno-builtin (as on the console); the test unit is not.
  "$cxx" -std=gnu++17 "$opt" -fno-builtin ${wrap_extra[@]+"${wrap_extra[@]}"} ${san_c[@]+"${san_c[@]}"} \
    -Iplatform/include -Itests/copy49_stub -c vita/vgx-game/smallcopy_wrap.cpp -o "$out/wrap$opt.o"
  "$cxx" -std=gnu++17 "$opt" ${san_c[@]+"${san_c[@]}"} \
    -Iplatform/include -Itests/copy49_stub -c tests/copy49_smallcopy_test.cpp -o "$out/test$opt.o"
  "$cxx" ${san[@]+"${san[@]}"} -pthread "$out/wrap$opt.o" "$out/test$opt.o" -o "$out/t$opt"

  echo "== host ($cxx $opt): header + NEON/fallback wrappers + census"
  "$out/t$opt"
  echo "== host ($cxx $opt): IsUncachedCdram [0x60000000, 0x80000000) + WC burst"
  "$out/t$opt" cdram
  echo "== host ($cxx $opt): GXV_SMALLCOPY=0"
  "$out/t$opt" off
  echo "== host ($cxx $opt): GXV_SMALLCOPY_KINDS=2"
  "$out/t$opt" kinds
  echo "== host ($cxx $opt): census never asks newlib for _reent"
  "$out/t$opt" censusreent
done

V=${VITASDK:-/opt/vitasdk}/arm-vita-eabi
G=15.2.0
if [[ -d "$V/include" ]] && command -v clang++ > /dev/null 2>&1 && command -v llvm-objdump > /dev/null 2>&1; then
  FL="--target=arm-vita-eabi --sysroot=$V -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -fsigned-char -fno-short-enums -femulated-tls -fno-pic -munaligned-access -D__vita__ -nostdinc++ -nostdlibinc -isystem $V/include/c++/$G -isystem $V/include/c++/$G/arm-vita-eabi -isystem $V/include/c++/$G/backward -isystem $V/include -std=gnu++17 -fno-exceptions -fno-rtti -fno-builtin -Iplatform/include"
  for opt in -O2 -O3; do
    clang++ $FL "$opt" -Wall -Wextra -c vita/vgx-game/smallcopy_wrap.cpp -o "$out/arm$opt.o"
    llvm-objdump -dr --no-show-raw-insn "$out/arm$opt.o" | awk '/^[0-9a-f]+ <__wrap_/{p=1} /^[0-9a-f]+ <(vgxvita|_GLOBAL|__wrap_sceKernel)/{p=0} p' > "$out/arm$opt.wrap.s"
    if grep -E "\b(ldrd|strd|ldm|stm|ldmia|stmia|stmdb|ldmdb|vldm|vstm)" "$out/arm$opt.wrap.s" | grep -vE "vpush|vpop|\[sp[],]"; then
      echo "FAIL: forbidden multi-word access in the ARM $opt wrappers"
      exit 1
    fi
    if grep -E "R_ARM_THM_(CALL|JUMP24)\s+(memcpy|memmove|memset|sceClibMemcpy)\b" "$out/arm$opt.wrap.s"; then
      echo "FAIL: a wrapper calls the function it stands in for"
      exit 1
    fi
    echo "== ARM clang $opt: compiled; no LDRD/STRD/LDM/STM, no self-call; vector accesses: $(grep -cE 'vld1\.8|vst1\.8|vld1q_|vst1q_' "$out/arm$opt.wrap.s")"
  done
  clang++ --target=arm-vita-eabi -mcpu=cortex-a9 -mthumb -c vita/vgx-game/smallcopy_aeabi.S -o "$out/aeabi.o"
  llvm-objdump -dr --no-show-raw-insn "$out/aeabi.o" > "$out/aeabi.s"
  if grep -E "\b(vld|vst|vpush|vpop|vmov|vdup|q[0-9]|d[0-9]|s[0-9])\b" "$out/aeabi.s"; then
    echo "FAIL: VFP/NEON instruction or register found in smallcopy_aeabi.S"
    exit 1
  fi
  echo "== ARM smallcopy_aeabi.S: pure integer Thumb-2 verified"
fi

if [[ -x "${VITASDK:-/opt/vitasdk}/bin/arm-vita-eabi-g++" ]]; then
  "${VITASDK:-/opt/vitasdk}/bin/arm-vita-eabi-g++" -std=gnu++17 -fsyntax-only -O2 -fno-builtin -fno-tree-loop-distribute-patterns -Iplatform/include -x c++ - <<<'#include "port/smallcopy.h"
void f(void*d,const void*s,unsigned n){portsc::Copy(d,s,n);portsc::Fill(d,1,n);}'
  echo "== arm-vita-eabi-g++ -fsyntax-only: ok"
fi
