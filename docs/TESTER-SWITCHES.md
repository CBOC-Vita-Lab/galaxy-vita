# Tester switches for the removed Settings rows

Settings in the game no longer show these rows. A settings file from 2.3 keeps the values it has for them (the 2.3 tuning is not changed);
a new file uses the value in the second column. A line in `ux0:data/smg/env.txt` still forces the old behaviour, and an `env.txt` value wins
over the file. These are for testers; players should not need them.

Each line is `NAME=value` in `ux0:data/smg/env.txt`, one per line. Restart the game after changing the file.

| Removed row | Automatic value | `env.txt` lines that force the old choice |
|---|---|---|
| Game speed: Smooth (slowdown allowed) | Full speed | `GXV_SLIP=1` and `PETARI_FRAMESKIP=3` (together) |
| Sharpness | Follows the upscale (`auto`) | `GXV_SHARPEN=off`, or a number such as `GXV_SHARPEN=0.5` (0 to 1.5) |
| HD textures | On when the HD pack is installed | `GXV_HDTEX=0` |
| Depth of field | On | `GXV_DOF=0` |
| Core plan: Off | Every part on the fourth core, when the console allows | `GXV_CORE3_IO=0`, `GXV_CORE3=0`, `GXV_GC_CORE=2`, `GXV_AUDIO_THREAD_CORE=0` (all four make the old "off" plan) |
| Renderer: Standard | Direct renderer | `GXV_GXM_DIRECT=0` |
| Logic overlap: Off | On | `GXV_DRAWDONE_DEFER=1` |
| Material updates: every turn | Made once per picture | `GXV_DL_LAZY=0` |
| Far animation: Full | Simplified when far away | `GXV_ANIM_LOD=0` (off), or `GXV_ANIM_LOD_DIST=1000` (a nearer distance, in game units) |
| Safe saves: Off | Always on | `SMG_ATOMIC_SAVES=0` |
| The whole settings file | Read at start | `GXV_SETTINGS=0` (the file is ignored and Settings applies nothing at start-up) |

Notes:
- Every name above was checked against the code (`platform/src/settings/settings_launch.cpp` and the reader of each switch).
- `GXV_SLIP=1` allows slowdown; `PETARI_FRAMESKIP=3` lets up to 3 pictures be skipped in a row. The old "Smooth" speed used both.
- `GXV_CORE3_IO` and `GXV_CORE3` are read by `platform/include/port/core_layout.h`, `GXV_GC_CORE=2` by `platform/vgx/vita/vgx_host_galaxy_vita.cpp`
  (the collector runs on core 2 instead of the render core), `GXV_AUDIO_THREAD_CORE` by `vita/runtime/audio.cpp`.
- `GXV_ANIM_LOD_DIST` is read only when `GXV_ANIM_LOD` is not `0`; values below 500 are ignored. The default distance is 3000.
- Picture, 60 Assist and Language are still Settings rows. **60 Assist** (shown under Picture while Picture is Smooth Motion; key `assist60` in
  `player-settings.cfg`, absent = On) is read once at start-up: On keeps 2.3's estimated second picture (`GXV_HRW=5`), Off asks for `GXV_HRW=0`
  (only real pictures, the plain 60 target). A `GXV_HRW` line in `env.txt` wins and dims the row. `GXV_FPS_LIMIT=30` in `env.txt` with Smooth
  Motion still means the fixed 30 cap (`GXV_HRW=0`), as in 2.3. Other test switches are in [TECHNICAL.md](TECHNICAL.md#runtime-switches).

## Front-end spike absorber (3.1.2, off by default)

`GXV_SPIKE_ABSORB=1` (credit and display guard) or `=2` (credit only) in `env.txt`; 0 or unset = exactly as before. Plain 60 only, with
`GXV_PRESENT_SYNC=2` (Performance); the fixed 30 of Quality never reads it. Every 5 s one `spike-absorb:` line in the basic log: spikes seen,
absorbed, missed, how often the credit was on, the extra latency in pictures. Tuning (rarely needed): `GXV_SPIKE_US` (2500), `GXV_SPIKE_HITCH_US`
(12000), `GXV_SPIKE_MARGIN_US` (8000), `GXV_SPIKE_HOLD_MS` (3000), `GXV_SPIKE_RAISE` (2), `GXV_SPIKE_EXTRA` (1). Test: `tests/spike_absorb_test.cpp`.

## Pacing measurements and trials (3.1.2, logging builds; the trials are off by default)

- `feel:` (every 5 s of pictures, `GXV_FEEL_LOG=0` turns it off): frame-time consistency. Display interval median / p95 / p99 / worst, missed
  refreshes and their longest run, time under 55 fps, hitches (a hold of 4 refreshes or more at 60) and how long the picture took to be even
  again, and the holds' histogram. `python3 tools/tourstat.py log.txt` adds the windows up per stage. Test: `tests/feel_meter_test.cpp`.
- `sim-exact:` (every 5 s): game turns against the display's retraces. `ahead N turns` is game speed over 100 % (no-wait turns that no lost
  refresh paid for); `not taken` / `census only` counts the late skips that had no lost refresh behind them. `GXV_SIM_EXACT=1` makes the skip
  rule use the exact test (a turn is left out as late only when a refresh was really lost; `GXV_SIM_EXACT_CAP`, 4 refreshes kept at most).
  Ignored in a multiplayer session. Test: `tests/sim_clock_test.cpp`.
- `GXV_EVEN60_DEADLINE=1`: the 60 / 30 choice follows the measured stage costs. A second with an isolated event (first use, a forgiven stall,
  one long turn among turns that fit) is no evidence; plain 60 falls to the even 30 after 4 skipping seconds whose costs cannot hold 60
  (`GXV_EVEN60_DEADLINE_DROP_S`); the even 30 tries 60 after 3 seconds whose costs fit (`GXV_EVEN60_DEADLINE_CPU_MS10` 155,
  `GXV_EVEN60_DEADLINE_GPU_MS10` 185). One `even60-deadline:` line every 10 s of play. Never in Quality mode or a multiplayer session.
  Test: `tests/even60_deadline_test.cpp`.
- `GXV_FLIGHT30=1` (default 0; 2 = census only: log, change nothing): Performance only, never Quality or a multiplayer session. While a stage's non-interactive
  flight runs (opening camera, scenario starter fly-in, demo; the seconds the 60 / 30 controller does not judge) and 2 quiet seconds in a row (`GXV_FLIGHT30_NEED`)
  have costs that cannot hold plain 60 (game thread or front end over 20 ms, GPU over 26), the picture goes to the even 30 for the rest of the flight. At control it
  returns through the controller's own trial of 60 (first judgement `GXV_FLIGHT30_CREDIT`, 3, seconds into control; with the deadline model, 3 seconds whose costs fit).
  Log: `flight30: ... flight N s at the even 30 (costs: game A ms, FE B ms, GPU C ms), back to 60 after S s of control` (plus a line at the switch and one when control begins).
  Test: `tests/flight30_test.cpp`.
