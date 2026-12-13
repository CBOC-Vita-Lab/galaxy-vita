#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
link=()
if [[ $(uname -s) == Darwin ]]; then link=(-Wl,-dead_strip,-undefined,dynamic_lookup); fi
"${CXX:-c++}" -std=c++17 -O1 -pthread -DPORT_RUNTIME_DIAGNOSTICS="${DIAGNOSTICS:-1}" -DPORT_LOGGING="${DIAGNOSTICS:-1}" \
    -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party \
    tests/vgx_texproof.cpp platform/vgx/src/vgx_{state,draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,stats,backend_null,texcomp}.cpp \
    "${link[@]}" -o "$out/texproof"
"$out/texproof"
"$out/texproof" compression
export GXV_FS_REGS=1 GXV_FS_ATFAST=1 GXV_IND_VS=1 GXV_IND_PRECOMP=1 GXV_TEXVEC2=1 GXV_VSOUT=1
export GXV_DISCARD_BLEND=1 GXV_WATER_PIPE=3 GXV_FOLDREGS=1 GXV_NO_SHADERLIST=1 GXV_SPLIT=0
GXV_WATER_TAIL=0 "$out/texproof" tail
for cache in 0 1; do
    GXV_RSCACHE=$cache GXV_WATER_TAIL=1 "$out/texproof" tail enabled
done
GXV_TEVIN_CANON=2 GXV_FIX_TEVIN=1 GXV_TEVWRAP=2 GXV_FS_HALF=1 GXV_FS_TRIM=1 GXV_FS_TRIM_PARTS=47 \
    GXV_FS_FINCLAMP=1 GXV_FS_PROJ=1 GXV_RSCACHE=1 GXV_SPLIT=1 GXV_WATER_TAIL=1 "$out/texproof" tail enabled
