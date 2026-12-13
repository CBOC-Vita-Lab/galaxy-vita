#!/usr/bin/env python3
"""Rank bounded blended-draw census rows from a Galaxy Vita basic log."""

import argparse
import re
import sys
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path


PREFIX = re.compile(r"^(\d{2}:\d{2}:\d{2}\.\d{3})\s+(.*)$")
CONTROL = re.compile(r"xskip: control \(first controllable turn\) stage=HeavenlyBeachGalaxy(?:\s|$)")
BUILD = re.compile(r"load-split: scene build of (.*?) \(key ([0-9a-fA-F]{8})\): wall ([0-9]+(?:\.[0-9]+)?) s on the loading thread")
HEADER = re.compile(r"blend-ledger: ([0-9]+(?:\.[0-9]+)?) s EFB blended color signatures=(\d+) dropped=(\d+) unbounded=(\d+) \(estimated projected screens per window\)")
ROW = re.compile(
    r"blend-ledger top (\d+): stage ([0-9a-fA-F]{8,16}) phase (\d+) EFB (\d+)x(\d+) samples (\d+) "
    r"fs (\d+) key ([0-9a-fA-F]{16}) draws (\d+) coverage ([0-9]+(?:\.[0-9]+)?) screens; "
    r"blend (\d+) src (\d+) dst (\d+) eq (\d+) color-mask ([0-9a-fA-F]+) alpha-mask ([0-9a-fA-F]+) "
    r"dst-alpha-zero (\d+); texture (known|unknown):(\d+) (\d+)x(\d+)"
)


def clock_seconds(value):
    hour, minute, second = value.split(":")
    return int(hour) * 3600 + int(minute) * 60 + float(second)


def timed_lines(lines):
    """Attach monotonic seconds to timestamped lines, including midnight rollover."""
    day = 0
    prior = None
    for number, raw in enumerate(lines, 1):
        match = PREFIX.match(raw.rstrip("\n"))
        if not match:
            continue
        stamp = clock_seconds(match.group(1))
        if prior is not None and stamp < prior - 12 * 3600:
            day += 86400
        prior = stamp
        yield number, day + stamp, match.group(2)


@dataclass(frozen=True)
class Window:
    end: float
    start: float
    seconds: float
    signatures: int
    dropped: int
    unbounded: int
    rows: tuple


def parse_log(lines):
    records = list(timed_lines(lines))
    controls = [(t, n) for n, t, payload in records if CONTROL.search(payload)]
    if not controls:
        raise ValueError("missing first controllable HeavenlyBeachGalaxy turn")
    control_time, control_line = controls[0]

    stage_keys = []
    loads = []
    for number, timestamp, payload in records:
        match = BUILD.search(payload)
        if match:
            stage, key, duration = match.groups()
            loads.append((timestamp - float(duration), timestamp, number, stage, key.lower()))
            if stage == "HeavenlyBeachGalaxy":
                stage_keys.append((timestamp, key.lower()))
    before_control = [key for at, key in stage_keys if at <= control_time]
    if not before_control:
        raise ValueError("missing Beach Bowl load-split key before controllable turn")
    stage_key = before_control[-1]

    windows = []
    i = 0
    while i < len(records):
        number, timestamp, payload = records[i]
        header_match = HEADER.fullmatch(payload)
        if payload.startswith("blend-ledger:") and not header_match and "diagnostic-only" not in payload:
            raise ValueError(f"line {number}: malformed blend-ledger window header")
        if not header_match:
            i += 1
            continue
        seconds, signatures, dropped, unbounded = header_match.groups()
        rows = []
        j = i + 1
        while j < len(records) and not records[j][2].startswith("blend-ledger:"):
            j += 1
        for row_number, row_time, row_payload in records[i + 1:j]:
            if not row_payload.startswith("blend-ledger top "):
                continue
            row_match = ROW.fullmatch(row_payload)
            if not row_match:
                raise ValueError(f"line {row_number}: malformed blend-ledger top row")
            values = row_match.groups()
            # The logger time-stamps each line; a preempted renderer can
            # take longer than two milliseconds to drain the eight rows.
            if row_time < timestamp or row_time - timestamp > 0.5:
                raise ValueError(f"line {row_number}: row timestamp differs from its window header")
            rows.append({
                "stage": values[1].lower(), "phase": int(values[2]), "width": int(values[3]), "height": int(values[4]),
                "samples": int(values[5]), "fs_id": int(values[6]), "key": values[7].lower(), "draws": int(values[8]),
                "coverage": float(values[9]), "blend": int(values[10]), "src": int(values[11]), "dst": int(values[12]),
                "eq": int(values[13]), "color_mask": int(values[14], 16), "alpha_mask": int(values[15], 16),
                "dst_alpha_zero": int(values[16]), "texture_known": values[17] == "known", "texture_id": int(values[18]),
                "texture_width": int(values[19]), "texture_height": int(values[20]),
            })
        duration = float(seconds)
        windows.append(Window(timestamp, timestamp - duration, duration, int(signatures), int(dropped), int(unbounded), tuple(rows)))
        i = j

    if not windows:
        raise ValueError("no blend-ledger windows found")
    return control_time, control_line, controls, stage_key, loads, windows


