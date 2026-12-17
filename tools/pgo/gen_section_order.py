#!/usr/bin/env python3
"""Generate a GNU ld --section-ordering-file fragment from Clang IR PGO and/or GXVSAMP1 sampler profiles.

Reads `llvm-profdata show --all-functions --counts` on a .profdata or .profdata.gz file
and/or GXVSAMP1 binary sampler dumps (`--sampler-bin`) resolved against an ELF or `nm -nS`
listing (`--elf` / `--nm-text`), ranks functions by hotness, and emits a linker-script
fragment mapping Vita crt0 entry sections first followed by `*(.text.hot.<sym> .text.<sym>)`
so the hot working set packs tightly at the front of .text (Cortex-A9 L1I 32 KiB / L2 512 KiB).
"""
import argparse
import bisect
import gzip
import os
import re
import shutil
import struct
import subprocess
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
# Pinned hot runtime / vitaGL draw / smallcopy / wait-wrap / arena / TLS functions
# packed right after CRT0 alongside the hottest PGO renderer routines so the entire
# draw-loop working set stays inside the front 512 KiB L2 / iTLB footprint.
HOT_RUNTIME_PINS = (
    # libvitaGL.a hot draw / uniform / swap routines
    "vglDrawElementsDirect",
    "vglUniformShadowWritten",
    "_glDrawElements_CustomShadersIMPL",
    "glUseProgram",
    "glUniform4fv",
    "glUniformMatrix4fv",
    "vglSwapBuffers",
    "vgl_flush_uniform_buffers",
    # smallcopy_wrap / smallcopy_aeabi
    "__wrap_memcpy",
    "__wrap_memset",
    "__wrap_memmove",
    "__wrap_sceClibMemcpy",
    "__wrap___aeabi_memcpy",
    "__wrap___aeabi_memmove",
    "__wrap___aeabi_memset",
    # wait_wrap hot GXM / kernel wrappers
    "__wrap_sceGxmDraw",
    "__wrap_sceGxmReserveVertexDefaultUniformBuffer",
    "__wrap_sceGxmReserveFragmentDefaultUniformBuffer",
    "__wrap_sceGxmBeginScene",
    "__wrap_sceGxmEndScene",
    "__wrap_sceGxmNotificationWait",
    "__wrap_sceGxmDisplayQueueAddEntry",
    "__wrap_sceGxmTransferFinish",
    "__wrap_sceKernelWaitSema",
    "__wrap_sceKernelDelayThread",
    # vita_rend_arena hot allocators
    "__wrap_malloc",
    "__wrap_free",
    "__wrap_realloc",
    "__wrap_calloc",
    "__wrap__free_r",
    "__wrap__realloc_r",
    "__wrap_malloc_usable_size",
    # fast_tls hot TLS accessors
    "__wrap___getreent",
    "__wrap_pte_osTlsGetValue",
    "__wrap___emutls_get_address",
)

SAMPLER_MAXSLOTS = 12
SAMPLER_HDR = struct.Struct("<8s15I48s32s")
SAMPLER_SLOT = struct.Struct("<6I24s")
SAMPLER_ENTRY = struct.Struct("<4I")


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


def load_nm_symbols(nm_text: str) -> tuple[list[int], list[tuple[int, int, str]], dict[str, int]]:
    rows = []
    by_name = {}
    for ln in nm_text.splitlines():
        parts = ln.split(None, 3)
        if len(parts) == 4 and re.fullmatch(r"[0-9a-fA-F]+", parts[0]) and re.fullmatch(r"[0-9a-fA-F]+", parts[1]) and len(parts[2]) == 1:
            addr, size, typ, name = int(parts[0], 16) & ~1, int(parts[1], 16), parts[2], parts[3].strip()
        elif len(parts) >= 3 and re.fullmatch(r"[0-9a-fA-F]+", parts[0]) and len(parts[1]) == 1:
            addr, size, typ, name = int(parts[0], 16) & ~1, 0, parts[1], " ".join(parts[2:]).strip()
        else:
            continue
        if typ in "TtWwVvIi" and SAFE_SYM.match(name):
            rows.append((addr, size, name))
            by_name.setdefault(name, addr)
    rows.sort(key=lambda r: r[0])
    addrs = [r[0] for r in rows]
    return addrs, rows, by_name


