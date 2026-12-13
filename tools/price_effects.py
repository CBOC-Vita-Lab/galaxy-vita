#!/usr/bin/env python3
"""Rank tagged GPU extra-submission prices from gpu-price log rows."""
import argparse
import csv
import json
import math
import re
import statistics
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass
from typing import Iterable


LINE = re.compile(r"^(\d{2}:\d{2}:\d{2}\.\d{3})\s+gpu-price:\s*(.*)$")
PLAY = re.compile(r"^(\d{2}:\d{2}:\d{2}\.\d{3})\s+xskip: control \(first controllable turn\) stage=HeavenlyBeachGalaxy ")
SIZE = re.compile(r"^\d+x\d+$")
REQUIRED = ("seq", "stage", "class", "x", "scene", "kind", "size", "msaa", "draws", "idx",
            "hit", "hitidx", "extra", "refused", "ta", "pixel", "feed")
NUMERIC = ("seq", "x", "msaa", "draws", "idx", "hit", "hitidx", "extra", "refused", "ta", "pixel", "feed")
IDENTITY = ("scene", "kind", "size")
WORKLOAD = ("draws", "idx", "hit", "hitidx")
SWEEP = 11  # gpuprice::Count four-picture blocks between trials of the same class
# Mode 3 tour: GXV_GPU_PRICE_KEYS is ",".join(R13_KEYS). Check the order and
# workload here, outside the renderer. Equal index counts are not identities.
R13_INDICES = {"66550b5265a79fff": 1824, "f9952b848534d922": 1785, "c692e3f2fba655a0": 1872,
               "d6551ddddf22ecb9": 1872, "a77936f310a1a439": 1824}
R13_KEYS = tuple(R13_INDICES)
KEY_SWEEP = len(R13_KEYS)
TOLERANCE = 0.15


@dataclass(frozen=True)
class Row:
    time: float
    seq: int
    stage: str
    cls: str
    x: int
    scene: str
    kind: str
    size: str
    msaa: int
    draws: int
    idx: int
    hit: int
    hitidx: int
    extra: int
    refused: int
    ta: int
    pixel: int
    feed: int
    sweep: int = SWEEP

    def identity(self):
        return self.scene, self.kind, self.size


def parse_clock(value: str) -> float:
    match = re.fullmatch(r"(\d{2}):(\d{2}):(\d{2})(?:\.(\d{1,3}))?", value)
    if not match:
        raise ValueError(f"invalid time: {value}")
    h, m, s, fraction = match.groups()
    if int(h) > 23 or int(m) > 59 or int(s) > 59:
        raise ValueError(f"invalid time: {value}")
    ms = int((fraction or "0").ljust(3, "0"))
    return int(h) * 3600 + int(m) * 60 + int(s) + ms / 1000


def parse_row(line: str):
    match = LINE.match(line.rstrip("\n"))
    if not match:
        return None
    time, payload = match.groups()
    fields = dict(re.findall(r"([A-Za-z_][A-Za-z0-9_]*)=([^\s]+)", payload))
    missing = set(REQUIRED) - fields.keys()
    if missing:
        raise ValueError("missing fields: " + ",".join(sorted(missing)))
    if fields["x"] not in ("1", "2"):
        raise ValueError("x must be 1 or 2")
    if not SIZE.fullmatch(fields["size"]):
        raise ValueError("size must be WIDTHxHEIGHT")
    try:
        nums = {name: int(fields[name]) for name in NUMERIC}
    except ValueError as exc:
        raise ValueError("non-integer numeric field") from exc
    if any(value < 0 for value in nums.values()):
        raise ValueError("negative count or time")
    sweep = int(fields.get("sweep", SWEEP))
    if sweep not in (4, KEY_SWEEP, SWEEP):
        raise ValueError("unknown GPU price schedule")
    for name in ("stage", "class", "scene", "kind"):
        if not fields[name]:
            raise ValueError(f"empty {name}")
    return Row(parse_clock(time), nums["seq"], fields["stage"], fields["class"], nums["x"], fields["scene"],
               fields["kind"], fields["size"], nums["msaa"], nums["draws"], nums["idx"], nums["hit"],
               nums["hitidx"], nums["extra"], nums["refused"], nums["ta"], nums["pixel"], nums["feed"], sweep)


