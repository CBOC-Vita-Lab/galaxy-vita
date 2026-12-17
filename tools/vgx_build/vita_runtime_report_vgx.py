#!/usr/bin/env python3
"""Summarise a vgx runtime build and archive the objects: <dir>/libgalaxy_vita_runtime_vgx.a
usage: vita_runtime_report_vgx.py <galaxy-root> <runtime-build-dir>
Exit status 1 when a unit that was attempted failed."""
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path


def find_llvm_ar(out_dir: Path) -> str:
    ninja = out_dir / "build.ninja"
    if ninja.is_file():
        for line in ninja.read_text(errors="replace").splitlines():
            if line.startswith("  cmd = "):
                parts = shlex.split(line.split("=", 1)[1].strip())
                if parts:
                    clang_path = Path(parts[0])
                    clang_ar = clang_path.parent / "llvm-ar"
                    if clang_path.is_absolute() and clang_ar.is_file():
                        return str(clang_ar)
                break
    for env_key in ("CXX", "CC"):
        compiler = os.environ.get(env_key, "")
        if compiler:
            clang_path = Path(compiler)
            clang_ar = clang_path.parent / "llvm-ar"
            if clang_path.is_absolute() and clang_ar.is_file():
                return str(clang_ar)
    return shutil.which("llvm-ar-18") or shutil.which("llvm-ar") or "llvm-ar"

out = Path(sys.argv[2]).resolve()
rows = [line.split("\t") for line in (out / "inventory.tsv").read_text().splitlines()[1:]]
good, bad, excluded = [], [], []
first_error = re.compile(r"^(.+?):(\d+):(\d+): (fatal error|error): (.*)$", re.M)
report = []
for source, selection, group, reason in rows:
    obj = out / "objects" / (source + ".obj")
    if selection != "attempt":
        excluded.append((source, reason))
        report.append((source, "excluded", group, reason))
    elif obj.exists():
        good.append((source, obj))
        report.append((source, "compiled", group, ""))
    else:
        log = Path(str(obj) + ".log")
        text = log.read_text(errors="replace") if log.exists() else ""
        m = first_error.search(text)
        why = f"{m[4]}: {m[5]}  ({m[1]}:{m[2]})" if m else (text.strip().splitlines() or ["no diagnostics captured"])[0]
        bad.append((source, why))
        report.append((source, "FAILED", group, why))
thinlto_list = out / "vgx_gx_thinlto.txt"
thinlto_sources = set(thinlto_list.read_text().splitlines()) if thinlto_list.is_file() else set()
use_thinlto = (os.environ.get("TC_VGX_THINLTO") == "1") or bool(thinlto_sources)
if use_thinlto and not thinlto_sources:
    thinlto_sources = {
        source for source, selection, group, _ in rows
        if selection == "attempt" and (group == "vgx" or (source.startswith("platform/src/gx/") and source.endswith(".cpp")))
    }
archive = out / "libgalaxy_vita_runtime_vgx.a"
members = [obj for _, obj in good]
if good and not bad:
    if use_thinlto:
        thinlto_obj = out / "vgx_gx_thinlto.o"
        if not thinlto_obj.is_file():
            log = Path(str(thinlto_obj) + ".log")
            why = (log.read_text(errors="replace").strip().splitlines() or ["missing ThinLTO linked object"])[0] if log.exists() else "missing ThinLTO linked object"
            bad.append(("vgx_gx_thinlto.o", why))
        else:
            members = [obj for source, obj in good if source not in thinlto_sources] + [thinlto_obj]
    if not bad:
        archive.unlink(missing_ok=True)
        subprocess.run([find_llvm_ar(out), "rcs", str(archive), *map(str, sorted(members))], check=True)
(out / "runtime-report.tsv").write_text("source\tstatus\tgroup\treason\n" + "".join("\t".join(r) + "\n" for r in report))
print(f"runtime units: {len(good)} compiled, {len(bad)} failed, {len(excluded)} excluded")
for source, why in bad:
    print(f"  FAILED {source}\n         {why}")
print(f"archive: {archive} ({archive.stat().st_size if archive.exists() else 0} bytes, {len(members)} members)")
sys.exit(1 if bad or not good else 0)