def lookup_symbol(addrs: list[int], rows: list[tuple[int, int, str]], addr: int) -> str | None:
    a = addr & ~1
    idx = bisect.bisect_right(addrs, a) - 1
    if idx < 0:
        return None
    sym_addr, size, name = rows[idx]
    if size and a >= sym_addr + size and (a - (sym_addr + size)) > 64:
        return None
    return name


def parse_sampler_bins(bin_paths: list[Path], nm_text: str) -> Counter:
    addrs, rows, by_name = load_nm_symbols(nm_text)
    if not rows:
        raise SystemExit("gen_section_order: no symbols found in nm input")
    elf_base = addrs[0]
    counts = Counter()

    for path in bin_paths:
        data = path.read_bytes()
        need = SAMPLER_HDR.size + SAMPLER_MAXSLOTS * SAMPLER_SLOT.size
        if len(data) < need or data[:8] != b"GXVSAMP1":
            raise SystemExit(f"{path}: not a GXVSAMP1 sampler dump")
        fields = SAMPLER_HDR.unpack_from(data, 0)
        (_magic, version, _index, _period, _interval, _window, tbase, _tsize,
         anchor, nent, _dropped, _runs, _waits, _failed, _pcw, _lrw, _stage, aname) = fields
        if version != 1:
            raise SystemExit(f"{path}: unknown GXVSAMP1 version {version}")

        anchor_name = aname.split(b"\0", 1)[0].decode("ascii", "replace")
        load_off = 0
        if anchor and anchor_name in by_name:
            load_off = (anchor & ~1) - by_name[anchor_name]
        elif tbase:
            load_off = (tbase & ~1) - elf_base

        avail = min(nent, (len(data) - need) // SAMPLER_ENTRY.size)
        for i in range(avail):
            pc, lr, tag, cnt = SAMPLER_ENTRY.unpack_from(data, need + i * SAMPLER_ENTRY.size)
            kind = (tag >> 8) & 0xFF
            if kind != 0 or cnt == 0:
                continue
            sym_pc = lookup_symbol(addrs, rows, pc - load_off)
            if sym_pc:
                counts[sym_pc] += cnt
            if lr:
                sym_lr = lookup_symbol(addrs, rows, lr - load_off)
                if sym_lr and sym_lr != sym_pc:
                    # Half-weight caller credit for inclusive hotness without overriding self samples.
                    counts[sym_lr] += max(1, cnt // 2)
    return counts


def read_nm_text(args: argparse.Namespace) -> str:
    if args.nm_text is not None:
        return args.nm_text.read_text(encoding="utf-8", errors="replace")
    if args.elf is None:
        raise SystemExit("gen_section_order: --sampler-bin requires --elf or --nm-text")
    nm_tool = (
        args.nm
        or shutil.which("arm-vita-eabi-nm")
        or shutil.which("llvm-nm")
        or shutil.which("nm")
    )
    if not nm_tool:
        raise SystemExit("gen_section_order: no nm tool found for --elf (pass --nm or --nm-text)")
    proc = subprocess.run(
        [nm_tool, "-nS", str(args.elf)],
        capture_output=True,
        text=True,
        check=True,
    )
    return proc.stdout


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("profdata", nargs="?", type=Path, help="Input .profdata or .profdata.gz file")
    ap.add_argument("-o", "--out", type=Path, required=True, help="Output order.ld path")
    ap.add_argument("--llvm-profdata", default="", help="Path to llvm-profdata (auto-discovers llvm-profdata / llvm-profdata-18)")
    ap.add_argument("--sampler-bin", action="extend", nargs="+", type=Path, default=[], help="One or more GXVSAMP1 sampler-*.bin dumps")
    ap.add_argument("--elf", type=Path, default=None, help="Unstripped ELF for resolving GXVSAMP1 addresses")
    ap.add_argument("--nm", default="", help="Path to nm tool (defaults to arm-vita-eabi-nm / llvm-nm / nm)")
    ap.add_argument("--nm-text", type=Path, default=None, help="Pre-generated `nm -nS` output file for resolving GXVSAMP1 addresses")
    ap.add_argument("--max-funcs", type=int, default=1000, help="Max hot functions to order")
    ap.add_argument("--coverage", type=float, default=0.96, help="Stop once cumulative weight reaches this share")
    args = ap.parse_args()

    if args.profdata is None and not args.sampler_bin:
        raise SystemExit("gen_section_order: provide profdata and/or --sampler-bin")

    counts = Counter()
    if args.profdata is not None:
        prof_tool = args.llvm_profdata or shutil.which("llvm-profdata") or shutil.which("llvm-profdata-18")
        if not prof_tool:
            raise SystemExit("gen_section_order: llvm-profdata (or llvm-profdata-18) not found in PATH")
        counts = parse_profdata(args.profdata, prof_tool)
        if not counts and not args.sampler_bin:
            raise SystemExit(f"gen_section_order: no function counts parsed from {args.profdata}")

    if args.sampler_bin:
        nm_text = read_nm_text(args)
        samp_counts = parse_sampler_bins(args.sampler_bin, nm_text)
        if counts and samp_counts:
            # Blend sampler weights into PGO scale so neither source drowns out the other.
            prof_sum = sum(counts.values())
            samp_sum = sum(samp_counts.values())
            scale = max(1, prof_sum // samp_sum) if samp_sum > 0 else 1
            for sym, w in samp_counts.items():
                counts[sym] += w * scale
        else:
            counts.update(samp_counts)

    if not counts:
        raise SystemExit("gen_section_order: no function counts parsed from inputs")

    ranked = sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))
    grand = sum(counts.values())
    pinned_syms = {sec[len(".text."):] for sec in CRT0_SECTIONS if sec.startswith(".text.")}
    pinned_runtime = []
    for sym in HOT_RUNTIME_PINS:
        if SAFE_SYM.match(sym) and sym not in pinned_syms:
            pinned_syms.add(sym)
            pinned_runtime.append(sym)
    selected = []
    cum = 0
    for sym, weight in ranked:
        if len(selected) >= args.max_funcs:
            break
        if grand > 0 and cum >= args.coverage * grand and len(selected) >= 64:
            break
        if sym in pinned_syms:
            cum += weight
            continue
        pinned_syms.add(sym)
        selected.append(sym)
        cum += weight

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w", encoding="utf-8") as f:
        pct = (100.0 * cum / grand) if grand else 0.0
        f.write(f"/* gen_section_order.py: {len(pinned_runtime)} pinned runtime + {len(selected)} hot PGO functions ({pct:.1f}% of {len(ranked)} functions) */\n")
        f.write(".text : {\n")
        f.write("  /* Vita crt0 & entry pinned first */\n")
        for sec in CRT0_SECTIONS:
            f.write(f"  *({sec})\n")
        f.write("  /* Hot vitaGL draw, smallcopy, wait_wrap, rend_arena & fast_tls pinned near front */\n")
        for sym in pinned_runtime:
            f.write(f"  *(.text.hot.{sym} .text.hot.{sym}.llvm.* .text.{sym} .text.{sym}.llvm.*)\n")
        for sym in selected:
            f.write(f"  *(.text.hot.{sym} .text.hot.{sym}.llvm.* .text.{sym} .text.{sym}.llvm.*)\n")
        f.write("}\n")

    print(f"gen_section_order: wrote {args.out} ({len(pinned_runtime)} pinned + {len(selected)} hot functions, {pct:.1f}% of profile weight)")


if __name__ == "__main__":
    main()
