#!/usr/bin/env bash
# Whole recording of the README ("Record a profile again"), for a machine that has the armhf toolchain (clang with the arm-linux-gnueabihf
# target, arm-linux-gnueabihf-g++ and its sysroot), qemu-arm (or qemu-arm-static), VITASDK and the cooked game data.
#   tools/pgo/record_all.sh <work-dir> <cooked-data-dir>
# Environment:
#   ROUTES="name:seconds ..."  default: every route below, longest first. A name that begins with "tourq" is played in Quality, the rest in PICTURE_MODE
#   PICTURE_MODE=60|30         the console's picture mode (default 60 = Performance, the release default; tools/pgo/gen_vita_env.py)
#   PAR=1                      routes played at the same time; JOBS=2 ninja jobs
#   WEIGHTS="name:n ..."       a route's counts n times in the merge (default: the three single-stage routes of the heavy stages, 3 each)
#   EXTRA_GXV="A=1 B=2"        more switches, over the console's defaults
#   OLD_PROFILE=<file>         an earlier profile for the comparison at the end (default: the tree's own)
#   QEMU_ARM, SYSROOT, TIMEOUT as in run_route.sh.
# <work-dir> should be NEW for a new source: ninja knows nothing of a changed route or switch, and a route whose run directory exists is kept (that is what
# makes an interrupted recording go on; delete the directory to play the route again).
# Exit: 0 profile written and verified, 1 no usable profile, 3 profile written and verified but there are warnings (<work-dir>/warnings.txt).
set -euo pipefail
[ $# -eq 2 ] || { sed -n '2,17p' "$0"; exit 2; }
W=$1; DATA=$2; SRC=$(cd "$(dirname "$0")/../.." && pwd); mkdir -p "$W"; W=$(cd "$W" && pwd)
stamp() { echo "== $(date '+%F %T') $*"; }
WARN="$W/warnings.txt"; : > "$WARN"
warn() { echo "WARNING: $*" | tee -a "$WARN"; }
stamp "switches"
"$SRC/tools/test_pgo_env.sh"
stamp "profile runtime"
[ -f "$W/rt/libclang_rt.profile-armhf.a" ] || "$SRC/tools/pgo/build_profile_rt.sh" "$W/rt"
[ -d "$W/case-shim" ] || python3 -I "$SRC/tools/vgx_build/make_case_shim.py" "$SRC" "$W/case-shim" > "$W/case-shim.log"
export CPATH="$W/case-shim" VITASDK=${VITASDK:-/opt/vitasdk}
stamp "configure"
cmake -S "$SRC/armhf" -B "$W/obj" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$SRC/armhf/toolchain.cmake" -DCMAKE_BUILD_TYPE= \
      -DARMHF_PGO_GEN=ON -DARMHF_PGO_GEN_RENDERER=ON -DARMHF_VGX_BACKEND=gl-stub -DARMHF_VITA_RUNTIME_FLAGS=ON \
      -DARMHF_PROFILE_RT="$W/rt/libclang_rt.profile-armhf.a" > "$W/configure.log" 2>&1 || { tail -20 "$W/configure.log"; exit 1; }
if grep -A3 "CMake Warning" "$W/configure.log"; then warn "cmake: see $W/configure.log (without the Vita SDK's library headers the renderer's profile matches less well)"; fi
stamp "instrumented build (log: $W/build.log)"
nice ninja -C "$W/obj" -j"${JOBS:-2}" game > "$W/build.log" 2>&1 || { grep -E "error:|undefined reference|FAILED" "$W/build.log" | head -30; tail -5 "$W/build.log"; exit 1; }
# the console's defaults of THIS tree: entry.cpp's, the bundle's and the Settings start-up's for the picture mode
for m in 60 30; do python3 -I "$SRC/tools/pgo/gen_vita_env.py" --picture-mode $m > "$W/vita_env.$m.sh"; done
# a tree the console build or Vita3K has run on is in the Vita's bucket layout, which the harness cannot read: a flat view of links
if [ -n "$(find "$DATA/files" -maxdepth 2 -type d -name '_bk[0-9][0-9]' -print -quit)" ]; then
  [ -d "$W/data-flat" ] || python3 -I "$SRC/tools/pgo/flat_view.py" "$DATA" "$W/data-flat"
  DATA=$W/data-flat
fi
export QEMU_ARM=${QEMU_ARM:-$(command -v qemu-arm || command -v qemu-arm-static || echo qemu-arm)}
mkdir -p "$W/runs"
R="$SRC/tools/pgo/routes"
# route, game seconds (README, "What it covers"). tour5 / tour20 / tour21: Honeyhive, Beach Bowl and the Observatory alone, 90 s each.
ALL="tour12:1150 tour13:1150 tour14:1150 tour15:1150 tour2:805 tour8:780 tour9:780 tour10:780 tourq:780 tour7:685 tour11:655 tour6:565 tour3:525 tour:485
     tour4:425 tour16:420 tour17:420 tour18:420 tour19:420 tour5:335 tour20:335 tour21:335 opening:140"
WEIGHTS=${WEIGHTS-tour5:3 tour20:3 tour21:3}
# run_route.sh exits 1 when no picture was saved (the routes save none): that is normal, 124 / 137 (time-out) and 128+n (a signal) are not.
play() {
  local name=$1 secs=$2 mode=${PICTURE_MODE:-60} rc=0
  case $name in tourq*) mode=30;; esac
  # shellcheck disable=SC1090
  . "$W/vita_env.$mode.sh"
  EXTRA_ENV="$VITA_ENV ${EXTRA_GXV:-}" "$SRC/tools/pgo/run_route.sh" "$W/obj/game" "$DATA" "$R/$name.txt" "$W/runs/$name" "$secs" > "$W/runs/$name.txt" 2>&1 || rc=$?
  echo "$rc" > "$W/runs/$name.rc"
  stamp "route $name done: $(tail -1 "$W/runs/$name.txt")"
}
names=()
for spec in ${ROUTES:-$ALL}; do
  name=${spec%%:*}; names+=("$name")
  if [ -s "$W/runs/$name/route.profraw" ]; then stamp "route $name: $W/runs/$name exists, kept"; continue; fi
  rm -rf "${W:?}/runs/$name"   # (an interrupted run: no counters)
  while [ "$(jobs -rp | wc -l)" -ge "${PAR:-1}" ]; do wait -n || true; done
  stamp "route $name (${spec##*:} game s)"
  play "$name" "${spec##*:}" &
