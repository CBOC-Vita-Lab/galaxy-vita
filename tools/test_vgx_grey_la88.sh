#!/usr/bin/env bash
# GXV_GREY_LA88 host proof (tests/vgx_grey_la88.cpp): grey palette textures go as LA88 and expand to the old RGBA8 bytes; colour and mipmapped ones do not.
#   tools/test_vgx_grey_la88.sh       (BASE_ROOT=<full tree> when this tree is sparse)
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
base=${BASE_ROOT:-$root}
pick() { if [ -f "$root/$1" ]; then echo "$root/$1"; else echo "$base/$1"; fi; }
out=${OUT:-$(mktemp -d)}
[ -z "${OUT:-}" ] && trap 'rm -rf "$out"' EXIT
srcs=()
for u in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats vgx_backend_null; do
    srcs+=("$(pick platform/vgx/src/$u.cpp)")
done
link=(-Wl,--gc-sections)
if [[ $(uname -s) == Darwin ]]; then link=(-Wl,-dead_strip); fi
"${CXX:-c++}" -std=c++20 -O1 -g -DVGX_NO_NEON -ffunction-sections -fdata-sections -I"$root/platform/include" -I"$root/platform/vgx/src" -I"$base/platform/vgx/src" -I"$base/platform/vgx/third_party" \
    "$(pick tests/vgx_grey_la88.cpp)" "${srcs[@]}" "${link[@]}" -pthread -o "$out/vgx_grey_la88"
fail=0
for m in 0 1 2; do
    env GXV_LA88=1 GXV_MIPGEN=1 GXV_MIPCLAMP=1 GXV_GREY_LA88=$m "$out/vgx_grey_la88" $m || fail=1
done
exit $fail
