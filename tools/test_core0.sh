#!/usr/bin/env bash
# core0 (11 Dec 2026) host checks of the game-thread switches of that day, all default 0:
#   GXV_MEMEQ       tests/memeq.cpp: port::memeq::Equal against memcmp(...) == 0 (every length and alignment, one differing byte at every position, long blocks,
#                   the joint-matrix shape, the three modes); the PC path under ASan + UBSan, the console's NEON path under qemu-arm; a negative control that must fail
#   GXV_FRAMESP     tests/frame_sp.cpp: the packed stack range against thread identity with 12 real threads, and the packing rules; PC (64-bit) and ARM (32-bit, qemu);
#                   a negative control that must fail
#   GXV_CPULOD_PTR  tests/perf32_cpulod_memo.cpp with the switch off and on (the memo against the old search, ASan + UBSan, two threads, names at many addresses),
#                   and a negative control (the slot trusted without the pointer test) that must fail
# GXV_SHV_KNOB and GXV_OCEAN_PF have no arithmetic to compare (a kept constant; cache hints): GXV_SHV_KNOB=2 verifies itself on the console.
#   bash tools/test_core0.sh [outdir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d "${TMPDIR:-/tmp}/core0.XXXXXX")}
mkdir -p "$out"
CXX=${CXX:-g++}
ARMCXX=${ARMCXX:-arm-linux-gnueabihf-g++}
QEMU=${QEMU_ARM:-$(command -v qemu-arm || command -v qemu-arm-static || echo qemu-arm)}
ARMFLAGS="-march=armv7-a -mfpu=neon -mfloat-abi=hard -mthumb -static"
must_fail() {  # must_fail <what> <command...>
  local what=$1; shift
  if "$@" > "$out/neg.txt" 2>&1; then echo "negative control ($what) PASSED (it must fail): FAIL"; exit 1; else echo "negative control ($what) fails as it must"; fi
}
"$CXX" -std=gnu++17 -O1 -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$root/platform/include" "$root/tests/memeq.cpp" -o "$out/memeq"
"$out/memeq"
"$ARMCXX" -std=gnu++17 -O2 -Wall $ARMFLAGS -I"$root/platform/include" "$root/tests/memeq.cpp" -o "$out/memeq-arm"
"$QEMU" "$out/memeq-arm" | tee "$out/memeq-arm.txt"
grep -q "path: NEON" "$out/memeq-arm.txt" || { echo "the ARM build did not take the NEON path: FAIL"; exit 1; }
"$ARMCXX" -std=gnu++17 -O2 -DMEMEQ_NEG=1 $ARMFLAGS -I"$root/platform/include" "$root/tests/memeq.cpp" -o "$out/memeq-arm-neg"
must_fail "memeq without its tail, NEON" "$QEMU" "$out/memeq-arm-neg"
"$CXX" -std=gnu++17 -O1 -DMEMEQ_NEG=1 -I"$root/platform/include" "$root/tests/memeq.cpp" -o "$out/memeq-neg"
must_fail "memeq without its tail, PC" "$out/memeq-neg"

"$CXX" -std=gnu++17 -O1 -g -Wall -pthread -I"$root/platform/include" "$root/tests/frame_sp.cpp" -o "$out/frame_sp"
"$out/frame_sp"
"$ARMCXX" -std=gnu++17 -O2 -Wall $ARMFLAGS -pthread -I"$root/platform/include" "$root/tests/frame_sp.cpp" -o "$out/frame_sp-arm"
"$QEMU" "$out/frame_sp-arm"
"$CXX" -std=gnu++17 -O1 -DFRAMESP_NEG=1 -pthread -I"$root/platform/include" "$root/tests/frame_sp.cpp" -o "$out/frame_sp-neg"
must_fail "a stack range without its upper end" "$out/frame_sp-neg"

"$CXX" -std=gnu++17 -O1 -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -pthread -I"$root/platform/include" "$root/tests/perf32_cpulod_memo.cpp" -o "$out/cpulod_memo"
GXV_CPULOD_PTR=0 "$out/cpulod_memo"
GXV_CPULOD_PTR=1 "$out/cpulod_memo"
"$CXX" -std=gnu++17 -O1 -DCPULOD_PTR_NEG=1 -pthread -I"$root/platform/include" "$root/tests/perf32_cpulod_memo.cpp" -o "$out/cpulod_ptr_neg"
must_fail "a pointer memo that trusts its slot" env GXV_CPULOD_PTR=1 "$out/cpulod_ptr_neg"
echo "test_core0: PASS"
