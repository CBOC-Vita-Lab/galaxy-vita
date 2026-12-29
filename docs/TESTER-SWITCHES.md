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
  `player-settings.cfg`, absent = On) is read once at start-up: On sets `GXV_HRW=5` (2.3's estimated second picture, which the even-60 rule holds back unless `GXV_HRW_EVEN60_ASSIST=1`), Off asks for `GXV_HRW=0`
  (only real pictures, the plain 60 target). A `GXV_HRW` line in `env.txt` wins and dims the row. `GXV_FPS_LIMIT=30` in `env.txt` with Smooth
  Motion still means the fixed 30 cap (`GXV_HRW=0`), as in 2.3. Other test switches are in [TECHNICAL.md](TECHNICAL.md#runtime-switches).

## Water in test legs (3.2.5)

`PETARI_STAGE=<Galaxy>:<scenario>@cold` puts the player into the stage's first cold water area, 200 units under the surface, for 12 s, then back where he stood
for 12 s, again and again; `@water` takes any water area. `@cold:<area>:<depth>:<seconds>` changes the three numbers (a leg is at most 63 characters). His last
life point is kept. Lines: `water-leg:` (the move, then the place and whether he swims), and with `PETARI_SURVEY=1` one `survey: water area` line per area.
Example: `PETARI_STAGE=IceVolcanoGalaxy:3@cold` with `PETARI_STAGE_HOLD=5400`. Test: `tools/test_water_leg.sh`.

## Front-end spike absorber (3.1.2, off by default)

`GXV_SPIKE_ABSORB=1` (credit and display guard) or `=2` (credit only) in `env.txt`; 0 or unset = exactly as before. Plain 60 only, with
`GXV_PRESENT_SYNC=2` (Performance); the fixed 30 of Quality never reads it. Every 5 s one `spike-absorb:` line in the basic log: spikes seen,
absorbed, missed, how often the credit was on, the extra latency in pictures. Tuning (rarely needed): `GXV_SPIKE_US` (2500), `GXV_SPIKE_HITCH_US`
(12000), `GXV_SPIKE_MARGIN_US` (8000), `GXV_SPIKE_HOLD_MS` (3000), `GXV_SPIKE_RAISE` (2), `GXV_SPIKE_EXTRA` (1). Test: `tests/spike_absorb_test.cpp`.

## Cold water (3.2.5)

- `GXV_EFBSWAP2_ADEAD=0` (default 1): the screen capture behind Mario's cold-water ripple is a copy again, as in 3.2.4. With 1 it is the picture's own buffer,
  one GPU scene less a picture; the same for any RGB565 capture whose readers take the alpha only into a result nothing uses. Line `efbswap2:` counts them.
  Test: `tools/test_vgx_coldwater_gl.sh`.
- `GXV_COLD_WARM=0` (default 1): no warm-up of the ripple's materials. With 1 a stage with cold water draws them once behind its closed screen, so the first
  dive finds them linked (`cold-warm:` line, once a scene). Needs `GXV_PREWARM312=1` (the default), so it is off in Safe Mode. Same test.
- `GXV_DD_DYN_SWAP=0` (default 1; Performance): with under 16 MiB of video memory free, or 12 display textures in use, every hand-over of a screen capture is refused, as in
  3.2.4, until up to 120 pictures after the memory is back. With 1 the picture goes on with a plain buffer; when the memory is back the plain buffers are replaced by display
  textures, one a hand-over. Line `efbswap2:` ends with the refusals by reason. Tests: `tools/test_vgx_direct_display_gl.sh`, `tools/test_vgx_dd_handover_fuzz_gl.sh`.
- `GXV_DD_DYN=1` (Performance): its limits (16 MiB of video memory left free, at most 12 display textures) now count with 60 Assist off too, not only with it on.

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

- **1–2 early exits:** the next launch boots in Safe Mode (`launchguard: safe boot` in `log.txt`), setting all **111** switches in `kSafeDisableKeys` (26 from 3.0.4–3.1.3, 23 added in 3.2, 10 in 3.2.3, 38 in 3.2.4 and 14 in 3.2.5) to `0` unless explicitly set in `ux0:data/smg/env.txt`.
- **3+ early exits:** Launch Guard gives up for that cycle and leaves normal defaults active so a non-switch crash never permanently locks Safe Mode on.
- **Clearing / testing / disabling:**
  - Reaching 300 presented game frames (roughly 10 s after the loading screen clears) or exiting cleanly clears `launch_guard.txt` back to `0`.
  - To clear Safe Mode manually, delete `ux0:data/smg/launch_guard.txt`.
  - To force a Safe Mode boot for testing, write `1` into `ux0:data/smg/launch_guard.txt` (remember: any key explicitly set in `env.txt` overrides Safe Mode).
  - To disable Launch Guard completely, put `GXV_LAUNCH_GUARD=0` in `ux0:data/smg/env.txt`.

## Version 3.2.5 switches

`0` is 3.2.4's behaviour, and Safe Mode sets `0`.

| Switch | Default | What it controls |
|---|---|---|
| `GXV_ZOOMBLUR_FIX` | `1` | The zoom blur (switch to first person, bosses' roars) adds the last picture a second time, as the game means it. `0` = the picture's last row smeared over the whole screen in vertical streaks. |
| `GXV_SEAM_FILL` | `1` | Rosalina's dress is drawn from both sides, near and far models: the one for middle distances is slit down its front, and what is behind her showed through as a black line (#56). The `seam-fill:` lines (written with `0` too) say whether each model's dress is closed. `0` = 3.2.4. |
| `GXV_HALO_CLIP` | `1` | The light behind Rosalina at the Gateway tower stays while any of it is in the picture (`halo-clip:` line). `0` = it goes when a 1500-unit sphere around Rosalina leaves the picture. Always `0` in a multiplayer session. |
| `GXV_TITLE_CLOUD` | `1` | The clouds of the title's and the Gateway's sky: `1` = always the texture's full level, `0` = the disc's softer levels, `2` = the disc's levels without their bias (a test: less sparkle far away, as sharp near; no new shader). Not in Safe Mode. |

The `player-light:` lines (no switch) say when Mario's light changes from one light area's to another's, and after how many turns it is there.

## Version 3.2.4 switches

`0` is 3.2.3's behaviour unless noted, and Safe Mode sets `0`. (P) = Performance mode only. More 3.2.4 switches are in the table below this one.

| Switch | Default | What it controls |
|---|---|---|
| `GXV_BLOOM_FOLD` | `4` (P) | The normal bloom unfolded: narrow and wide blur with their own limits. `3` = 3.2.3 (square plates). Not in Safe Mode. |
| `GXV_BLOOM_GATE` | `1` | The glow's threshold is tested per 4x4 pixels, then averaged, as in the original. `0` = once per 8x8 pixels (Quality, 3.2.3). |
| `GXV_FIX_TICOSOUND` | `1` | A Luma that takes a star bit plays its sound. `0` = the old name, which no sound has. |
| `GXV_FP_EYES` | `1` | Hides Mario's eyelid while he is drawn see-through (first-person switch, multiplayer ghosts). |
| `GXV_NPOT_MIRROR` | `1` | Mirrored textures with one odd side keep their mirror (Bowser emblem). |
| `GXV_NPOT_WRAP` | `1` | 3.2.5: textures repeated along a power-of-two side while the other side is odd repeat instead of smearing their last column (`npot-wrap:` lines name the first ones). `0` = 3.2.4. |
| `GXV_IND_FLAT_KEEP` | `1` (P) | 3.2.5: glass, ice and crystal highlights keep the warp that puts them in place (`ind-flat: a highlight ...` lines); 0 = all simple warps left out, as 3.2.4 (the white glare in Good Egg's glass capsule) |
| `GXV_IND_FLAT_BACK` | `0` (P) | 3.2.5, candidate: with `GXV_IND_FLAT=1`, `1` = glass and crystal models that read the last picture's screen capture keep their warp (`ind-flat:` lines), `2` = particles and small shapes too, `0` = 3.2.4. |
| `GXV_DD_SCANOUT` | `1` | A picture still on the display is not drawn into (`direct-display:` line). |
| `GXV_CAPTURE_FRESH` | `1` | A left-over screen capture request ends with its scene. |
| `GXV_HRW_COPY_CARRY` | `1` | A capture made in a turn without a picture is carried to the next picture. |
| `GXV_AUDIO_LOADQ_MS` | `200` | Sound kept ready while a scene loads, in ms (`audio-load:` line). `0` = 44 ms always. |
| `GXV_AUDIO_LOADQ_SELECT` | `1` | The loads under the star select get that queue too; not while the menu waits for the player. `0` = none of the star select, as 3.2.4. |
| `GXV_AUDIO_CLOSE_DRAIN` | `0` | Closing the sound output drains only a port that still holds sound. `1` = always drain, as 3.2.4. |
| `GXV_SAVE_RETRY` | `1` | A failed save is written again for up to 20 s (not when the card is full). Not in Safe Mode. |
| `GXV_SAVE_FAIL_GOON` | `1` | After a save that still fails the game goes on. Not in Safe Mode. |
| `GXV_MOVIE_RETRY` | `1` | A failed read of a movie is made again. Not in Safe Mode. |
| `GXV_DECOR_KEEP` | `2` | Far flower / bush beds past the distance where they were cut (Performance; Quality only while it sheds load): `2` cheap beds, `1` full beds, `0` cut. |
| `GXV_PLANT_MERGE` | on (P) | A resting far bed is drawn as one model (`plant-merge:` line). Companions `GXV_PLANT_MERGE_DIST` (3000), `GXV_PLANT_MERGE_LIMIT` (1), `GXV_PLANT_MERGE_SNAP` (1). |
| `GXV_PENDING_PAY` | `1` (P) | A late picture costs one turn, not a row of them. Fourth core only (`GXV_PENDING_PAY_3CORES=1`: with three cores too). |
| `GXV_TURN_ELASTIC` | `1` (P) | A turn may start one refresh late while the display has room. |
| `GXV_DVD_GIVEUP_S` | `60` | 3.2.5: a file that is gone from the memory card (asked ten times over about 5 s), or whose reads have failed for this many seconds, ends the start (on the loading screen) or the game (in `log.txt`) with its name. `0` = the loader asks for ever, a picture that stands still (3.2.4). |
| `GXV_EVEN60_TRIAL_MEAN` | `54` | A trial of 60 that averages this many pictures a second is kept. |
| `GXV_EVEN60_TRIAL_RECOVER` | `3` | A trial that is recovering gets up to this many seconds more. |
| `GXV_CONSOLE_PROFILE` | `1` | Stock consoles get their far-detail step 5 s sooner. |
| `GXV_SHV_REPEAT` | `1` | Shadow volumes are sent once and repeated by the front end (`shv-batch:` line, passes lost must be 0). |
| `GXV_SHV_JOIN` | `0` | `2` = the volumes of a pass in one draw. Slower on the console. |
| `GXV_WATERPLANT_BATCH` | `1` | Water plants drawn together. |
| `GXV_FISH_POSE` | `1` (P) | Far small fish bend every 2nd or 3rd turn. |
| `GXV_POSE_HOLD` | on (P) | Far models that move less than half a pixel keep their pose for a turn. |
| `GXV_DL_SHARE` | `1` | Models of the same data share one test for repeated material lists. `GXV_DL_FAR` (default `0`) is the inexact form. |
| `GXV_HUD_NULL` | `1` | Fully faded HUD panes are not set up (`hud-null:` line). |
| `GXV_PTCL_CULLCB` | `1` | Particle groups outside the picture skip their drawing callbacks. |
| `GXV_PTCL_IDLE` | `1` | Emitters without particles are not set up. `3` checks. |
| `GXV_PTCL_SMALLFADE` | `0.15` | Small far glows fade in and out instead of switching. |
| `GXV_FIX_SUSCALE` | `1` | Bump maps use their coordinate's own size. |
| `GXV_FARLOGIC_MOB` | `0` | `1` = far walkers at half pace, as 3.2.3. Not in Safe Mode. |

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
| `GXV_DD_CHARA` | `1` | `0` | A picture with Mario's or Luigi's edge smoothing rectangle is shown directly (`GXV_DIRECT_DISPLAY`) when that smoothing would draw nothing, which is always so at 960x544 with `GXV_CHARAA_AUTO=1`. `0` = as 3.2.4: copied to the display ("sharpen [... chara 1]" in the `direct-display:` line). Same pixels. |
| `GXV_STATIC_ARENA` | `0` | `0` | Opt-in back-end static buffer arena in `vgx_backend_gl.cpp`. |
| `GXV_MASKFULL_RGB8_FAST` | `0` | `0` | Opt-in fast RGB8 full-mask copy path (`GXV_MASKFULL_CENSUS=1`, default `0`, logs maskfull counts). |
| `GXV_PASSDIRECT2_R4R8` | `0` | `0` | Opt-in direct-pass R4/R8 fast path in `vgx_backend_gl.cpp`. |
| `GXV_NATIVE_XF` | `1` | `0` | Emit native little-endian `0x5D` XF writes directly into the GX FIFO (`__PortGXNativeXfLive`). |
| `GXV_J3D_MERGEHEAP` | `0` | `0` | `1`: a material's state list and its first differed list are sent as one merged list (`GXV_J3D_MATMERGE`) in the game's scenes: the block comes from the scene's large heap, which keeps 2 MiB free. `0` = as 3.2.4: the test for the heap never holds there and nothing is ever merged (`j3d lists:` line, "merged lists made 0.00"). First run with `GXV_J3D_MATMERGE=2` as well: it compares the bytes at every call (`WRONG` must be 0). Not run on a console yet. |
| `GXV_MTXDELTA` | `1` | `0` | Delta-encode `OP_MTX` rows between front-end and finishing thread (`vgx_fesplit.cpp`). |
| `GXV_BE_PREP` | `0` | `0` | A helper thread on the fourth core makes the draws' uniform images ahead of the back end (`vgx_be_prep.h`). `1` helper only, `3` the back end also makes late ones itself, `2` back end only (no fourth core needed), `5` check without using them (`be-prep:` line, must say `WRONG 0`). Never waits for an image; nothing on three cores. |
| `GXV_REC_SIG` | `1` | `0` | The finishing thread writes one word per draw record (writes alpha? which textures?), so the picture-end passes skip most records (`vgx_recsig.h`); `2` also checks every word (`recsig:` line, must say `0 bad`). |
| `GXV_LIMITS_LOG` | `1` | `1` | Log only: the `limits:` line beside `floor:` every 5 s, every stage's mean over the same pictures and its share of the picture interval (the stage near 100 % is the limit). |
| `GXV_DATA_FIND` | `1` | `0` | 3.2.5: the first complete copy of the game files on `ux0: uma0: imc0: xmc0: ur0:` is used (a partial one on `ux0:` no longer hides it; a card that answers with an error is asked again for up to 3 s), and a start without usable files says what is wrong and where it looked (`data:` lines in `log.txt`). `0` = `ux0:`, then `uma0:`, and one text for every cause. |
| `GXV_DRAIN33_REST` | `600` (Performance) | `0` | 3.2.4: a display queue of one picture that is back within 20 s of being drained is left alone for this many pictures, then twice as long, at most 7200 (`drain:` line, "resting"). |
| `GXV_PENDING_PAY_3CORES` | `0` | `0` | 3.2.4: `1` keeps `GXV_PENDING_PAY` (a late picture at plain 60 is paid for with one turn) on a console without the fourth core; `0` = the rules of 3.2.3 there. |
| `GXV_EVEN30_FLOOR` | `1` | `0` | 3.2.4: at an even 30 a picture stays up for a second refresh when the next one then comes at most one refresh after its own slot. Before, a picture that came late was shown at once and the next one after a single refresh. `2` = always (no bound: after a late picture, or the step from 60 to 30, the delay from pad to picture stays 1 to 5 refreshes longer) |
| `GXV_PLANT_PARK` | `1` | `0` | 3.2.4: flowers of far beds that are over the limit of 8 beds and have shrunk away are taken off the game's lists instead of being carried through every picture. Nothing changes on screen |
| `GXV_ASYNC_PACKED` | `1` | `0` | 3.2.4: the shader worker does not compile a shader the package already holds, and does not count it as being written. |
| `GXV_STANDIN_SHAPE` | `1` | `0` | 3.2.4: the look-alike for a draw whose program is still compiling must cut the same shape (`discard`) and write the same alpha; else the draw waits. |
| `GXV_FE_KEEP` | `0` | `0` | A J3D shape call that repeats unchanged is drawn from one compact card instead of the retained record, the cache entry, its run and its bounds (`vgx_fe_shapekeep.inc`). `2` compares every such call with the ordinary path, which then draws (`fe-keep:` line, `WRONG` must be 0). |
| `GXV_SPLIT_CHUNK` | `64` | `64` | KiB of front-end operations per chunk handed to the finishing thread (`vgx_fesplit.cpp`); 64 = as 3.2.3. |
| `GXV_TEXBAKE_POST` | `1` | `0` | Post-stage `TexBakeMask` optimization (`vgx_draw.cpp`). |
| `GXV_INDCAP_DECAY` | `120` (Performance) | `0` | 3.2.4: pictures without a reader after which a stage's unread refraction captures are left out again (every 8th is still made, `GXV_INDCAP_DECAY_REFRESH`). Worst case: the first picture of a refracting object uses a capture up to 8 pictures old. `0` = as 3.2.3. |
| `GXV_INDCAP_HALF_PRE` | `0` | `0` | 3.2.4, opt-in (`1`): with half-rate captures, also those only the next picture reads, except while the camera turns (`GXV_INDCAP_TURN_DEG`, `35` hundredths of a degree a turn). |
| `GXV_INDCAP_HALF_HUB` | `0` | `0` | 3.2.4, opt-in (`1`): the Comet Observatory and its domes make their refraction capture every other picture while the camera does not turn. `0` = every picture, as 3.2.3. |
| `GXV_INDCAP_COVER` | not set: the stage key `indcap_cover` (`15` at Beach Bowl and Sea Slide, none elsewhere) | `0` | #60: with half-rate captures (`GXV_INDCAP_HALFRATE`, Performance) a capture is made in every picture when what reads it covers at least this many thousandths of the picture. A number here counts in every stage. `0` = as 3.2.4: every 2nd picture shows the previous one behind the water. Each capture is about 1 ms of GPU. The `indcap:` line counts them. |
| `GXV_OCEAN_LIVE` | `2` (Performance) | `0` | #60: the seas of Beach Bowl and Sea Slide, seen from above, darken the finished picture and add the waves over it (two blended draws, shaders the game has already) instead of reading a capture of it, so what is behind the water is this picture's. Where a low camera sees one wave behind another the capture is used, or the crests would shine (`ocean-live:` line). `1` = tester only, one draw with a shader that is not in the package. `0` = as 3.2.4. |
| `GXV_INDCAP_HELDHALF` | `2` with `GXV_OCEAN_LIVE=2` | `0` | The half rate also for captures that nothing has read for `GXV_INDCAP_PREDICT` pictures and only the stage's latch or warm-up keeps. `1` = also while the next picture's readers are about. `0` = as 3.2.4. |
| `GXV_WATERCAM_BLEND` | `1` (Performance) | `0` | The colour of the picture under water is taken off with one blended square, without a copy of the picture. Same pixels, one scene fewer. `0` = as 3.2.4. |
| `GXV_WATER_GLOW` | `2` (Performance) | `0` | #60: the glow of the water surface seen from below, where every 2nd picture reuses the last one (`PETARI_BLOOM_HALFRATE=2`). `2` = Beach Bowl at 60: the old glow is moved to where the surface is now; at an even 30, after a cut and in Sea Slide it is made in every picture. `1` = made in every picture. `0` = as 3.2.4: the old glow stays where it was, which looks like the water trailing the camera. |
| `GXV_PAIR_CONFIRM` | `0` | `1` | Pair cuts (`GXV_PAIRPOSE`, `GXV_CLIP_PAIR`, `GXV_PAIR_LAYOUT`, `GXV_POSE_PHASE`) act only where the last drawn + undrawn pair held, not after a single skipped picture; the `pairpose:` line counts the one-turn-old pictures. |
| `GXV_GLUE_SPSC` | `1` | `0` | Lock-free Core 2 ↔ Core 1 SPSC rings in `vgx_galaxy.cpp` (active when `GXV_HRW=0`, e.g., Quality mode or 60 Assist Off). |
| `GXV_SLPOOL` | `1` | `0` | Fixed pool allocator for `SlEntry` (`vgx_state.cpp`, enabled by `entry.cpp` default `1`). |
| `GXV_FE_ORDER` | `1` | `0` | Material lists' words in calling order in blocks of their own; material lists are no longer written into the draw-replay trace (`vgx_fe_order.h`, `vgx_state.cpp`, `vgx_dlcache.cpp`). Exact. |
| `GXV_STATICBUF_SMALL` | `3` | `0` | Small display-list static-buffer promotion mode (`vgx_dlcache.cpp`; `0` restores 3.1.4 non-promotion). |
| `GXV_VITA_FPU_FZ` | `1` | `0` | Set ARM `FPSCR` flush-to-zero (`FZ`) + default-NaN (`DN`) on Vita render, finisher, and audio/DSP threads (never on Core 0 / game thread). |
| `GXV_PAD_GRACE_MS` | `600` | `0` | 3.2.5: a controller that does not answer for a moment keeps its last state for up to 100 ms, then counts as there with nothing pressed; only after this many ms is the game told that it is gone. `0` = at the first read without an answer |
| `GXV_SUSPEND_LOG` | `1` | `0` | 3.2.5: log lines only. `power: suspended for N s, resumed (the same run goes on)` after the PS button or sleep, and at each start `previous run: ...`: left by itself, restarted by Settings, crashed, or closed while suspended. `0` = the lines of 3.2.4. |
| `GXV_FS_HALF_MINOR` | `0` | `0` | Opt-in minor-change half-precision fragment shader promotion (kept `0` so the 5,651-shader `8ab5b3ee` seed stays matched). |
| `GXV_GPU_TIMER_PRIO` | `0x8F`; `0xA1` with three cores in Performance | *(n/a)* | Priority for the GPU/scene timer watcher threads (was hard-coded `0x60` in 3.1.4; not in `kSafeDisableKeys`). |
| `GXV_TAILDEPTH_RUN` | `120` | *(n/a)* | Consecutive dead-tail pictures before dropping tail depth store when `GXV_TAILDEPTH=1` (not in `kSafeDisableKeys`). |