done
wait
inputs=(); raws=0
for name in "${names[@]}"; do
  raw="$W/runs/$name/route.profraw"; log="$W/runs/$name/console.log"; rc=$(cat "$W/runs/$name.rc" 2>/dev/null || echo "?")
  case $rc in 0|1) ;; *) warn "route $name ended with exit code $rc (see $log)";; esac
  if ! [ -s "$raw" ]; then warn "route $name wrote no raw profile (see $log)"; continue; fi
  if ! llvm-profdata-18 show "$raw" > /dev/null 2> "$W/runs/$name.show"; then warn "route $name: raw profile unreadable: $(head -1 "$W/runs/$name.show")"; continue; fi
  # the stages a tour asked for and the ones it got to (a stage that never ends its play holds the rest: another route has those)
  asked=$(sed -n 's/^#!env PETARI_STAGE=//p' "$R/$name.txt" | tr ',' '\n' | grep -c . || true); got=$(grep -c "tour: jumping to" "$log" || true)
  echo "  $name: $got of $asked stage(s) entered"
  if [ "$asked" -gt 0 ] && [ "$got" -eq 0 ]; then echo "  $name: no stage line in its log (verify_profile.py says what was played)"; fi
  n=1; for x in $WEIGHTS; do [ "${x%%:*}" = "$name" ] && n=${x##*:}; done
  inputs+=("--weighted-input=$n,$raw"); raws=$((raws + 1))
done
[ $raws -gt 0 ] || { echo "no raw profile was written"; exit 1; }
stamp "merge $raws raw profile(s) (weights: ${WEIGHTS:-none})"
llvm-profdata-18 merge --sparse -o "$W/all.profdata" "${inputs[@]}" 2> "$W/merge.log" || { cat "$W/merge.log"; exit 1; }
if [ -s "$W/merge.log" ]; then warn "llvm-profdata: $(head -3 "$W/merge.log" | tr '\n' ' ')"; fi
llvm-profdata-18 merge --text -o "$W/all.txt" "$W/all.profdata"
sed -E -i "s#^$SRC/(decomp|platform|vita)/#/source/\\1/#" "$W/all.txt"
python3 -I - "$W/all.txt" <<'PY'
import re, sys
path = sys.argv[1]
drop_rx = re.compile(r"(?:^|;)_ZN3vgx6CmdBuf5clearEv$|NoInitAlloc(?:ator)?.*(?:_M_default_append|__append)|NK?(?:12_GLOBAL__N_1)?(?:3vgx6beprep|.*7beprepx|.*6prepgl)")   # (the last three: GXV_BE_PREP cannot run without vitaGL; no record = not taken for cold)
with open(path, encoding="utf-8", errors="surrogateescape") as f:
    blocks = f.read().strip("\n").split("\n\n")
keep = []
dropped = 0
for block in blocks:
    blines = block.split("\n")
    j = 0
    while j < len(blines) and (blines[j].startswith("#") or blines[j].startswith(":")):
        j += 1
    func = blines[j] if j < len(blines) else ""
    if func and drop_rx.search(func):
        dropped += 1
        if j > 0:
            keep.append("\n".join(blines[:j]))
    else:
        keep.append(block)
with open(path, "w", encoding="utf-8", errors="surrogateescape") as f:
    f.write("\n\n".join(keep) + "\n")
print(f"{dropped} summary-skewing records dropped")
PY
llvm-profdata-18 merge --sparse -o "$W/smg.profdata" "$W/all.txt"
rm -f "$W/smg.profdata.gz"; gzip -9 -n -k "$W/smg.profdata"
leaks=$(llvm-profdata-18 merge --text -o - "$W/smg.profdata" | python3 -I -c '
import re, sys
rx = re.compile(r"^/(?!source/).*/(?:decomp|platform|vita)/")
print(sum(1 for line in sys.stdin if rx.search(line)))
')
stamp "profile: $W/smg.profdata(.gz), $leaks line(s) naming a host path (must be 0)"
[ "$leaks" -eq 0 ] || { echo "$leaks host path(s) left in $W/smg.profdata" >&2; exit 1; }
stamp "verify"
python3 -I "$SRC/tools/pgo/verify_profile.py" "$W/smg.profdata.gz" --old "${OLD_PROFILE:-$SRC/tools/pgo/smg.profdata.gz}" | tee "$W/verify.txt" || { echo "the profile does not hold the console's hot loops: do NOT use it"; exit 1; }
if grep -E "^  WARN" "$W/verify.txt" >> "$WARN"; then :; fi
n=$(grep -c . "$WARN" || true)
stamp "done: $raws of ${#names[@]} routes, $n warning(s)"
[ "$n" -eq 0 ] || { cat "$WARN"; exit 3; }
