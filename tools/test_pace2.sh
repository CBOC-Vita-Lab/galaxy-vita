#!/usr/bin/env bash
# pace2 (3.1.2): host tests of the pacing measurements and trials: port/feel_meter.h (the "feel:" line), port/sim_clock.h with the real skip rule (GXV_SIM_EXACT,
# the "sim-exact:" line), the deadline model in port/hrw_mp.h (GXV_EVEN60_DEADLINE), the flight rule there (GXV_FLIGHT30), and the display hook's syntax (FeelShown on stubs, as tools/test_pace24.sh does for SmoothShown).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-$(mktemp -d)}; mkdir -p "$out"
cxx=${CXX:-g++}
for t in feel_meter_test sim_clock_test even60_deadline_test flight30_test; do
  "$cxx" -std=c++17 -O1 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=undefined -I"$root/platform/include" "$root/tests/$t.cpp" -o "$out/$t"
  "$out/$t" | tail -1
done
{
  cat <<'STUB'
#include <cstdint>
#include <cstdio>
#include "port/feel_meter.h"
#define PORT_LOGGING 1
namespace vgx { long EnvInt(const char*, long d) { return d; } }
extern "C" void port_log_summary(const char* fmt, ...) __attribute__((weak));
extern "C" void port_log_summary_cb(const char* fmt, ...) __attribute__((weak));
extern "C" int port_screen_quiet(void) __attribute__((weak));
extern "C" int port_scene_loading_active(void) __attribute__((weak));
STUB
  sed -n '/^__attribute__((noinline)) void FeelShown(uint32_t shown, unsigned target) {/,/^}/p' "$root/platform/vgx/vita/vgx_host_galaxy_vita.cpp"
  echo 'int main() { for (uint32_t i = 0; i < 700; ++i) FeelShown(i, 1); return 0; }'
} > "$out/feel_hook.cpp"
"$cxx" -std=c++17 -Wall -Wextra -Werror -I"$root/platform/include" -fsyntax-only "$out/feel_hook.cpp"
echo "vita feel hook: syntax ok"
python3 "$root/tools/check_display_callees.py" --root "$root" >/dev/null
echo "test_pace2: ok"
