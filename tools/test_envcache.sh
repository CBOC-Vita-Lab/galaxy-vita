#!/usr/bin/env bash
# envcache (GXV_ENVCACHE, platform/include/port/env_cache.h, vita/vgx-game/env_wrap.cpp): host tests and the micro-benchmark.
#   tools/test_envcache.sh [seconds-per-concurrent-case] [out-dir]
#     1. tests/envcache_test.cpp under ASan + UBSan, then under ThreadSanitizer, then built for ARMv7 (Cortex-A9 flags) and run under qemu-arm
#     2. tests/envcache_bench.cpp: cost of one getenv with a 500-name environment, library vs the wrapper off vs the table
#     3. arm-vita-eabi syntax check of env_wrap.cpp, as CMake builds it (no dynamic initialiser may appear in it)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
secs=${1:-3}
out=${2:-$(mktemp -d "${TMPDIR:-/tmp}/envcache.XXXXXX")}
mkdir -p "$out"
sdk=${VITASDK:-/opt/vitasdk}
echo "== 1a. ASan + UBSan"
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$root/platform/include" "$root/tests/envcache_test.cpp" -o "$out/t_asan" -pthread
ASAN_OPTIONS=detect_leaks=0 "$out/t_asan" "$secs"   # (the model environment leaks its strings on purpose, as newlib's does)
echo "== 1b. ThreadSanitizer"
g++ -std=c++17 -O1 -g -fsanitize=thread -Wno-tsan -I"$root/platform/include" "$root/tests/envcache_test.cpp" -o "$out/t_tsan" -pthread
"$out/t_tsan" "$secs"
if command -v arm-linux-gnueabihf-g++ >/dev/null && command -v qemu-arm-static >/dev/null; then
  echo "== 1c. ARMv7 (Cortex-A9 flags) under qemu"
  arm-linux-gnueabihf-g++ -std=c++17 -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -Wno-psabi -I"$root/platform/include" "$root/tests/envcache_test.cpp" -o "$out/t_arm" -pthread -static
  qemu-arm-static -cpu cortex-a9 "$out/t_arm" "$secs"
fi
echo "== 2. benchmark (500-name environment)"
g++ -std=c++17 -O2 -I"$root/platform/include" "$root/tests/envcache_bench.cpp" -o "$out/bench"
"$out/bench"
if [[ -x "$sdk/bin/arm-vita-eabi-g++" ]]; then
  echo "== 3. env_wrap.cpp, arm-vita-eabi"
  "$sdk/bin/arm-vita-eabi-g++" -std=gnu++17 -O3 -Wall -Wextra -fno-short-enums -fno-exceptions -fno-rtti -I"$root/platform/include" -c "$root/vita/vgx-game/env_wrap.cpp" -o "$out/env_wrap.o"
  if "$sdk/bin/arm-vita-eabi-nm" "$out/env_wrap.o" | grep -q GLOBAL__sub; then echo "env_wrap.cpp has a dynamic initialiser"; exit 1; fi
  echo "  env_wrap.cpp: ok, no dynamic initialiser"
fi
