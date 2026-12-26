#!/usr/bin/env bash
# GXV_FE_ORDER on the host: the cells alone (tests/vgx_fe_order.cpp, AddressSanitizer + UBSan), then the real front end (tests/vgx_fe_work.cpp): the same command
# buffers with the switch at 0 and 1 over scene changes, the retained records on, checked (2) and off, the finishing thread on and off; and a sanitizer run.
#   tools/test_vgx_fe_order.sh [frames]      (CXX: host compiler, default g++; OUT: build directory)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
frames=${1:-60}
out=${OUT:-$(mktemp -d)}
mkdir -p "$out"
cxx=${CXX:-g++}
cd "$root"
common=(-std=c++17 -w -g -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -pthread)
san=(-O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
$cxx "${common[@]}" "${san[@]}" tests/vgx_fe_order.cpp -o "$out/cells" && "$out/cells"
srcs=(tests/vgx_fe_work.cpp)
for u in state draw fesplit dlcache guestmem bpsync shadergen texcache texdecode stats backend_null texcomp; do srcs+=("platform/vgx/src/vgx_$u.cpp"); done
[ -x "$out/few" ] || $cxx "${common[@]}" -O2 "${srcs[@]}" -o "$out/few"
[ -x "$out/few-asan" ] || $cxx "${common[@]}" "${san[@]}" "${srcs[@]}" -o "$out/few-asan"
export GXV_STATICCULL=1 GXV_DLWELD=1 GXV_DL_VARIANTS=24 GXV_DIRECT_J3D=1 GXV_FEPLAN=1 GXV_SLPOOL=1 GXV_FECUT_SLHOT=1 GXV_FECUT_HINT=1 GXV_SL_BANK=1 FEW_J3DFMT=1 FEW_CONSOLE=1 FEW_PACKETS=150
fail=0 runs=0
for scene in "FEW_SCENE=15" "FEW_GAME=1 FEW_SCENE_DROP=7 GXV_SL_SCENEDROP=1" "FEW_FUR=8 FEW_PLANTS=40 FEW_MIXED=4 FEW_SCENE=20"; do
  for r in 0 1 2; do for split in 0 1; do
    ref=$(env $scene FEW_RETAINED=$((r > 0)) GXV_RETAINED=$r GXV_SPLIT=$split GXV_FE_ORDER=0 "$out/few" "$frames" 1 2>/dev/null | md5sum)
    new=$(env $scene FEW_RETAINED=$((r > 0)) GXV_RETAINED=$r GXV_SPLIT=$split GXV_FE_ORDER=1 "$out/few" "$frames" 1 2>/dev/null | md5sum)
    runs=$((runs + 1))
    [ "$ref" = "$new" ] || { echo "FAIL: [$scene] GXV_RETAINED=$r GXV_SPLIT=$split: the pictures differ"; fail=1; }
  done; done
  env $scene FEW_RETAINED=1 GXV_RETAINED=1 GXV_SPLIT=1 "$out/few-asan" "$((frames * 2 / 3))" 1 > /dev/null 2> "$out/asan.txt" || { echo "FAIL: sanitizers [$scene]"; grep -m1 -A20 "ERROR\|runtime error" "$out/asan.txt"; fail=1; }
done
[ $fail = 0 ] && echo "PASS: GXV_FE_ORDER 0 and 1 the same in $runs scenes; sanitizers clean (synthetic stream, not Vita timing)"
exit $fail
