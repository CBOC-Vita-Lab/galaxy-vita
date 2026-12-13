#!/usr/bin/env python3
"""Compare two frame-replay results (GXV_FRAMEREPLAY, platform/src/gx/vgx_galaxy_fcap_b.inc).

A result is the text the replay writes: <capture folder>/result-<tag>.txt, or a log.txt that holds one or more of them (the last block is
used, or --index N). Lines look like

    framereplay: info capture=... picture=... efb=640x456 ...
    framereplay: env GXV_SOMETHING=1
    framereplay: fidelity live draws=.. prims=.. verts=.. replay draws=.. prims=.. verts=.. SAME
    framereplay: hash first=<hex> last=<hex> size=WxH stable
    framereplay: stat fe_cpu_us n=300 med=.. p95=.. mean=.. min=.. max=..

Usage:  compare.py A B [--index-a N] [--index-b N] [--metric fe_cpu_us ...] [--noise PCT]

Prints, per metric, A and B (median, p95) and the change from A to B (negative = B is faster), the settings that differ between the two
runs, and whether the two pictures are bit-identical (same hash) and the two captures the same. Exit status: 0 normally; 2 when a file has no result.
"""
import argparse
import re
import sys

STAT = re.compile(r"framereplay: stat (\S+) n=(\d+) med=([-\d.]+) p95=([-\d.]+) mean=([-\d.]+) min=([-\d.]+) max=([-\d.]+)")
KV = re.compile(r"(\w+)=(\S*)")
ORDER = ["fe_cpu_us", "fe_wall_us", "fe_prelude_us", "be_cpu_us", "be_wall_us", "gpu_us", "gpu_span_us"]
LABEL = {"fe_cpu_us": "front end CPU", "fe_wall_us": "front end wall", "be_cpu_us": "back end CPU", "be_wall_us": "back end wall", "gpu_us": "GPU busy", "fe_prelude_us": "FE prelude", "gpu_span_us": "GPU span"}


def blocks(text):
    """Split a log into result blocks (each starts at an info line with capture=)."""
    out, cur = [], None
    for line in text.splitlines():
        i = line.find("framereplay: ")
        if i < 0:
            continue
        line = line[i:]
        if line.startswith("framereplay: info capture="):
            cur = []
            out.append(cur)
        if cur is not None:
            cur.append(line)
    return out


def parse(path, index):
    with open(path, errors="replace") as f:
        bl = blocks(f.read())
    if not bl:
        sys.exit("%s: no frame-replay result in it" % path)
    block = bl[index]
    r = {"stats": {}, "info": {}, "env": {}, "hash": {}, "fidelity": "", "path": path, "blocks": len(bl)}
    for line in block:
        m = STAT.match(line)
        if m:
            r["stats"][m.group(1)] = dict(n=int(m.group(2)), med=float(m.group(3)), p95=float(m.group(4)), mean=float(m.group(5)), lo=float(m.group(6)), hi=float(m.group(7)))
        elif line.startswith("framereplay: info "):
            r["info"].update(KV.findall(line))
        elif line.startswith("framereplay: env "):
            k, _, v = line[len("framereplay: env "):].partition("=")
            r["env"][k] = v
        elif line.startswith("framereplay: hash "):
            r["hash"] = dict(KV.findall(line))
            r["hash"]["verdict"] = line.rsplit(" ", 1)[-1]
        elif line.startswith("framereplay: determinism "):
            r["determ"] = dict(KV.findall(line))
            r["determ"]["verdict"] = line.rsplit(" ", 1)[-1]
        elif line.startswith("framereplay: note "):
            r["note"] = dict(KV.findall(line))
        elif line.startswith("framereplay: fidelity "):
            r["fidelity"] = line[len("framereplay: fidelity "):]
    return r


