#!/usr/bin/env bash
# GXV_BE_PREP (platform/vgx/src/vgx_be_prep.h, .inc): uniform images made on a helper core. No game data, no Vita. Passes when
#   - tests/be_prep_test.cpp: the images are the draws' own bytes, and the hand-over holds (plain, ThreadSanitizer, AddressSanitizer);
#   - tests/vgx_be_prep.cpp: the console's path over a model of vitaGL: every setting gives each draw its own values (also under ThreadSanitizer), and a build that
#     does not refuse a draw which begins a scene (VGX_BEPREP_NEG=1) is caught;
#   - with EGL (Mesa): tests/vgx_shadowfill_gl.cpp's pictures are the same with =0, 1, 2 and 3.
#   tools/test_vgx_be_prep.sh     (OUT=<dir>; NO_GL=1 leaves the pictures out)
set -uo pipefail
cd "$(dirname "$0")/.."
out=${OUT:-$(mktemp -d)}; mkdir -p "$out"; fail=0
inc="-Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party"
for san in none thread address,undefined; do
    f=; [ $san = none ] || f=-fsanitize=$san
    g++ -std=gnu++20 -O1 -g -Wall -Wextra $f $inc tests/be_prep_test.cpp -lpthread -o "$out/unit" || exit 2
    "$out/unit" > "$out/unit.log" 2>&1 && ! grep -q "Sanitizer\|runtime error" "$out/unit.log" || { echo "FAIL be_prep_test ($san)"; tail -5 "$out/unit.log"; fail=1; }
    echo "$san: $(head -1 "$out/unit.log")"
done
model() { # out flags...
    local o=$1; shift
    nice "${CXX_BACKEND:-clang++}" -std=c++20 -O1 -DNDEBUG -w -D__VGX_VITA__=1 -DPORT_RUNTIME_DIAGNOSTICS=0 "$@" -include tests/asynclink_glshim.h -include psp2/gxm.h -Iarmhf/glstub \
        -Itests/autoq_clock_stubs $inc -Itests -ffunction-sections -fdata-sections tests/vgx_be_prep.cpp platform/vgx/src/vgx_shadergen.cpp platform/vgx/src/vgx_autoq.cpp \
        -lpthread -Wl,--gc-sections -o "$o" || exit 2
}
model "$out/model"
for shadow in 0 1; do for m in 0 1 2 3 5 6; do GXV_LOG=0 "$out/model" $m $shadow || { echo "FAIL model =$m shadows $shadow"; fail=1; }; done; done
NO_HELPER=1 GXV_LOG=0 "$out/model" 1 1 | grep "images used 0 " || { echo "FAIL model: three cores"; fail=1; }
model "$out/neg" -DVGX_BEPREP_NEG=1
GXV_LOG=0 "$out/neg" 3 1 > "$out/neg.log" 2>&1 && { echo "FAIL control: a draw that begins a scene was not refused, and nothing noticed"; fail=1; }
if [ -z "${NO_TSAN:-}" ]; then
    model "$out/tsan" -fsanitize=thread -g
    for m in 1 3; do GXV_LOG=0 "$out/tsan" $m 1 > "$out/tsan.log" 2>&1 && ! grep -q ThreadSanitizer "$out/tsan.log" || { echo "FAIL model under ThreadSanitizer =$m"; grep -A12 -m1 "ThreadSanitizer\|FAIL" "$out/tsan.log"; fail=1; }; done
fi
if [ -z "${NO_GL:-}" ] && [ -f /usr/include/EGL/egl.h ]; then
    o=()
    for u in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq; do
        nice g++ -std=c++20 -w -O1 $inc -pthread -c platform/vgx/src/$u.cpp -o "$out/$u.o" || exit 2; o+=("$out/$u.o")
    done
    g++ -std=c++20 -w -O1 $inc -pthread "${o[@]}" tests/vgx_shadowfill_gl.cpp platform/vgx/host/vgx_host_egl.cpp -lEGL -lGLESv2 -o "$out/gl" || exit 2
    V="LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 GXV_SPLIT=1 GXV_FIX_DSTA=1 GXV_DSTALPHA_ZERO=1 GXV_NODISCARD=1 GXV_TEVWRAP=2 GXV_PALROWS=1 GXV_FS_REGS=1 SF_TRIPLE=1 GXV_FIX_TEVIN=1 GXV_FIX_TEXOFF=1 GXV_PX_NOOP=1 GXV_PX_DEADCLEAR=1 GXV_PX_SCISSOR=1 GXV_RIGIDMERGE=1 SF_RW=128 SF_RH=128"
    for w in "SF_STENCIL=1 GXV_SHADOW_STENCIL=1" "SF_SILH=1 GXV_SILH_GATE=1 GXV_SHADOW_STENCIL=1" "SF_STENCIL=1 GXV_SHADOW_STENCIL=1 GXV_CORNERPASS=1 GXV_EFBSWAP2=1 GXV_EFBSWAP=1 SF_HOOK=1 GXV_BE_MERGE=1"; do
        for m in 0 1 2 3; do env $V $w GXV_BE_PREP_MIN=1 GXV_BE_PREP_LOG=4 GXV_BE_PREP=$m "$out/gl" > "$out/gl.$m" 2>&1 || { echo "FAIL pictures =$m: $w"; fail=1; }; done
        for m in 1 2 3; do cmp -s <(grep -E '^frame|FAIL' "$out/gl.0") <(grep -E '^frame|FAIL' "$out/gl.$m") || { echo "FAIL pictures: =$m differs from =0: $w"; fail=1; }; done
        grep -q 'images used [1-9]' "$out/gl.2" && grep -q 'images used [1-9]' "$out/gl.3" || { echo "FAIL pictures: no image was used: $w"; fail=1; }
        echo "pictures: $(grep -c '^frame' "$out/gl.0") equal ($w); $(grep -h -o 'images used [0-9]* (made by the back end [0-9]*)' "$out/gl.3" | tail -1)"
    done
fi
[ $fail = 0 ] && echo "PASS: GXV_BE_PREP"
exit $fail
