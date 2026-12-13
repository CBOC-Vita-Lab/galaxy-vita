"""Audit one offline 3.1.2 log. No device access or FPS-lock inference."""
import argparse
import re
from pathlib import Path


CHECKS = ("state-burst", "dyn-early", "merge-fast", "strip-decode", "hudretain", "bck-active", "seg-carry",
          "ocean-pack:surface", "ocean-pack:bloom", "uni-small", "stage-tally")
COUNTS = re.compile(r"(\d+) checked, (\d+) differ(?:ed)?\b")
SIM = re.compile(r"sim-clock: (\S+) (\d+) turns in ([\d.]+) s, [\d.]+ turns/s, "
                 r"[\d.]+% of real time, worst second ([\d.]+)%, excluded ([\d.]+) s")
FULL = re.compile(r"q60-frame: picture (\d+) EFB (\d+)x(\d+) samples (\d+); "
                  r"wrong size/samples or cheap background (\d+) cumulative")


def audit(lines, verify=False, full=False, grid=False):
    # Some comparison counters are cumulative and some reset per window.
    # Only demand nonzero work, and never let a later clean window hide a miss.
    exercised = set()
    problems = []
    stats = {}
    pictures = 0
    pricing = False
    for number, line in enumerate(lines, 1):
        if not pricing and ("gpu-price: diagnostic" in line or "gpu-price: seq=" in line):
            problems.append("duplicate-submission pricing run is not a performance or image acceptance test")
            pricing = True
        if re.search(r"FATAL:|\b(?:data|prefetch) abort\b", line, re.I):
            problems.append(f"line {number}: runtime error")
        sim = SIM.search(line)
        if sim:
            stage, turns, seconds, worst, excluded = sim.groups()
            row = stats.setdefault(stage, [0, 0.0, float("inf"), 0.0])
            row[0] += int(turns)
            row[1] += float(seconds)
            row[2] = min(row[2], float(worst))
            row[3] += float(excluded)
        image = FULL.search(line)
        if image:
            picture, width, height, samples, wrong = map(int, image.groups())
            if (width, height, samples) != (960, 544, 2) or wrong:
                problems.append(f"line {number}: native 2x image check failed")
            if picture <= pictures:
                problems.append(f"line {number}: non-increasing picture counter")
            pictures = picture
        name = None
        match = None
        if "ocean-grid:" in line:
            name = "ocean-grid"
            match = re.search(r"verified (\d+) mismatches (\d+)\b", line)
        elif "static-memo: lane=" in line:
            name = "static-memo"
            match = re.search(r"checked=(\d+) mismatches=(\d+)\b", line)
        elif "draw-memo: GXV_DRAW_MEMO=" in line:
            name = "draw-memo"
            match = re.search(r"verify (\d+) mismatches (\d+)\b", line)
        elif "uni-small: verify" in line:
            name = "uni-small"
            match = re.search(r"verify checks (\d+), mismatches (\d+)", line)
        elif "GXV_STAGEBUILD_VERIFY: stage" in line:
            name = "stage-tally"
            match = re.search(r"(\d+) builds agreed, (\d+) did not", line)
        elif " checked," in line:
            tag = re.search(r"\b(state-burst|dyn-early|merge-fast|strip-decode|hudretain|ocean-pack|bck-active|seg-carry):", line)
            if tag:
                name = tag[1]
                if name == "ocean-pack":
                    name += ":bloom" if " bloom:" in line else ":surface"
                match = COUNTS.search(line)
        if name:
            if not match:
                problems.append(f"line {number}: incomplete {name} comparison")
            elif int(match[2]):
                problems.append(f"line {number}: {name} reported {match[2]} differences")
            elif int(match[1]):
                exercised.add(name)
    if verify:
        missing = sorted(set(CHECKS) - exercised)
        if missing:
            problems.append("no comparisons recorded: " + ", ".join(missing))
    if full and pictures < 300:
        problems.append("missing native 2x checkpoint at or beyond picture 300")
    if grid and "ocean-grid" not in exercised:
        problems.append("no ocean grid comparisons recorded")
    if not stats:
        problems.append("no counted sim-clock windows")
    return stats, pictures, sorted(exercised), problems


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("log", type=Path)
    p.add_argument("--verify", action="store_true", help="require all comparisons, including both water passes")
    p.add_argument("--full", action="store_true", help="require cumulative native 2x evidence")
    p.add_argument("--grid", action="store_true", help="require complete ocean grid index and vertex comparisons")
    args = p.parse_args()
    with args.log.open(errors="replace") as log:
        stages, pictures, checked, problems = audit(log, args.verify, args.full, args.grid)
    for stage, (turns, seconds, worst, excluded) in stages.items():
        if seconds > 0:
            print(f"{stage}: {turns / seconds:.2f} turns/s over {seconds:.3f}s, "
                  f"worst counted second {worst:.2f}%, excluded {excluded:.3f}s within reported windows")
    print("Comparisons exercised:", ", ".join(checked) or "none")
    if pictures:
        print("Last cumulative image checkpoint:", pictures)
    for problem in problems:
        print("CHECK:", problem)
    print("Simulation is not presentation. No lock or pixel-equivalence verdict.")
    return int(bool(problems))


if __name__ == "__main__":
    raise SystemExit(main())
