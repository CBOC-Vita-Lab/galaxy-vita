#!/usr/bin/env python3
"""Does a recorded profile hold counts for the code the console really runs?

    python3 -I tools/pgo/verify_profile.py <new .profdata[.gz]> [--old <earlier .profdata[.gz]>] [--also REGEX ...]

Every REQUIRED function below must have a count above 0: they are the front end's hot loops with the release's switches on. The profiles up to 3.2.3
fail here (StateRun<false, 0> has the counts and StateRun<false, 1> no record: the 3.1.2 bundle was off while they were recorded). The WATCHED ones are
functions of the 3.2.4 switches: one without counts is a warning (no route reached it, or Clang inlined it before instrumenting). With --old, the
hottest functions of the earlier profile that have no counts now are listed. Exit 1: a required function has no counts."""
import argparse
import gzip
import re
import subprocess
import sys
import shutil
import tempfile

REQUIRED = [
    ("StateRun<false, 1>", r"StateRunILb0ELi1EE"),
    ("ProcessStreamT<false>", r"_ZN3vgxL14ProcessStreamTILb0EEEjPKhjbb$"),
    ("split::Mtx", r"_ZN3vgx5split3MtxE"),
    ("split::BuildTevC", r"_ZN3vgx5split9BuildTevCE"),
    ("EmitDraw", r"_ZN3vgx8EmitDrawE"),
]
WATCHED = [   # (names as the instrumented objects of the armhf harness hold them)
    ("GXV_SHV_REPEAT / GXV_SHV_JOIN", r"_ZN3vgx11ShvEmitMeshEj|_ZN3vgx10ShvMeshAddE|_ZN3vgx5split12FinishRepeatE"),
    ("GXV_POSE_HOLD", r"_Z24port_pose_hold_materials"),
    ("GXV_PLANT_MERGE", r"PortMergeFillEP|PortMergeJoinEP"),
    ("GXV_WATERPLANT_BATCH", r"_ZN4port10plantbatch7OutsideE"),
    ("GXV_FISH_POSE", r"_ZN4Fish8holdPoseEv$"),
    ("GXV_PTCL_IDLE", r"_Z24port_jpa_idle_draw_group"),
    ("GXV_DL_SHARE", r"DlShareAskEP"),
    ("GXV_HUD_NULL", r"Material16PortDrawsNothingE"),
]


def load(path):
    tool = shutil.which("llvm-profdata-18") or shutil.which("llvm-profdata")
    if not tool:
        sys.exit("verify_profile.py: no llvm-profdata")
    with tempfile.NamedTemporaryFile(suffix=".profdata") as tmp:
        data = open(path, "rb").read()
        tmp.write(gzip.decompress(data) if data[:2] == b"\x1f\x8b" else data)
        tmp.flush()
        text = subprocess.run([tool, "merge", "--text", "-o", "-", tmp.name], check=True, capture_output=True).stdout.decode("utf-8", "replace")
    out = {}
    lines = text.split("\n")
    for i, line in enumerate(lines):
        if line != "# Func Hash:" or i == 0 or i + 5 >= len(lines):
            continue
        n = int(lines[i + 3])
        counts = [int(x) for x in lines[i + 5:i + 5 + n]]
        name = lines[i - 1]
        out[name] = max(out.get(name, 0), max(counts, default=0))
    return out


ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
ap.add_argument("profile")
ap.add_argument("--old")
ap.add_argument("--also", action="append", default=[], help="one more required function (a regular expression on the mangled name)")
args = ap.parse_args()
new = load(args.profile)
print(f"functions with a record: {len(new)}")
bad = 0
for label, rx in REQUIRED + [(a, a) for a in args.also]:
    hits = {n: c for n, c in new.items() if re.search(rx, n)}
    best = max(hits.values(), default=0)
    print(f"  {'ok  ' if best else 'FAIL'} {label}: {best if hits else 'no record'}")
    bad += best == 0
sr = {k: max((c for n, c in new.items() if f"StateRunILb0ELi{k}EE" in n), default=0) for k in "01"}
if sr["0"] > sr["1"]:
    print("  FAIL StateRun<false, 0> ran more than StateRun<false, 1>: the recording did not have GXV_STATE_BURST=1")
    bad += 1
for label, rx in WATCHED:
    best = max((c for n, c in new.items() if re.search(rx, n) and "4InitI" not in n), default=0)
    print(f"  {'ok  ' if best else 'WARN'} {label}: {best or 'no counts'}")
if args.old:
    old = load(args.old)
    print(f"earlier profile: {len(old)} functions with a record")
    top = sorted(old, key=old.get, reverse=True)[:300]
    dropped = re.compile(r"_ZN3vgx6CmdBuf5clearEv$|NoInitAlloc.*(_M_default_append|__append)")   # (record_all.sh takes these out on purpose)
    gone = [n for n in top if not new.get(n) and not dropped.search(n)]
    print(f"  of its 300 hottest functions {len(gone)} have no counts now (renamed, inlined, replaced, or not run):")
    for n in gone[:40]:
        print(f"    {old[n]:>14}  {n.split(';')[-1][:150]}")
sys.exit(1 if bad else 0)