def percentile(values, p):
    ordered = sorted(values)
    if not ordered:
        return None
    pos = (len(ordered) - 1) * p
    lo = math.floor(pos)
    hi = math.ceil(pos)
    return ordered[lo] + (ordered[hi] - ordered[lo]) * (pos - lo)


def close_enough(a, b):
    return abs(a - b) / max(a, b, 1) <= TOLERANCE


def summarize(samples):
    result = {"n": len(samples), "thin": len(samples) < 5}
    for field in ("pixel_us", "ta_us"):
        values = [sample[field] for sample in samples]
        result[field] = {"median": statistics.median(values) if values else None,
                         "p25": percentile(values, 0.25), "p75": percentile(values, 0.75),
                         "positive_median": bool(values and statistics.median(values) > 0)}
    return result


def analyze(rows: Iterable[Row], *, shader_keys=None):
    # A new shader sibling changes the key, not the mesh in its slot.
    # Require the caller's pinned order rather than learning it from the log.
    keys = R13_KEYS if shader_keys is None else tuple(shader_keys)
    if (len(keys) != KEY_SWEEP or len(set(keys)) != KEY_SWEEP or
            any(not re.fullmatch(r"[0-9a-f]{16}", k) or not int(k,16) for k in keys)):
        raise ValueError("expected five unique, nonzero, lowercase 16-hex shader IDs")
    expected_indices = dict(zip(keys, R13_INDICES.values()))
    groups = defaultdict(lambda: defaultdict(list))
    sweep = None
    for row in rows:
        if sweep is not None and row.sweep != sweep:
            raise ValueError("cannot pool standard and focused trials")
        sweep = row.sweep
        if shader_keys is not None and sweep != KEY_SWEEP:
            raise ValueError("explicit shader keys require a five-slot diagnostic sweep")
        if sweep == KEY_SWEEP and row.cls != keys[(row.seq // 4) % KEY_SWEEP]:
            raise ValueError(f"unexpected shader key or sweep order at seq={row.seq}")
        group_key = (row.stage, row.cls, row.msaa, row.seq // 4)
        groups[group_key][row.seq].append(row)

    samples = defaultdict(list)
    exclusions = Counter()
    excluded_by_key = defaultdict(Counter)
    group_counts = Counter()
    group_ids = defaultdict(set)
    for stage, cls, msaa, group in groups:
        group_ids[(stage, cls, msaa)].add(group)
    for key, ids in group_ids.items():
        ordered = sorted(ids)
        n_gaps = sum(max(0, (b - a) // sweep - 1) for a, b in zip(ordered, ordered[1:]))
        exclusions["missing_group_gaps"] += n_gaps
        excluded_by_key[key]["missing_group_gaps"] += n_gaps

    def reject(key, name, count=1):
        exclusions[name] += count
        excluded_by_key[key][name] += count

    for (stage, cls, msaa, group), seqmap in sorted(groups.items()):
        summary_key = (stage, cls, msaa)
        group_counts[summary_key] += 1
        base = group * 4
        expected = [base + i for i in range(4)]
        if any(seq not in seqmap for seq in expected):
            reject(summary_key, "incomplete_groups")
            reject(summary_key, "incomplete_pairs", 2)
            continue
        if any(len(seqmap[seq]) != len({r.identity() for r in seqmap[seq]}) for seq in expected):
            reject(summary_key, "ambiguous_groups")
            reject(summary_key, "ambiguous_pairs", 2)
            continue
        if any(len({r.x for r in seqmap[seq]}) != 1 for seq in expected):
            reject(summary_key, "wrong_patterns")
            reject(summary_key, "wrong_pattern_pairs", 2)
            continue
        xseq = [seqmap[seq][0].x for seq in expected]
        patterns = ([1, 2, 2, 1], [2, 1, 1, 2])
        if xseq not in patterns or (sweep == KEY_SWEEP and xseq != patterns[(group // KEY_SWEEP) % 2]):
            reject(summary_key, "wrong_patterns")
            reject(summary_key, "wrong_pattern_pairs", 2)
            continue

        for left_slot, right_slot in ((0, 2), (1, 3)):
            left_seq, right_seq = expected[left_slot], expected[right_slot]
            left_rows, right_rows = seqmap[left_seq], seqmap[right_seq]
            if any(r.refused for r in left_rows + right_rows):
                reject(summary_key, "refused_pairs")
                continue
            if any(r.hit + r.refused <= 0 for r in left_rows + right_rows):
                reject(summary_key, "untagged_pairs")
                continue
            if any(r.extra != (r.x - 1) * r.hit or r.hitidx == 0 for r in left_rows + right_rows):
                reject(summary_key, "submission_pairs")
                continue
            if sweep == KEY_SWEEP and (len(left_rows) != 1 or len(right_rows) != 1 or
                                       any(r.kind != "0" or r.hit != 1 or r.hitidx != expected_indices[cls]
                                           for r in left_rows + right_rows)):
                reject(summary_key, "shader_workload_pairs")
                continue
            left_by_id = {r.identity(): r for r in left_rows}
            right_by_id = {r.identity(): r for r in right_rows}
            if left_by_id.keys() != right_by_id.keys():
                reject(summary_key, "scene_set_pairs")
                continue
            mismatch = False
            for identity in left_by_id:
                a, b = left_by_id[identity], right_by_id[identity]
                if any(not close_enough(getattr(a, f), getattr(b, f)) for f in WORKLOAD):
                    mismatch = True
                    break
            if not mismatch:
                for field in WORKLOAD:
                    if not close_enough(sum(getattr(r, field) for r in left_rows),
                                        sum(getattr(r, field) for r in right_rows)):
                        mismatch = True
                        break
            if mismatch:
                reject(summary_key, "workload_pairs")
                continue
            control, treatment = (left_rows, right_rows) if xseq[left_slot] == 1 else (right_rows, left_rows)
            samples[summary_key].append({
                "group": group, "parity": left_slot % 2,
                "control_seq": control[0].seq, "extra_seq": treatment[0].seq,
                "pixel_us": sum(r.pixel for r in treatment) - sum(r.pixel for r in control),
                "ta_us": sum(r.ta for r in treatment) - sum(r.ta for r in control),
                "draws": sum(r.draws for r in control), "idx": sum(r.idx for r in control),
                "scenes": len(control),
            })

    keys = sorted(set(group_counts) | set(samples))
    results = []
    for key in keys:
        stage, cls, msaa = key
        vals = samples[key]
        p = summarize(vals)
        p["stage"], p["class"], p["msaa"] = stage, cls, msaa
        p["groups_seen"] = group_counts[key]
        p["samples"] = vals
        if sweep == KEY_SWEEP:
            p["control_parity"] = {"even": sum(v["parity"] == 0 for v in vals),
                                   "odd": sum(v["parity"] == 1 for v in vals)}
        p["exclusions"] = dict(sorted(excluded_by_key[key].items()))
        results.append(p)
    # Independent rankings only; a negative or unknown median is never promoted to a saving.
    for field in ("pixel_us", "ta_us"):
        by_target = defaultdict(list)
        for row in results:
            if row[field]["positive_median"] and not row["thin"]:
                by_target[row["stage"], row["msaa"]].append(row)
        for subset in by_target.values():
            for rank, row in enumerate(sorted(subset, key=lambda r: r[field]["median"], reverse=True), 1):
                row[field]["rank"] = rank
        for row in results:
            row[field].setdefault("rank", None)
    return {"results": results, "exclusions": dict(sorted(exclusions.items()))}


def load_rows(path, start=None, end=None, from_control=False, duration=None):
    parsed, malformed = [], 0
    anchor = None
    with open(path, encoding="utf-8", errors="replace") as source:
        for line in source:
            if from_control and anchor is None:
                match = PLAY.match(line)
                if match:
                    anchor = parse_clock(match.group(1))
            if "gpu-price:" not in line or "gpu-price: diagnostic" in line:
                continue
            try:
                row = parse_row(line)
            except ValueError:
                malformed += 1
                continue
            if row is None:
                malformed += 1
            else:
                parsed.append(row)
    if from_control:
        if anchor is None:
            raise ValueError("missing Beach Bowl first controllable turn")
        start, end = anchor, anchor + duration
    selected = [r for r in parsed if (start is None or r.time >= start) and (end is None or r.time <= end)]
    window = None if start is None and end is None else {"start_s": start, "end_s": end}
    return selected, {"tagged_rows": len(parsed), "malformed_rows": malformed,
                      "time_filtered_rows": len(parsed) - len(selected), "time_window": window}


def render_text(report):
    meta = report["input"]
    print(f"gpu-price rows={meta['selected_rows']} malformed={meta['malformed_rows']} time-filtered={meta['time_filtered_rows']}")
    if meta["time_window"]:
        print(f"window={meta['time_window']}")
    print("class                            pairs  pixel us median [p25,p75]  rank   TA us median [p25,p75]  rank")
    for row in report["results"]:
        px, ta = row["pixel_us"], row["ta_us"]
        thin = " THIN" if row["thin"] else ""
        label = f"{row['stage']}/{row['class']}/msaa{row['msaa']}"
        print(f"{label:32} {row['n']:5d}{thin:5}  {fmt(px['median'])} [{fmt(px['p25'])},{fmt(px['p75'])}] {fmt_rank(px['rank']):>4}   "
              f"{fmt(ta['median'])} [{fmt(ta['p25'])},{fmt(ta['p75'])}] {fmt_rank(ta['rank']):>4}")
    print("exclusions=" + (json.dumps(report["exclusions"], sort_keys=True) if report["exclusions"] else "none"))
    print("Rankings are separate, signed medians; negative/unknown medians are unranked. Pixel and TA times are not additive or exact.")


def fmt(value):
    return "?" if value is None else f"{value:.1f}"


def fmt_rank(value):
    return "-" if value is None else str(value)


def render_csv(report):
    fields = ("stage", "class", "msaa", "pairs", "thin", "pixel_median_us", "pixel_p25_us", "pixel_p75_us", "pixel_rank",
              "ta_median_us", "ta_p25_us", "ta_p75_us", "ta_rank", "groups_seen", "exclusions")
    writer = csv.DictWriter(sys.stdout, fieldnames=fields)
    writer.writeheader()
    for row in report["results"]:
        writer.writerow({"stage": row["stage"], "class": row["class"], "msaa": row["msaa"], "pairs": row["n"], "thin": row["thin"],
                         "pixel_median_us": row["pixel_us"]["median"], "pixel_p25_us": row["pixel_us"]["p25"],
                         "pixel_p75_us": row["pixel_us"]["p75"], "pixel_rank": row["pixel_us"]["rank"],
                         "ta_median_us": row["ta_us"]["median"], "ta_p25_us": row["ta_us"]["p25"],
                         "ta_p75_us": row["ta_us"]["p75"], "ta_rank": row["ta_us"]["rank"], "groups_seen": row["groups_seen"],
                         "exclusions": json.dumps(row["exclusions"], sort_keys=True)})


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log")
    parser.add_argument("--start", type=parse_clock)
    parser.add_argument("--end", type=parse_clock)
    parser.add_argument("--from-control", action="store_true", help="start at the first controllable Beach Bowl turn")
    parser.add_argument("--duration", type=float, help="seconds of play; requires --from-control")
    parser.add_argument("--format", choices=("text", "json", "csv"), default="text")
    parser.add_argument("--shader-keys", help="GXV_GPU_PRICE_KEYS in the five original mesh slots, comma separated")
    args = parser.parse_args(argv)
    if args.from_control:
        if args.duration is None or args.start is not None or args.end is not None or not math.isfinite(args.duration) or args.duration <= 0:
            parser.error("--from-control requires positive --duration and cannot combine with --start/--end")
    elif args.duration is not None:
        parser.error("--duration requires --from-control")
    if args.start is not None and args.end is not None and args.end <= args.start:
        parser.error("--end must be after --start")
    rows, meta = load_rows(args.log, args.start, args.end, args.from_control, args.duration)
    try:
        result = analyze(rows, shader_keys=args.shader_keys.split(",") if args.shader_keys is not None else None)
    except ValueError as error:
        parser.error(str(error))
    report = {"input": {**meta, "selected_rows": len(rows)}, **result}
    if args.format == "json":
        print(json.dumps(report, indent=2, sort_keys=True))
    elif args.format == "csv":
        render_csv(report)
    else:
        render_text(report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
