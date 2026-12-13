#!/usr/bin/env bash
# Host test of the frame capture/replay (platform/vgx/src/vgx_framecap*.h, tests/vgx_framecap.cpp, the FEW_FRAMECAP/FEW_FRAMEREPLAY part of
# tests/vgx_fe_work.cpp): the pure serialization test, then capture a picture of the J3D-shaped fixture and replay it through the front end
# under two settings. Passes when the pure test passes, the replay's primitive counts match the live picture, and the warm picture's hash
# is the same in every warm run and under both settings (GXV_SPLIT=0 and 1).
#   tools/test_vgx_framecap.sh [picture]     (CXX: host compiler, default g++; build in $OUT)
set -euo pipefail
cd "$(dirname "$0")/.."
pic=${1:-5}
cxx=${CXX:-g++}
out=${OUT:-${TMPDIR:-/tmp}/vgx_framecap}
mkdir -p "$out"
common=(-std=c++17 -g -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -pthread)
$cxx "${common[@]}" -O1 -fsanitize=address,undefined -Wall -Wextra tests/vgx_framecap.cpp -o "$out/pure"
"$out/pure"
srcs=(tests/vgx_fe_work.cpp platform/vgx/src/vgx_state.cpp platform/vgx/src/vgx_draw.cpp platform/vgx/src/vgx_fesplit.cpp
      platform/vgx/src/vgx_dlcache.cpp platform/vgx/src/vgx_guestmem.cpp platform/vgx/src/vgx_bpsync.cpp platform/vgx/src/vgx_shadergen.cpp
      platform/vgx/src/vgx_texcache.cpp platform/vgx/src/vgx_texdecode.cpp platform/vgx/src/vgx_stats.cpp platform/vgx/src/vgx_backend_null.cpp platform/vgx/src/vgx_texcomp.cpp)
$cxx "${common[@]}" -O1 "${srcs[@]}" -o "$out/few"
FEW_FRAMECAP=$pic FEW_FRAMECAP_FILE="$out/pic.gxfc" "$out/few" $((pic + 3)) 1 >"$out/capture.log" 2>&1
test -s "$out/pic.gxfc"
fail=0; ref=""
for split in 0 1; do
  GXV_SPLIT=$split FEW_FRAMEREPLAY="$out/pic.gxfc" FEW_RUNS=6 "$out/few" >"$out/replay$split.out" 2>"$out/replay$split.err"
  grep -q "^replay: .*: SAME$" "$out/replay$split.err" || { echo "FAIL: replay under GXV_SPLIT=$split does not match the live picture"; tail -1 "$out/replay$split.err"; fail=1; }
  warm=$(grep '^replay [3-6]:' "$out/replay$split.out" | awk '{print $3}' | sort -u)
  [ "$(echo "$warm" | wc -l)" = 1 ] || { echo "FAIL: warm runs differ under GXV_SPLIT=$split"; fail=1; }
  [ -z "$ref" ] && ref=$warm
  [ "$warm" = "$ref" ] || { echo "FAIL: warm hash differs between GXV_SPLIT=0 and 1 ($ref vs $warm)"; fail=1; }
done
[ $fail = 0 ] && echo "framecap host test: passed (warm hash $ref)"
exit $fail
