#!/usr/bin/env bash
# Merge the .profraw files of the instrumented console eboot (README "Record on the console") into the profile the build takes.
#   tools/pgo/merge_console.sh <out-dir> <pgo.profraw>...
# Writes <out-dir>/smg.profdata and smg.profdata.gz.  The functions with internal linkage carry the path of the source file they
# were compiled from: the game units say /source/source/..., the renderer units the resolved checkout (/home/.../source/...).
# Both are rewritten to /source/..., as record_all.sh does, and build.py (prepare_profile) rewrites that to the checkout it builds.
set -euo pipefail
[ $# -ge 2 ] || { sed -n '2,3p' "$0"; exit 2; }
OUT=$1; shift; mkdir -p "$OUT"
PD=$(command -v llvm-profdata-18 || command -v llvm-profdata) || { echo "llvm-profdata not found" >&2; exit 1; }
"$PD" merge --sparse -o "$OUT/all.profdata" "$@"
"$PD" merge --text -o "$OUT/all.txt" "$OUT/all.profdata"
python3 -I - "$OUT/all.txt" <<'PY'
import re, sys
path = sys.argv[1]
rx = re.compile(r"^/.*?(?=/(?:decomp|platform|vita)/)")
drop_rx = re.compile(r"(?:^|;)_ZN3vgx6CmdBuf5clearEv$|NoInitAlloc(?:ator)?.*(?:_M_default_append|__append)|NK?(?:12_GLOBAL__N_1)?(?:3vgx6beprep|.*7beprepx|.*6prepgl)")   # (the last three: GXV_BE_PREP cannot run without vitaGL; no record = not taken for cold)
with open(path, encoding="utf-8", errors="surrogateescape") as f:
    lines = f.read().split("\n")
n = 0
for i, line in enumerate(lines):
    new = rx.sub("/source", line, count=1)
    if new != line:
        lines[i] = new; n += 1
blocks = "\n".join(lines).strip("\n").split("\n\n")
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
print(f"{n} function names rewritten to /source/..., {dropped} summary-skewing records dropped")
PY
python3 -I - "$OUT/all.txt" <<'PY'
import re, sys
rx = re.compile(r"^/(?!source/).*/(?:decomp|platform|vita)/")
with open(sys.argv[1], encoding="utf-8", errors="surrogateescape") as f:
    for line in f:
        if rx.search(line):
            print("a host path is left in the profile", file=sys.stderr)
            sys.exit(1)
PY
"$PD" merge --sparse -o "$OUT/smg.profdata" "$OUT/all.txt"
gzip -9 -n -c "$OUT/smg.profdata" > "$OUT/smg.profdata.gz"
"$PD" show --detailed-summary "$OUT/smg.profdata" | sed -n '1,12p'
echo "profile: $OUT/smg.profdata.gz"
