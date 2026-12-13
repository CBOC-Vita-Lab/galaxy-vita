#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -f "$out/bank"; rmdir "$out"' EXIT
flags=(-O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
if [[ ${1:-} == bench ]]; then flags=(-O3 -DNDEBUG -DPORT_RUNTIME_DIAGNOSTICS=0 -DPORT_LOGGING=0); fi
if [[ ${SCALAR:-0} == 1 ]]; then flags+=(-DVGX_NO_NEON); fi
link=(-Wl,--gc-sections)
if [[ $(uname -s) == Darwin ]]; then link=(-Wl,-dead_strip -Wl,-undefined,dynamic_lookup); fi
"${CXX:-clang++}" -std=c++17 "${flags[@]}" -pthread -ffunction-sections -fdata-sections \
    -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party tests/vgx_sl_bank.cpp \
    platform/vgx/src/vgx_{draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,stats,backend_null,texcomp}.cpp \
    "${link[@]}" -o "$out/bank"
export UBSAN_OPTIONS=halt_on_error=1 GXV_REGSHADOW=1 GXV_SLDELTA=1
if [[ ${1:-} == bench ]]; then
    GXV_FECUT_SLHOT=1 GXV_SL_BANK=1 "$out/bank" 1 bench
else
    for compact in 0 1; do
        for mode in 0 1 2; do
            GXV_FECUT_SLHOT=$compact GXV_SL_BANK=$mode "$out/bank" "$mode"
        done
    done
fi
