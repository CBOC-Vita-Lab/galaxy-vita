# Technical Notes

How the port works, the switches it reads at start-up, and the engineering notes for each version.
For building, see [Building](BUILDING.md); for what a release was built from, [Source Record](SOURCE.md).

## How It Works

- **The game** is the [Petari](https://github.com/SMGCommunity/Petari) decompilation of Super Mario
  Galaxy (`decomp/`), compiled as native 32-bit ARM code with Clang. Release builds link it with
  ThinLTO.
- **The platform layer** (`platform/`) stands in for the Wii's SDK: threads and alarms, memory,
  disc reads, audio (AX/DSP), Wii Remote and Nunchuk input, movies (THP) and the GX graphics API.
  `vita/runtime/` holds the Vita side: buttons, touch, motion, audio output, memory and the
  handheld controls.
- **The renderer** (`platform/vgx/`, "vgx") turns the game's GX command stream into vitaGL draws on
  the Vita's GPU. It runs on three cores: core 0 runs the game thread, core 2 the front end
  (the "player": parses the stream, resolves state, builds draws) and core 1 the back end (vitaGL
  submission), which also hosts the front end's finishing thread. Helper threads (audio, input,
  clocks) run on cores 1-2.
- **The game data** is the player's own disc, converted on the computer by `tools/cook/`
  (or by CBOC Vita Installer's `galaxy` step, which gives the same files): archives decompressed,
  big-endian structures made little-endian, formats the game reads as byte streams left as they
  are, and the four largest folders split into `_bkNN` bucket folders (FNV-1a of the lower-case
  name) so a card lookup reads 32 entries instead of 1,800. `sys/fst.bin` and the runtime agree on
  that layout.

### On The Memory Card

| Path | What it is |
| --- | --- |
| `ux0:app/SMGV00001/` | the app (`eboot.bin`, LiveArea, the compiled-shader seed in `shadercache/`) |
| `ux0:data/smg/game/` | the prepared game files (`sys/`, `files/`) |
| `ux0:data/smg/saves/` | saves |
| `ux0:data/smg/settings.ini` | pause-menu settings (camera zoom, rear touch aiming) |
| `ux0:data/smg/shadercache/` | vitaGL's compiled shaders (`<key>/v3/...`) and the shader warm-up list |
| `ux0:data/smg/hdtex.pack` | optional HD textures ([tools/hdtex](../tools/hdtex/README.md)) |
| `ux0:data/smg/env.txt` | optional `NAME=value` switches, read once at start-up |
| `ur0:data/libshacccg.suprx` | the shader compiler (the player's own) |

## Runtime Switches

Put one `NAME=value` per line in `ux0:data/smg/env.txt`. Defaults are the release's behaviour;
every switch keeps the older path reachable for comparison. The ones a player might want:

| Switch | Default | Effect |
| --- | --- | --- |
| `GXV_AUTOQ` | 1 | Automatic picture quality. `0` keeps the fixed 640x456 picture |
| `GXV_AUTOQ_MSAA` | 1 | The anti-aliased rungs of the automatic quality. `0` leaves them out |
| `GXV_AUTOQ_LEVEL` | -1 | A fixed rung, 0-8 (`-1`: automatic) |
| `GXV_AUTOQ_MIN` / `_MAX` | 0 / 8 | The lowest and highest rung the automatic quality may use |
| `GXV_HDTEX` | 1 | HD textures when `hdtex.pack` exists. `0` off |
| `GXV_SHARPEN` | auto | Sharpening of an upscaled picture: `auto`, `off` or an amount |
| `GXV_RENDER_SIZE` | | A fixed internal size such as `640x456` (also turns the automatic quality off) |
| `PETARI_SETTINGS_PANEL` | 1 | The settings panel in the pause menu. `0` hides it |
| `PETARI_SETTINGS_SE` | 1 | Its sounds. `0` silences them |
| `PETARI_REAR_ACCUM` | 1 | Rear touch aiming adds up slow slides. `0`: only faster slides move the pointer |
| `GXV_CHARAA` | 0 | Edge smoothing of the characters and key items only (FXAA in small boxes inside the final upscale, the HUD left alone). `1` on, `2` shows its coverage tinted red |
| `GXV_EDGE_AA` | 0 | Edge smoothing of the whole picture in the present (FXAA 3.11 console, in place of the blit or sharpened upscale; the HUD drawn again unfiltered; off on the multisampled rungs). `1` on, `2` shows the pixels it changes tinted red, `3` on for the left half of the screen only (A/B screenshots) |
| `GXV_PRESENT_FAST` | 0 | One-pass present (upscale + unsharp mask + edge smoothing) with non-dependent reads, half maths and no branch, in place of the sharpened upscale and of `GXV_EDGE_AA`'s FXAA program. `1`: 3 reads without edge smoothing (Strikers' FAST mask), `2`: 5 reads (today's mask exactly); with `GXV_EDGE_AA` both use a 5-read kernel that blends along horizontal / vertical edges (diagonals only at 960x544 1:1); the HUD drawn again plainly. `GXV_PRESENT_FAST_EDGE` / `_RAMP` (per mille, 100 / 150): where smoothing starts / is full |

Developer switches (`GXV_*` in `platform/vgx/src/` and `platform/vgx/vita/vgx_host_galaxy_vita.cpp`,
`PETARI_*` in `platform/src/`) are documented where they are read. Many have a verify mode
(`=2`) that runs the fast path and the old path side by side and logs every difference:
`GXV_STATELIST`, `GXV_RSCACHE`, `GXV_REGSHADOW`, `GXV_TEXMEMO`, `GXV_MERGEFAST`, `GXV_SPLIT`.

The automatic quality's ladder (rungs 0-8): 544x388, 592x422, 640x456 (the Wii's EFB size and the
start), 720x480, 800x504, 880x520, 960x544, then 960x544 with the EFB multisampled 2x and 4x.

## Settings in the game (3.0)

The package has no LiveArea Settings tile (`template.xml` has no `liveitem`, content-rev 4; `settings.png` stays in the tree but is not in the VPK; `tools/handheld/check_livearea.py` requires the tile to be absent). Settings open inside the game: a **Settings** choice on the Single Player / Multiplayer screen and **△ Settings** in the pause menu. An updated console keeps the old tile (the Vita does not refresh LiveArea); its `psla:-settings` request opens the in-game Settings. Rows that were removed are forced to their defaults for the run (file lines kept) and env.txt still wins: [TESTER-SWITCHES.md](TESTER-SWITCHES.md). Safe saves is always on (`SMG_ATOMIC_SAVES=0` still turns it off for a test).

## Version 3.2.5 changes

Same 5,651-shader `8ab5b3ee` seed, multiplayer build id `3.0.0` (protocol 5). Bubble version `03.25`, log banner `release 3.2.5`. Every switch is in [TESTER-SWITCHES.md](TESTER-SWITCHES.md); `0` is 3.2.4's behaviour.

- **Water above (#60):** the sea reads a half-rate copy of the picture, so every second picture showed the one before behind it. `GXV_OCEAN_LIVE=2` lays the sea over the picture itself in two blended draws with shaders the game already has, no copy; a low camera, where the sea lies over itself, uses the copy, made in that picture (stage key `indcap_cover`, `GXV_INDCAP_COVER`).
- **Water below (#60):** the half-rate bloom added the previous picture's glow where it had been. `GXV_WATER_GLOW=2` moves it with the camera at 60, and makes it in every picture at 30 and in Sea Slide. `GXV_WATERCAM_BLEND=1` takes the water's colour off with one blended square instead of a copy.
- **Direct display:** `GXV_DD_CHARA=1`: a picture with Mario's smoothing rectangle goes to the display without a copy when the smoothing would draw nothing (always at 960x544). `GXV_DD_DYN_SWAP=1`: with little video memory a hand-over goes on with a plain buffer and returns to display buffers when memory is free. The scan-out records no longer lose a buffer that is still in flight (3.2.4 could reuse it while it was on the screen).
- **Cold water (#61):** `GXV_EFBSWAP2_ADEAD=1` (a capture whose readers' alpha is unused is handed over, one GPU scene less) and `GXV_COLD_WARM=1` (the ripple's materials are drawn once behind the closed screen).
- **Rosalina (#56):** `GXV_SEAM_FILL=1` draws her dress from both sides: the Middle model has 40 open edges down its front. `GXV_HALO_CLIP=1` keeps the light at the Gateway tower while any of it is in the picture. `player-light:` lines say when Mario's light changes.
- **Zoom blur:** `GXV_ZOOMBLUR_FIX=1` adds the second layer with the picture's own coordinates; one GPU scene less.
- **Textures:** `GXV_NPOT_WRAP=1` (a texture repeated along its power-of-two side with an odd other side). `GXV_IND_FLAT` no longer leaves the front end's key templates unused in Performance (a wrong hash since 3.2.2).
- **Material lists:** `GXV_J3D_MERGEHEAP=0`: a material's state list and its first differed list go as one, made in the scene's own heap. 
- **Start and loading (#59):** `GXV_DATA_FIND=1`, `GXV_DVD_GIVEUP_S=60`; an archive that is cut short is named instead of crashing; a full heap is logged with its caller (`scene-heap:` lines say how much was left).
- **Files:** `rename()` in the SDK's C library deletes the destination first and never looks at the source. The link wraps it (`--wrap=rename`): the destination is moved aside and comes back if the move fails; the save and the online settings no longer take a card error for "no file".
- **Controls:** `GXV_PAD_GRACE_MS=600`. **Sound:** `GXV_AUDIO_LOADQ_SELECT=1`, `GXV_AUDIO_CLOSE_DRAIN=0`, `GXV_FIX_TICOSOUND=1`.
- **Values:** Guppy's first roll (an angle read before it was set, picture only) and the end of the arc cosine table.
- **Log:** `GXV_SUSPEND_LOG=1`: `power: suspended for N s, resumed` and `previous run: ...`.
- **Test tools:** `PETARI_STAGE=<Galaxy>:<scenario>@water|@cold`, `GXV_GLARE_BISECT`, `PETARI_BOSS_OBJ`.
- **Compiler profile:** 3.2.4's (recorded on the 3.2.4 code under qemu-arm, an emulator).
- **Console tests:** Final build: Performance tour of five galaxies, a pack-miss tour of six stages (two fragment shaders missed the package under Gateway's loading screen and came from the card; 0 compiler runs), three Beach Bowl runs with and three without the new switches (50.9 and 49.4 pictures a second, GPU 16.1 and 17.3 ms), Good Egg's capsule with stills, Safe Mode; FATAL 0, no new core dump. The build before it, which differs in `GXV_IND_FLAT_KEEP` only: Performance, `GXV_STOCK_SIM=1` and Quality tours (Quality: 29.8, 28.8, 29.8, 29.9 and 29.9), swimming (59.7 with the camera under water) and `GXV_HRW=0` for two galaxies (lowest free video memory 28.5 MiB). Capsule comparison, same spot and moments: warps left out (3.2.4) white, `GXV_IND_FLAT=0` clear, Quality clear, final build clear. Repository tests: OK.

## Version 3.2.4 changes

3.2.4 fixes the open points of #56, hardens saving and movies, removes uninitialised values, and cuts front-end, game-thread and render-thread work. Same 5,651-shader `8ab5b3ee` seed, multiplayer build id `3.0.0` (protocol 5). Bubble version `03.24`, log banner `release 3.2.4`. Every switch is in the tables below and in [TESTER-SWITCHES.md](TESTER-SWITCHES.md); `0` is 3.2.3's behaviour.

- **Glow (#56):** `GXV_BLOOM_FOLD=4` adds the narrow and the wide blur with their own limits, as the original does (`3` kept one sum at twice the brightness on a 16-pixel grid). `GXV_BLOOM_GATE=1` tests the threshold per 4x4 pixels, then averages (Quality tested once per 8x8).
- **Eyes (#56):** `GXV_FP_EYES` hides `EyeLid_v` while the see-through list draws Mario (and multiplayer puppets): that list drops the lid's alpha test, so the lid covered the eyes.
- **Flower beds (#56):** `GXV_DECOR_KEEP=2` keeps beds past the `GXV_PB_DECOR` distance as fewer, larger, resting members; `GXV_PLANT_MERGE` draws a resting far bed as one model; at most `GXV_DECOR_KEEP_BEDS` (8) of both kinds. Flowers of beds over that limit leave the game's lists once they have shrunk away (`GXV_PLANT_PARK`).
- **Emblem (#56):** `GXV_NPOT_MIRROR`: a texture mirrored along its power-of-two side keeps the mirror when the other side is odd (`WipeKoopa`).
- **Corner (#56):** `GXV_DD_SCANOUT`: a buffer given to the display is not drawn into until a vertical blank has taken it off the screen (`direct-display:` line counts the flips held).
- **Previous save (#56):** `GXV_CAPTURE_FRESH` ends a left-over capture timing with its scene; `GXV_HRW_COPY_CARRY` keeps a capture made in an undrawn turn.
- **Jingle (#56):** `GXV_AUDIO_LOADQ_MS=200`: the device queue may grow while a scene loads (`audio-load:` line).
- **Saves and movies:** `GXV_SAVE_RETRY`, `GXV_SAVE_FAIL_GOON`, `GXV_MOVIE_RETRY` (tests: `tools/test_save_write_retry.sh`, `tools/test_save_fail_goon.sh`, `tools/test_movie_read_retry.sh`).
- **Values never set:** `MarioCollision` wall normals (a reference to a local, as in the Star Ball), pipe axes, `DemoRabbit`, `CollisionParts`, `RingBeam`, `LavaGalaxyParts`. No switch; they differ from 3.2.3 only where 3.2.3 read left-over memory.
- **Even 30:** `GXV_EVEN30_FLOOR=1`: how many refreshes a picture stays up at an even 30 (`present:` line, "kept for a second refresh"; the switch table has the rule).
- **Names:** `MpGather::playingRooms` cleans a running room's name with `mp_name_clean`, word filter included.
- **Pacing:** `GXV_PENDING_PAY` (a late picture is paid for once; only with the fourth core, with three cores the rule of 3.2.3 stays unless `GXV_PENDING_PAY_3CORES=1`), `GXV_TURN_ELASTIC` (a turn may start a refresh late while the display has room), `GXV_EVEN60_TRIAL_MEAN` and `GXV_EVEN60_TRIAL_RECOVER` (a trial of 60 is judged by its mean, and by its latest seconds while it recovers). Off in multiplayer.
- **Less work, same picture:** `GXV_SHV_REPEAT`, `GXV_REC_SIG`, `GXV_FE_ORDER`, `GXV_DL_SHARE`, `GXV_HUD_NULL`, `GXV_PTCL_CULLCB`, `GXV_PTCL_IDLE`, `GXV_WATERPLANT_BATCH`. `GXV_BE_PREP` (off): a helper thread makes uniform images ahead of the render thread; exact, no clear gain in pictures a second on the console.
- **Performance mode only, small differences:** `GXV_POSE_HOLD` (under half a pixel), `GXV_FISH_POSE`, `GXV_INDCAP_DECAY`. `GXV_FARLOGIC_MOB=0` gives far walkers their own pace back.
- **GPU timer:** an overflowing timer recovers (`tools/vitagl/gpu_timers.py`, `vdeps-324`). With the fourth core, and in Quality mode, the watcher thread is back at priority `0x8F`. With three cores in Performance mode it stays at `0xA1` as in 3.2.3: there it shares its core with the render thread and its helpers, and its times can read too high.
- **Compiler profile:** recorded on 22 Dec 2026 from the 3.2.4 code (rc3) under qemu-arm (an emulator, not the console): 23 routes, 19,293 functions with counts.
- **Console tests:** Final build rc7: one tour each in Performance, Performance with GXV_STOCK_SIM=1, and Quality (Quality: 29.9, 29.3, 29.9, 29.9 and 30.0 pictures a second in the five galaxies; 3.2.3: 30.0, 29.5, 29.9, 30.0, 30.0); Honeyhive standing still scores 100 of 100 for evenness; FATAL 0, no new core dump. Earlier build rc4: three Performance, two stock and one Quality tour, two Honeyhive runs, stills of the lamp glow and the wipe. Repository tests: OK.

## Version 3.2.3 changes

3.2.3 combines visual fixes for #56, `libvitaGL` `vdeps-323` (`patches-post/0061`), hardware-proven CPU/FE/BE/stutter defaults, and Star Ball / camera / VitaOS / audio / Safe Mode hardening while preserving the 5,651-shader `8ab5b3ee` seed (`ABI=36a1ddf20df1d2e6`, `0` shader changes) and multiplayer build id `3.0.0` (protocol 5). Bubble version `03.23`, log banner `release 3.2.3`.

- **Issue #56 visual fixes:**
  - `platform/vgx/src/vgx_automip.h` (`automip::Coverage`) & `vgx_texcache.cpp`: skip scaling when `t <= 0 || t >= 128` (plus empty-mip guard and `EncodeDxt1` opacity guard) so opaque `255` alpha texels on `Rosetta_eye_Lid` and `Rosetta_eyeball` mips stay opaque (`255`) rather than dropping below the `0.625 * TEXA^2 >= 128` alpha-test floor. Host test: `tools/test_automip_coverage.sh` (`8/8` pass).
  - `decomp/src/Game/System/ResourceHolder.cpp`: extended `C183` `BaseCloud` linear base-level sampler rewrite to `VROrbit.bdl` (`Cloud01k` in Gateway Galaxy; verified live on console).
- **Upgraded `libvitaGL` (`vdeps-323`, `tools/vitagl/patches-post/0061-vp49-direct-tex-stale-mip-sync-dd-vram-dcache-oom.patch`):**
  - Persistent `vgl_direct_tex_stale = ~0u` mask in `custom_shaders.c` so direct-draw shaders with sampler-unit gaps never leave stale GXM texture bindings behind.
  - `gpu_alloc_mipmaps_ex` checks `sceGxmTransferDownscale(...) == 0`, flushes `sceGxmTransferFinish()` on `pending_transfer` before CPU fallback and `vglInitLinearTexture()`, flushes D-cache on cached destinations, and sets `tex->last_frame = vgl_framecount`.
  - `vglMakeDisplayTexture()` enforces `VGL_MEM_VRAM`; display flip failures increment an atomic counter (`vglGetDisplayFlipFailures()`).
  - `STRICT_DRAW_COMPLIANCE` packed/attr-0 guard in `_glMultiDrawArrays` / `_glDrawArrays`, 64-byte aligned `vgl_dcache_flush`, `vglSetAllowKubridgeFlush(GLboolean)`, `vgl_compiler_init_failed` latch + `vglShaderCompilerLockInit()`, and `glNamedBufferSubData` bounds/overflow checks.
- **Hardware-proven default speedups & Quality polish:**
  - `GXV_PREWARM312=1` + `GXV_IO_PREFETCH_MB=3` (`vita/vgx-game/entry.cpp`), `GXV_VGL_LOADFROM=1` (`vgx_host_galaxy_vita.cpp` + `vgx_backend_gl.cpp`: `11,948` Perf / `12,269` Stock scene colour loads per 5-stage tour, `0` fallbacks), `GXV_VGL_UNIHIST=0`, `GXV_GPU_TIMER_PRIO=0xA1`, and `GXV_PASSHALF=0` in Quality (`2` in Performance).
  - ARM NEON 16-bit indexed `DecodeAttr` (`vgx_state.cpp`, `tools/test_vgx_decode_idx16_neon.sh`: `47,520` cases / `1,036,800` verts / `0` diffs), 3-stage BE software prefetch (`GXV_BE_UPF`) + `GXV_BE_PLANPF` + `GXV_LATEDIRECT_MEMO` keyed on `g_shaderRegs` (`vgx_backend_gl.cpp`), HUD same-state early-out, zero-alloc opaque/atlas sorts, `kStaticArenaMaxLivePages = 6`, `alignas(64)` `vita_fastclock.h`, native-LE `0x5D` particle XF encoding (`GXDisplayList.c` + `vgx_state.cpp`), `MTXDELTA` dirty bitmasks (`vgx_fesplit.cpp`), `FogHalfLanes` side-table cache (`vgx_draw.cpp`), `smallcopy_aeabi.S` single `pld`, static-reused `Sweep()` vectors (`vgx_dlcache.cpp`), `q30lock` build-version stamping (`# q30lock v5 build=3.2.3:`) + stage-end GPU mean/p95 summary, and `[seamless]` ignoring `hud-native` / behind-wipe transitions.
- **Star Ball, camera, audio, VitaOS & Safe Mode hardening:**
  - `BallGoalDbg.hpp`: default `GXV_GOAL_LOG=0`, stage/camera `reset()` / `syncStage()`, static actor pointers moved into `State`, null-guarded player getters.
  - `BallOpener.cpp` / `JumpHole.cpp` (`holeBindCheck` before velocity update), `Tamakoro.cpp` (degenerate quat, collinear front/up, non-finite `mMarioPos` before copy), `CameraDirector.cpp` (safe `farZ` and target-matrix finiteness), `free_camera.h` (`baseUp` check).
  - `entry.cpp`: PSVshell 444 MHz resume floor when `pre >= 470 MHz`; Safe Mode empty-value fix, kept-keys log, `LaunchGuardClear("suspend")` on clean suspend, decoupled `kubridgeAvail` / `vglSetAllowKubridgeFlush(0)`; 10 new keys added to `kSafeDisableKeys` (`59` total).
  - `vita/runtime/audio.cpp` & `aaudio_out.cpp`: `reopenPort()` DMA drain, 1 s cooldown, 8 ms Q16 fade-in, `port_vita_audio_reopening()` watchdog guard (`tools/test_audio_resume.sh` ASan+UBSan pass).
  - `vita_runtime_hardening.cpp`: single bounded 3 s `SfpLock` deadline + `sSfpGate`, `crash.txt` → `crash.prev.txt` rotation; `fd_guard.cpp`: one-time `lseek` layout self-test; `vgx_core3_probe_vita.h`: safe probe teardown; `mp_transport.h` / `mp_gather.cpp`: `MP_DIRECT_PORT=24120` on Vita (bare-IP wire default `41100` preserved); `SceneFunction.cpp` `pipe25 VERIFY` LE/BE fix; `vgx_galaxy.cpp` atomic Quality census totals.

## Version 3.2.2 changes

3.2.2 fixes the root cause of the Star Ball blue screen (#54, #55) and of the frozen picture after Rolling Green's first jump hole on 3.2.1 (#57), and two Performance-mode picture reports (#56). Built with `run_runtime_link_31.py --rebuild-all` (the 3.x recipe: SDK overlay, `GXV_SHADER_CACHE_PACK`, the wave7 vitaGL id), so the 5,651-shader `8ab5b3ee` package keeps its key. Bubble version `03.22`.

- **Root cause (#54, #55, #57), `decomp/src/Game/Ride/Tamakoro.cpp` `Tamakoro::updateMoment`:** off the ground (`isGroundMomentBall()` is true for `JumpHole`, the rail nerves and `DashRail` without a ground binding) the up vector was `&tmpVec` with `TVec3f tmpVec(-mGravity)` declared inside the `else` block, and `MR::calcMomentRollBall(&moment, mVelocity, *up, mBaseRadius)` read it after the block ended. Clang (ThinLTO, PGO) reuses the slot after the lifetime end; CodeWarrior on the Wii did not, which is why the original game never showed it. The moment came out NaN, `MR::rotateQuatMoment` made `mBallRotateQuat` NaN, the base matrix and the `Body` sensor followed, then the hole bind, the ball, Mario and the camera. Under `TARGET_PC` the temporary is declared at block scope (the original form is kept in the `#else`). A scan of `decomp/src` for the same pattern (a pointer taken to a block-local and used after the block) found no other case.
- **State repair (`Tamakoro::portRepairState`, under `GXV_HOLEGUARD`):** before and after the ball's update in `Tamakoro::control`, a non-finite `mBallRotateQuat`, `mMarioRotateQuat`, `mMoment`, `mRingUp`, `mKickVel`, `mMarioUp`, `mMarioFront`, `mMarioPos`, `mDirectionToMario`, `mAccelDir`, `mMarioBindRequestPos`, `mAccelRate`, `mMarioRotateYAngle`, `mMarioOffset`, `mMarioOffsetVelocity` or `mGravity` is reset (quaternions to identity, vectors to zero or to `-gravity`, Mario's front re-orthogonalised, Mario's rotation from `MR::makeQuatUpFront`), and the first 8 cases are logged as `hole: Star Ball state non-finite before|after its update: <fields> | nerve <name> step <n> | ...`. `BallGoalDbg::holeBindCheck` falls back to the ball's finite position (else the hole centre) when the previous position is itself non-finite. On the 3.2.2 rc1 console run (before the root fix) it reported `ballRotate moment` after the update on every `JumpHole` step and the ride completed; with the root fix it never fires.
- **Toads and other NPCs up close in Performance (#56), `decomp/src/Game/LiveActor/LodCtrl.cpp`:** a camera-depth `LodCtrl` (`_1B`, set by `MR::createLodCtrlNPC`: `NPCActor` and its kin, `Kinopio` (Toads, 1500 / 2500), `PenguinRacer`, `Rabbit`, `TicoRail`, `ModelObj`) outside its extent keeps the game's own Middle / Low distances while the player (`port_safe_player_pos()`) is within the game's Low distance of the actor; farther ones are scaled by `GXV_PB_LOD` as before. Off in lockstep multiplayer, as every LOD change.
- **Small particle emitters thinned whole (#56), `JPAResource.cpp` / `JPADynamicsBlock.cpp` / `platform/include/port/ptcl_thin.h`:** a lamp glow is two or three billboards re-spawned into pool slots, so the draw thinning's pool-address hash (`GXV_PTCL_THIN`) picked a different subset at each respawn and the emission thinning (`GXV_PB_PTCL`) left gaps between its rare particles: it blinked. An emitter is small when its steady size, new particles a frame times the particle life (`mRate / (mRateStep + 1) * mLifeTime`), is at most 16 (`GXV_PTCL_SMALLKEEP_N`; it follows from the emitter's own rate and life, so it does not flip from frame to frame; a fixed-interval emitter: 16 or fewer alive, draw only). A small emitter is thinned whole: the draw keeps all of its particles or none, by a hash of its slot in the manager's pool (`EmitterKeep`, `kSaltDraw`) against the same distance fraction, and its emission runs at the full rate or not at all, by a second hash (`kSaltEmit`) against the budget's scale. The expected share of its particles made and drawn is the product, as in 3.2.1, so the cost is 3.2.1's; the kept sets are nested in the fraction (each emitter switches once as the camera moves), and the slot (not the address) keeps the choice the same in the serial and the parallel particle turn (`tools/test_par_ptcl.sh` with `PTCL_PB=1`). Rules tried first, all measured at the Comet Observatory in Performance, where every emitter in the thinning distance holds 16 or fewer particles (about 20 a frame): Comet Observatory, Performance, 64 s runs, alternating, fps: 3.2.1's thinning 56.3 to 56.7 in every build; rc3's rule 53.5 (3.6x the particle quads; its draw part alone 55.4, its emission part alone 56.1); small emitters whole at any distance (rc4) 53.6 / 53.7; whole out to D1 (rc5) 55.4 / 55.5, out to D1 / 2 55.9 / 56.0; thinned whole (rc6, the default) 56.7 / 56.4 / 56.6 against 56.5 / 56.7, and 56.6 in the release build. Opening town: 57.3 with both. Screenshots of both places taken at the same moments (a test build that reads the display buffer back before its swap, the panel dark) show the same picture as 3.2.1's thinning. `GXV_PTCL_SMALLKEEP`: 2 (default) whole-emitter thinning, 5 small emitters whole out to `GXV_PTCL_SMALLKEEP_FAR` x D1 then on their own ramp, with their emission not thinned (`GXV_PTCL_SMALLKEEP_EMIT`), 1 rc3's rule, 3 / 4 its draw / emission part alone, 0 the 3.2.1 thinning; `GXV_PTCL_SMALLKEEP_LOG=1` writes a `ptcl-small:` line every 8192 thinning-distance emitter draws (both size rules' counts, the steady-small ones by distance). Host test: `tools/test_ptcl_thin.sh`.
- **Eyes (#56, open):** console A/B at Good Egg with Mario facing the camera at the default 1.5x zoom, the HD pack in identification only (originals uploaded, as for the reporter): irises drawn with the defaults, with `GXV_FS_TRIM=0`, `GXV_TEVIN_PREWRAP=0`, `GXV_TEVWRAP=1`, `GXV_FS_HALF=0`, all exact paths at once, and in Quality. Not reproduced at play distance; the reports are close-ups (cutscenes, a galaxy's opening camera, the first-person transition), which a `PETARI_BOOT` console run does not show (the opening camera plays behind the loading picture).
  - Console (rc6 and the release build, which is rc6's source built again: their ELFs differ only in the build-time strings; every run with the panel dark): `HellProminenceGalaxy:2` with `GXV_HOLEGUARD=0 GXV_CAMGUARD=0` in Performance and in Quality, and with the defaults: the ride ended (`exeBindEnd`), `requestAppearPowerStar`, 0 `hole:`, 0 `[camguard] BAD`, every `goal:` value finite (rc1, before the root fix: `ballRotate moment` non-finite after the update on every `JumpHole` step; with every guard off Mario and the camera went NaN). Performance tours of the five test stages (rc6 / the release build, 3.2.1 in brackets; a tour's stage segments are 24 to 57 s and move about 1 fps between runs): Comet Observatory 55.5 / 55.9 (56.0), Good Egg 58.9 / 59.2 (59.1), Honeyhive 51.5 / 52.3 (51.4), Beach Bowl 45.3 / 43.3 (44.9), Freezeflame 58.5 / 57.8 (58.5); Quality tours 29.6 to 30.1 fps, as 3.2.1; 0 `hole:`, 0 BAD, 0 FATAL; saves unchanged. `PETARI_BALL_BOARD` boards Rolling Green's mission 1 ball but `PETARI_BALL_GOAL_HOLE` did not reach its jump hole; #57's 3.2.1 log shows the same first-`JumpHole` failure.

## Version 3.2.1 changes

3.2.1 fixes the 3.2 start-up crash on consoles whose `kubridge` is older than 0.3.1 (GitHub #53) and the Star Ball goal-hole blue screen (#54, #55). Built with `run_runtime_link_31.py` (the 3.x recipe: SDK overlay, `GXV_SHADER_CACHE_PACK`, the wave7 vitaGL id, so the 5,651-shader package keeps its key).

- **Cause:** `StartGl` (`platform/vgx/vita/vgx_host_galaxy_vita.cpp`) and `vgl_dcache_flush` in `vdeps-32` call `kuPowerGetSysClockFrequency`, which `kubridge` exports only from 0.3.1. With an older `kubridge` loaded, the import stays unlinked and the call jumps to address 0 (prefetch abort on the render thread). Checking the function address does not help, because the weak stub is always present.
- **Fix (`vita/vgx-game/kubridge_guard.cpp`, `vita/vgx-game/CMakeLists.txt`):** `-Wl,--wrap` for `kuKernelFlushCaches`, `kuKernelRegisterExceptionHandler` and `kuPowerGetSysClockFrequency`. Each wrapper reads the import stub once and calls `kubridge` only when it finds the system's call sequence (`mov r12, #n` / `svc #0` / `bx lr`). Otherwise the clock probe answers `-1`, which every caller already treats as "no usable kubridge" (no cached stream arena, no exception handler: the 3.0.4 paths). `log.txt` gets one `kubridge: 0|1 <name> (import stub ...)` line per function.
- **Tester switch:** `GXV_KUBRIDGE_OFF=1` behaves as if `kubridge` could answer nothing.
- **Version:** LiveArea bubble `03.21`.
- **Log banner:** `release 3.2.1; built ...` (entry.cpp; the multiplayer build id, fingerprint and app version are unchanged).
- **Failed start kept:** before the log rotates, a launch guard above 0 (the last start did not reach 300 presented frames) copies `log.txt` to `log.crash.txt` (the older copy to `log.crash.1.txt`).
- **Start-up memory note:** one `memory at start-up: free main ..., cdram ..., phycont ...; default vitaGL RAM pool ... (kubridge path | no-kubridge path)` line at the first `kubridge` probe.
- **PSVshell:** `HasPsvshellPlus()` now requires `PSVshellPlus_Kernel.skprx` in `ur0:tai` or `ux0:tai`; the original PSVshell's `ur0:data/PSVshell/profiles` alone no longer triggers a PSVshellPlus-format profile.
- **Kept off:** `GXV_PREWARM312` (a console A/B left the Good Egg hitch and added 40–50 ms frames), the hang watch (its thread priority 0x38 is refused; needs a runtime rebuild), and the 2 Quality-mode Comet Observatory shaders (the console compile-list run did not produce them; still in KNOWN-ISSUES).
- **Star Ball goal-hole blue screen (#54, #55):** the reporters' flat blue is the game's EFB clear colour `Color8(30,30,200)` (`GameSystemObjHolder.cpp`), so no 3D draw landed after the goal hole while the game, sound and Pause menu kept running. Reproduced on the console at Melty Molten's goal (`HellProminenceGalaxy:2`, test switches below): at the first `BallOpener::bindHole` the ball's bound sensor position was already NaN (the ball's centre still finite, so its rotation / base matrix), the bind result followed, the host velocity `position - previous` made the ball NaN, Mario (bound to it) and the event camera followed; the renderer still received ~1,100 draws a picture and the GPU clipped all of them. The camera output is a chain of recursive filters (`CameraViewInterpolator::reduceOscillation`, `OnlyCamera` pose), so it never recovered by itself.
  - `GXV_HOLEGUARD` (default 1, `decomp/include/Game/Ride/BallGoalDbg.hpp`, `BallOpener.cpp`, `JumpHole.cpp`, `Tamakoro.cpp`): after `bindHole` a non-finite position, bind velocity or ball velocity is thrown away (the ball stays at the last finite position, or the hole's centre, still); every frame `Tamakoro::control` puts a non-finite ball position or velocity back to the last good position. The first six cases of each are logged as `hole:` lines with their inputs. Console A/B at Melty Molten's goal: guards off = blue screen (ball, Mario and camera NaN for the rest of the stage); `GXV_CAMGUARD` alone = a frozen last good view with Mario lost; defaults = the ride ends, Power Star demo, every value finite, in Performance and Quality.
  - `GXV_CAMGUARD` (default 1, `decomp/src/Game/Camera/CameraDirector.cpp`): after `createViewMtx()`, a view whose rotation rows are not unit length or whose values are non-finite or above 5e6, or a fovy outside 0.5-179 / near >= far, restores the last good view, interpolator state and poses, clears the Free Camera's orbit state, and after 8 bad frames in a row forces a camera reset. `GXV_CAMGUARD_LOG` (default 1) logs each bad episode as `[camguard] BAD camera ...` (with whether the Free Camera was steering); 2 also logs the camera once a second.
  - Free Camera (`platform/include/port/free_camera.h`, `applyFreeCamera`): non-finite state resets, bad base positions are rejected, `ApplyFloorLift` / `ApplyCollisionPull` check their output, and a final pose gate keeps the game's pose when the Free Camera's is bad. A host test (300 runs x 400 frames of normal orbit) gives the same bit hash before and after.
  - `GXV_GOAL_LOG` (default 1): `goal:` lines in `log.txt` only after a `BallOpener` ends a ride (end bind, bind end, power star, kill; camera, view/projection, Mario and ball state once a second for 30 s; the first non-finite value; the renderer's draw count).
  - Test switches (off by default): `PETARI_BALL_BOARD=<s>` puts the player on a waiting Star Ball, `PETARI_BALL_GOAL=<s>` moves the ball above the nearest goal hole after that many seconds of riding (`PETARI_BALL_GOAL_HOLE=1`: the nearest `JumpHole`).
  - Console checks of the final build: the goal A/B above; a Performance tour of the five test stages (Comet Observatory, Good Egg, Honeyhive, Beach Bowl, Freezeflame) with 0 `[camguard] BAD`, 0 `hole:` and 0 FATAL lines, the 5,651-binary C182 seed indexed. The test switch could not board Rolling Green's tutorial ball, so #54's exact spot was not reproduced; its goal and jump holes use the same guarded `BallOpener` / `JumpHole` code.
- **Host tests:** `tools/test_kubridge_guard.sh` (stub decoder and wrappers, 693 + 44 checks) and `tests/test_kubridge_guard_link.py` (every `ku*` reference wrapped).

## Version 3.2 changes

3.2 brings upgraded `libvitaGL` (`vdeps-32`), VGX back-end CPU & GPU submission cuts, Native-LE XF + front-end/glue speed-ups, `vgx+gx` ThinLTO + freshly recorded 21-route ARMv7 PGO (`19,028` functions, `20.5B` max count, `0` `/home` leaks), VitaOS runtime hardening, and TLS/STUN networking improvements — with **zero shader changes** (100% parity with the 5,651-shader `8ab5b3ee` Wave 7 FP16 package seed), preserving saves, settings, `hdtex.pack`, and `build id 3.0.0` (protocol 5) multiplayer compatibility with `3.0–3.1.4`.

- **Upgraded `libvitaGL` (`vdeps-32`, `platform/vgx/vita/vgx_host_galaxy_vita.cpp`):**
  - GXM 24-setter state cache via `vglSetStateCache(0x3F)` (`GXV_VGL_STATE_CACHE`, 6-bit bitmask, default `0x3F`, auto-disabled under Vita3K `GXV_VITA_MASK_GUARD`).
  - Lazy clear (`vglSetLazyClear`, `GXV_VGL_LAZY_CLEAR=1`), direct-draw fast stream path (`vglSetDirectStreamFast`, `GXV_VGL_DIRECT_FAST=1`), and precompiled direct draws (`vglPrecompDirectDraws(1, 2048)`, `GXV_VGL_PRECOMP=1` / `GXV_VGL_PRECOMP_CAP=2048`) with `VGL_PC_INFLIGHT=6`, full 16-stream invalidation, OOB bounds guard, and D-cache flush.
  - `vglUseProgramClean`, `direct_tex_identity` sampler-switch skip, 4-entry constant-attribute `vprog` MRU, global 512 KiB uniform history capped at `256 B` (`GXV_VGL_UNIHIST_MAX=256`), `VGL_MEM_EXTERNAL` D-cache flush, OOM NULL guards, uniform-pool rollover state restore, `mempool_mspace[255]` bounds check, `gpu_alloc_mipmaps_ex` async transfer guard, and 16-byte uniform ring alignment (plus opt-in `GXV_VGL_RING_MEM_CDRAM`, default `0` to avoid starving Quality `2× MSAA`).
- **VGX Back-End CPU & GPU cuts (`platform/vgx/src/vgx_backend_gl.cpp`, `vgx_autoq.cpp`):**
  - `ApplyRenderState` split into independent `geomSame`/`blendSame`/`depthSame`/`cull`/`maskSame` tracks; `vglUseProgramClean`; `GXV_TEV_CACHE=1`; `g_programLast` MRU; packed 64-bit `LastTexBind`; `GlState::stencilOn`/`atocOn` cache with unknown-state `-1` invalidation.
  - Strict `CMP_LESS` opaque draw sort (`GXV_BE_OPA_SORT=1`), deferred display clear (`GXV_DEFER_DISP_CLEAR=1`, with depth-first quad clear and alpha-establish fix), `StageFrameBegin` `steadyLive` throttle, cached `ScaleX`/`ScaleY`/`directMemo`, frame-batched `g_directDrawsLocal`, `GXV_GPU_TIMER_PRIO=0x8F`, `GXV_TAILDEPTH_RUN=120`, and `HonestPicture` / `vgx_autoq` bogus-load guards.
- **Front-End, Native-LE XF & Glue (`decomp/src/RVL_SDK/gx/`, `platform/vgx/src/vgx_state.cpp`, `vgx_dlcache.cpp`, `vgx_texcache.cpp`, `vgx_fesplit.cpp`, `platform/src/gx/gx_fifo.cpp`, `vgx_galaxy.cpp`):**
  - Native-LE XF `0x5D` writes (`GXV_NATIVE_XF=1`), `FogLinearCached` (`noinline` 4-slot per-`BlockCtx` memo around `FogVtxCoeffs`), `TexBakeMask` `post==1` (`GXV_TEXBAKE_POST`), `GXV_MTXDELTA`, and fixed `SlEntry` pool (`GXV_SLPOOL=1`).
  - `vgx_dlcache` optimizations (`AgeAndSweep` hoist, `GXV_STATICBUF_SMALL=3`, `RpReplay`, byte-packed `SameState`, `MapFront` hoist, fast clock) and `vgx_texcache` `TexMemo[1024]` with `g_texPatchGen` live-remap check.
  - Core 0→2 publish/wake step read once at boot from `GXV_PUBLISH_STEP_KIB` (default 32 KiB, clamp 4–256; a 4 KiB step in the first 3.2 candidate made every Beach Bowl ocean pass fall back to strips), `__PortGXFifoReserve(n)` for the ocean mesh/pack and the REPLAY25 hit path, and Quality-mode Core 2→1 `GXV_GLUE_SPSC=1` lock-free SPSC ring.
- **Toolchain, Runtime, VitaOS Hardening & Multiplayer Net (`tools/vgx_build/`, `tools/pgo/`, `platform/include/port/`, `vita/vgx-game/`, `net/src/`):**
  - `vgx+gx` Clang ThinLTO (`TC_VGX_THINLTO=1` with `-mllvm -emulated-tls` and `.llvm.*` PGO section ordering in `tools/pgo/gen_section_order.py`) and freshly recorded 21-route ARMv7 Clang IR PGO (`tools/pgo/smg.profdata.gz`, `19,028` functions, `20.5B` max count, `0` `/home` leaks).
  - Off-Core-0 `FPSCR FZ+DN` (`GXV_VITA_FPU_FZ`, applied on `RenderMain`, `SplitThreadInit`, and audio/DSP threads — kept off Core 0 for `fpbits.h` & MP `3.0.0` lockstep); `sceKernelGetProcessTimeLow()` lock-free 64-bit CAS fast clock (`vita_fastclock.h`); immediate resume clock recovery (`100 ms` power watcher + `{500, 1500, 3000}` ms retries off Core 0 via `port_vita_power_resume_tick`); `LwCond` zero-waiter coalescing + `SCE_KERNEL_ATTR_THREAD_PRIO` (`vita_lwcond.h`); Core 3 timed-out probe off-core eviction.
  - Single-grab `__wrap__lseek_r` (`vita/vgx-game/fd_guard.cpp`), `SfpLock` atomic owner fallback (`vita/vgx-game/vita_runtime_hardening.cpp`), atomic `fast_tls.c`, dormant/dead check before timed-out thread delete (`vgx_host_galaxy_vita.cpp`), `smallcopy_aeabi.S` `<= 15 B` bypass + `pld`, TLS 1.3 `NewSessionTicket` drain + 300 ms STUN fast-complete + non-blocking `np_https_poll` (`net/src/`), and 23 new `3.2` switches wired into Launch Guard Safe Mode (`platform/include/port/launch_guard.h`, keeping `GXV_FS_ATFAST=1` pinned).

## Version 3.1.4 changes

3.1.4 fixes the Rolling Green Galaxy blue-sky teleport when jumping into the first `JumpHole` (GitHub #54) and closes a codebase-wide audit of similar cone-bind, Star Ball, parabolic launcher, Big Bubble, and camera `NaN` / divide-by-zero bugs (same 21-route PGO profile, same 5,651-shader Wave 7 FP16 package seed, same normal-boot performance and rendering).

- **Star Ball hole cone-bind teleport (`decomp/src/Game/Util/GeometryBindUtil.cpp`):** added missing `pResult->mPosition = correction;` in `MR::bindSpereToCone` when `within && wasInside != isInside` (previously left `BindResult::mPosition` at `(0, 0, 0)`, teleporting `Tamakoro` + Mario into empty skybox when jumping into the rim of a `JumpHole` or `BallOpener`), and normalized `mDirection` in `BindCone::setDirection`.
- **Launcher & hole hardening (`JumpHole.cpp`, `BallOpener.cpp`, `DragonHeadFlower.cpp`, `MathUtil.cpp`, `SpinDriver.cpp`, `SphereRailDash.cpp`):** guarded `t <= 0.0001f` in `MR::calcParabolicFunctionParam` against `Inf`/`NaN`; clamped `JumpHole::mLaunchDuration` and `DragonHeadFlower::mParabolaSteps` to `>= 1` (catching `0` and `NaN`); initialized launch/gravity fields, added zero-gravity and dead-host guards, zeroed host velocity on `SetCenter` timeout, and guarded zero-step/zero-length divisions in `SpinDriver` and `SphereRailDash`.
- **Star Ball state hardening (`decomp/src/Game/Ride/Tamakoro.cpp`):** null-checked `mTutorial->requestEnd()` in `exeBindStartLand()` (for non-tutorial Star Balls), and restored `MR::onBind`, `"Bind"` sensor, clipping, and tilt controller deactivation on `ACTMES_RUSH_FORCE_CANCEL`.
- **Big Bubble `NaN` fix (`decomp/src/Game/Util/OctahedronBezierSurface.cpp`):** added the missing `return;` inside `if (MR::isNearZero(distAB) || MR::isNearZero(distCB))` in `calcBezierHandlePoint` so `distCB / distAB` does not divide `0/0` and overwrite handles with `NaN`.
- **Camera `NaN` / singular-matrix guards (`CameraViewInterpolator.cpp`, `CameraFixedPoint.cpp`, `CameraFixedThere.cpp`):** initialized `TPos3f inv` to identity before `inv.invert(mMtx)` so a singular `mMtx` cannot send stack garbage to `MR::setCameraViewMtx`, and replaced unguarded `MR::normalize` calls with `MR::normalizeOrZero` + safe fallbacks.

## Version 3.1.3 changes

3.1.3 is a targeted start-up stability and Launch Guard Safe Mode hotfix on top of 3.1.2 (same 21-route PGO profile, same 5,651-shader Wave 7 FP16 package seed, same normal-boot performance and rendering).

- **Async render / shader-pack race (`platform/vgx/vita/vgx_host_galaxy_vita.cpp`):** `StartGl()` now checks `g_shaderPackDone.load(std::memory_order_acquire)` before reading `g_shaderPack.Entries()`, preventing an unlocked read while `PrepareShaderPack()` populates `g_shaderPack` on the main thread under `GXV_RENDER_ASYNC=1`.
- **Non-`kubridge` / Safe-Mode vitaGL pools (`platform/vgx/vita/vgx_host_galaxy_vita.cpp`):** `kuPowerGetSysClockFrequency()` is short-circuited when `GXV_VGL_STREAM_CACHED=0`, and `!useCachedStream` now restores `16 MiB` circular / `64 MiB` main vitaGL pools instead of squeezing to `6 / 48 MiB`. Consoles with `kubridge >= 0.3.1` keep `6 / 48 MiB` + cached stream unchanged.
- **RTABI `__aeabi_mem*` gating (`vita/vgx-game/smallcopy_wrap.cpp`, `vita/vgx-game/smallcopy_aeabi.S`):** exported `g_smallcopy_aeabi_enabled` (default `0`, enabled in `ConfigureFromEnv()` only when `GXV_SMALLCOPY > 0`) so early CRT startup and Safe Mode (`GXV_SMALLCOPY=0`) stay on the strict 4-byte-aligned scalar loops with zero `ldmia`/`stmia`, zero unaligned accesses, and zero VFP/NEON instructions.
- **Complete Launch Guard Safe Mode (`platform/include/port/launch_guard.h`, `vita/vgx-game/vita_rend_arena.cpp`):** expanded `kSafeDisableKeys` from 11 to 26 switches (`GXV_RENDER_ASYNC`, `GXV_ENVCACHE`, `GXV_FAST_TLS`, `GXV_PERF312`, `GXV_SHADERPACK`, `GXV_TEXUP_SCRATCH`, `GXV_VITA_CLOCKS`, `GXV_AUDIO_CPU1`, and all 3.1/3.1.2 `GXV_VGL_*` flags, while keeping `GXV_FS_FASTPREC` on so the `8ab5b3ee` precompiled cache key still matches), and moved the `GXV_MALLOC_ARENA <= 0` early return above the 512 KiB `g_oomReserve` allocation and `std::set_new_handler`.
- **Early-boot log flushes (`platform/vgx/vita/vgx_host_galaxy_vita.cpp`, `platform/src/gx/vgx_galaxy.cpp`):** added `port_log_flush()` checkpoints around `EnsureThread()`, `PrepareFrontEnd()`, and `vglInitWithCustomSizes()` so crashes inside the ~33 ms graphics init window are flushed immediately.

## Version 3.1.2 changes

3.1.2 = 3.1.1 + Beach Bowl work + a second round of exact front-end and game-thread savings + crash fixes. Everything below is for developers and testers; players get the plain version in the [changelog](../CHANGELOG.md). Put test switches one per line in `ux0:data/smg/env.txt`; a line there always wins over the default, including a `0`. The shipped behaviour is the `GXV_PERF312=1` bundle (`platform/include/port/perf312.h`, applied from `vita/vgx-game/entry.cpp` after `env.txt` is read). `GXV_PERF312=0` turns the whole bundle off (the structural fixes below stay); `GXV_PERF312=2` is the compare bundle: every exact shortcut also runs the original path and counts differences (diagnostic builds, zero differences expected). Each log line named below appears in the basic log.

### New default-on switches (the 3.1.2 bundle; all exact, `NAME=0` turns one off)

Animation and game thread
- `GXV_BCK_ACTIVE`: a steady tick skips animation-effect emitters that cannot fire (a remembered prefix of up to 16 ordered emitters; any change to animation, bindings or array size takes the full walk). Also off with `PETARI_BCK_MEMO=0`.
- `GXV_BCK_SHARE`: key-animation joint transforms answered from a per-turn table keyed by animation, frame and joint. A window with under 1 repeat in 10 pauses the table. `bck-share:` line every 600 turns.
- `GXV_HUDRETAIN`: stopped HUD animation links retain up to six writes inside the link array's own allocation (largest extra 13 KiB per transform), so nothing can leak across a scene change. This is the 3.1.1 leak, fixed; unsupported curves and allocation pressure use normal evaluation.
- `GXV_SHAPECULL_COHERE` (not in the bundle, default 1): the last failing plane is tested first for a rigid shape. Same decision, fewer plane tests.

Front end
- `GXV_SEG_TRYDRAW`, `GXV_SEG_CARRY`: roll the draw FIFO over at once when the reader has caught up, and at a hard overflow move the pending suffix to the other bank instead of waiting for every published byte. `GXV_SEG_CARRY=2` compares the copied bytes before publication.
- `GXV_STATE_BURST`, `GXV_SL_BANK`, `GXV_DECODE_X4`, `GXV_DYN_EARLY`, `GXV_UNI_SMALL`, `GXV_MERGE_FAST`, `GXV_MSAA_CORNER_GUARD`: repeated BP writes consumed in pairs; one fixed 29-register pattern replayed as a bank; indexed decode with a range scan; a cheaper order of the rigid-draw intersection tests; fixed-size copies for the common six-row and nine-row uniform blocks; early rejection of impossible draw merges; no corner-pass copy where MSAA would waste it.
- `GXV_DL_STRIP_RUN`: first use of a display list joins cold rigid strips that share state (never above the 32-vertex CPU-transform limit).
- `GXV_TALLY_REUSE`: stage shader tally reused when no unrelated key appeared (affects which shaders are warmed, never the picture).
- `GXV_SPLIT_PHASED`: finishing-thread wake plan (timing only).
- `GXV_GEN_RELAX` (default 1, not in the bundle): the per-call hit paths of the state lists, retained calls, display-list cache and texture memo read the guest-memory write epoch and counters without an acquire barrier each (a `dmb` on ARMv7), with one acquire fence only when the epoch moved. The writes the front end must see are already ordered by the game thread's publish of the command stream (release) and the player's take (acquire). Reviewed for the C++ and ARMv7 memory models; console A/B: about 0.1-0.3 ms less front end a picture. The guest-memory counters and the bank table also sit on cache lines of their own now (no false sharing with the game thread's write counters).
- Back end: the plan's per-record loop reads its six switches once a picture instead of a guarded static per record; the overscan test compares bit patterns; `GXV_UNI_SMALL` copies every multiple-of-4 uniform size with the NEON word copy (about 0.2 ms a picture by the console profile).
- Game thread: `GXV_COLL_PF`, `GXV_AREA_PF` (prefetch of the next collision part / area in the hot walks) and a two-way 128-entry area-manager memo (was 64 direct-mapped; hit rate 22 % -> 78 % on a Honey Hive load). Exact.
- `GXV_TILESAVE` (Performance picture only, set by `ApplyPicture`): bloom tile saves that are never read are left out on the render thread.

Pacing (Performance only)
- `GXV_EVEN60_DEADLINE` (set by `ApplyPicture` in Performance): the 60 <-> even-30 choice follows the measured stage costs, and an isolated event (first use, a stall, one long turn) is no evidence. The picture is still only a plain 60 or an even 30, but a failed return trial no longer waits out a 20 s back-off when the costs fit. Console (ab7, 2 rounds): Beach Bowl 42.5 -> 47.8 fps, other stages unchanged. `even60-deadline:` line every 10 s. Never in Quality or multiplayer; `=0` restores the 3.1.1 rules.
- `GXV_SIM_EXACT=1` and `GXV_SPIKE_ABSORB=2` (both set by `ApplyPicture` in Performance): the skip rule's late test uses the exact retrace count, so a turn is left out only when a refresh was really lost, and a front-end spike that costs no picture gets one more slot in the back end's queue instead of a dropped turn (credit only; `=1` adds a display guard that can raise the latency by one picture, not used). With both, Beach Bowl held about 48-50 fps in 4 of 4 console runs; without them 2 of 8 runs did, the rest sat at the even 30 for 10-20 s after a failed return. Never in Quality, at an even 30 or in a lockstep session; `sim-exact:` and `spike-absorb:` lines; `=0` in `env.txt` turns either off.

Beach Bowl (water and underwater snow)
- `GXV_OCEAN_MESH` (and `GXV_OCEAN_MESH_FE`, default 1): the ocean's 625 wave points are sent once per picture as one grid-ordered triangle strip packet; the front end decodes each point once and emits the original strips' triangles in the original order. `GXV_OCEAN_MESH_FE=2` compares with the strip path.
- `GXV_OCEAN_GRID`, `GXV_OCEAN_ROWS` (4 in Performance, 24 in Quality and the compare bundle), `GXV_OCEAN_PACK`: complete, identical water rows (surface, submerged and bloom variants) are joined into one grid job; strips are packed straight into the FIFO when the layout matches.
- `GXV_MARINE_CULL`: underwater snow quads wholly outside one clip plane are not sent (the first quad of a cell is always kept).
- `GXV_MARINE_BATCH`: the quads of a snow cell go out as one primitive (never above the CPU-transform limit). On in mode 1, off in the compare bundle so the single quads can be checked.
- `GXV_TEXUP_WC`: texture upload copies with a write-combining NEON writer (same bytes; `texup-wc:` line shows `differ 0` in the compare bundle).

Textures and memory
- `GXV_GREY_LA88`: a grey RGBA8 texture (IA8-palette C4/C8/C14X2, or grey RGB565, RGB5A3, RGBA8) is stored as LA88 and samples `(L, L, L, A)`. Half the bytes. `GXV_TEXFMT_RESIDUE` is a census of the formats still left.
- Out-of-memory paths (no switch): the over-aligned and `nothrow` forms of `operator new` are replaced, so a full heap fails with a log line or reaches the caller's fallback instead of an uncaught `std::bad_alloc`; a per-stage heap high-water line is logged.

Fixes without a switch
- Core-3 meter: its 64-bit atomics (`ldrexd`) faulted when the meter was created through the game's 4-byte-aligned `operator new`. It is now static 8-aligned storage (`platform/include/port/core3_budget.h`, test `tests/core3_budget_test.cpp`). This is the start-up crash some setups saw.
- Bee Mario and the other body swaps (reports #31, #32, #38, #39): `MarioActor` has one model manager, display-list maker and material-animation buffer, built for the 9-material normal body, for six bodies. The bee body has 10 materials, so everything indexed by material number read one past the end. `MaterialAnmBuffer::getDiffFlag` is bounds-checked, `DisplayListMaker` flag arrays grow to the largest body (one `dlmaker: flag arrays grown` line), and a differed display list longer than its buffer is regrown instead of dropped. Test: `tests/` bee and lazy-retarget cases.
- Cold-water and raster-scroll copy (issue #50): the effect is skipped when the scene heap cannot hold its copy (`docs/WATER-COPY-ALLOC-GUARD.md`). Test pins the one-copy-plus-one-quad-batch fast path.
- Core probe at start-up: a low first CPU-share reading gets one yield and a re-read; six completed low samples get a 500 ms settling interval and need two successful probes (50% threshold, placement checks and post-resume path unchanged).
- Title-art capture before Settings has opened; display sampling guarded during menu changes.
- Front-end source structure: cold paths of state-list replay, `GetProgram` and the stage note moved out of line, per-draw switch reads latched without a guard barrier. Behaviour-preserving, no switch.
- Game draw and front-end layout (no switch): the drawn turn's material flush and shape-draw code split into hot and cold parts, and the front end's state-list entry keeps its hot fields on one cache line. On the console (ab12, 2 rounds, logging builds) Honey Hive's game thread is 0.8 ms lighter a turn and its front end 0.7 ms lighter a picture; other stages unchanged.
- vitaGL: patch 0051 from the Strikers series (texture-unit gap sampler, failed render-target create by result, framebuffer deleted once) and 0052 (the uniform-history compare of patch 0047 in NEON, same bitwise answer). The library is built from the 9 Dec 2026 source of 3.1/3.1.1, which was reproduced byte for byte first (`tools/vitagl/dec9/`). Shader cache key unchanged.
- PGO: the profile was recorded again on the final 3.1.2 code (`tools/pgo/smg.profdata.gz`): 21 routes in the armhf harness, every galaxy of the stage table reached at least once in Performance and six of them again in Quality (`tourq`), 19,008 functions (3.1.1's profile: 16,936). Routes and how they were played: `tools/pgo/README.md`. The section order of the hot code follows it.
- Compiled-shader seed (`8ab5b3ee`, pack ABI `36a1ddf20df1d2e6`): 5,651 programs (3.1.1: 5,506). 118 came from the test console's own cache (3.1.x play and testing); 27 from a console harvest of the final code (24 from the harvest walk, 3 from a last sweep played like a player with the owner's settings and with default settings, in both picture modes): `GXV_SEEDWALK=1` + `GXV_STAGE_ENUM=2` (every material of every loaded model is resolved and its program compiled behind the screen), the compiled programs in a tagged card folder (`GXV_SHADER_CACHE_TAG=hv312`), every stop of `tools/pack24/tour_legs.txt` in Performance (131 of 131 reached), every galaxy in Quality (43 of 43), the domes and the library, the Multiplayer menus (screen on: with the screen switched off by the test relay the menu's network start-up waits for ever, on 3.1.1 as well) and the 2P demo; the power-up cycle and the start-point survey in every stop. Merged with `tools/pack24/refill_pack.py`: stage lists 22,776 records (most of the new ones can-draw records from the enumeration; 3.1.1: 16,401), key list 7,180 programs, every name the list makes present; six records whose key no list holds were taken out, so the closure is complete. Two card-learned keys whose texts no console ever compiled were left out of the key list.

Shadow volume batch (3.2.4)
- `GXV_SHV_REPEAT=1` (both modes): the game sends the far faces of all shadow volumes first, with a marker before each volume; the front end makes each volume's draw records once more, right behind them, with the near faces' cull mode and blend. The render thread gets the very commands of the old order. `GXV_SHV_REPEAT=2`, and the join below: all far faces first, then all near faces; the count at every pixel is the same: before the additions over one place could pass 255 (64 volumes, also those wholly behind the scene), the near faces of the volumes so far are made. `GXV_SHV_REPEAT=0` is the old order.
- `GXV_SHV_JOIN=2` (off since the console run: Honeyhive's fly-in lost 1-2 fps; 146 draws fewer, but about 190 KB more vertices and indices streamed a picture, render thread +0.9 ms): volume meshes of up to `GXV_SHV_JOIN_VERTS` (160) positions go through the CPU transform, so the volumes of a pass become one record: two GL draws for the pass instead of two a volume. No new shader program. The normals (no volume shader reads them) are left out of the comparison that joins vertices: the sphere has 62 positions, 264 position / normal pairs. `=1`: whole vertices compared (the sphere is then never joined) and at most 40 volumes.
- `shv-batch:` line every 600 passes: draws repeated, volumes joined, meshes outside the view, lists without a mesh (skinned, too large, or built ahead), parts (1 unless many volumes lie over one place), passes lost (must be 0). Test: `tools/test_vgx_shvbatch_gl.sh`.

### Measured on the console and left off
- `GXV_PERF_LITE=1|2` (Performance only; the "barely noticeable" set: specks under 2 px^2 left out, fur shells closer than 0.75 px merged, the underwater filter's capture at half size; level 2 also the hub's draw distances as the stages' base): no gain in Honey Hive or the other stages over 2 rounds (ab8), so it stays an option.
- `GXV_CACHE24=1` (front-end prefetch of the next delta), `GXV_HSR_ORDER=1 GXV_HSR_ORDER_TIES=4` (opaque before cut-out draws): no gain; the reorder costs 0.4-0.8 ms of back end.
- `GXV_HORIZON=2` census: planets as occluders would cull almost nothing in the tour stages.
- `GXV_FLIGHT30=1` (an even 30 during non-interactive flights that cannot hold 60, back to 60 with control): Honey Hive's fly-in turns into 30 as designed, but the switch-back cost a 100 ms picture and more missed refreshes (ab12), so it stays a tester option.
- `GXV_FLUSH_PF2=1` (staged prefetch of the drawn turn's material flush), `GXV_FESM_PASSPF=1` (prefetch hints for the picture-end pass walks), `GXV_SPLIT_POLL_US=100` (finisher poll): within noise over 2 rounds (ab10, ab12).
- Honey Hive (ab11, 2 rounds): `GXV_TINYRUN=1` with `GXV_TINYRUN_PX=8` or `16`, and `GXV_STATIC_INST=1 GXV_DL_DEDUP=1`, within noise. `GXV_PB_DEMO=0` (the far-detail budget also during flights) gave +3 fps there, but brings back the port-made pop-ins in the fly-ins that `GXV_PB_DEMO=2` was made to stop (Honey Hive 45 -> 4), so it stays 2.

### Left off by default (testers)

Each is `NAME=1` (or the value shown) in `env.txt`. None changes a player setting.

Pacing and speed (logging builds read the matching lines)
- `GXV_REALTIME312=1`: the speed guard's grace after a screen opens drops from 3000 to 750 ms (pictures are left out during first-use work).
- `GXV_TRIAL_RECHECK`, `GXV_TRIAL_STALL`: 60/30 recheck rules. `GXV_PTCL_RESUME`: particle worker resume back-off. `GXV_PTCL_LOOKPAR`: particle look on the worker in Quality (moves game callbacks to another thread; off under lockstep).
- `GXV_PREWARM312=1` (or `2`, compare): fills in a fan-out of stage prewarm switches before a stage opens (display lists built, opening wipe held up to `GXV_PREWARM312_HOLD_MS`, 2500 ms; budgets `_DL_KIB` 6144, `_DL_MAX` 4096, `_FRAME_KIB` 256). `prewarm312:` lines show what was prewarmed; with 2, `N checked, M differ` must have `M = 0`.

Picture and renderer
- `GXV_RG_ZCLEAR=1` (2 counts only, with `GXV_RGRAPH=1` census): the game's constant depth clears count as whole-depth overwrites in the EFB depth plan, with a fallback clear when the quad is not drawn. `rgraph:` census line.
- `GXV_DEPTH_ONLY_KILL=1`: depth-only clear removal. Never fired on the console (0 accepted clears in 22 windows).
- `GXV_FLAT_MIP=1` (Performance): flat mip filter for uniform-level textures.
- `GXV_FIX_SUSCALE=1` (0 = before): GX sizes a texture coordinate once, per coordinate. An indirect lookup that shares its coordinate with a colour texture of another size now runs at the coordinate's size (a uniform, no shader text changes). `texscale:` lines (at most 16) name each size pair met; `base NOT corrected` names the opposite case, where the colour texture would need it.
- `GXV_IND_FLAT_KEEP=1` (default; 0 = 3.2.4; GitHub #43): Performance's `GXV_IND_FLAT=1` leaves out the warp of simple blended indirect reads. On glass and ice that
  warp is no wobble: the indirect texture also holds a fixed offset (the glass capsule of Good Egg: 12 % of the highlight texture across and up to 21 % down), so without it the
  highlight sat in another place, over the whole view from inside the capsule. A stage that reads an ordinary texture (not the screen capture) which clamps along an axis the
  matrix can shift by more than a fifth of its size now keeps its warp. In the game's models that is glass, ice and crystal highlights, the star ball, the black hole's ring and
  a few waterfalls; repeating water textures and everything that reads the capture stay flat. The warped shaders have Quality's keys; one the pack lacks compiles at first use.
- `GXV_IND_FLAT_BACK=0` (default, as 3.2.4; candidate, not measured): Performance's `GXV_IND_FLAT=1` drops the warp of simple blended indirect reads. `1` keeps it for models that read the screen capture before this picture has made it (they read the last picture, themselves included), `2` for particles and small shapes too. It restores the refraction; it does not by itself make a glass that feeds on itself darker. `ind-flat:` lines name the first eight. Readers of this picture's own capture (water, haze) stay flat.
- `GXV_NPOT_MIRROR=1` (0 = before): a texture mirrored along its power-of-two side whose other side is not a power of two (half of a symmetric picture) is resampled on that other side and stored swizzled, so the mirror works; before, both axes were clamped and the mirrored half repeated the last column. `npot-mirror:` lines name each one, `mirror-linear:` lines name mirrored textures that still could not be stored swizzled.
- `GXV_NPOT_WRAP=1` (0 = 3.2.4): the same for a texture repeated along its power-of-two side (the fix Mario Party 5 and Melee HD have): the odd side goes to the next power of two, under twice the bytes and at most 256 K texels; larger ones stay clamped. The texture warm-up behind the loading screen makes such a texture (and a mirrored one) with the model's own wrap, so that its first use in play does not decode it again. Seen in the log as `npot-wrap:`.
- `GXV_FS_MIXFOLD=1` (2 adds a fusable product): literal-selector folds of the TEV combine `D +/- mix(A, B, C)`. New shader text: compiles at first use, in `VGX_TEXT_SWITCHES_OPT`.
- `GXV_WATER_TAIL=1` (2 also writes the literal-zero mixes as products): the projected-water tail with scalar sampling. New shader text.
- `GXV_MARINE_FOLD=1`: underwater snow with no colour channel (one record per cell; pictures equal on Mesa, another shader pair). The best A/B candidate for Beach Bowl.
- `GXV_OCEAN_VIS=1` (2 counts): cut of unseen grid columns. Exact, but the test costs more than it saves on the host.
- `GXV_OCEAN_DEFER=1`: Quality water wave-update deferral.
- `GXV_ATOC=1` (2 also covers draws that write alpha): alpha-to-coverage for one-sided alpha-tested cut-outs under Quality's 2x MSAA, with `GXV_ATOC_WIDTH` (48 levels). The first use probes the GL state and logs `atoc: ... probe accepted / REFUSED`. New shader text.
- `GXV_HUD_NATIVE=1` (2 plans and counts): the 2D layer is drawn at the panel's 960x544 over the upscaled 3D picture. `hud-native:` line every 600 pictures, with the reasons a picture fell back.
- `GXV_DLVCACHE_EXACT=1` (needs `GXV_DLVCACHE=1`, `GXV_DLWELD=1`; 2 is a census): vertex-cache order only for runs proven never to cover a sample twice.

Memory
- `GXV_HOSTNEW_ARENA=1`: small 16-aligned host `new` blocks from the calling thread's slab instead of newlib's `memalign` (fewer holes, no global lock). Slab statistics are logged.
- `GXV_SLPOOL=1`: state-list entries from a fixed pool instead of one over-aligned `new` each.

Good Egg glass (issue #43, under investigation)
- `GXV_LENSFLARE` (default 1): `0` leaves the three flare models (ring, glow, line) hidden everywhere.
- `GXV_BRIGHT_GLASS` (default 1): `0` makes glass and ice-glass floors count as walls in the sun-visibility raycast, so a light behind a glass shell is hidden from inside it. A `glare:` line is logged about every 10 s while a flare area is on. One run with each at `0` separates the lens flare, the bloom and the glass material as the cause.
- `GXV_GLARE_BISECT=<seconds>` (test only, unset = off; needs `PETARI_SCRIPT_ANCHOR=play`): one run goes through 12 steps, each for that many seconds of play: as shipped, warps kept, readers of the last picture's capture out, lens flare out, image effects out, glass as a wall, translucent planets out, translucent map objects out, everything after the capture out, air out, clip field out, shadows out (`port/glare_bisect.h`; `glare-bisect:` lines). With `GXV_SHOTS` at the end of every step the still that loses the fault names its source. `PETARI_BOSS_OBJ=<placement name>` lets a `PETARI_STAGE` leg's `@boss` go to any placed model, for example `ReverseGravityTowerPlanet`, and logs its place and radius.

Diagnostics (diagnostic builds)
- Frame replay lab: `GXV_FRAMECAP=<picture>` (or `GXV_FRAMECAP_COMBO=1`, L+R+Triangle+Circle) captures one picture's draw stream to `ux0:data/smg/framecap/<name>/frame.gxfc` (`GXV_FRAMECAP_NAME`, `_DIR`, `_MB`). `GXV_FRAMEREPLAY=<folder or file>` runs that picture through the renderer by itself (the game does not start, pacing is off) and reports per-picture time, GPU wait and a determinism hash over `GXV_FRAMEREPLAY_DETERM` warm runs (`STABLE` expected). `tools/framelab/compare.py` compares two runs.
- `GXV_Q60_PROBE=1` (full Quality image at a 60 target for measuring) is compiled only into diagnostic builds.
- `GXV_FEEL_LOG` (default 1, logging builds): `feel:` frame-time consistency every 5 s. `python3 tools/tourstat.py log.txt` totals per stage. `GXV_STICK_RANGE=1` samples stick deflection.

### Not shipped

- The Beach Bowl GPU displacement and bounded water capture were investigated and cannot be made exact. `GXV_HORIZON` (planet horizon culling) exists but has never been measured on the console.
- Honey Hive's front end (about 4 ms plus 30 us a draw) is almost all cache misses on static J3D geometry; the host model finds no further exact saving worth 3 ms, so the next step is a console profile.

### How the pieces were built (engineering notes)

- Ocean: each 50-vertex strip is written in a checked reservation (original GX begin/end, byte order and overflow fallback). The surface and bloom strips are decoded in one traversal after the 50-index patterns and contiguous, in-range UV arrays are proven (four range checks instead of 200 per-vertex ones). The old decoder remains the fallback for any other layout.
- Skinning: position rows are compared in place and shader palettes are built directly in the uniform arena (three normal components and a positive zero per four-word row), with no 1,536-byte temporary palette.
- Shadow and silhouette: classification is limited to the final candidate capture or target transition. Look-ahead, stale-texture checks and reader hazards still span the full buffer.
- State lists: a small second lookup table protects recently displaced same-slot entries and is cleared with the primary table. A hit still passes the byte, generation and validity checks.
- Finisher: after two similar large frames the wake-ups are coalesced and work is requested more often near the predicted tail; it backs off for eight pictures after an expensive final drain.
- Uniform and matrix uploads keep the bitwise compare and dirty-stage handling; only the copy is fixed-length.
- Not exact by construction, and therefore off: anything that changes shader text or the draw order (see the list above).

### Offline checks

`bash tools/test_perf312.sh`, `bash tools/test_core_layout.sh`, `bash tools/test_loading_artwork.sh`, `bash tools/test_bck_share.sh`, `bash tools/test_ocean_mesh.sh`, `bash tools/test_marine_clip.sh`. For one hardware log at a time: `python3 -I tools/check_perf312.py LOG` (add `--verify` on a full comparison tour that reaches both water passes). Missing or zero comparisons are not passes. Compare unique presentations and missed vblanks, frame p95/p99 and game turns per second rather than the target rate.

## Version 3.1.1 changes

3.1.1 = 3.1 + launch-crash fixes + hardening + more speed. Everything below is for developers; players get the plain version in the [changelog](../CHANGELOG.md).

### New default-on switches (all exact)

Each can be turned off with `NAME=0` in `ux0:data/smg/env.txt`. All are bit-exact: the picture and the game state are unchanged.

- `GXV_CPULOD_PTR`
- `GXV_OCEAN_PF`
- `GXV_MEMOKEY_PF`
- `GXV_MEMEQ`
- `GXV_ENVCACHE`: `getenv` answered from a table while the environment is unchanged (about 2 us per lookup before, thousands per second).
- `GXV_FEHOT`
- `GXV_DECODE_NEON`
- `GXV_DL_STATIC` (plus `GXV_DL_STATIC_TM` and `GXV_DL_STATIC_XANIM`): material cache for models that cannot change.

### Left off, and why

- `GXV_PIPE25`: only 0.25-0.58 ms of the draw can leave the game thread, and the pipe's own overhead cost about 2 fps.
- `GXV_TILESAVE`: the case it targets never triggered on the console.
- `GXV_FRAMESP`: the stack range is unknown on the console.
- `GXV_HUDRETAIN`: exact, but its per-link buffers are freed only by `~AnimationLink`, which never runs when a scene's heap is dropped, so it would leak a little at every scene change. (Fixed and on by default in 3.1.2.)

### Review fixes

- A missing game folder now parks the start-up thread with the message on the loading screen (it used to call the DVD thread's park before any OS thread existed: a crash instead of the message).
- `port/safe_replace.h` on the Vita: newlib's `rename` removes the destination first, so the old file always goes to `.bak` before the new one is renamed in, and the complete `.tmp` is never removed while the file is missing.

### Boot fix

The loading screen's direct video-memory block is freed only when its drawing thread has been idle for 100 ms and is not busy. Before, it could be freed mid-copy. On the test Vita 5 of 13 cold starts of 3.1 crashed; 0 of more than 40 with the fix.

### Log timestamps

The log writes local time without newlib's `tzset` environment walk on every line.

### Fix commits since 3.1 (`c2b7549..HEAD`)

- defaults: exact 3.1 switches on (bundle measured on the Vita: Observatory 55 -> 57 fps)
- hudretain: GXV_HUDRETAIN replays a stopped HUD animation link's stores without walking the animation resource (0 off, 1 on, 2 verify), host test
- core0: five exact game-thread overhead cuts, each behind a switch (default 0)
- front end: GXV_FEHOT (StateRun stream hint, indexed XF loads without a copy), DynCenMode as a knob
- log: local time stamp without newlib's tzset environment walk on every line
- envcache: getenv answered from a table while the environment is unchanged (GXV_ENVCACHE)
- boot: never free the loading screen's video memory while its thread may still copy into it
- GXV_TILESAVE: leave out the simple bloom's dead corner save and put-back
- vgx: GXV_DECODE_NEON, NEON decode of 16/8-bit fixed-point attributes and fused position defaults
- MemoKey joint walk: optional prefetch (GXV_MEMOKEY_PF, default 0)
- settings: a failed raw input start no longer counts as a clean exit
- boot: show missing game data on the loading screen
- JKRDvdRipper: streaming Yaz0 reads must return the full length
- dvd: retry a transient stat failure in entrySize
- Stage warm-up and texture cache: retry before giving up for the session
- Cache fallback writes and stage warm-up header use the safe replace
- Settings save: never leave the card without the old file
- diagnostics: the vblank-gap line names what it samples (swap-return, not display flip)
- release: gates and scripts read the release version from cboc-release.json; release builds default to build id 3.0.0
- vita host: vglSetCircularPoolSize as a weak reference with a null check
- nw4r: ResFontBase destructor invalidates the glyph cache when a resource is still attached
- title art: never copy the display while the Settings menu can free it
- vgx: CMD_SET_TARGET ends a skipped pass; GXV_GLCACHE=0 also drops lastBind
- vgx: GXV_TINYLIST=2 verify restores mark the state caches dirty
- vgx: AutoMip ban table remembers the content it banned and is bounded
- tests: seed-cache host test derives the shader-cache key from the code under test
- build: link keeps a shader-reader archive the configure already holds
- RenderMain: release the arena owner slot when startup fails
- Core 3: threads pinned there move to their fallback cores when the core is lost
- vgx: re-apply the scoped aniso-off after the min filter is re-issued
- vgx: GXV_PX_NOOP must not drop GXV_SILH_OCC query draws
- Input: MiniVitaTV keeps the built-in pad as P1; PS TV fallback caps
- Audio: atomic port release, APP_RESUME watchdog, resampler reset on a rate switch
- build: link refuses to ship without the shader-cache reader; pin weak-only hooks; weak kubridge stub
- np_udp_vita: serialise NetUp
- Online: a failed socket reopen after Wi-Fi loss stays LOST and retries
- LodCtrl: game's own swap distances in a lockstep session

## Version 2.3 Picture Modes (modes26)

Settings > Display > **Picture mode** has two choices; the older Quality / Performance / Locked 30 rows, Preset, Dynamic resolution, Sharper when possible,
Prioritize Mario, Anti-aliasing and Effects quality are no longer shown (their keys stay in `player-settings.cfg` and are read and written as before; the
mode ignores them). Settings maps the choice to start-up switches (`platform/src/settings/settings_launch.cpp`); an `env.txt` value wins and is listed as an override.

| | Performance (60), the default | Quality (30) |
| --- | --- | --- |
| Settings text | "60 fps. The smoothest play. Some far detail and effects are lighter." | "30 fps, smooth, with the highest quality. Always." |
| File | `fps_limit=0` `perf_mode=1` | `fps_limit=30` `perf_mode=0` |
| `GXV_PICTURE_MODE` | 60 | 30 |
| Frame rate | `GXV_FPS_LIMIT` unset (= 0), `GXV_AUTOQ_TARGET=60`, `GXV_STEADY30=0` | `GXV_FPS_LIMIT=30` (the driver's fixed cap: an even 30), `GXV_AUTOQ_TARGET=30`, `GXV_STEADY30=0` |
| Picture size | `GXV_AUTOQ_MIN=6` `GXV_AUTOQ_MAX=6` `GXV_AUTOQ_MSAA=0`: 960x544 only | the same, plus `GXV_AUTOQ_LOCKED30_FLOOR=6` `_START=6` |
| Edge smoothing | `GXV_EDGE_AA_NATIVE=0` (no pass over a 1:1 picture, about 3.5 ms of GPU), `GXV_AUTOQ_EDGESTEP=1` | `GXV_EDGE_AA_NATIVE=1`, `GXV_AUTOQ_EDGESTEP=0`, `GXV_PACE23_LOCKED_EDGE=0`: kept in every picture |
| Load steps | `GXV_AUTOQ_FXSTEP` as the start-up sets it (3) | `GXV_AUTOQ_FXSTEP=0` |
| Visual budget | `GXV_PERF_BUDGET=1` | `GXV_PERF_BUDGET=0` |
| `GXV_SMOOTH60` ladder | off unless `env.txt` turns it on | never runs |
| Stage table | the stage's row as written | exact keys only; frame forced to 960x544 fixed, edge pass on, effect steps held, no half-rate captures; plus the `mode=30` rows |

Old files migrate when read (the file on the card is rewritten only when the player saves): `perf_mode=1` and `fps_limit=0` read Performance; `fps_limit=30`,
`steady30`, and a file with `fps_limit=0` and no `perf_mode` or `perf_mode=0` (the old Quality) read Quality; any unknown `fps_limit` or `perf_mode` value reads Performance.

**The stage table by mode.** `platform/include/port/stage_knob.h` `Desc::ex` classes every stage-settable key: `x` exact (a bit-identical picture and game, applies in
both modes: `indcap_skip`, `scenes_dry`, `clearq`, `mirror_census`, `clip_skipempty`), `p` exact up to a value (`lightvol` 3, `mirror` 1, `colshadow_clip` 1), `s` a sacrifice
(everything else, including every key nobody has proven exact; `hsr_ties` too, as only 4 is exact). The decision follows `new/policy26/LEDGER.tsv` ("player loses: nothing
(exact)" / "bit-identical") and the older class letter E. A row without a tag is a 60-mode row; `mode=30` on a row (`Stage mode=30 ...`, `* mode=30 ...`) makes it a 30-mode row,
read only in the 30 mode and applied whole after the stage's exact keys. In the 30 mode `Resolve` (`platform/vgx/src/vgx_stagepreset.h`) reads the stage's 60 row, drops every
sacrifice key and its frame, applies the stage's `mode=30` row (else the `* mode=30` row), and fixes the frame. Every stage load logs one line:
`mode: 60|30, stage <name>[:scenario], preset keys applied: <switch>=<value> ..., skipped for mode: <key> ... frame` (in `log.txt`; with `GXV_STAGE_PRESETS=0` it says nothing was applied).

**The third class, `b` barely noticeable (q30-26).** The Quality (30) mode keeps `x`, `p` up to its exact value, and `b`: a cut a player would not see in normal play, kept so that the locked 30
has headroom while the picture stays at its best. A `b` key with levels has a range (`Desc::bMin` / `bMax`); Quality clamps a stage row's value into it instead of dropping the key (a `p` key
is lowered to its exact value: `lightvol=7` becomes 3). The umbrellas have a Quality level, "q", chosen when the mode is known (`platform/include/port/quality30.h`; `GXV_CPULOD`,
`GXV_ACROSS`, `GXV_GLOW26`, `GXV_FE_GOV`, `GXV_GAME_GOV` at any level mean q in Quality): cpulod q = the far-model material refresh and the far small-character / marked-family pose every second turn
beyond 3000 units (`cpulod.h` `Member::q`; star bits and coins shielded by `GXV_PROTECT_SPRITES=1`), across q = `INDCAP_SKIP`, `CLEARQ` and the silhouette gate confirmed by the occlusion query
(`across.h`), glow26 q = `GXV_IND_FLAT=1` and the exact light-volume cull (`glow26.h` `kQ`). The two governors run in Quality at level 1 only and aim at the 30 fps budget (front end 30.9 ms,
game thread 25.0 ms for the drawn turn, `fegov.h`); the far-draw governor (`GXV_CPUGOV`) stays off. The `mode:` line now reads
`mode: 30, stage <name>, preset keys applied: ..., clamped for Quality: <alias>=<asked>><kept> ..., skipped for mode: ...`; the `quality30:` line says what the q level rewrote.

## Version 2.3 Switches

Every 2.3 change is behind a switch in `ux0:data/smg/env.txt` (defaults are set in `vita/vgx-game/entry.cpp` or where the switch
is read). "perf" means on in Performance mode only (`GXV_AUTOQ_TARGET=60` without `GXV_FPS_LIMIT=30`); `=2` is a verify or
census mode where one exists (the fast path is checked against the original and differences are logged).

**On by default** (`NAME=0` gives the 2.2.1 / r110 behaviour, for comparison only):

| Switch | Default | What it does |
| --- | --- | --- |
| `GXV_DL_LAZY_KEY` | 1 | The Bee Mushroom crash: a deferred material-list refresh runs only while Mario's model manager still points at the models it was asked for (his one manager switches between his bodies) |
| `GXV_DL_GUARD` | 1 | A differed display list longer than its buffer is not stored (`FATAL: display list overflow` line) instead of overwriting the heap |
| `GXV_RT_DEFER` | 4 | The Comet Observatory crash: a texture the GPU may draw into is deleted this many presents after the back end drops it, and a copy texture that changes size gets a new name. vitaGL frees an unsampled texture's storage at once |
| `GXV_DRAWDONE_OTHER` | 1 | A draw-done wait made by the loading thread waits for its own finish (by count) and no longer takes the game thread's deferred wait, which could starve it at 60 pictures a second |
| `GXV_FOG_BIND` | 2 | The vertex-fog varying `v_fogt7` on TEXCOORD7 (`GXV_FOG_SLOT`); `1` = `v_fogc` on FOG (check with `GXV_FOG_SELFTEST=1`); `0` = the unbound `v_fog` of 2.0-2.2 |
| `GXV_FP_EYES` | 1 | Issue 56: while Mario fades in the first-person transition, his open eyelid (`EyeLid_v`) is left out, as the game does in his reflection; the fade's one-stage list paints the lid without its cut-out and hid the eyeballs behind white ovals. `0` = the original draw. `fp-eyes:` log lines, once a body |
| `GXV_ZOOM_LOGIC_VIEW` | 1 | Object clipping and every `isJudgedToClipFrustum` test use the game's own field of view, not the handheld zoom's narrower one |
| `GXV_ZOOM_DRAWCULL` | 1 | An actor kept alive by the above is still not drawn while it is outside the zoomed picture |
| `GXV_PIECETHIN_NEAR` | 8000 | Performance leaves out every second resting star bit only beyond this distance; 0 = the rows' own 3500 / 4500, as 3.2.3 |
| `GXV_ZOOM_PULLSTAR` | 1 | (minor change) the zoom eases to 1.0 while a Pull Star is in reach |
| `GXV_ZOOM_FIXEDCAM` | 1 | (minor change) the zoom eases to 1.0 while the camera is a fixed point shot; `2` also for fixed-eye cameras that turn |
| `GXV_SETTINGS_POLL_MS` / `GXV_SETTINGS_EVENTS` | 250 / 2 | The Settings request (from a stale LiveArea tile) is polled every 250 ms (was 1 s), and system events are read: a resume or parameter notice checks for the request at once, a quit request is held for `GXV_SETTINGS_QUIT_MS` (750) and honoured only if no Settings request comes with it; `2` (the default since 2.3) logs the first 40 events, `0` reads none |
| `GXV_COLSHADOW_STABLE` | 1 | Mario's ground shadow: a stable choice of ground triangles (a band on the camera and facing thresholds, nearest to the drop point at the cap, a box radius that never shrinks below the radius it last grew to). `0` is the game's selection, `2` also lifts the polygons 10 units. `GXV_COLSHADOW_LOG=1` writes a `colshadow:` line every 300 pictures that ends in a verdict |
| `GXV_RUNG_SKIPRS_SETTLE` | 300 | Presents after a destroyed scene (a stage load) in which a picture-size change does not skip the resample of "rewritten every picture" textures; the evidence is forgotten at the load. `0` = off |
| `GXV_PAD_RAWFALLBACK` | 1 | When the Settings menu's pad read fails, the plain read of the Vita's own controls is used (logged once as `pad:`). `0` = off |
| `GXV_ABORT_TRAP` | 1 | `abort()`, `std::terminate` and `sceKernelExitProcess(!=0)` write a `FATAL:` line to the basic log and stop with a core dump |
| `GXV_HUD_NULL` | 1 | HUD panes, windows and texts faded out completely (alpha 0 in every corner) are not set up or sent; the front end dropped 13-15 such draws a picture after doing their work. Exact, not while 60 Assist opens pairs. `0` draws them, `2` counts (`hud-null:` line) |
| `GXV_SENSOR_BP` | 1 | Sensor hit checks: a sorted broad phase with a proven margin, same hit lists in the same order (`2` verifies against the plain loops) |
| `GXV_UPD_PREFETCH` | 1 | Cache hints in the update's pointer-chasing loops; nothing read for a result changes |
| `GXV_TITLEART_LIVEAREA` | 1 | The captured title art is also written to `ur0:appmeta/<ID>/livearea/contents` when that folder exists and the console allows it |
| `GXV_PERF_BUDGET` | perf | (minor changes) Performance mode's visual budget, parts `GXV_PB_LOD` 0.6, `_DECOR` 5000, `_PTCL` 0.5, `_SHADOW` 2800, `_ANIM` 2000, `_FUR` 2500 (each `0` = that part off); never near the player, no gameplay change. One `perf-budget:` line per stage load |
| `GXV_FLUSH_OFFSCREEN` / `GXV_PLANT_DRAWCULL` | perf | Flower-group plants wholly outside the picture are not posed / not drawn (exact) |
| `GXV_FARLOGIC_MOB` | 0 | Far walkers (kotebug, karipon, petit piranha) keep the game's own pace; 1 = half pace beyond 25 m in Performance, as 3.2.3 |
| `GXV_DECOR_KEEP` | 2 | Flower / bush beds past the `GXV_PB_DECOR` distance: 2 = fewer, larger members holding one pose, to the game's own far clip; 1 = full beds; 0 = clipped there |
| `GXV_PLANT_MERGE` | perf | A resting flower / bush bed over `GXV_PLANT_MERGE_DIST` (3000 units) from the camera is drawn as one model (all its members, full size; the sway stands still); such a bed is never thinned by `GXV_DECOR_KEEP`, only left out over its limit. 0 off, 1 also in Quality. Line `plant-merge:` every 30 s |
| `GXV_PLANT_MERGE_LIMIT` / `GXV_PLANT_MERGE_SNAP` | 1 / 1 | `GXV_DECOR_KEEP_BEDS` (8) also counts merged beds past the `GXV_PB_DECOR` distance: the nearest stay, the others shrink away / a bed coming into view with its geometry made takes that pose at once (else up to 2 s as 7 separate flowers) |
| `GXV_PLANT_PARK` | 1 | The flowers of a bed over `GXV_DECOR_KEEP_BEDS`, once shrunk away, leave the calc-anim and draw lists as clipped actors do; the bed itself runs as before. 0 keeps them listed. Count in the `plant-far:` line |
| `GXV_EVEN60_TRIAL_RECOVER` | 3 | A trial of plain 60 that would fail while its last second runs at 52 or more is judged by its latest three seconds, for at most this many seconds more; 0 = the vote and the mean alone |
| `GXV_FARDRAW_KEEP` | 0 | 1 = `GXV_FARDRAW` removes nothing |
| `GXV_HR_PLANTMOVE` | perf | (minor change) far resting flower-group members move every second turn, their clock replayed |
| `GXV_SHADERPACK` / `GXV_SHADERPACK_SEED` | 1 / 1 | The RAM shader pack (`stages.pack`, one read at start-up) answers vitaGL's compiled-shader lookups; with no pack on the card the package's `app0:shadercache/<key>/stages.pack` is used. The package's pack must be built from the same seed it ships with (`tools/vita_shader_pack.cpp`) |
| `GXV_RUNG_RSORDER` / `GXV_RUNG_PREMULTI` / `GXV_RUNG_RSFREE` | 1 | A picture-size change resamples into premade textures first, has one premade texture per resampled texture, and never resamples through a pooled object (no GPU wait mid-change) |
| `GXV_STAGEWARM_REBUILD` | 1 | A warm-up queue made before its shaders were registered (the start-up menu list) is made again |
| `GXV_EFBSWAP2` | 1 | The shadow-alpha and indirect screen captures without an EFB scene split (r110; exact) |
| `GXV_FLUSH_PREFETCH` | 1 | Prefetch in the drawn turn's flushes (r110) |

Also back on from 2.2 (r108; 2.2.1 ran the 2.1.1 code): the stage warm-up hold (`GXV_STAGEWARM_HOLD_MS` 5000 and the
`GXV_STAGEWARM_*` family), the prebuilt picture sizes (`GXV_RUNG_PREBUILD`, `GXV_RUNG_SKIPRS`, both 1) and `GXV_AUTOQ_FAST60` (1).

**Available, off by default** (in the source for console A/B; set `1`, or `2` to verify first):

| Area | Switches |
| --- | --- |
| Front end (core 2) | `GXV_DL_VARIANTS` (8; 24 makes fur layers cache hits), `GXV_RETAINED`, `GXV_DIRECT_J3D`, `GXV_FE_PARALLEL` (vertex decode on core 3), `GXV_TEX_SWIZZLE`, `GXV_FE_CENSUS`, `GXV_STATIC_INST` (instanced plants in one draw) |
| Shaders (new texts: the pack needs a refill) | `GXV_TEVIN_CANON`, `GXV_FS_FINCLAMP`, `GXV_FS_ADEAD`, `GXV_FS_PROJ`, `GXV_IND_PRECOMP` (minor change) |
| GPU scenes and vertices | `GXV_INDCAP_SKIP`, `PETARI_BLOOM_SKIP`, `GXV_LA88_MIPS`, `GXV_SHADOWFETCH` (needs vitaGL vp24; minor change at shadow edges), `GXV_SHADOW_STENCIL` (pass24; exact on the host, default 0 until the console A/B: the shadow volumes are counted in the EFB's stencil and the silhouette fill drawn where it is not 0, so the whole-EFB alpha capture and its EFB scene split are left out; 2 = analyse and count only), `GXV_STATICCULL_PAL`, `GXV_DYNCULL`, `GXV_DLVCACHE`; half-rate (minor changes): `GXV_INDCAP_HALFRATE`, `PETARI_BLOOM_HALFRATE`, `PETARI_SHADOWTEX_HALFRATE` |
| Game thread | `GXV_PAR_PTCL` (+ `GXV_PAR_PTCL_OVERLAP`, already 1), `GXV_PTCL_LOOKPAR`, `GXV_JPA_LOOK_PURE`, `GXV_PAR_ANIM_CB2`, `GXV_PAR_LATE=2`, `GXV_PAR_PLANT`, `GXV_LIGHT_DEDUP`, `GXV_OC_LIGHTFIND`, `GXV_OC_CLIPFAST`, `GXV_ALOD` (minor change: far actors' update every second turn) |
| Pacing and picture | `GXV_PACE23`, `GXV_PACE60`, `GXV_UPSCALE` (`3` = Performance only), `GXV_UPSCALE_NEAR` |
| Boss fights (minor changes) | `PETARI_BOSS_PTCL`, `PETARI_BOSS_PTCL_GROW`, `PETARI_BOSS_HAZE`, `PETARI_BOSS_PSHADOW` |

Each one's exact behaviour is in the comment where entry.cpp sets it.

## What's In Version 1.0

Everything below is in the source of this release; figures are labelled
with where they were measured. "ARM harness" figures are instruction counts from running the
Vita build's ARM code under QEMU with a fixed input script (Comet Observatory, frames 8200-8500),
not console timings.

### Front end (the "player" thread)

- **State lists.** Material display lists that only set state are parsed once into host-order
  operations and replayed while their memory is unchanged. Plain BP writes are kept as runs and
  replayed with one compare each; the table uses open addressing (no division). A list whose
  memory was rewritten with the same bytes (J3D rewrites its materials every picture) is
  recognised by a kept copy instead of a hash (`GXV_SLBYTES`). `GXV_STATELIST=2` verified
  0 mismatches in 458,752 replays (Comet Observatory) and in emulator runs.
- **Resolution cache** (`GXV_RSCACHE`): a hash of exactly the registers the shader keys read,
  kept up to date by the register writers, maps to the shader ids through a memo (4-way, 2,048
  sets; `GXV_KEYMEMO_WAYS`, 1 = direct-mapped; the first version had 1,024 direct-mapped entries and
  missed 7.4% of its lookups in the Comet Observatory, 4.3% in Good Egg, now 0.01% and 0.03% over a
  whole desktop run); render state, texture bindings and uniform blocks are rebuilt only from what
  they depend on.
- **Register no-op shadows** (`GXV_REGSHADOW`) for TEV colours and CP vertex formats, and a
  **texture binding memo** (`GXV_TEXMEMO`).
- **Bigger front caches:** shader registry 64 -> 1,024 slots, texture cache 128 -> 1,024, program
  front 64 -> 1,024 with a multiplicative hash; stage-effect tables found by hash; layout
  pane-name compares settle on the first character; `getMaterialAnm` skips the region scan for a
  null pointer.
- **Front-end split** (`GXV_SPLIT`, on by default on the Vita): uniform blocks, draw records and
  the CPU transform of small primitives are finished on a second thread (on the back end's core,
  one priority step above it). At a frame's end the player takes over whatever is left rather
  than waiting. `GXV_SPLIT=2` compares every frame with the single-thread path; a jitter mode
  and a ThreadSanitizer host test cover the hand-over.
- **Results (ARM harness, Comet Observatory):** the BP runs and table changes took the front end
  from 5.54 to 5.20 million instructions per picture; the resolution cache, shadows, memo and
  byte compares then took it from 5.26 to 4.47 million (measured with the harness clock held for
  the front end, `PETARI_VCLOCK_FE=1`, so both runs play the same frames). Every verify mode
  reported 0 mismatches.

### Game thread and build

- **ThinLTO for the game code:** the 1,834 decompiled units as bitcode, linked into one object
  with `--lto-O2`. Game thread -12 % in the festival plaza (ARM harness, 2.540 -> 2.234 million
  instructions per turn).
- The renderer is built at `-O3` (-3 % front-end instructions).
- Helper threads (audio, input, clocks) moved off the game thread's core 0 to cores 1-2
  (`GXV_HELPER_CORES=0` restores the old placement).

### Back end and GPU

- **Fewer GPU scenes per picture.** Every EFB copy used to end a GXM scene (store, then reload).
  A per-frame depth plan (`GXV_DEPTHPLAN`), swapping the EFB colour buffer instead of copying it
  (`GXV_EFBSWAP`), late direct passes (`GXV_PASSDIRECT2`) and a hoisted corner copy
  (`GXV_PASSHOIST`, only on whole render pixels) cut the number of scenes. The desktop build's
  in-process verifier (`GXV_PASSVERIFY`) checks each change frame by frame. `GXV_EFBSWAP2` extends
  the swap to the two whole-screen captures every game picture makes with a format conversion (the
  shadow-volume / silhouette alpha capture, A8, and the indirect-effect capture, RGB565) when the
  frame's shaders read only channels the conversion leaves unchanged; a later frame that reads
  another channel gets the buffer converted first. Two scenes fewer per picture
  (`tools/test_vgx_efbswap2_gl.sh`).
- Reduced-size additive effects (`GXV_FXHALF`) are in the source but **off** by default. Half-size blur passes (`GXV_PASSHALF`)
  are on for the bloom chain only (`GXV_PASSHALF=2`, the default since gpu960; `0` = full size, `1` = every blur pass).
- **Asynchronous shaders** (`GXV_ASYNC_SHADERS`, default **off** since 2.1: the r101 console A/B showed cached links waiting behind the
  worker's compile lock; `1` turns it on, `0` = the blocking behaviour, exactly). A draw whose program is not
  linked and whose shaders are in neither the card's cache nor the package's seed does not compile on the render thread: the pair goes to one worker
  thread (`platform/vgx/src/vgx_async_shaders.h`; cores 1-2 at the lowest priority, never the fourth (system) core: hitch33 item 11 refuses to run the
  worker if that core is in its mask; an earlier core-3 worker powered a console off) and the draw is
  skipped, as a draw of a program that failed to link always was, until the worker has written vitaGL's cache files (`vglCompileShaderPairToCache`,
  `tools/vitagl/patches/0020`; no GL object, no GXM call off the render thread). The program then links with a file read. Never skipped: the characters'
  draws (the HD pack's list), the HUD and every draw without depth test, draws into textures, opaque cached geometry (the map). A skipped draw goes on to
  the blocking path after `GXV_ASYNC_SHADERS_MAXWAIT_MS` (15,000). `GXV_ASYNC_SMALL_VERTS=<n>` lets opaque cached draws of at most n vertices wait too.
  The basic log gets `async shaders: on, worker ...` once and an `async-shaders-5s:` line when the worker or a skipped draw had work in the window.
  Host tests: `tools/test_vgx_async_shaders.sh`.
  The worker compiles only while the C heap has `GXV_ASYNC_SHADERS_HEAP_MIB` (8) free, and (asyncsh31) every vitaGL allocation it makes comes from newlib's
  heap only (`vita/vgx-game/alloc_wrap.cpp`, link wrappers of vglMalloc / vglCalloc / vglMemalign / vglRealloc; `platform/vgx/src/vgx_worker_alloc.h`): a block the
  heap cannot give fails the job over to the render thread instead of reaching vitaGL's unlocked pools. Host test: `tools/test_vgx_worker_alloc.sh`.
- **Ubershader census** (`GXV_UBERSHADER`, default **0**; asyncsh31, stage 1 of `reports/asyncsh31.md`): `1` = count only, nothing is drawn differently. One
  `first-use: ubershader census:` line per stage left: the draws in play whose program needed the compiler, by whether the fragment ubershader
  (`platform/vgx/src/vgx_ubershader.{h,cpp}`: one program per varying/sampler interface that reads the key's TEV configuration from `u_ucfg`) would have drawn
  them meanwhile, and the compiles that would still block. Host proof: `tools/test_vgx_ubershader_gl.sh` (ubershader against each key's own text on Mesa).
- Half precision (fp16) fragment shaders (`GXV_FS_HALF`, **off** by default). `1`: only the shaders
  `FsHalfAnalyse` proves to differ from the float shader by at most one 8-bit level (a forward error
  analysis of the TEV stages: unit-range inputs, a half rounding after every operation; no indirect
  stages, fog, compare-mode stages, wrapped final values or registers outside 0..255); their colour
  variables and the `u_tev` array are `half`, texture coordinates and the alpha test stay float.
  `3`: the same with a bound of half a level. `2`: every shader through vitaGL patch 0012 (A/B only).
  Host test: `tools/test_vgx_fshalf.sh`. Turning it on changes the text of the eligible shaders, so the
  shipped shader seed has to be regenerated.
- **Video memory:** render targets are owned and bounded explicitly; idle pooled framebuffers are
  deleted after 60 presents (`GXV_POOL_IDLE`); textures are detached from pooled framebuffers
  before deletion (`GXV_DETACH_DELETE`), so vitaGL really frees them; no new EFB buffer or effect
  pass below 6 MiB free.
- **Shader failures recover:** a shader that does not compile, or a program that does not link,
  is deleted and retried after 60, 120 and 240 frames instead of holding one of vitaGL's 1,024
  program slots for good (`GXV_GL_RETRY`).

### Automatic picture quality

- **Dynamic resolution** (`GXV_AUTOQ`, on by default on the Vita): the back end's render size
  follows the ladder above. A watcher thread times each scene on the GPU (vitaGL `GPU_TIMERS`), so
  the controller can tell a GPU limit from a CPU limit. A change is applied between frames: the
  EFB and every render-target texture are resampled to the new size and keep their pictures.
- **Anti-aliasing rungs:** at 960x544, with GPU time and video memory to spare, the EFB alone is
  multisampled 2x or 4x (vitaGL `FBO_MSAA`); the resolved picture is what copies read.
- **Sharpened present:** a smaller render is upscaled with a light unsharp mask (`GXV_SHARPEN`).
- **Calm rules** (`GXV_AUTOQ_CALM=1`, from the first console runs): the first console log showed
  24 changes in 7 minutes, each freezing the picture 100-270 ms (5.7 s of hitches in all), and an
  Observatory that oscillated between sizes. Now a step up must fit 70 % of the frame budget
  across a whole stretch of room and waits for a quiet moment (the pause menu, or a fade or wipe
  at least 90 % closed); without one, only after 120 s. Steps down need 1.5 s of a saturated GPU
  and go only as far as the load says; blocked rungs wait 60 s, doubling to 480 s. Each galaxy
  remembers its rung, applied during the load. On the host model of a console-like Observatory
  over 300 s: the old rules made 19 changes (2.67 s frozen), the calm rules 5, one of them in play;
  on a scene that alternates between 60 and 30 fps, 0 changes in play. The second console run
  (before the last round of rules) made 11 changes in 9 minutes.
- Video-memory gates on every step up (16 MiB margin, 32 MiB above 640x456), with an immediate
  drop to 640x456 below 12 MiB.

### HD textures (optional)

- 94 character and item textures (Mario and his forms, Luigi, Peach, Rosalina, Lumas, Toads,
  Bowser, Bowser Jr., Power Stars, launch and sling stars, power-ups) at 2x, made from the
  player's own game files with Real-ESRGAN (`realesr-general-x4v3`) and stored as DXT1/DXT5 with
  full mip chains: 4.5 MiB on the card. Built by [tools/hdtex](../tools/hdtex/README.md); never
  shipped.
- At run time a guest texture is hashed only on upload, and only when its format and size occur in
  the pack. Replaced textures keep the original's guest-visible size and sample their second
  level (the original's size) wherever they are not magnified. The pack is read whole at start-up
  (`GXV_HDTEX_PRELOAD`, 8 MiB), so no first use during play waits on the card.
- The builder pads borders by wrap-around only for textures that really tile, and a fidelity pass
  pulls the HD level back to the original wherever they differ by more than 4/255; the border
  check flags 0 of 94 textures (largest bias 3.6/255).

### Shader cache

- **Compiled shaders ship with the game.** The package carries a seed of 1,131 compiled shaders for the
  vitaGL in use (`shadercache/` in the VPK, copied to the card's cache at the first start). They are the
  port's own generated shaders, compiled with the Vita's shader compiler; they contain no game data.
  - 961 came from a console's own cache after tonight's play tests; 170 more come from a sweep of 100 galaxy and
    scenario entries on the desktop build (scripted play: triple jumps, spins, long jumps, Star Bits, pauses),
    compiled in Vita3K, whose output is byte-identical to the console's for the 961 both have.
  - Why it matters: on the console a shader compiled in play costs 200-400 ms (two of them took 846 ms in Good Egg
    Galaxy); from the cache it is a load of a few milliseconds.
  - The warm-up list (`shadercache/vgx_shaderlist.bin`, the programs linked behind the title) stays at the console's
    844 programs: listing all of the sweep's 1,012 would come close to vitaGL's 1,024-program table. The rest are
    linked when first drawn, from the cache.
  - The per-galaxy list (`shadercache/vgx_stagewarm.bin`, same format as the card's `ux0:data/smg/shadercache/vgx_stagewarm.bin`)
    is read from the package too, only when the package holds the seed folder of this build's key; the card's records
    win, the others are added and written to the card's file at the next quiet moment (`GXV_STAGEWARM_PKG`, default 1).
    While a galaxy loads, its programs may take up to `GXV_STAGEWARM_COMPILE_MS` (default 1500) ms beyond the usual slices.
- **The vertex-fog varying has a fixed register (2.3, `GXV_FOG_BIND`, default 2).** Before 2.3 `v_fog` had no semantic binding,
  so vitaGL gave it the first free TEXCOORD of whichever shader met it first in that run; vertex and fragment shaders compiled in
  different runs (card, package, emulator) could disagree, and the fog was lost or a texture coordinate read the fog. Now the
  varying is `v_fogt7` on TEXCOORD7 (`GXV_FOG_SLOT`, free in every fog shader of the 2.2 list), or `v_fogc` on FOG with
  `GXV_FOG_BIND=1` (`GXV_FOG_SELFTEST=1` logs whether the console's compiler takes it); `0` is the old unbound `v_fog`. The new
  name changes only the ~210 fog shader texts, so their old compiled files are never found again (vitaGL's cache is keyed by the
  text), while the cache folder key, every other packaged shader and the warm-up lists stay valid.
- The vitaGL in use (upstream HEAD) keeps its cache in `v3`; the port's folder, the package's
  compiled-shader seed and the shader RAM pack follow it (`GXV_VGL_CACHE_DIR`).
- **Caches stay valid across updates:** an older cache layout is moved in place, in whole folders, before the graphics library starts.
### Controls and settings

- **Settings panel:** the pause menu's camera zoom and rear-touch setting are drawn as a panel in
  the game's own window style, message font and button pictures, in seven languages, with the
  game's menu sounds (`platform/src/port/settings_panel*.cpp`). The layout code is shared with an
  offline preview tool (`tools/settings_panel_preview/`).
- **Rear touch aiming** adds up slow slides below the pad's noise step, so a careful slide moves
  the pointer (before, slower than about 90 units a second stood still). Off by default; Triangle
  in the pause menu turns it on.

### From the Mario Strikers Charged port

- `DetachFromPool` skips the framebuffer in use; idle eviction never deletes the bound or in-use
  object.
- A step below today is undone only if the frames stayed about as long.
- vitaGL: uniform pool lifetime and blit flip, allocation recovery that waits for the collector,
  title ID buffer, shader cache and shader/program robustness, shader source length.

### vitaGL

Upstream vitaGL at `76f43e6` plus the patches and options in [tools/vitagl](../tools/vitagl/README.md):
`DEPTH_HINT` (per-scene depth load/store), `UNIFORM_PINGPONG` (two uniform arenas, no GPU drain at
a rollover), `ALIGNED_POOL`, `GPU_TIMERS`, `FBO_MSAA`, `DEPTH_SAMPLE`, `MASK_SKIP`, `ANISO_SWITCH`
(off unless asked for).

### Console test of the 1.0 code

A scripted 150 s route (walking, turning, jumps, triple jumps, spins, camera turns and two pauses), driven remotely on
a PS Vita through vitacompanion. First with the released 1.0 package itself (its basic log: frame rate, hitches over 100 ms
and picture size every 5 s; rear touch on, zoom 1.5×), then with the logging build of the 1.0 source for the A/B below:

| Scene (released 1.0 package) | Shown frame rate, 5 s windows | Hitches over 100 ms in play | Picture size |
| --- | --- | --- | --- |
| Good Egg Galaxy | 50.6 fps average, 40.8 lowest, 56.4 highest | 0 (longest frame 70 ms) | 640×456 throughout |
| Comet Observatory (early game) | 42.6 fps average, 31.5 lowest, 55.3 highest | 0 (longest frame 73 ms) | 640×456 throughout |

| Scene (logging build) | Shown frame rate | Picture-size changes in play |
| --- | --- | --- |
| Good Egg Galaxy | 49.4 fps average, 34.6 lowest 5 s window, 57 highest | 0 |
| Comet Observatory (early game) | 43.3 fps average, 33.1 lowest | 0 |
| Comet Observatory with `GXV_CHARAA=1` | 41.0 fps average, 30.3 lowest; the front end 0.66 ms a frame dearer | 0 |

That A/B is why the character edge smoothing ships off: the Observatory is limited by the front end and draws up to about 190
character draws a frame (the Lumas), and the gain on the picture is modest.
The run also showed what a missing shader costs on the console: two compiles in the middle of Good Egg took 846 ms. The
package's compiled-shader seed and warm-up list are why that should not happen to a player (see Shader cache).

### What has not been measured

Heavy boss fights (the Bowser's Galaxy Reactor finale) could not be reached by script and are unmeasured on the console.

