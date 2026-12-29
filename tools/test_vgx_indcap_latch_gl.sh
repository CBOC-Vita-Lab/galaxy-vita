#!/usr/bin/env bash
# GXV_INDCAP_DECAY / GXV_INDCAP_HALF_PRE (gpucut324) on Mesa: tests/vgx_indcap_latch_gl.cpp.   tools/test_vgx_indcap_latch_gl.sh [output-dir]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$(mktemp -d)}
mkdir -p "$out"
src="$root/platform/vgx/src"
khr=${KHR_INCLUDE:-/work/khr/include}
args=()
for unit in vgx_state vgx_draw vgx_fesplit vgx_dlcache vgx_guestmem vgx_bpsync vgx_shadergen vgx_texcache vgx_texcomp vgx_texdecode vgx_stats vgx_backend_gl vgx_autoq; do args+=("$src/$unit.cpp"); done
if [[ "${LATCH_SKIP_BUILD:-0}" != 1 ]]; then
  nice -n 10 "${CXX:-g++}" -std=c++20 -O1 -I"$src" -I"$root/platform/include" -I"$root/platform/vgx/third_party" -I"$khr" \
    "$root/tests/vgx_indcap_latch_gl.cpp" "${args[@]}" "$root/platform/vgx/host/vgx_host_egl.cpp" -lEGL -lGLESv2 -pthread -o "$out/latch"
fi
# (GXV_INDCAP_COVER=0: the rules of the half rate itself; this reader covers 6 % of the picture. tools/test_vgx_indcap_cover_gl.sh has the size rule)
W="GXV_INDCAP_SKIP=1 GXV_INDCAP_WARMUP=3 GXV_INDCAP_PREDICT=4 GXV_INDCAP_COVER=0 GXV_INDCAP_HELDHALF=0"
H="GXV_INDCAP_HALFRATE=1 GXV_INDCAP_CAMGATE=1"
runs=("off:$W TEST_OFF=1" "decay:$W GXV_INDCAP_DECAY=4" "ownless:$W GXV_INDCAP_DECAY=4 TEST_OWNLESS=1" "pair:$W GXV_INDCAP_DECAY=4 $H GXV_INDCAP_HALF_PRE=1 TEST_PAIR=1"
      "hub:$W GXV_INDCAP_HALFRATE=1 GXV_INDCAP_CAMGATE=2 GXV_INDCAP_HALF_HUB=1 TEST_HUB=1 TEST_TURN=25" "huboff:$W GXV_INDCAP_HALFRATE=1 GXV_INDCAP_CAMGATE=2 TEST_HUB=1 TEST_OFF=1"
      "hoff:$W $H TEST_OFF=1" "half:$W $H GXV_INDCAP_HALF_PRE=1" "cut:$W $H GXV_INDCAP_HALF_PRE=1 TEST_CUT=30" "turn:$W $H GXV_INDCAP_HALF_PRE=1 TEST_TURN=25" "both:$W $H GXV_INDCAP_HALF_PRE=1 GXV_INDCAP_DECAY=4"
      "held:$W $H GXV_INDCAP_HELDHALF=2 TEST_OFF=1" "heldpair:$W $H GXV_INDCAP_HELDHALF=2 TEST_OFF=1 TEST_PAIR=1" "heldhub:$W GXV_INDCAP_HALFRATE=1 GXV_INDCAP_CAMGATE=2 GXV_INDCAP_HELDHALF=2 TEST_OFF=1")
for r in "${runs[@]}"; do
  v=${r%%:*}
  env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_SPLIT=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 LATCH_DUMP="$out/$v.rgba" ${r#*:} "$out/latch" > "$out/$v.log" 2>&1 || true
  grep -E "^info|FAIL" "$out/$v.log" | sed "s/^/[$v] /" || true
  grep -q "^info" "$out/$v.log" || { echo "FAILED: $v did not finish"; tail -5 "$out/$v.log"; exit 1; }
done
if grep -h FAIL "$out"/*.log; then echo "FAILED: a check"; exit 1; fi
python3 -I - "$out" <<'PY'
import re, sys
o = sys.argv[1]; n = 64 * 64 * 4
def load(v): b = open(f"{o}/{v}.rgba", "rb").read(); return [b[i:i+n] for i in range(0, len(b), n)]
base = load("off")
assert base == load("hoff"), "the half rate alone changed a picture without its own reader"
def diff(v):
    r = {}
    for f, (x, y) in enumerate(zip(base, load(v))):
        px = [i // 4 for i in range(0, n, 4) if x[i:i+3] != y[i:i+3]]
        if px: r[f] = (len(px), max(p % 64 for p in px))
    return r
d = diff("decay")
print("decay: pictures that differ from off (picture: pixels, rightmost column):", d)
assert set(d) <= set(range(45, 50)) and 45 in d, "only the returning reader's first picture and the feedback of it"
assert all(c < 16 for _, c in d.values()), "only inside the reader's rectangle"
s = [d.get(f, (0, 0))[0] for f in range(45, 50)]
assert s[1] <= s[0] // 3 and s[3] <= s[1], "the difference shrinks at once"
h = diff("half")
print("half: pictures that differ:", {k: v[0] for k, v in h.items()})
assert all((f < 5 or 45 <= f < 57) and c < 16 for f, (_, c) in h.items()), "only pictures with the reader, only its rectangle"
# GXV_INDCAP_HELDHALF=2 (GXV_OCEAN_LIVE=2's): a copy that only the stage's latch holds is made every 2nd picture; not while its readers are about, in a 60 Assist pair, or in the hub
made = lambda v: [int(x) for x in re.findall(r"^picture \d+ .*?scenes=(\d+)", open(f"{o}/{v}.log").read(), re.M)]
off, held = made("off"), made("held")
fewer = [f for f in range(len(off)) if held[f] < off[f]]
print("held: pictures without their copy:", fewer)
assert all(b - a > 1 for a, b in zip(fewer, fewer[1:])) and all(9 <= f < 45 or f >= 61 for f in fewer) and len(fewer) >= 20, "every 2nd picture of the latch's, none of the reader's"
assert set(diff("held")) <= {45, 46, 47, 48, 49} , "only the returning reader's first picture and the feedback of it"
assert not [f for f in range(20, 41) if made("heldpair")[f] < off[f]] and made("heldhub") == off, "60 Assist pairs and the hub: every copy"
print("PASS: indcap latch")
PY
