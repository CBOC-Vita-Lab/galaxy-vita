#!/usr/bin/env python3
"""tools/test_zoomblur_gl.sh: the zoom blur of 3.2.4 (old) and with GXV_ZOOMBLUR_FIX (new) against the console's drawing (hw), picture by picture."""
import sys
import numpy as np

out = sys.argv[1]
W, H = 640, 456


def pic(run, n):
    a = np.fromfile(f"{out}/{run}/f{n}-{W}x{H}.rgba", dtype=np.uint8)
    return a.reshape(H, W, 4)[:, :, :3].astype(np.int32)


def scenes(run):
    return [int(line.split("scenes=")[1].split()[0]) for line in open(f"{out}/{run}.txt") if line.startswith("frame")]


ok = True
streaks = 0
for n in range(4, 11):  # (the blur's alpha is up from the 4th picture on)
    hw, old, new, off = (pic(r, n) for r in ("hw", "old", "new", "off"))
    rms = lambda a: float(np.sqrt(np.mean((a - hw) ** 2)))
    # The streaks: how much of the sky (rows 0-39, columns 5-94: one colour, no block and no trail of one there) differs from column to column.
    sky = lambda a: int(np.ptp(a[0:40, 5:95].mean(axis=0).sum(axis=1)))
    print(f"picture {n}: rms to the console: old {rms(old):.2f}, new {rms(new):.2f} (no blur {rms(off):.2f}); columns of the clear sky: console {sky(hw)}, old {sky(old)}, new {sky(new)}")
    streaks = max(streaks, sky(old))
    ok = ok and sky(new) <= 3 and sky(hw) <= 3 and rms(new) < rms(off) and rms(new) * 2 < rms(old)
ok = ok and streaks >= 30  # (the fault must show with the switch at 0)
print("scenes a picture: console", scenes("hw")[-1], "old", scenes("old")[-1], "new", scenes("new")[-1])
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