def pct(a, b):
    return "%+.1f%%" % (100.0 * (b - a) / a) if a else "n/a"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--index-a", type=int, default=-1, help="which result block of A (default the last)")
    ap.add_argument("--index-b", type=int, default=-1)
    ap.add_argument("--metric", action="append", help="only these metrics (default all)")
    ap.add_argument("--noise", type=float, default=2.0, help="changes under this percent of the median are marked as noise (default 2)")
    args = ap.parse_args()
    A, B = parse(args.a, args.index_a), parse(args.b, args.index_b)

    print("A: %s (tag %s, %s runs)" % (A["path"], A["info"].get("tag", "?"), A["info"].get("runs", "?")))
    print("B: %s (tag %s, %s runs)" % (B["path"], B["info"].get("tag", "?"), B["info"].get("runs", "?")))
    same_cap = all(A["info"].get(k) == B["info"].get(k) for k in ("picture", "name", "stream_bytes", "ranges", "memory_bytes"))
    print("capture: %s" % ("the same picture (%s, %s stream bytes)" % (A["info"].get("picture"), A["info"].get("stream_bytes")) if same_cap else "NOT THE SAME CAPTURE: the numbers do not compare"))
    for tag, r in (("A", A), ("B", B)):
        if r["info"].get("autoq_level", "").startswith("NOT"):
            print("note: %s ran without GXV_AUTOQ_LEVEL: the quality controller may have moved the picture's size" % tag)
        if r["fidelity"] and not r["fidelity"].rstrip().endswith("SAME"):
            print("note: %s: the replay's counters differ from the live picture's (%s)" % (tag, r["fidelity"]))

    names = [m for m in (args.metric or ORDER) if m in A["stats"] and m in B["stats"]]
    print()
    print("%-16s %10s %10s %9s %8s | %10s %10s %9s" % ("metric (us)", "A median", "B median", "change", "", "A p95", "B p95", "change"))
    for m in names:
        a, b = A["stats"][m], B["stats"][m]
        if a["n"] == 0 or b["n"] == 0:
            print("%-16s %s" % (LABEL.get(m, m), "no samples (A n=%d, B n=%d)" % (a["n"], b["n"])))
            continue
        d = b["med"] - a["med"]
        rel = 100.0 * d / a["med"] if a["med"] else 0.0
        mark = "noise?" if abs(rel) < args.noise else ("faster" if d < 0 else "slower")
        print("%-16s %10.0f %10.0f %+9.0f %8s | %10.0f %10.0f %9s   (n %d / %d, %s)" % (LABEL.get(m, m), a["med"], b["med"], d, mark, a["p95"], b["p95"], pct(a["p95"], b["p95"]), a["n"], b["n"], pct(a["med"], b["med"])))
    if "fe_cpu_us" in A["stats"] and "be_cpu_us" in A["stats"]:
        # the stage that limits a 60 fps picture is the slowest of the three; show which one it is in each
        for tag, r in (("A", A), ("B", B)):
            cand = [(r["stats"][m]["med"], LABEL[m]) for m in ("fe_cpu_us", "be_cpu_us", "gpu_us") if m in r["stats"] and r["stats"][m]["n"]]
            if cand:
                top = max(cand)
                print("%s slowest stage by median: %s, %.1f ms (16.7 ms is 60 fps)" % (tag, top[1], top[0] / 1000.0))

    print()
    ha, hb = A["hash"], B["hash"]
    if ha and hb:
        if ha.get("last") == hb.get("last"):
            print("picture: IDENTICAL in A and B (warm hash %s, %s)%s" % (ha.get("last"), ha.get("size"), "" if ha.get("first") == hb.get("first") else "; the cold first runs differ"))
        else:
            print("picture: DIFFERENT  A first %s last %s | B first %s last %s" % (ha.get("first"), ha.get("last"), hb.get("first"), hb.get("last")))
        for tag, h in (("A", ha), ("B", hb)):
            if h.get("first") != h.get("last"):
                print("note: %s's cold first run and warm last run differ (normal while caches fill; the warm hash is the one to compare)" % tag)
    for tag, r in (("A", A), ("B", B)):
        d = r.get("determ")
        if d:
            print("determinism %s: %s (%s warm runs, %s distinct hashes)" % (tag, d.get("verdict"), d.get("runs"), d.get("distinct")))
        n = r.get("note")
        if n:
            print("  %s: fe_cpu zero samples %s, gpu missing %s, gpu partial %s" % (tag, n.get("fe_cpu_zero_samples"), n.get("gpu_missing"), n.get("gpu_partial")))
    ke = sorted(set(A["env"]) | set(B["env"]))
    diff = [(k, A["env"].get(k), B["env"].get(k)) for k in ke if A["env"].get(k) != B["env"].get(k)]
    print("settings that differ (GXV_*): %s" % ("none" if not diff else ""))
    for k, x, y in diff:
        print("  %-28s A=%s  B=%s" % (k, "(unset)" if x is None else x, "(unset)" if y is None else y))


if __name__ == "__main__":
    main()