def rank(lines):
    control_time, control_line, controls, stage_key, loads, windows = parse_log(lines)
    totals = defaultdict(lambda: {"draws": 0, "coverage": 0.0, "windows": 0})
    accepted = 0
    before = 0
    straddled = 0
    wrong_stage = 0
    partial_windows = 0
    unbounded_skips = 0
    for window in windows:
        prior_controls = [at for at, _ in controls if at <= window.start]
        if not prior_controls:
            if window.end > control_time:
                straddled += 1
            else:
                before += 1
            continue
        anchor = max(prior_controls)
        following_controls = [at for at, _ in controls if at > anchor]
        following_loads = [load_start for load_start, _, _, _, _ in loads if load_start > anchor]
        boundaries = following_controls + following_loads
        boundary = min(boundaries) if boundaries else float("inf")
        # The header duration has 0.1 s precision; leave a margin at each boundary.
        if window.start < anchor + 0.1 or window.end > boundary - 0.1:
            straddled += 1
            continue
        if not window.rows:
            continue
        if any(row["stage"] != stage_key for row in window.rows):
            wrong_stage += 1
            continue
        accepted += 1
        unbounded_skips += window.unbounded
        if window.signatures > len(window.rows) or window.dropped:
            partial_windows += 1
        seen = set()
        for row in window.rows:
            # Exclude volatile draw ids: fs_id and texture_id are deliberately not aggregation keys.
            key = (row["stage"], row["key"], row["phase"], row["width"], row["height"], row["samples"], row["blend"],
                   row["src"], row["dst"], row["eq"], row["color_mask"], row["alpha_mask"], row["dst_alpha_zero"],
                   row["texture_known"], row["texture_width"], row["texture_height"])
            item = totals[key]
            item["draws"] += row["draws"]
            item["coverage"] += row["coverage"]
            if key not in seen:
                item["windows"] += 1
                seen.add(key)
    ranked = sorted(totals.items(), key=lambda pair: pair[1]["coverage"], reverse=True)
    summary = {
        "stage_key": stage_key, "control_time": control_time, "control_line": control_line, "accepted": accepted,
        "before": before, "straddled": straddled, "wrong_stage": wrong_stage, "partial": partial_windows,
        "unbounded_skips": unbounded_skips,
        "ranked": ranked,
    }
    return summary


def format_report(result, limit=12):
    lines = [f"Beach Bowl blend ledger: stage {result['stage_key']}; first controllable anchor at line {result['control_line']}",
             f"windows accepted={result['accepted']} before-control={result['before']} straddled-control/load={result['straddled']} wrong-stage={result['wrong_stage']} partial-top8-or-overflow={result['partial']} unbounded-skips={result['unbounded_skips']}",
             "Coverage is a lower bound from emitted top-eight rows only; these are projected screen estimates, not GPU timings."]
    for rank_number, (key, totals) in enumerate(result["ranked"][:limit], 1):
        (stage, shader, phase, width, height, samples, blend, src, dst, equation, color_mask, alpha_mask, dst_alpha_zero,
         tex_known, tex_width, tex_height) = key
        tex = f"{tex_width}x{tex_height}" if tex_known else "unknown-size"
        lines.append(f"{rank_number:2}. key={shader} phase={phase} target={width}x{height}/{samples}x blend={blend}:{src}/{dst}/eq{equation} "
                     f"mask={color_mask:x}/{alpha_mask:x}/dza{dst_alpha_zero} tex={tex} coverage>={totals['coverage']:.2f} screens "
                     f"draws={totals['draws']} windows={totals['windows']}")
    return "\n".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, help="path to the local basic log")
    parser.add_argument("--limit", type=int, default=12, help="number of ranked signatures to print")
    args = parser.parse_args(argv)
    if args.limit < 1:
        parser.error("--limit must be positive")
    try:
        result = rank(args.log.read_text(encoding="utf-8", errors="replace").splitlines())
    except (OSError, ValueError) as exc:
        print(f"rank_blend_ledger: {exc}", file=sys.stderr)
        return 2
    print(format_report(result, args.limit))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
