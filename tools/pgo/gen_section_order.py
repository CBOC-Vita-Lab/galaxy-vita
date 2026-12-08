#!/usr/bin/env python3
"""Generate a GNU ld --section-ordering-file fragment from a Clang IR PGO profile.

Reads `llvm-profdata show --all-functions --counts` on a .profdata or .profdata.gz file,
ranks functions by total basic-block execution count, and emits a linker-script fragment
mapping Vita crt0 entry sections first followed by the hottest .text.<sym> sections so
the hot working set packs tightly at the front of .text (Cortex-A9 L1I 32 KiB / L2 512 KiB).
"""
import argparse
import gzip
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

SAFE_SYM = re.compile(r"^[A-Za-z_][A-Za-z0-9_.]*$")
CRT0_SECTIONS = (
    ".text._start",
    ".text._init_vita_newlib",
    ".text._free_vita_newlib",
    ".text.main",
)


def parse_profdata(profdata_path: Path, llvm_profdata: str) -> Counter:
    tmp_path = None
    src = profdata_path
    try:
        if profdata_path.suffix == ".gz":
            fd, tmp_name = tempfile.mkstemp(suffix=".profdata")
            os.close(fd)
            tmp_path = Path(tmp_name)
            with gzip.open(profdata_path, "rb") as fin, tmp_path.open("wb") as fout:
                fout.write(fin.read())
            src = tmp_path

        proc = subprocess.run(
            [llvm_profdata, "show", "--all-functions", "--counts", str(src)],
            capture_output=True,
            text=True,
            check=True,
        )
    finally:
        if tmp_path is not None:
            tmp_path.unlink(missing_ok=True)

    counts = Counter()
    current_sym = None
    for line in proc.stdout.splitlines():
        if line.startswith("  ") and not line.startswith("    ") and line.endswith(":"):
            raw = line[2:-1].strip()
            if ";" in raw:
                raw = raw.rsplit(";", 1)[1]
            current_sym = raw if SAFE_SYM.match(raw) else None
        elif current_sym and line.startswith("    Block counts: ["):
            inner = line[line.find("[") + 1 : line.rfind("]")]
            if inner:
                total = 0
                for tok in inner.split(","):
                    tok = tok.strip()
                    if tok:
                        total += int(tok)
                if total > 0:
                    counts[current_sym] += total
            current_sym = None
    return counts


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("profdata", type=Path, help="Input .profdata or .profdata.gz file")
    ap.add_argument("-o", "--out", type=Path, required=True, help="Output order.ld path")
    ap.add_argument("--llvm-profdata", default="", help="Path to llvm-profdata (auto-discovers llvm-profdata / llvm-profdata-18)")
    ap.add_argument("--max-funcs", type=int, default=1000, help="Max hot functions to order")
    ap.add_argument("--coverage", type=float, default=0.96, help="Stop once cumulative weight reaches this share")
    args = ap.parse_args()

    prof_tool = args.llvm_profdata or shutil.which("llvm-profdata") or shutil.which("llvm-profdata-18")
    if not prof_tool:
        raise SystemExit("gen_section_order: llvm-profdata (or llvm-profdata-18) not found in PATH")

    counts = parse_profdata(args.profdata, prof_tool)
    if not counts:
        raise SystemExit(f"gen_section_order: no function counts parsed from {args.profdata}")

    ranked = sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))
    grand = sum(counts.values())
    selected = []
    cum = 0
    for sym, weight in ranked:
        if len(selected) >= args.max_funcs:
            break
        if grand > 0 and cum >= args.coverage * grand and len(selected) >= 64:
            break
        selected.append(sym)
        cum += weight

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", encoding="utf-8") as f:
        pct = (100.0 * cum / grand) if grand else 0.0
        f.write(f"/* gen_section_order.py: {len(selected)} hot functions ({pct:.1f}% of {len(ranked)} PGO functions) */\n")
        f.write(".text : {\n")
        f.write("  /* Vita crt0 & entry pinned first */\n")
        for sec in CRT0_SECTIONS:
            f.write(f"  *({sec})\n")
        for sym in selected:
            f.write(f"  *(.text.{sym}) *(.text.hot.{sym})\n")
        f.write("}\n")

    print(f"gen_section_order: wrote {args.out} ({len(selected)} hot functions, {pct:.1f}% of PGO weight)")


if __name__ == "__main__":
    main()
