#!/usr/bin/env bash
# GXV_PTCL_IDLE (and GXV_PTCL_CULLCB under it) host check: tests/jpa_ptcl_idle.cpp. The real JPA units with GX as a recorder of every register.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d "${TMPDIR:-/tmp}/jpa-ptcl-idle.XXXXXX")}
mkdir -p "$out"
D=$root/decomp
flags=(-std=gnu++17 -O1 -DTARGET_PC=1 -DNDEBUG=1 -DVERSION=0 -fshort-wchar -fsigned-char -fno-strict-aliasing -fwrapv -fms-extensions
       -fno-exceptions -fno-rtti -w -Wno-register -include string -include "$root/platform/include/port/compat.h"
       -I"$root/platform/include" -I"$D/include" -I"$D/libs/JSystem/include" -I"$D/libs/RVL_SDK/include" -I"$D/libs/nw4r/include")
objs=()
for f in JParticle/JPAResource JParticle/JPAParticle JParticle/JPAEmitter JParticle/JPADynamicsBlock JParticle/JPABaseShape JParticle/JPAExTexShape \
         JParticle/JPAExtraShape JParticle/JPAChildShape JParticle/JPAMath JMath/JMATrigonometric JMath/JMath JSupport/JSUList; do
    "${GAMECXX:-clang++}" "${flags[@]}" -c "$D/src/JSystem/$f.cpp" -o "$out/${f#*/}.o"
    objs+=("$out/${f#*/}.o")
done
"${CC:-gcc}" -O1 -I"$root/platform/include" -I"$D/libs/RVL_SDK/include" -include stdint.h -include "$root/tests/glibc_fabs_shim.h" -w -c "$root/platform/src/sdk/mtx.c" -o "$out/mtx.o"
"${GAMECXX:-clang++}" "${flags[@]}" -c "$root/tests/jpa_ptcl_idle.cpp" -o "$out/test.o"
"${CXX:-g++}" -std=c++17 -O1 -c "$root/tests/jpa_ptcl_idle_stubs.cpp" -o "$out/stubs.o"
"${CXX:-g++}" "$out/test.o" "${objs[@]}" "$out/mtx.o" "$out/stubs.o" -o "$out/jpa_ptcl_idle"
"$out/jpa_ptcl_idle"
# negative control: a stripe counted as plain (its first strip then reads another emitter's TEV register 0): must FAIL
"${GAMECXX:-clang++}" "${flags[@]}" -DPORT_PTCL_IDLE_NEG=1 -c "$D/src/JSystem/JParticle/JPAResource.cpp" -o "$out/JPAResource.o"
"${CXX:-g++}" "$out/test.o" "${objs[@]}" "$out/mtx.o" "$out/stubs.o" -o "$out/neg"
if "$out/neg" > "$out/neg.txt"; then echo "negative control PASSED (it must fail): FAIL"; exit 1; else echo "negative control fails as it must"; fi
