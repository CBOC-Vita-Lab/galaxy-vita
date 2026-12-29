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
# The load under the star select (#56): 65 ms stalls, the longest turn in the player's log there.
selOld=$(GXV_AUDIO_LOADQ_MS=200 GXV_AUDIO_LOADQ_SELECT=0 "$out/t" 65 select); selNew=$(GXV_AUDIO_LOADQ_MS=200 "$out/t" 65 select)
echo "select, 3.2.4: $selOld"; echo "select, fixed: $selNew"
(( $(get "$selOld" late) >= 1 )) || { echo "FAIL: star select: no hole with the old rule" >&2; exit 1; }
(( $(get "$selNew" late) == 0 && $(get "$selNew" underruns) == 0 )) || { echo "FAIL: star select load" >&2; exit 1; }
echo "ai load queue: star select load covered"
# Load, wait for the choice, load: a star taken after 1.2 s (the menu's sounds at the normal depth by then) and one taken at once.
slow=$(GXV_AUDIO_LOADQ_MS=200 "$out/t" 65 select 1200); fast=$(GXV_AUDIO_LOADQ_MS=200 "$out/t" 65 select 60)
echo "choice after 1.2 s: $slow"; echo "choice at once: $fast"
for r in "$slow" "$fast"; do
    (( $(get "$r" late) == 0 && $(get "$r" underruns) == 0 && $(get "$r" early) == 0 && $(get "$r" afterMs) <= 55 )) || { echo "FAIL: star select, load on both sides of the choice" >&2; exit 1; }
done
(( $(get "$slow" menuMs) <= 60 )) || { echo "FAIL: star select: the menu's sounds are late" >&2; exit 1; }
echo "ai load queue: both sides of the choice covered, normal depth while the menu waits"
