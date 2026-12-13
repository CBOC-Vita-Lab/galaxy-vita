#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
out=${OUT:-$(mktemp -d)}
mkdir -p "$out"
cxx=${CXX:-c++}
srcs=(tests/vgx_fe_work.cpp platform/vgx/src/vgx_state.cpp platform/vgx/src/vgx_draw.cpp platform/vgx/src/vgx_fesplit.cpp
      platform/vgx/src/vgx_dlcache.cpp platform/vgx/src/vgx_guestmem.cpp platform/vgx/src/vgx_bpsync.cpp platform/vgx/src/vgx_shadergen.cpp
      platform/vgx/src/vgx_texcache.cpp platform/vgx/src/vgx_texdecode.cpp platform/vgx/src/vgx_stats.cpp platform/vgx/src/vgx_backend_null.cpp
      platform/vgx/src/vgx_texcomp.cpp tests/vgx_drawmemo_link_stubs.cpp)
"$cxx" -std=c++17 -O2 -g -include tests/vgx_drawmemo_host_compat.h -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -pthread "${srcs[@]}" -o "$out/few"
"$cxx" -std=c++17 -Wall -Wextra -Werror -Iplatform/vgx/src tests/vgx_drawmemo.cpp -o "$out/memo-unit"
"$out/memo-unit"
frames=${1:-320}
workloads=("FEW_JPA=200 FEW_JPAVAR=1" "FEW_BIG=36 FEW_BYPASS=65 FEW_JPA=80")
for seed in 1 2; do
  for workload in "${workloads[@]}"; do
    env $workload GXV_DRAW_MEMO=0 GXV_SPLIT=0 "$out/few" "$frames" "$seed" > "$out/base.txt" 2> "$out/base.err"
    grep -q 'drawmemo-host: cache allocations 0' "$out/base.err" || { echo "FAIL: disabled mode allocated memo storage"; exit 1; }
    for mode in 1 2; do
      env $workload GXV_DRAW_MEMO=$mode GXV_SPLIT=0 "$out/few" "$frames" "$seed" > "$out/memo.txt" 2> "$out/memo.err"
      cmp -s "$out/base.txt" "$out/memo.txt" || { echo "FAIL: mode $mode changes command buffers ($workload seed $seed)"; exit 1; }
      grep -q 'drawmemo-host: cache allocations 1' "$out/memo.err" || { echo "FAIL: active mode did not allocate exactly once"; exit 1; }
      if [[ "$mode" == "1" ]]; then
        grep -Eq 'draw-memo: GXV_DRAW_MEMO=1 .* mismatches 0' "$out/memo.err" || { echo "FAIL: memo summary missing ($workload seed $seed)"; exit 1; }
        if [[ "$workload" == "FEW_JPA=200 FEW_JPAVAR=1" ]]; then
          grep -Eq 'draw-memo: GXV_DRAW_MEMO=1 .* hits [1-9][0-9]*' "$out/memo.err" || { echo "FAIL: no production memo hits ($workload seed $seed)"; exit 1; }
        fi
      else
        grep -Eq 'draw-memo: GXV_DRAW_MEMO=2 .* mismatches 0' "$out/memo.err" || { echo "FAIL: production verification mismatched ($workload seed $seed)"; exit 1; }
        if [[ "$workload" == "FEW_JPA=200 FEW_JPAVAR=1" ]]; then
          grep -Eq 'draw-memo: GXV_DRAW_MEMO=2 .* verify [1-9][0-9]* mismatches 0' "$out/memo.err" || { echo "FAIL: no production verification comparisons ($workload seed $seed)"; exit 1; }
        fi
      fi
    done
  done
done
echo "test_vgx_drawmemo: PASS (exact helper mutations; production modes 0/1/2 command buffers identical)"
