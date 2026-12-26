#!/usr/bin/env bash
# GXV_AUDIO_LOADQ_MS (#56): a game that stops for 120 ms during a load leaves holes in the sound with the switch off and none with it on;
# in play the queue is back at its normal depth. tests/ai_load_queue_test.cpp drives the real ai_dsp.cpp.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d "${TMPDIR:-/tmp}/ai-load-queue.XXXXXX")}
mkdir -p "$out"
flags=(-std=c++20 -fwrapv -fms-extensions -DTARGET_PC=1 -DPORT_PLATFORM_CODE=1 -DPORT_RUNTIME_DIAGNOSTICS=1 -m64 -O2 -fno-pie
    -I"$root/platform/include" -I"$root/decomp/include" -I"$root/decomp/libs/JSystem/include"
    -I"$root/decomp/libs/RVL_SDK/include" -I"$root/decomp/libs/nw4r/include" -I"$root/decomp/libs/RVLFaceLib/include"
    -include string -include "$root/platform/include/port/compat.h" -Wno-register -Wno-unknown-pragmas -pthread)
for s in "$root/tests/ai_load_queue_test.cpp" "$root/platform/src/audio/ai_dsp.cpp" "$root/platform/src/audio/dsp_mixer.cpp"; do
    "${CXX:-clang++}" "${flags[@]}" -c "$s" -o "$out/$(basename "$s" .cpp).o"
done
"${CXX:-clang++}" -no-pie -pthread "$out"/*.o -o "$out/t"
off=$(GXV_AUDIO_LOADQ_MS=0 "$out/t" 120); on=$(GXV_AUDIO_LOADQ_MS=200 "$out/t" 120)
echo "off: $off"; echo "on:  $on"
get() { echo "$1" | sed -E "s/.*$2 ([0-9]+).*/\1/"; }
(( $(get "$off" late) >= 4 )) || { echo "FAIL: the stalls left no hole with the switch off" >&2; exit 1; }
(( $(get "$on" late) == 0 && $(get "$on" underruns) == 0 && $(get "$on" early) == 0 )) || { echo "FAIL: switch on" >&2; exit 1; }
(( $(get "$on" afterMs) <= 55 )) || { echo "FAIL: the extra depth did not drain" >&2; exit 1; }
echo "ai load queue: no hole with 120 ms stalls, normal depth again in play"
