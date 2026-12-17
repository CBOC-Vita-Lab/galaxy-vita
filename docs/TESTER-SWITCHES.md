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

## Launch Guard Safe Mode (3.1.3 / 3.2)

Launch Guard (`platform/include/port/launch_guard.h`, `vita/vgx-game/entry.cpp`) protects against boot-time crash loops by tracking consecutive launches that end before **300 non-splash game frames** are presented (`ux0:data/smg/launch_guard.txt`):

- **1–2 early exits:** the next launch boots in Safe Mode (`launchguard: safe boot` in `log.txt`), setting all **49** switches in `kSafeDisableKeys` (26 from 3.0.4–3.1.3 plus 23 added in 3.2) to `0` unless explicitly set in `ux0:data/smg/env.txt`.
- **3+ early exits:** Launch Guard gives up for that cycle and leaves normal defaults active so a non-switch crash never permanently locks Safe Mode on.
- **Clearing / testing / disabling:**
  - Reaching 300 presented game frames (roughly 10 s after the loading screen clears) or exiting cleanly clears `launch_guard.txt` back to `0`.
  - To clear Safe Mode manually, delete `ux0:data/smg/launch_guard.txt`.
  - To force a Safe Mode boot for testing, write `1` into `ux0:data/smg/launch_guard.txt` (remember: any key explicitly set in `env.txt` overrides Safe Mode).
  - To disable Launch Guard completely, put `GXV_LAUNCH_GUARD=0` in `ux0:data/smg/env.txt`.

## Version 3.2 switches

All 23 switches added to Launch Guard Safe Mode in 3.2 (plus companion 3.2 tuning switches). Unless noted, `0` restores the pre-3.2 (`3.1.4`) behaviour.

| Switch | Default | Safe Mode | What it controls |
|---|---|---|---|
| `GXV_VGL_STATE_CACHE` | `0x3F` (63) | `0` | **6-bit bitmask** (`0x00`–`0x3F`) passed to `vglSetStateCache` for GXM state-setter caching. Do **not** set `=1` expecting all groups on (`=1` enables only bit 0; use `0x3F` for all 6 groups, `0` to disable). Auto-forced to `0` when Vita3K `GXV_VITA_MASK_GUARD` is active. |
| `GXV_VGL_LAZY_CLEAR` | `1` | `0` | `vglSetLazyClear`: skip redundant clear work in vitaGL. |
| `GXV_VGL_DIRECT_FAST` | `1` | `0` | `vglSetDirectStreamFast`: fast direct-draw vertex stream path in vitaGL. |
| `GXV_VGL_PRECOMP` | `1` | `0` | `vglPrecompDirectDraws`: precompiled direct draws (flipped from opt-in `0` in 3.1.4 to default `1` in 3.2). Companion cap: `GXV_VGL_PRECOMP_CAP` (default `2048`, clamped `64..16384`). |
| `GXV_VGL_RING_MEM_CDRAM` | `0` | `0` | Opt-in: place vitaGL's `8 MiB × 2` uniform ring in CDRAM instead of uncached RAM (off by default to avoid starving Quality `2× MSAA` VRAM). |
| `GXV_VITA_USSE_CDRAM` | `0` | `0` | Opt-in: place shader USSE code pools / fragment USSE ring in VRAM (`vglUseVramForUSSE`). |
| `GXV_VGL_FRAGMEMO` | `1` | `0` | Memoize patched vitaGL fragment programs per blend/color-mask/target combination. |
| `GXV_VGL_UNIREUSE` | `1` | `0` | Reuse unchanged uniform ring copies across consecutive draws of a program. |
| `GXV_VGL_UNIHIST` | `1` | `0` | Global uniform history deduplication in vitaGL. Companion byte cap: `GXV_VGL_UNIHIST_MAX` (default `256`). |
| `GXV_TEV_CACHE` | `1` | `0` | Skip redundant `u_tev` `glUniform4fv` uploads when TEV stage values match. |
| `GXV_BE_OPA_SORT` | `1` | `0` | Re-sort consecutive opaque, depth-writing `CMP_LESS` non-discard triangle draws by shader/state/texture/VBO. Companion opt-in: `GXV_BE_OPA_SORT_LEQUAL` (default `0`). |
| `GXV_DEFER_DISP_CLEAR` | `1` | `0` | Defer display framebuffer clear until needed (with depth-first quad clear). |
| `GXV_STATIC_ARENA` | `0` | `0` | Opt-in back-end static buffer arena in `vgx_backend_gl.cpp`. |
| `GXV_MASKFULL_RGB8_FAST` | `0` | `0` | Opt-in fast RGB8 full-mask copy path (`GXV_MASKFULL_CENSUS=1`, default `0`, logs maskfull counts). |
| `GXV_PASSDIRECT2_R4R8` | `0` | `0` | Opt-in direct-pass R4/R8 fast path in `vgx_backend_gl.cpp`. |
| `GXV_NATIVE_XF` | `1` | `0` | Emit native little-endian `0x5D` XF writes directly into the GX FIFO (`__PortGXNativeXfLive`). |
| `GXV_MTXDELTA` | `1` | `0` | Delta-encode `OP_MTX` rows between front-end and finishing thread (`vgx_fesplit.cpp`). |
| `GXV_TEXBAKE_POST` | `1` | `0` | Post-stage `TexBakeMask` optimization (`vgx_draw.cpp`). |
| `GXV_GLUE_SPSC` | `1` | `0` | Lock-free Core 2 ↔ Core 1 SPSC rings in `vgx_galaxy.cpp` (active when `GXV_HRW=0`, e.g., Quality mode or 60 Assist Off). |
| `GXV_SLPOOL` | `1` | `0` | Fixed pool allocator for `SlEntry` (`vgx_state.cpp`, enabled by `entry.cpp` default `1`). |
| `GXV_STATICBUF_SMALL` | `3` | `0` | Small display-list static-buffer promotion mode (`vgx_dlcache.cpp`; `0` restores 3.1.4 non-promotion). |
| `GXV_VITA_FPU_FZ` | `1` | `0` | Set ARM `FPSCR` flush-to-zero (`FZ`) + default-NaN (`DN`) on Vita render, finisher, and audio/DSP threads (never on Core 0 / game thread). |
| `GXV_FS_HALF_MINOR` | `0` | `0` | Opt-in minor-change half-precision fragment shader promotion (kept `0` so the 5,651-shader `8ab5b3ee` seed stays matched). |
| `GXV_GPU_TIMER_PRIO` | `0x8F` | *(n/a)* | Priority for the GPU/scene timer watcher threads (was hard-coded `0x60` in 3.1.4; not in `kSafeDisableKeys`). |
| `GXV_TAILDEPTH_RUN` | `120` | *(n/a)* | Consecutive dead-tail pictures before dropping tail depth store when `GXV_TAILDEPTH=1` (not in `kSafeDisableKeys`). |
