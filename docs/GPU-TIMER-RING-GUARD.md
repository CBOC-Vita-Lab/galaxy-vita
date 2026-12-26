# GPU Timer Ring Guard

`GXV_GPU_TIMER_GUARD=1` enables a read-once guard against overwriting a GPU
timer record that the watcher still owns. The default is `0`; unset or `0`
retains the old path. This requires rebuilding the GPU_TIMERS vitaGL variant
with the matching `tools/vitagl/gpu_timers.py` recipe. An older driver remains
usable and logs that the requested guard is unavailable.

The baseline producer can wrap its 256-record metadata ring while the watcher
waits for a scene notification. Replacing the waiting record's fence can make
completion of an old scene certify newer, unfinished scenes. The fence also
protects uniform-buffer reuse, so this is a correctness issue, not just an
inaccurate timing sample.

With the guard enabled, a full ring leaves the owned records intact. Extra
scenes still submit through the existing hardware completion fence, without
waiting for the watcher or discarding rendering commands. Only their timing
records are dropped. Recording resumes after the watcher drains space.

Since 3.2.4 an overflow no longer ends GPU timing for the run. The library
leaves out every picture with a dropped scene or with a scene stamped while the
watcher was catching up, and hands out whole pictures again once the watcher is
in step with the GPU (`gpu_timers.py`, "Recovery from an overflow"). Until then
the GPU's time is unknown (`FrameTimes::gpuLost`): automatic quality and the
Quality ladder hold their state, and the pacing is given no GPU figure instead
of the last one. The first four overflows and recoveries are logged:
`GPU timer ring overflow N` and `GPU timer recovered from overflow N after ... ms`.
With an older library the first overflow still ends the timing until restart.

## Local Checks

```sh
bash tools/test_vgx_gpu_timer_ring.sh
GUARD=0 bash tools/test_vgx_gpu_timer_ring.sh
GXV_GPU_TIMER_GUARD=1 CXX=clang++ bash tools/test_vgx_autoq_clock.sh
GXV_GPU_TIMER_GUARD=0 CXX=clang++ bash tools/test_vgx_autoq_clock.sh
CXX=clang++ bash tools/test_vgx_autoq.sh
```

The ring test executes C extracted from the actual driver recipe under
ASan/UBSan. It forces the producer to run while the watcher is blocked, verifies
the guard, drains and resumes the ring, and checks that incomplete timing stays
invalid. A second program (`tests/vgx_gpu_timer_recover.c`) runs both watchers in
simulated time, keeps one of them asleep past an overflow, and checks that every
picture handed out carries its exact cost and that timing returns. The OFF oracle deliberately confirms the old premature-fence defect
when 256 or more new scenes arrive. This is a deterministic fault injection,
not proof that a physical console reached that backlog.

## Console Check

Use the same build, save, route, and other settings, restarting between
`GXV_GPU_TIMER_GUARD=0` and `1`. Confirm the requested guard is available in the
basic log. Include long sessions, water entries/exits, and scene transitions.
Record any overflow message, fatal message, crash, or visual difference and
retain the exact build hash. The candidate does not claim that the reported
hardware freeze was caused by this interleaving, nor any FPS gain. Native SDK
linking, ARM memory-order behavior, and device completion semantics still need
validation. Sequence-number wraparound is not covered by this change.
