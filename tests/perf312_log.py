"""Log-gate controls. All input here is synthetic, never device evidence."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_perf312 import audit


clock = "sim-clock: Test:1 300 turns in 5.000 s, 60.00 turns/s, 100.00% of real time, worst second 99.00%, excluded 0.000 s"
image = "q60-frame: picture 300 EFB 960x544 samples 2; wrong size/samples or cheap background 0 cumulative"
rows = [clock, image, "strip-decode: 50 checked, 0 differ",
        "hudretain: anim links: verify: 301 checked, 0 differed since the start",
        "uni-small: verify checks 4096, mismatches 0",
        "stage warm-up: GXV_STAGEBUILD_VERIFY: stage 11111111: the cached tally equals the loop's (5 entries; 1 builds agreed, 0 did not)"]
rows += [tag + ": ... 513 checked, 0 differ" for tag in ("state-burst", "merge-fast", "dyn-early", "bck-active", "seg-carry")]
rows += ["ocean-pack: GXV_OCEAN_PACK=2 " + name + ": 24 strips, 0 packed, 24 checked, 0 differ, 0 fallback"
         for name in ("surface", "bloom")]
stats, pictures, checked, problems = audit(rows, verify=True, full=True)
assert not problems and pictures == 300 and len(checked) == 11 and stats["Test:1"][0] == 300
for i in range(len(rows)):
    assert audit(rows[:i] + rows[i + 1:], True, True)[-1], rows[i]
assert audit(["merge-fast: 8 checked, 1 differ"] + rows, True, True)[-1]
assert audit([clock, image.replace("0 cumulative", "1 cumulative")], full=True)[-1]
assert audit([clock, image.replace("picture 300", "picture 1")], full=True)[-1]
assert audit([clock, "FATAL: simulated crash"])[-1]
assert not audit([clock])[-1]
grid = "ocean-grid: mode 2 groups 12 strips 48 shared vertices 900 verified 12 mismatches 0"
assert not audit([clock, grid], grid=True)[-1]
assert audit([clock], grid=True)[-1]
assert audit([clock, grid.replace("mismatches 0", "mismatches 1"), grid])[-1]
assert audit([clock, "static-memo: lane=1 records=100 hits=85 checked=85 mismatches=1"])[-1]
assert audit([clock, "draw-memo: GXV_DRAW_MEMO=2 verify 1 mismatches 1"])[-1]
assert audit([clock, "gpu-price: seq=0"])[-1]
print("perf312 log controls: PASS")
