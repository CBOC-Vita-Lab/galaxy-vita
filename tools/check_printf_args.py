#!/usr/bin/env python3
"""Scan Vita-compiled C/C++ sources for unsupported newlib printf length modifiers (%z, %j).

VitaSDK's newlib lacks C99 %zu/%zd/%jd formatting, causing silent corruption or crashes
in formatted logs. Checks `vita/`, `platform/`, and `decomp/` excluding desktop-only files.
"""

from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCAN_DIRS = ("vita", "platform", "decomp")
EXTENSIONS = frozenset({".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".inl", ".inc"})
EXCLUDED_PREFIXES = (
    "platform/src/xr/",
    "platform/src/gx/gl_renderer.cpp",
    "platform/src/gx/headless_render.cpp",
)
# Match C99 length modifiers 'z' or 'j' in printf conversion specs, ignoring '%%'.
PRINTF_SPEC_RE = re.compile(
    r"%(?:%|[-+ #0']*(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|ll|[hlLzjt])?[diuoxXfFeEgGaAcspn])"
)
UNSUPPORTED_RE = re.compile(
    r"^%(?:[-+ #0']*(?:\*|\d+)?(?:\.(?:\*|\d+))?)[zj][diuoxXn]$"
)


def extract_c_string_literals_without_line_comments(text: str) -> list[tuple[int, str]]:
    """Return (1-based line, literal content) for C/C++ string literals, ignoring // comments."""
    results: list[tuple[int, str]] = []
    i = 0
    n = len(text)
    line = 1
    in_block_comment = False
    while i < n:
        ch = text[i]
        if ch == "\n":
            line += 1
            i += 1
            continue
        if in_block_comment:
            if ch == "*" and i + 1 < n and text[i + 1] == "/":
                in_block_comment = False
                i += 2
            else:
                i += 1
            continue
        if ch == "/" and i + 1 < n:
            nxt = text[i + 1]
            if nxt == "/":
                nl = text.find("\n", i + 2)
                if nl == -1:
                    break
                i = nl
                continue
            if nxt == "*":
                in_block_comment = True
                i += 2
                continue
        if ch == '"':
            start_line = line
            i += 1
            buf: list[str] = []
            while i < n:
                c = text[i]
                if c == "\\":
                    if i + 1 < n:
                        nxt = text[i + 1]
                        if nxt == "\n":
                            line += 1
                        buf.append(c)
                        buf.append(nxt)
                        i += 2
                        continue
                    i += 1
                    break
                if c == '"':
                    i += 1
                    break
                if c == "\n":
                    line += 1
                buf.append(c)
                i += 1
            results.append((start_line, "".join(buf)))
            continue
        if ch == "'":
            i += 1
            while i < n:
                c = text[i]
                if c == "\\":
                    if i + 1 < n and text[i + 1] == "\n":
                        line += 1
                    i += 2
                    continue
                if c == "'":
                    i += 1
                    break
                if c == "\n":
                    line += 1
                i += 1
            continue
        i += 1
    return results


def should_skip(rel_posix: str) -> bool:
    for prefix in EXCLUDED_PREFIXES:
        if rel_posix == prefix or rel_posix.startswith(prefix):
            return True
    return False


def scan_repo(root: pathlib.Path) -> list[tuple[str, int, str, str]]:
    hits: list[tuple[str, int, str, str]] = []
    for sub in SCAN_DIRS:
        base = root / sub
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix.lower() not in EXTENSIONS:
                continue
            rel = path.relative_to(root).as_posix()
            if should_skip(rel):
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            for line_no, lit in extract_c_string_literals_without_line_comments(text):
                for m in PRINTF_SPEC_RE.finditer(lit):
                    spec = m.group(0)
                    if UNSUPPORTED_RE.match(spec):
                        hits.append((rel, line_no, spec, lit))
    return hits


def main() -> int:
    hits = scan_repo(ROOT)
    for rel, line_no, spec, lit in hits:
        preview = lit.replace("\n", "\\n")
        if len(preview) > 100:
            preview = preview[:97] + "..."
        print(f"{rel}:{line_no}: unsupported Vita printf modifier {spec!r} in \"{preview}\"", file=sys.stderr)
    if hits:
        print(f"Found {len(hits)} unsupported %z/%j printf specifier(s).", file=sys.stderr)
        return 1
    print("check_printf_args: OK (0 unsupported %z/%j specifiers)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
