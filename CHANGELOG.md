# Version 3.2.5 — December 2026

**Water that keeps up with the camera, much smoother swimming at Beach Bowl, no more white glare in Good Egg's glass capsule, and more faults from #56 fixed.** Outside the water, speed is about the same as 3.2.4.

### Water
- **The water no longer trails behind the camera (#60).** In Performance mode at Beach Bowl and Sea Slide, what you saw in and under the water was one picture old, so it seemed to lag when you turned. Everything now moves together.
- **Swimming at Beach Bowl is much smoother.** With the camera under water it runs at 53 to 60 pictures a second instead of 34.
- **Freezeflame's cold water (#61)** takes less work for the graphics chip, and the first dive no longer has to prepare its picture. On our PS Vita it stays at 58 to 60. We could not reproduce the heavy slowdown and freezing from the report, so please tell us if you still see it, and attach `ux0:data/smg/log.txt`.

Swimming at Beach Bowl on a PS Vita (Performance mode, 500 MHz), pictures a second:

| Camera | 3.2.4 | 3.2.5 |
|---|---|---|
| Under water | 34 | 53 to 60 |
| At the surface | 33 | 31 to 36 |

At the surface, the busiest stretch still settles at an even 30.

### Picture
- **No more white glare inside the glass capsule of Good Egg's second star (#43).** In Performance mode the big reflection on the glass sat right in front of the camera. It is back in its place, and so are similar highlights on other glass, ice and crystal. Quality mode never had this fault.
- **The black line down Rosalina's dress is gone (#56).** Her model for middle distances has a slit in the front of the dress. It is drawn closed now.
- **No more smeared colours when you switch to the first-person view.** The zoom effect stretched one line of the picture over the whole screen.
- **The light behind Rosalina at the Gateway tower** no longer goes out when she moves to the edge of the screen (#56). We have not seen this one on a PS Vita yet.
- **Damaged corner on light screens (#56).** We found one more way in which the game could draw into a picture that was still on the display, and closed it.
- **Some repeating textures** ended in a smeared stripe. They repeat correctly now.

### Reliability
- **"Game files not found" now tells you why (#59).** The game uses the first complete copy on any memory card, and says which file is missing, cut short or damaged. If the card stops answering, you see the name of the file instead of a loading screen that never ends.
- **Files are replaced more safely.** On the PS Vita, replacing a file deletes the old one first. If the card failed at that moment twice in a row, both the old and the new save could be lost. The old file now stays until the new one is there.
- **A short hiccup of the buttons or the stick (#36)** is bridged for a moment and no longer pauses the game.
- **Sound:** the sound output opens again cleanly after a pause, the star selection keeps more sound ready while it loads, and Lumas are heard when they take a Star Bit.
- **After the PS button (reported on Reddit).** We looked for a reason why the game could start over when you come back from the LiveArea, and found none in the game. The log now says how long the game was paused and how the last run ended, so please attach it if this happens to you.

### Speed
On a PS Vita at 500 MHz with four cores, average pictures a second (one tour each, the final builds):

| Galaxy | 3.2.4 | 3.2.5 |
|---|---|---|
| Honeyhive | 52.7 | 52.6 |
| Beach Bowl | 46.7 | 45.9 |
| Comet Observatory | 56.0 | 56.2 |
| Freezeflame | 58.1 | 59.4 |
| Good Egg | 58.8 | 59.1 |

The tour stays out of the water. That is the same speed: runs differ by about this much, and Beach Bowl by more (40.5 and 45.9 in two tours of 3.2.5, 40.8 to 48.0 in earlier versions, depending on when the game goes back from 30 to 60). In six more runs at Beach Bowl, 3.2.5 averaged 50.9 with this version's new steps on and 49.4 with them off.

With stock clocks and three cores (set by a test switch on the same Vita; one tour each):

| Galaxy | 3.2.4 | 3.2.5 |
|---|---|---|
| Honeyhive | 49.3 | 48.8 |
| Beach Bowl | 44.6 | 44.5 |
| Comet Observatory | 51.0 | 51.1 |
| Freezeflame | 57.0 | 57.5 |
| Good Egg | 57.8 | 57.7 |

### Tested
On one PS Vita, with the final build: a tour of five galaxies in Performance mode at 500 MHz, a second tour of six stages with glass and water, Good Egg's glass capsule, six runs at Beach Bowl, the screen switched off and on during play, and a Safe Mode start. The tours with stock clocks and in Quality mode, the swimming and the stills of the water were made with the build just before it, which differs only in the glass highlights. Earlier 3.2.5 test builds made 47 more runs. No crash and no changed save in any of them.

**Not tested:** a game between two consoles, a memory card that fails while saving (only simulated on a PC), and the light behind Rosalina at the Gateway tower.

### Unchanged
- Same 5,651-shader `8ab5b3ee` package, saves, settings, `hdtex.pack` and multiplayer version (build id `3.0.0`, protocol 5).

Full release notes: [docs/RELEASE-NOTES-3.2.5.md](docs/RELEASE-NOTES-3.2.5.md) · Engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-325-changes).

---

# Version 3.2.4 — December 2026

**The picture and sound faults from #56, and saves that no longer freeze the game.** Speed is about the same as 3.2.3; on a Vita with stock clocks Beach Bowl is faster (about 39 to 45 pictures a second).

### Picture and sound fixes
- **Lamps, windows and castle lights glow softly again (#56).** In Performance mode their glow was drawn as bright square plates. It is round and soft now. In Quality mode we fixed a cause of small lights blinking while you walk. We tested the Quality part on a computer only.
- **Mario's eyes no longer turn white when you switch to the first-person view (#56).** The original game does this too; we now hide the eyelid that caused it. See-through players in multiplayer (Star Race ghosts) get the same fix. We have not looked at this one on a PS Vita yet, so please tell us how it looks for you.
- **Flower beds stay in view (#56).** In Performance mode far flower and bush beds used to vanish. Now the eight nearest far beds stay in view. They are drawn in a simpler way and do not sway until you come closer.
- **The Bowser emblem on the "life lost" screen is whole again (#56).** Its right half was a smeared band.
- **Damaged pictures in the bottom left corner (#56).** On light, still screens (the opening letter, the galaxy map) the game could start drawing into a picture that was still on the display. It now waits. We could measure this on a PS Vita, but we have not seen the reported fault ourselves, so please tell us if it is gone for you.
- **Pictures from the previous save (#56).** After loading another save, an old picture could flash up in water, haze and scene changes. We found and fixed two ways this could happen, but could not reproduce the report itself.
- **The jingle when you leave a dome (#56).** On our PS Vita a piece of the sound was late both times we left a dome with the old setting. The game now keeps more sound ready while it loads: three exits, none late.

### Reliability
- **Saving no longer freezes the game.** If the memory card is not back yet after sleep or the PS button, the save is tried again for up to 20 seconds. If it still fails, you see the message and can keep playing. Before, the game froze or closed.
- **A movie that cannot be read is tried again** instead of standing still for good. If it still fails, the game goes on without it. We tested the save and movie changes on a computer with made-up card faults, not with a real one.
- **Several values that were never set are set now**, in the same family as the Star Ball bug: Mario next to walls and pipes, a bunny in the air, moving ground, and the Ball Beamer's shadow.
- **The graphics timer recovers.** On stock consoles the timer behind the automatic quality control could stop for the rest of a session.
- **Multiplayer:** the names of games already running nearby (Same Wi-Fi and Nearby) go through the same word filter as all other names.

### Speed
On a PS Vita at 500 MHz with four cores, average pictures a second (three runs of 3.2.3, one run of the final 3.2.4):

| Galaxy | 3.2.3 | 3.2.4 |
|---|---|---|
| Honeyhive | 52.5 (52.5, 52.3, 52.6) | 52.7 |
| Beach Bowl | 45.1 (48.0, 46.5, 40.8) | 46.7 |
| Comet Observatory | 56.2 (55.8, 56.7, 56.1) | 56.0 |
| Freezeflame | 57.9 (57.9, 57.9, 58.1) | 58.1 |
| Good Egg | 59.2 (59.1, 59.7, 58.8) | 58.8 |

That is the same speed: runs differ by about this much.

With stock clocks and three cores (set by a test switch on the same Vita; three runs of 3.2.3, one run of the final 3.2.4):

| Galaxy | 3.2.3 | 3.2.4 |
|---|---|---|
| Honeyhive | 49.4 (49.6, 49.3, 49.3) | 49.3 |
| Beach Bowl | 39.3 (37.8, 39.9, 40.0) | 44.6 |
| Comet Observatory | 51.6 (51.5, 51.7, 51.6) | 51.0 |
| Freezeflame | 57.1 (57.0, 57.0, 57.3) | 57.0 |
| Good Egg | 58.2 (57.8, 58.2, 58.6) | 57.8 |

Beach Bowl was also at 44.5 and 44.8 in two runs of an earlier 3.2.4 test build. The game goes back to 60 there where 3.2.3 stayed at 30. The other galaxies run at the same speed.

**A correction.** Our 3.2.3 notes said Beach Bowl went from 37.57 to 46.04 fps on a stock Vita. The graphics timer had failed during that run, so the figure cannot be relied on. We have withdrawn it.

### Tested
On one PS Vita, with the final build: a tour of five galaxies in Performance mode at 500 MHz, one with stock clocks and three cores, one in Quality mode, standing still at the start of Honeyhive, and a Safe Mode start. An earlier 3.2.4 test build made eight more runs. The switch between two saves, leaving a dome and the galaxy map were tested on earlier 3.2.4 test builds. No crash and no changed save in any of them.

**Not tested:** sleep and wake on the console and a game between two consoles.

### Unchanged
- Same 5,651-shader `8ab5b3ee` package, saves, settings, `hdtex.pack` and multiplayer version (build id `3.0.0`, protocol 5).

Full release notes: [docs/RELEASE-NOTES-3.2.4.md](docs/RELEASE-NOTES-3.2.4.md) · Engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-324-changes).

---

# Version 3.2.3 — December 2026

**Faster on stock Vitas, smoother stage starts, sharper Quality bloom, and graphics & stability fixes.** 3.2.3 fixes Rosalina's white eyes and missing eyelids (#56), fixes Gateway Galaxy's skybox clouds, eliminates display-list stutter spikes on stage entry, enables direct EFB colour-load reuse by default, upgrades `libvitaGL` (`vdeps-323`), and hardens Star Ball, camera, audio, VitaOS, and Safe Mode paths.

### Picture fixes
- **Rosalina's white eyes and missing eyelids fixed (#56):** `automip::Coverage()` no longer scales opaque alpha texels downward when texture coverage exceeds 50%, keeping `Rosetta_eye_Lid` and `Rosetta_eyeball` mips above the game's alpha-test threshold while preserving thin cutout alpha coverage (`tests/automip_coverage_test.cpp`).
- **Gateway Galaxy skybox clouds fixed (#56):** extended the `C183` `BaseCloud` linear sampler fix to `VROrbit.bdl` (`Cloud01k`).
- **Full-resolution Quality bloom (`GXV_PASSHALF=0` in Quality):** Quality mode keeps full-resolution bloom passes at 29.65–30.11 fps across all five test stages (`0` shader compiles, `0` false `[seamless]` hitches).
- **Per-build `q30lock.txt` versioning:** stamps `ux0:data/smg/q30lock.txt` with the build release so upgrades do not inherit old Quality cuts.

### Performance and stutter reduction
- **Stock PS Vita (442 MHz, 3 cores, `core3=0`):** Beach Bowl: figure withdrawn in 3.2.4 (the graphics timer had failed during that run), Comet Observatory `51.96 → 52.56 fps` (`0` hitches), Good Egg `58.06 → 58.63 fps` (`-29%` missed frames, `0` hitches, worst `83–117 → 50.1 ms`), Freezeflame `57.61 → 57.86 fps`.
- **Overclocked PS Vita (500 MHz, 4 cores):** Freezeflame `58.44 → 58.90 fps` (`-29%` missed frames vs 3.2.2), Good Egg `59.65–59.69 fps` (`0` hitches, worst `33.4 ms`), Comet Observatory `57.70–57.77 fps` (`0` hitches, worst `33.4 ms`), Honeyhive `54.46 fps`, Beach Bowl `43.0–48.2 fps` (`0` hitches, worst `50.1 ms`).
- **New defaults:** behind-wipe display-list prewarming (`GXV_PREWARM312=1`) + `3 MiB` disc prefetch (`GXV_IO_PREFETCH_MB=3`), direct EFB colour-load reuse (`GXV_VGL_LOADFROM=1`, ~12,000 loads/tour, `0` fallbacks), `GXV_VGL_UNIHIST=0`, `GXV_GPU_TIMER_PRIO=0xA1`, ARM NEON 16-bit indexed vertex attribute decoding, 3-stage BE prefetch (`GXV_BE_UPF`), zero-allocation opaque/atlas sorts, native-LE `0x5D` particle XF encoding, and `MTXDELTA` dirty bitmasks.

### Graphics library (`vdeps-323`) & stability fixes
- **`libvitaGL` patch `0061` (`vdeps-323`):** persistent `vgl_direct_tex_stale` mask for direct-draw shaders with sampler-unit gaps, `gpu_alloc_mipmaps_ex` GXM transfer sync + CPU fallback D-cache flush, `vglMakeDisplayTexture` VRAM validation + lock-free `vglGetDisplayFlipFailures` counter, `STRICT_DRAW_COMPLIANCE` packed/attr-0 guard, 64-byte aligned `vgl_dcache_flush`, `vglSetAllowKubridgeFlush`, compiler-init failure latch, and `glNamedBufferSubData` bounds checks.
- **Star Ball & camera audit fixes:** fixed stale-pointer UAF risk in `BallGoalDbg` (`GXV_GOAL_LOG=0` default, stage/camera reset), fixed `BallOpener` / `JumpHole` velocity ordering, guarded `Tamakoro` degenerate quats / collinear vectors / non-finite `mMarioPos`, guarded `CameraDirector` `farZ` / target matrices and `FreeCamera` `baseUp`.
- **VitaOS, audio, network & Safe Mode:** PSVshell 444 MHz resume floor, `audio.cpp` DMA drain + 1 s cooldown + 8 ms fade-in + watchdog guard, single bounded 3 s `SfpLock` deadline, `crash.txt` → `crash.prev.txt` rotation, `fd_guard` one-time `lseek` layout self-test, `MP_DIRECT_PORT=24120` on Vita (protocol-compatible with `41100` peers), and 10 new Safe Mode keys (`59` total, hardware-verified).

### Unchanged
- Same 5,651-shader `8ab5b3ee` package (ABI `36a1ddf20df1d2e6`), saves, settings, `hdtex.pack`, and multiplayer (build id `3.0.0`, protocol 5).

Full release notes: [docs/RELEASE-NOTES-3.2.3.md](docs/RELEASE-NOTES-3.2.3.md) · Engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-323-changes).

---

# Version 3.2.2 — December 2026

**The Star Ball fix, all the way down.** 3.2.1 caught the blue screen at the end of the rolling-ball courses; 3.2.2 removes its cause, fixes the frozen picture some players still saw in Rolling Green, and brings two Performance-mode picture fixes from your reports.

### Fixes
- **The Star Ball's real bug is fixed (#54, #55, #57).** When the Star Ball left the ground, on a jump hole or a rail, the game worked out its spin from a value it read after that value had already gone out of scope. On the Wii the old value happened to still be there. On the Vita the compiler reuses that memory, so the spin came out invalid and took the ball, Mario and the camera with it: the blue screen in 3.2, and the frozen picture some players still saw in 3.2.1's Rolling Green (#57). The value now lasts as long as it's needed. On a PS Vita, the Melty Molten ride that reproduced the bug now finishes cleanly even with every 3.2.1 safety check turned off.
- **A second safety net for the Star Ball.** 3.2.2 also checks the ball's own state every frame (its spin, and Mario's pose on it) and resets anything invalid, writing a `hole:` line to the log if it ever has to. 3.2.1's checks stay as well.
- **Toads and other characters keep their full model up close in Performance mode (#56).** Performance mode switched nearby Toads (and the other characters that use the same detail switch, such as penguins and bunnies) to their simpler distant model too early. Characters near Mario now keep the full model; distant ones still use the cheaper one.
- **Lamp and window glows no longer flicker in Performance mode (#56).** To save time, Performance mode thins out particle effects. Small glows, like the lamps in the opening town, could lose sparkles from one moment to the next. Small effects (16 particles or fewer at a time) are no longer thinned sparkle by sparkle: each one is drawn complete or, far away, left out, so a glow you can see stays steady. Big effects (dust, grass, snow) are thinned as before. If the lamps at the start still blink for you, please tell us on #56.

### Unchanged
- The 5,651-shader package, saves, settings, `hdtex.pack` and multiplayer (build id `3.0.0`, protocol 5) are the same as 3.2.1, and so is the speed: on a PS Vita in Performance, the Comet Observatory (the place with the most small effects) runs at 56.6 fps on average with the new rule and with 3.2.1's, and the opening town at 57.3 with both.
- Checked on a PS Vita (500 MHz, four cores): Melty Molten's Through the Meteor Storm with every safety check turned off, in Performance and in Quality, and with the defaults: the ride ends, the Power Star appears and no invalid value appears anywhere; the opening town and the Comet Observatory in Performance with the new particle rule and with 3.2.1's, including screenshots taken at the same moments; and normal tours of the five test stages in Performance and in Quality, in which no safety check was ever needed. Our test shortcut could not reach Rolling Green's exact jump hole, but the log from #57 shows the same failure there.

Still open: Mario's and Rosalina's eyes in close-ups (#56). See [Known Issues](KNOWN-ISSUES.md).

Full release notes: [docs/RELEASE-NOTES-3.2.2.md](docs/RELEASE-NOTES-3.2.2.md) · Engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-322-changes).

---

# Version 3.2.1 — December 2026

**The start-up fix for 3.2, and the fix for the Star Ball blue screen.** If 3.2 closed by itself while starting on your PS Vita, or the screen turned blue at the end of a rolling-ball course, this is the update.

### Fixes
- **3.2 no longer closes at start-up on Vitas with an older `kubridge` plug-in (GitHub #53).** 3.2 asked `kubridge` for a function that only exists from version 0.3.1. On a console with an older `kubridge` loaded (for example one installed by another installer or an older plug-in pack), that request had nowhere to go and the game closed during start-up. 3.2.1 checks first. When `kubridge` can't answer, the game carries on the way 3.0.4 did, without the optional cached-streaming speed-up. A Vita with a current `kubridge` or with none at all behaves as in 3.2.
- **Fixed the blue screen at the end of the Star Ball courses (#54, #55).** When the goal hole pulled the Star Ball to its centre, the ball could end up with an invalid position. Mario rides the ball and the camera follows them, so the camera went invalid too, and only the game's empty blue background was left on screen while the game itself kept running. We reproduced it on a PS Vita at the end of Melty Molten's Through the Meteor Storm. 3.2.1 throws away an invalid hole result and keeps the ball where it was, puts the ball back at its last good position if anything else ever breaks it, and keeps the camera's last good view if it ever comes out invalid. With the fix the ride ends normally and the Power Star appears, in Performance and in Quality mode. If you still see a blue screen, please attach `ux0:data/smg/log.txt` copied before you start the game again (or `log.txt.prev` if you already restarted): 3.2.1 writes `hole:`, `goal:` and `[camguard]` lines at that moment.
- **The log says which version wrote it.** The first line of `ux0:data/smg/log.txt` now reads "release 3.2.1", so a report shows its version at a glance.
- **A failed start keeps its log.** If the game closed during its last start, the next start saves that run's log as `log.crash.txt` before starting a new one. Attach it to your issue.
- **A start-up memory line.** The log notes the free memory at start-up, to help with any future start-up report.
- **PSVshell profiles.** The automatic 500 MHz profile is written only for PSVshellPlus, and never into the original PSVshell's folder.

### Unchanged
- The picture, the speed, the 5,651-shader package, saves, settings, `hdtex.pack` and multiplayer (build id `3.0.0`, protocol 5) are the same as 3.2. The new checks cost a few comparisons per picture.
- Checked on a PS Vita (500 MHz, four cores): the end of Melty Molten's Through the Meteor Storm, with the blue screen reproduced when every new check was turned off and fixed with 3.2.1 as shipped, in Performance and in Quality mode (the ride ends and the Power Star appears); and a normal tour of the five test stages in which no check was ever needed. Earlier 3.2.1 checks: normal start-up, start-up as on a Vita with an older `kubridge`, all five test stages in Performance and Quality on both paths, with no crash and at least 16 MB of memory free on the heaviest stage.

Still open: the Rosalina and lamp light reports (#56). See [Known Issues](KNOWN-ISSUES.md).

Full release notes: [docs/RELEASE-NOTES-3.2.1.md](docs/RELEASE-NOTES-3.2.1.md) · Engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-321-changes).

---

# Version 3.2 — December 2026

**A faster engine, a big lift for stock PS Vitas, and a long list of reliability fixes.** It looks the same as 3.1.4: no shader was changed, and the 5,651-shader package is unchanged. Saves, settings and `hdtex.pack` carry over, and multiplayer still uses build id `3.0.0` (protocol 5), the same as 3.0–3.1.4.

### Measured on a PS Vita (alternating 3.2 / 3.1.4 runs, same route, average fps over every window)
- **Stock (442 MHz, 3 cores, 2 runs each):**
  - Comet Observatory 45.2 → **52.0 fps**, no longer dropping to the steady 30 (3.1.4 dropped in every run).
  - Good Egg 56.5 → **58.1**.
  - Honeyhive and Freezeflame unchanged (53.3, 57.6).
- **Performance (500 MHz, 4 cores, 3 runs each):**
  - Comet Observatory 57.6 → **58.0** (16% fewer missed frames).
  - Good Egg 59.3 → **59.5** (31% fewer).
  - Honeyhive 54.4 → **54.7** (5% fewer).
  - Freezeflame 58.6 → **58.7** (10% fewer).
  - Beach Bowl 44.1 → **48.5** on average; this stage varies a lot from run to run.
- **Quality (30 fps, 2× MSAA, 1 run):** 29.5–30.1 fps in all five stages.
- **Reliability:** 0 crashes, 0 new crash dumps, and 0 shaders compiled in Performance play across 12 tours. Safe Mode boot checked on a console.

### Fixes
- Choosing Play or Restart in Settings soon after launch no longer leaves the crash guard armed, which used to make the next boot run in Safe Mode.
- Fixed a possible null-pointer crash in the display-list cache after a clean-up sweep. It is reproduced and fixed in a 1,500-frame host test.
- Beach Bowl's ocean is sent as one grid again. The command publish step is now `GXV_PUBLISH_STEP_KIB`, default 32 KiB, and the ocean reserves its room before writing.
- After long sleeps, the fast clock re-synchronises and can no longer step backwards.
- Stencil and alpha-to-coverage are reset before full-screen copies and draw-backs.
- Fixed a 10-second online keep-alive stall when the server sent a TLS 1.3 session ticket.
- `GXV_STOCK_SIM=1` now really turns the 4th core off.
- Vita3K's mask guard now also turns off lazy clear and precompiled draws.

### Under the hood
- **Graphics library (vitaGL `vdeps-32`):** GXM state cache, lazy clear, direct-draw fast stream path, precompiled static direct draws (6-frame in-flight tracking, full 16-stream invalidation, bounds check, D-cache flush), `vglUseProgramClean`, sampler-switch skip, a 4-entry constant-attribute program MRU, a uniform history capped at 256 B, and OOM, memory-pool and mipmap guards. The source is published as `tools/vitagl/patches-post/0053`–`0060` (LGPL-3.0-or-later).
- **Renderer and front end:** split render-state tracking, TEV uniform cache, MRU program, packed texture binds, opaque sort, deferred display clear, little-endian XF writes, thread-safe fog memo, texture-matrix bake and matrix-delta checks, a texture memo grown from 256 to 1,024 entries, and a Quality-mode lock-free hand-off ring.
- **Build and runtime:** ThinLTO across `vgx+gx`, a compiler profile recorded on 3.2 under an emulator (21 routes, 19,028 functions), flush-to-zero off the game thread only, a lock-free 64-bit fast clock, condition-variable waiter coalescing, safer seek, stdio-lock and thread-local-storage paths, non-blocking HTTPS polling, and a `vitagl32:` start-up log line.

Full release notes: [docs/RELEASE-NOTES-3.2.md](docs/RELEASE-NOTES-3.2.md) · Engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-32-changes).

---

# Version 3.1.4 — December 2026

**Rolling Green Galaxy / Star Ball & launch-physics bugfix update.** Fixes the Rolling Green Galaxy blue-sky teleport when jumping into the first hole (GitHub #54), along with a codebase-wide audit and fix of similar Star Ball, launcher, Big Bubble, and camera math bugs — with **zero performance or visual quality changes**, keeping the full 5,651-shader Wave 7 FP16 package seed, 21-route ARMv7 PGO profile, and 3.0–3.1.3 multiplayer compatibility (`build id 3.0.0`, protocol 5).

### Fixes
- **Fixed Rolling Green Galaxy blue-sky teleport when jumping into a Star Ball hole (`JumpHole` / `BallOpener`, GitHub #54).** In `MR::bindSpereToCone` (`GeometryBindUtil.cpp`), crossing the cone wall computed the corrected sphere position but never assigned it to `pResult->mPosition`, leaving the output at `(0, 0, 0)` and flinging Mario and the Star Ball thousands of units away into empty blue sky. Also normalized `BindCone::setDirection`, added zero-gravity and dead-host guards in `JumpHole` and `BallOpener`, and stopped stale velocity drift when entering the launch setup state.
- **Fixed Star Ball (`Tamakoro`) null-pointer crash and force-cancel softlock.** Guarded `mTutorial->requestEnd()` when `mTutorial` is null (non-tutorial Star Balls), and restored map collision (`onBind`), `"Bind"` sensor, and clipping if `Tamakoro` is force-cancelled mid-hole.
- **Fixed divide-by-zero / `NaN` launch and Big Bubble traps.** Added the missing `return;` in `OctahedronBezierSurface::calcBezierHandlePoint` (preventing `0/0 -> NaN` on Big Bubbles), guarded `t == 0` in `MR::calcParabolicFunctionParam`, and added safe duration/length guards in `JumpHole`, `DragonHeadFlower`, `SpinDriver`, and `SphereRailDash`.
- **Hardened fixed-point cameras against `NaN` / singular matrices.** Initialized the inverse view matrix before `invert()` in `CameraViewInterpolator`, and switched `CameraFixedPoint` and `CameraFixedThere` to safe `normalizeOrZero` with fallbacks so coincident camera/target vectors cannot poison the camera with `NaN`.

Full engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-314-changes).

---

# Version 3.1.3 — December 2026

**Start-up crash and Safe Mode hotfix for 3.1.2.** Fixes the early start-up crash reported by some players on 3.1.2 (GitHub #53) and makes Launch Guard Safe Mode fall back cleanly to a 3.0.4-safe runtime baseline — with zero performance or visual quality changes on normal boots. Upgrading keeps all saves and settings intact, preserves the full 5,651-shader Wave 7 FP16 package seed and 21-route ARMv7 PGO profile, and stays compatible with 3.0–3.1.2 multiplayer (`build id 3.0.0`, protocol 5).

### Fixes
- **Fixed start-up race during shader-pack preload.** On asynchronous render start (`GXV_RENDER_ASYNC=1`), the render thread could read the shader RAM pack before the main thread finished populating it. The render thread now waits for the acquire flag before reading the pack.
- **Fixed vitaGL memory pool sizing without `kubridge` / in Safe Mode.** When cached vertex streaming is unavailable or disabled (consoles without `kubridge >= 0.3.1` or in Safe Mode), vitaGL now keeps the full 16 MiB circular / 64 MiB main pool instead of running with the tighter 6 MiB / 48 MiB pool, and skips calling `kuPowerGetSysClockFrequency()` when cached streaming is off.
- **Fixed `__aeabi_mem*` wrappers ignoring `GXV_SMALLCOPY=0`.** The ARM RTABI copy/move/set wrappers now stay on their strict 4-byte-aligned scalar path during early C runtime start-up and whenever `GXV_SMALLCOPY=0` (including Safe Mode).
- **Complete Launch Guard Safe Mode.** If a console ever crashes early on boot, Safe Mode now disables all 26 optional 3.1/3.1.2 runtime switches (including async render start, `fasttls`, `envcache`, `perf312`, `shaderpack`, clock requests, and `GXV_VGL_*` switches) and skips the 512 KiB OOM reserve / `new` handler when `GXV_MALLOC_ARENA=0`, leaving newlib's 96 MiB heap untouched while keeping the precompiled `8ab5b3ee` shader cache key active.
- **Flushed early-boot log checkpoints.** Added immediate log flushes around render-thread start and `vglInitWithCustomSizes()` so any start-up failure is never hidden behind the log flusher's 100 ms interval.

Full engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-313-changes).

---

# Version 3.1.2 — December 2026

**The Beach Bowl and crash-fix update.** Less work under the water, a quicker front end, and fixes for a boot crash and the Honey Hive Bee Mushroom crash. Upgrading keeps all saves and settings intact, and online play and multiplayer still work with 3.0–3.1.1 players.

### Smoother play
- **Beach Bowl underwater is lighter.** The ocean is now sent as one grid instead of many separate strips, underwater snow outside the view is skipped, and the drifting underwater snow is drawn in batches. Same picture, less work: about 44 fps on average through the stage (41–48 across runs), up from 41 in 3.1.1, on a PS Vita at 500 MHz with the 4th core unlocked.
- **Fewer Beach Bowl hitches.** Swimming in and out of the water stutters less: about a quarter fewer long frames than 3.1.1 on the same test route.
- **Back to 60 sooner.** When a heavy stretch drops the picture to its smooth, even 30, the game now returns to 60 as soon as the work fits again, instead of waiting out a fixed 20 seconds after one unlucky try. A one-off load spike no longer counts against 60 either.
- **A quicker front end everywhere.** Less repeated work in the drawing pipeline, shared animation results and cheaper effect checks free up time in busy scenes: Comet Observatory 56.6 → 57.7 fps, Good Egg 58.4 → 59.0, Honey Hive 52.1 → 52.8 (its slowest stretch 43 → 46).

### Better picture
- **Same picture, with less memory.** Grey textures are now stored in half the space and look exactly the same. That leaves more video memory free in big scenes.

### Fixes
- **Boot crash fixed.** On some setups the game could close during start-up because a counter used by the fourth-core check sat at an address the Vita does not allow. It is now aligned correctly.
- **Honey Hive Bee Mushroom crash fixed.** Grabbing a Bee Mushroom (and changing into any other Mario or Luigi form) can no longer run past the end of a table sized for the normal body. Lists that are longer than their buffer are now stored in a bigger one instead of being dropped. This is the crash reported in several player issues for Mario and Luigi.
- **Water-copy crash guard.** The cold-water and ripple copy effects now skip themselves if the scene's memory cannot hold them, instead of running out of memory.
- **Safe when memory runs out.** Several allocations that could stop the game with an uncaught error now fail safely and use their fallback.

### Under the hood
- **Less to copy, less to wait for.** Common matrix and light uploads are copied in fixed blocks, the draw queue hands off a busy buffer without waiting, and pipeline stages skip checks that cannot change anything.
- **A newly recorded optimisation profile.** The compiler's profile was recorded again on this version's final code, playing every galaxy in both picture modes, so the hottest paths are laid out and optimised for how the game really runs.
- **Fewer stalls between the cores.** The drawing thread no longer waits on a memory barrier for every cached draw, and data the game thread writes no longer shares cache lines with data the drawing thread reads.
- **Graphics library hardening from Mario Strikers Charged.** Safer handling of empty texture slots, failed render targets and frame cleanup, plus a faster check for unchanged shader settings.
- **Every shader ready from the start.** Every scenario of every galaxy was played on a real PS Vita in both picture modes, along with the domes, Rosalina's library, the Multiplayer menus and the 2-player demo, and every material each stage can draw was compiled ahead of time. The package now holds 5,651 shaders (145 more than 3.1.1), including ones the game used to compile while you played (the library, Quality mode, the port's own start-up shaders), and the stage lists know 22,776 draws to prepare while a stage loads (16,401 before).
- **Online and multiplayer unchanged.** Multiplayer build id `3.0.0` (protocol 5): still compatible with 3.0–3.1.1.

Full engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-312-changes).

---

# Version 3.1.1 — December 2026

**The launch fix and speed update.** Version 3.1 was pulled because it crashed at launch for some players. 3.1.1 is 3.1 with those crashes fixed, a round of hardening, and more speed. Upgrading keeps all saves and settings intact, and online play and multiplayer still work with 3.0–3.1 players.

### Starts reliably
- **Startup crash fixed.** The loading screen's video memory could be freed while its drawing thread was still copying into it. On our test Vita, 5 of 13 cold starts of 3.1 crashed. With the fix, 0 of more than 40 did.
- **No more launch hang on older kubridge.** The crash handler is now off by default, so older kubridge versions can't lock up at launch, and the Vita's own crash reports stay intact. Clock requests are also deferred for every overclock plugin.
- **Safe-start fallback.** If the game crashes early twice in a row, it now starts in a safer mode by itself. Slow first boots no longer count against you.
- **Missing game files are now explained.** If the game files can't be found, the loading screen says so and points you to the install guide instead of failing silently.
- **PS TV and MiniVitaTV pads behave.** A PS TV pad that is still waking up at boot is recognised as a controller, and on MiniVitaTV the built-in pad stays player 1.

### Smoother play
- **Comet Observatory: 55.7 → 57.1 fps.** Measured on a PS Vita at 500 MHz with the 4th core unlocked.
- **Beach Bowl's busiest stretch** gives the renderer about 1 ms less work per frame. That stretch still steps down to a locked, even 30 by design.
- **Steadier 60.** Fixes to the 60/30 pacing logic stop the game from retrying 60 when it can't hold it, and from dropping after a recovered second.
- **Faster behind the scenes.** Settings lookups are cached (each one cost about 2 µs, and the game makes thousands). Vertex unpacking and models that can't change are faster too. All of it is exact: the picture is identical.

### Fixes
- **Safer saves.** Saving your settings never leaves the memory card without the old file: the old one is set aside before the new one goes in. Cache files and stage warm-up files are written the same safe way.
- **More forgiving memory-card reads.** Reads retry briefly on a transient error instead of giving up for the session.
- **Online survives Wi-Fi loss.** Losing Wi-Fi no longer leaves the connection stuck. The game keeps retrying with back-off, network start-up is serialised, and stale connections are dropped after sleep.
- **Multiplayer stays in step.** In a shared session, 3.1.1 consoles use the game's own model swap distances, so two 3.1.1 consoles can't drift apart there.
- **Audio fixes.** No more clicks in some effects, the audio port is released safely, playback is watched after resuming from sleep, and the resampler resets when the sample rate changes.
- **Picture fixes.** Mario's silhouette behind walls is no longer lost, texture filtering is re-applied correctly after filter changes, a skipped render pass no longer upsets the next one, textures can no longer overflow video memory, the title art can't copy the screen while Settings frees it, and a crash in the font glyph cache is gone.

### Under the hood
- **Lost 4th core handled.** If the 4th core is lost mid-game, work pinned to it moves back to the other cores. The engine's hot paths are also tuned further, with a newly recorded optimisation profile.

Full engineering notes: [docs/TECHNICAL.md](docs/TECHNICAL.md#version-311-changes).

---

# Version 3.1 — December 2026

A major graphics, CPU, memory, and visual-fidelity release on top of 3.0.4 — featuring a brand-new **5,506-shader Wave 7 FP16 native PS Vita seed pack (`0` missing shaders, `0` open stage records, `411 ms` RAM preload)**, a freshly recorded **real PS Vita hardware Clang PGO profile**, and **full cross-compatibility with 3.0–3.0.4 multiplayer sessions and online play (`galaxy.psvita.dev`)**. Upgrading keeps all saves and settings intact. **Hardware-verified on a real PS Vita (498 MHz, 4 cores) on 8 December 2026**: tested on 5 benchmark stages while enabling live auto-mipmapping (`260` textures), Catmull-Rom upscaling, scoped 4× AF, `-2/8` LOD bias, and IGN FP32 debanding, with **0 gameplay shader compiles**.

### Wave 7 FP16 Shaders & Visual Quality Upgrades
- **Complete 5,506-shader Wave 7 FP16 fragment shader seed (`8ab5b3ee`, `ABI=36a1ddf20df1d2e6`):** Rebuilt `libvitaGL.a` (`0046`–`0050`) with FP16 fragment compilation (`compiler_fastprecision=1` on fragment shaders only; vertex shaders remain strictly FP32), scoped anisotropic filtering, uniform ping-pong ring, and lazy `SceShaccCg` initialization. Harvested on real PS Vita hardware across all 46/46 tour stages, bosses, underwater/shell sequences, final stages, menus, Perf 60 + Quality 30 helpers, and all 7 power-up suits — passing `refill_pack.py --closure require` with **5,506/5,506 shaders (`16,401` stage records, `0` open, `0` missing)**.
- **Sharper, cleaner visuals at higher FPS:** Enabled live auto-mipmapping (`GXV_AUTOMIP=1`, `GXV_AUTOMIP_ALPHA=1` — 260 textures auto-mipmapped), full Catmull-Rom upscaler (`GXV_UPSCALE_LITE=0`), opaque-scoped 4× anisotropic filtering (`GXV_VGL_ANISO_SCOPE=1`), `-2/8` LOD bias, and interleaved gradient noise FP32 debanding — while cutting GPU frame times **14%–50%** on heavy stages (`HeavenlyBeachGalaxy` GPU `28.3–33.2 ms` → `20.0–24.2 ms`; its busiest stretch steps down to a locked, even 30 FPS by design; `IceVolcanoGalaxy` locked **`58.5–59.9 fps`** while keeping full background quality at `960×544`).

### Real-Hardware PGO, Engine, CPU & Memory Speed-Ups
- **Fresh real-PS-Vita Clang IR PGO profile (`tools/pgo/smg.profdata.gz`):** Recorded directly on retail PS Vita hardware across 6 gameplay routes (**13,253 hot functions**, **4.54 billion real-Vita execution counts**, **99.0% game-side match with 0 mismatches**), paired with ThinLTO and `order.ld` hot-section packing.
- **Lock-free 3-owner segregated slab allocator (`vita_rend_arena.cpp`, `GXV_MALLOC_ARENA=1`) & full-size NEON `smallcopy` (`GXV_SMALLCOPY=1`):** Carves a 10 MiB (`4+3+3 MiB`) lock-free slab inside newlib's `"SceLibc"` heap (`VITA_CHEAP_MIB=94`) so `vitaGL` `VGL_MEM_EXTERNAL` and `sceGxmMapMemory` cover every arena pointer natively, with owner-local bypass guards around `vitaGL`/`shark`/stdio, higher-class split tail reclamation, and integer-safe ARM RTABI `__aeabi_mem*` wrappers (`0` VFP/NEON clobbers).
- **Wave F PGO-driven renderer optimizations:** Scalar first-word fast-reject in `SameWords()` + 64-byte 4× NEON `CopyWords()` (`vgx_common.h`), zero-dead-store `DrawRecUninit` construction saving 140 bytes of wasted stores per draw record (`vgx_cmd.h` / `vgx_draw.cpp`), bit-exact ARMv7 NEON 4×4 `EncodeDxt1` (`vgx_texdecode.cpp`), and cache-friendly interleaved `Welder::Bucket` vertex deduplication (`vgx_dlcache.cpp`).
- **Fast Vita clocks, native short sleeps & faster loading:** Replaced slow Vita `steady_clock::now()` and quantized sleeps with `port::SteadyNow()` / `port::NapUs()`, native `SceKernel` alarm semaphore waits, and fast `gettimeofday()`, cutting stage-load CPU work **14%–20%**, boot disc probes **80%** (`97` → `19`), stage disc probes **89%–100%** (`46–57` → `0–6`), and Honeyhive visible frame holds **32%** (`81` → `55`).

### Bug Fixes & Hardening
- **Issue `#50` Freezeflame cold-water 1 FPS lag fixed:** Batched `MarioActor::drawColdWaterDamage()` and `drawRasterScroll()` into single-EFB-copy fast paths instead of 115+ per-frame EFB copies.
- **Boot & crash-handler fixes:** Fixed `WPADSetConnectCallback` synchronous invocation before `WPadHolder` init (`wpad.cpp`), fixed `CrashExceptionHandler` recursive exit loop (`__real_sceKernelExitProcess(1)` + ASLR `self=0x...`), restored reliable 4 ms Core 3 spin probe (`core_layout.h`), fixed `%zu` Vita printf specifiers (backed by `tools/check_printf_args.py`), and fixed Bee Mushroom `DisplayListMaker` material-table safety.

---

# Version 3.0.4 — December 2026

A focused performance, controls, stability, and online-reliability update on top of 3.0.3 — **100% compatible with the shipped 5,401-shader Wave 6 seed pack and fully cross-compatible with 3.0–3.0.3 multiplayer sessions and online play (`galaxy.psvita.dev`)**. Upgrading keeps all saves, settings, and your compiled shader cache intact.

### Galaxy Map Touch Fix & Vita Hardware Controls
- **Fixed touching planets on the Galaxy Maps selecting the previously hovered planet:** Split pointer drag-hold into active gameplay grab/blow mechanics (Sling Pods, Pull Stars, Spider Webs, Bubble Breeze) vs. 3D dome/file-select globes (`SphereSelector`) so touching a planet on a dome map or 2D galaxy map never triggers **A** before the pointer hover updates to the tapped planet, while dragging across the globe still spins it smoothly. Also synchronized touch-drag and map/menu tap confirmation to game frames (`port_game_frames()`) so even ultra-fast taps at 30 or 60 FPS always select the planet you touched.
- **Japanese / Asian PS Vita `Circle = Enter` in Settings:** The built-in Settings menu now queries `SCE_SYSTEM_PARAM_ID_ENTER_BUTTON` and swaps Cross/Circle confirm/back behavior and on-screen hints on Circle-enter consoles without affecting Super Mario Galaxy gameplay controls.
- **DS3 / DS4 hardware rumble & `ds34vita` L2/R2 mirroring:** Wired `WPADControlMotor` vibration to `sceCtrlSetActuator` on paired DualShock 3 / DualShock 4 controllers (PS TV and handheld `ds34vita`, stopping cleanly on disconnect/resume/exit) and mirrored L2/R2 from a paired external DS3/DS4 when handheld port 0 is active.
- **Non-destructive PSVshellPlus auto-profile:** When PSVshellPlus is already installed without an existing `SMGV00001` profile, writes a 500/222/222/166 MHz profile automatically (never overwriting any existing custom user profile; kill-switch `GXV_PSVSHELL_AUTO=0`).

### Engine, Audio, CPU & `vitaGL` Speed-Ups (Wave 6 Shader-Compatible)
- **Fast `__emutls_get_address` TLS lookup (`fast_tls.c`):** Extended TPIDRURO fast TLS beyond `__getreent` and `pte_osTlsGetValue` to cover libgcc's `__emutls_get_address` directly, with atomic acquire/release publication, 10-slot linearity verification, bit-31 ASLR key safety, and 3-probe boot self-verification.
- **PGO hot-function link ordering + unwind-table stripping:** Added `-ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables` across game, ThinLTO (`-mllvm -function-sections`), runtime, and net libraries, plus `tools/pgo/gen_section_order.py` (`-Wl,--section-ordering-file=order.ld`) to pack the hottest PGO functions at the front of `.text` for better Cortex-A9 L1I/L2 locality.
- **ARM NEON stereo audio resampler & peak meter (`-O3` hot audio/disc TUs):** Vectorized 32→48 kHz 4-point Catmull-Rom resampling (`float32x4_t`, branchless contiguous window, zero per-sample `push_back`), NEON L/R swap (`vrev32q_s16`), `memcpy` ring pushes, and NEON peak scanning (`vmaxq_s16`) in `vita/runtime/audio.cpp`, and upgraded hot audio/input/DVD units to `-O3 -fno-math-errno`.
- **Native `SceKernelLwCondWork` for sub-ms Vita waits (`vita_lwcond.h`):** Replaced millisecond-quantized pthread-embedded `std::condition_variable::wait_for` on the audio AI clock (`ai_dsp.cpp`, lowering Vita floor from 1 ms to 250 µs), front-end two-core worker (`vgx_twocore_impl.h`), and render queue (`vgx_galaxy.cpp`) with native microsecond `SceKernelLwMutexWork` / `SceKernelLwCondWork`.
- **Surgical `libvitaGL.a` safety & speed upgrades (`0045-vp35-304-safety-stream-texsub.patch`, zero shader changes):** Added `sceGxmSetVertexStream` deduplication in `GXM_STATE_CACHE`, skipped redundant uncached-VRAM readback on full-surface single-level `glTexSubImage2D`, added `sceGxmTransferFinish()` before non-reserved compressed mip `vgl_realloc`, added wrap-around bounds + fallback in `vgl_memcpy` DMA, and guarded null FBO `data`/`tex` in `_glReadPixels_gpu` and `glBlitNamedFramebuffer`.

### Stability, Recovery & Online / Server Reliability
- **TLS 1.3 `NewSessionTicket` keep-alive fix + DNS IPv4 cache + 4 backup Sectigo/USERTrust root CAs (`np_https`):** Drains up to 4 post-handshake TLS 1.3 session tickets instead of dropping keep-alive connections on every request, raises keep-alive reuse to 30 s, adds a 5-minute DNS cache (dropped on connect failure), sets `SO_RCVBUF = 64 KiB`, adds SMP acquire/release barriers and `-fno-short-enums` compile-time guards, relaxes clock floor to 180 days, and appends Cloudflare's 4 backup Sectigo/USERTrust roots (`8 -> 12` CAs).
- **TURN `438 Stale Nonce` race fix + `TK_REFRESH` retry + Google STUN fallback:** Added `nonceGen` generation tracking for concurrent TURN transactions, rescheduled `refreshAt_` on transient `TK_REFRESH` failures instead of dropping relays at ~5 min, cleared per-kind `permBusy`/`bindBusy` flags on errors, and added automatic `stun.l.google.com:19302` / `stun1.l.google.com:19302` fallback when default Cloudflare STUN fails.
- **Cloudflare Worker (`galaxy.psvita.dev`) improvements:** Fixed `over.hard`/`over.soft` self-healing so only valid non-auth/non-429 probes clear overload state and `retryAfterSec` is reported live in JSON; clamped `turn.js` `bumpCounter` SQL rollbacks at `>= 0`; added live online counts to `/v1/public/times` and a CSP-safe activity badge to `/times`.
- **Crash recovery & sleep/resume hardening:** Added Boot-to-Title Launch Guard (`launch_guard.h`, clears after 300 presented frames or clean exit), two-strike `SceShaccCg` crash sentinel (`shader_sentinel.h`, zero disk I/O on shader cache hits), `hdtex.pack` automatic reopen after sleep/resume (`vgx_hdtex.cpp`), `__wrap_remove` directory support (`fd_guard.cpp`), 64 KiB `galaxy_power` callback stack, and `.balign 4` alignment on `MeasureArmMHz()` loops.

---

# Version 3.0.3 — December 2026

A comprehensive gameplay, controls, rendering, and multiplayer polish release on top of 3.0.2 — **fully cross-compatible with 3.0, 3.0.1, and 3.0.2 multiplayer sessions and online play (`galaxy.psvita.dev`)**. Upgrading keeps all saves, settings, and your 5,401-shader cache intact. **Hardware-verified on a real PS Vita (498 MHz, 4 cores) on 1 December 2026** (fresh-cache 5,401-shader Wave 6 RAM preload in **421 ms** with **0** cold shader compiles and **0 ms** hold, Title **59.9–60.0 fps**, Performance 60 native `960×544` across Ghostly Galaxy **56.7–59.1 fps**, Bowser Jr.'s Airship Armada **59.9–60.0 fps**, Bowser's Star Reactor **59.3–60.0 fps**, solid AstroDome interior, live Hold-Cross dialogue & Multiplayer menu checks, **4/4** saves/settings unchanged, and **0** crashes).

### Gameplay, Controls & Rendering Fixes
- **Haunted Mansion & large interior see-through fix (#49):** Performance mode's `pb_lod` distance tightening (`LodCtrl`) and `ZoomCullJudge` (`ClippingActorHolder`) now protect solid and large interior rooms (`TeresaRoomPlanet` in *Luigi and the Haunted Mansion*, `AstroDome`, and giant/unmeasured sentinel rooms) whenever Mario or the camera is inside or nearby, while preserving full 60 fps distant-planet LOD speedup.
- **Holding Cross no longer freezes or cuts off dialogue (#48):** On Vita, silent unrendered fast-forward cutscene skipping (`GXV_SKIP_FASTFORWARD`) now defaults to **off** (opt-in via `env.txt`), so holding **Cross** in Rosalina's opening scene and NPC dialogues uses Super Mario Galaxy's native 3× text speed instead of freezing/muting dialogue. Interactive pointer tutorials (Toad's Sling Pod lesson) are also guarded from skip capture, while movies and galaxy fly-in intros keep native hold-Cross skipping.
- **Rear touchpad outer left/right aiming & front-touch Sling Pod / Pull Star drag-hold (#47):** The rear touchpad's outer left/right grip bands are now soft grip zones — resting/shifting palms stay ignored while a deliberate straight slide unlocks full-width aiming with zero pointer jump, with active-rect scaling for PS Vita 2000 Slim (`Aa`/`Disp`). Front touchscreen dragging in Sling Pod, Pull Star, and Bubble Pointer sequences now holds **A** continuously across full-screen drags (including dragging from empty space onto a target and when *Tap to Jump* is Off), and holding `>= 0.20 s` before dragging keeps **A** held in regular play.
- **Camera stuck zoomed-in fix (Bowser Jr. Airship Armada, Bowser battles & curved planets):** Added convex-sphere / sloped-deck horizon pitch escape in Free Camera collision pull-in (strictly excluding vertical walls), smooth pull release on chunk transitions, instant **△** zoom-rescue when pinned close, expanded Free Camera yield list for scripted/boss/rail/moving-ship cameras (`KoopaJrShipLv1Galaxy`, Tripod Boss, rail/cylinder cameras), dedicated pre-event pose preservation across `startEvent()`/`endEvent()`, and fixed Free Camera neutral re-anchoring and binder brake clamping.

### Multiplayer & Online Improvements
- **Multiplayer Star Bits preserved on return to Comet Observatory:** Hooked `MR::addStockedStarPiece()` into `MpStarBits` with a Guest banking grace floor, pending-result double-count elimination across Host/Guest skip orders, mid-banking host-migration preservation, post-banking snapshot refresh, and final Bowser move-order banking so banked Star Bits never reset to 0 or double-count.
- **Multiplayer disconnect error clears cleanly without relaunching:** `MpCore::uiLeave()` now clears latched errors in all phases, `MpGather` recovers cleanly from `FAILED`/`LEAVING`/`RECONNECTING`, `MpMenuSequence`/`MpMenuGather` flush latched errors and pending end-of-session notifications after IME keyboard close, sticky `"Reconnecting..."` toasts auto-clear when leaving reconnect phases, `SysInfoWindow` MP error/OK dialogs dismiss with **either Cross or Circle**, and `GameScene` keeps MP return-to-title progression alive without stranding.
- **Native Multiplayer online activity counter:** The Multiplayer menu now quietly displays live online players and open public games (`"3 players online · 1 open game"` / `"No players online right now."` in all 5 languages) in Mario Galaxy's native bottom banner once the server responds — throttled to once per 60 seconds and hidden cleanly when offline or unreachable.
- **Server & TURN hardening:** Fixed an out-of-bounds read in TURN attribute string copying (`np_turn.cpp`), added Durable Object budget persistence across evictions (`f1-galaxy` — saving on first request, every 20 requests, and trailing alarm), and added lightweight `live: { online, openRooms }` counts to `GET /v1/info`.

### Home Screen Bubble & LiveArea Artwork (#45, PR #46)
- **Updated Home Screen bubble, LiveArea background, Start gate, and launch splash (`content-rev 6`):** Integrated community-contributed official-style 8-bit palette LiveArea artwork from PR #46 (`@BetterWinds`). Existing Vita installs refresh LiveArea automatically on reinstall or via VitaShell *Refresh LiveArea*.

---

# Version 3.0.2 — November 2026

A focused stability, boot-time, audio, and lens-flare fix release on top of 3.0.1 — **fully cross-compatible with 3.0 and 3.0.1 multiplayer sessions and online play (`galaxy.psvita.dev`)**. Upgrading keeps all saves, settings, and your 5,401-shader cache intact. **Hardware-verified on a real PS Vita (498 MHz, 4 cores) on 29 November 2026** (fresh-cache boot to Title in **17.7 s**, Good Egg fresh load in **5.25 s** with **0 ms** hold, **0** cold shader compiles across all tested stages, Performance 60 & Quality 30 2× MSAA tours, LiveArea/power-callback BGM resume with **0** underruns, and **0** crashes).

### Cold Boot, Shader Seed & Warm-Up Fixes (#44)
- **Restored the full 5,401-shader Wave 6 seed pack (`0` open stage records, `0` missing shaders):** Fixed the 3.0.1 packaging pipeline regression that bundled a pre-Wave-6 shader seed (which caused fresh installs to spend ~78 s reaching the title and ~30 s stalling before the opening cutscene).
- **Cached-only speculative warm-up (`GXV_STAGEWARM_CACHED_ONLY=1` default on Vita):** Deferred boot warm-up (`RunWarm`), stage warm-up (`RunStageWarm`), idle warm-up (`StageWarmIdleSlice`), and non-deferred replay skip uncached shaders instead of triggering cold `SceShaccCg` compile storms, while clearing hold counts so `StageWarmHold` never hangs and leaving on-demand draw compilation intact. Added bounded negative-miss caching and O(log N) compact-seed index probes on Vita.
- **Automated release VPK closure gate (`stagetags.py checkvpk --closure`):** Packaging and verification now enforce pack/seed index framing, per-entry payload CRC32s, `listnames --closure` and `listnames --used` binary closure, and `GXV_VGL_ID` cache folder-key alignment so stale seeds fail the build automatically.

### Streaming BGM & Sleep/Resume Hardening (#7)
- **DVD short-read & SD2Vita resume recovery:** Added full-read loop (`preadFull`), transient `ENOENT`/`ENOTDIR`/`EACCES`/`EINVAL` retries during the post-resume remount window (`recentResume`), backoff retries across persistent short reads before known EOF (instead of silently zero-filling BGM buffers), short-read rejection in sequential read-ahead (`sRaBuf`), and unconditional descriptor refresh after urgent nested stream reads.
- **Per-stream audio error recovery (`GXV_STREAM_RECOVER=1` default):** A transient DVD failure on one `.ast` stream no longer permanently latches `UNK_BOOL_B` to silence every subsequent stream until reboot; new `headerLoad()` calls clear stale latches cleanly and active streams retry and unmute on recovery.

### Sun Glare & Lens Flare Occlusion (#16, #17)
- **CPU map-collision occlusion for `BrightObj` / `BrightSun` (`GXV_BRIGHT_OCCLUDE=1` default on Vita):** Replaces stubbed EFB alpha readback with two-sided forward/reverse map-collision raycasts using a 5-point coarse-to-fine fast path, filtering out hidden/invisible collider walls and glass/ice-glass floor codes (`CollisionFloorCode_Glass` / `CollisionFloorCode_GlassIce`) so sunlight shines cleanly through Good Egg glass domes while properly occluding behind planets and solid terrain. Also fixes behind-camera/`w==0` projection `NaN`s, overhead-sun axis degeneracy, cutscene lens-flare center alignment, and skips redundant `drawSphere()` passes.

---

# Version 3.0.1 — November 2026

A focused quality-of-life and stability update on top of 3.0 — **fully cross-compatible with 3.0 multiplayer sessions and online play (`galaxy.psvita.dev`)**. Upgrading from 3.0 keeps all saves, settings, and your 5,401-shader cache intact.

### Right-Stick Free Camera (New Default on Handheld & PS TV)
- **Full analog 360° Free Camera on the right stick:** Orbit smoothly around Mario with full horizontal yaw and vertical pitch (`-5°` to `+65°`) on eligible 3D gameplay cameras, including **spherical planet anchoring** so orbits stay level as you walk around curved planets.
- **Smart auto-yield:** Automatically yields cleanly to 2D/fixed/rail/boss/pipe/event cameras, opening flyovers, first-person view, Pull Star aiming, menus, and the multiplayer bubble-follow camera.
- **Smooth collision & recenter:** Real-time line-of-sight wall pull-in (`18–67 µs`), low-angle floor lift, and **△** to smoothly recenter behind Mario.
- **In-game Settings (all 5 languages):** Choose **Free Camera** (default), **Camera** (classic 45° snap), or **Pointer** under **Settings > Controls > Right Stick**, plus new **Camera Speed (1–10)** and **Invert Camera (Off / Horizontal / Vertical / Both)** rows.
- **Camera-turn scenery smoothness (30 fps & 60 fps):** Removed SMG's 75% wall/floor-graze orbit brake and double-damping Cartesian chord lag, added horizontal-biased leading-edge frustum pre-unclipping across `GXV_CLIP_PAIR` frames, paused/reset `GXV_LATE_TURN` pre-sleep during spins, and widened `60 Assist` turn guard bands (`4.0° -> 4.6°`) — cutting Observatory turning hitches by **67%** (`6 -> 2`) and visible multi-refresh holds by **71%** (`7 -> 2`) on real PS Vita hardware.

### Controller Plugins & Bug Fixes
- **Permanent fix for "Controller disconnected" popups with Vita plugins (`MiniVitaTV`, `ds4vita`, `reVita`, Bluetooth plugins):** 5-tier port failover across active ports plus `sceCtrlPeekBufferPositive(0)` fallback and `Positive2` trigger normalization; handheld Vitas with virtual pad plugins are no longer misclassified as PS TV, while genuine unpaired PS TV disconnect detection is preserved.
- **Controller init fallback:** `port_vita_input_init` now handles zero-cap boot states cleanly.
- **Settings UI hardening:** Fixed button-capture deadlock (`S_SET_CAPTURE` exits cleanly on conflict/disconnect), added `HostAllocScope` across Settings UI allocations, closed Settings cleanly on forced scene cuts, suppressed background `ZoomSave` while Settings is open, flushed camera zoom on clean exit, and fixed **Put Everything Back** so `Camera Speed` and `Invert Camera` always reset cleanly.
- **Fan-translated / patched ISO compatibility:** Replacing game files over an existing install now automatically invalidates `sizes.cache` (`fst.bin`, `Message.arc`, `Font.arc`), and malformed `0x1A` BMG text tags are safely guarded without breaking standard Wii button icon tags.
- **Sleep / LiveArea resume:** CPU/GPU/bus clocks (`GXV_CLOCK_KEEP=1` by default) and pad/touch/motion sampling now refresh immediately upon waking from sleep or returning from LiveArea.

---

# Version 3.0 — November 2026

This version includes everything in 2.3 (listed under Version 2.3 below), adds multiplayer, upgrades both **Performance (60 fps)** and **Quality (30 fps, hardware 2× MSAA)** modes with major GPU/shader/CPU speed-ups, ships refreshed Home Screen bubble, LiveArea and launch splash artwork (`content-rev 5`), and packs a complete **5,401-shader native PS Vita seed pack** so the game boots and plays cleanly with zero cold shader compiles across galaxies. **Hardware-verified on a real PS Vita (498 MHz, 4 cores) on 26–27 November 2026**, including live two-player Wi-Fi Play Together sessions (menus, gathering screen, fly-in, play, bubble rescue, checkpoints and leaving at 5–16 ms ping). **Two physical Vitas together, Nearby (ad hoc) play and far-away codes on real routers have not been tried on consoles yet.** [Known Issues](KNOWN-ISSUES.md) lists what is open and what has not been seen on a console yet.

### Multiplayer
- **Play Together** (2 to 4 players) shares the galaxy, switches, purple coins and stars. **Star Race** runs everyone's own copy of a scenario from a shared countdown, with a timer on screen, the standings while you wait and a results card. See [Multiplayer](docs/MULTIPLAYER.md).
- **One door to a game.** After the title, **Multiplayer**, then **Play Together** or **Star Race**: a gathering screen shows a face for each player it finds on the Wi-Fi (or nearby, with no router), and the leader presses **START**. There is no Host or Join to choose. For a friend far away the leader chooses **Invite from Far Away** and reads out a code; the friend chooses **Enter a Friend's Code**. A game that has already started shows as **Play with <name>**. Every button name and picture in the menus is the Vita's, and touch works on lists, faces and buttons. **How to Play** opens a short page with the controls of a game.
- **A new first screen.** After the title, the game asks **Single Player** or **Multiplayer** and remembers your choice. The round two-player button on the file select is gone. (`SMG_MP_MENU=0` in `env.txt` switches the multiplayer menus off.)
- **Back from the save files.** On the file select (the heads), **Circle** or the round Back button goes back to the Single Player / Multiplayer screen, with the game's own fade. Nothing is opened or saved.
- **Settings are in the game; the LiveArea tile is gone.** Choose **Settings** on the Single Player / Multiplayer screen, or press **△ Settings** in the pause menu (which now has two lines: camera zoom and Settings). Clean **2-mode Picture choice** (**Performance 60** and **Quality 30**); the user-facing 50 fps toggle is retired (`GXV_HRW_ALLOW50=1` remains available in `env.txt` for testers). Rows that added no value were removed and now set themselves, and **Safe saves is always on**. Testers keep `env.txt` lines for each: [Tester switches](docs/TESTER-SWITCHES.md).
- **Upgraded bubble, LiveArea and launch splash artwork (`content-rev 5`):** refreshed 8-bit palette PNGs for the Home Screen bubble, LiveArea background framed around the Start gate, transparent 3D title emblem, and full-screen launch splash (`vita/vgx-game/sce_sys/ARTWORK.md`).
- **Multiplayer console polish (hardware verified on PS Vita, 27 November):**
  - **Even 60 / even 30 pacing in multiplayer:** busy 2P scenes no longer stutter in an uneven 45–52 fps band; compact galaxies lock **60.0 fps** (Flipswitch: 300/300 1-vblank frames, 0 late) and heavier open galaxies snap cleanly into **even 30 fps** (Good Egg: 150/150 2-vblank frames, 0 long holds).
  - **Smoother remote player movement:** hardened pose interpolation, velocity-matched glide, animation blending, and 30 fps near/mid puppet cadence cut remote motion jitter dramatically (raw packet `p99=149.2 u` smoothed to `mean=5.68 u`, `p99=49.3 u` rendered).
  - **Zero fly-in pushing:** player-to-player collision pushing is suppressed cleanly through galaxy fly-in and landing so teammates never bump each other off the start spot.
  - **Full Luigi body on face-first fly-in:** fixed self-puppet / model visibility so Luigi renders completely during face-first launch-ring fly-ins.
  - **Bubble follow camera after death:** after falling into a bubble, the camera smoothly follows your bubbled character across the galaxy until a teammate pops you free (never overriding cutscenes or event cameras), and clears leftover death-area hits on pop.
  - **Group-restart & reconnect hardening:** epoch guards prevent late defeat/coin races during group restarts, and reconnect probing supports unicast + broadcast fallback with direct rejoin addressing.
- **Picture, 60 Assist and Language changes apply without quitting by hand.** They are read when the game starts, so leaving Settings offers **Save and Start Again** and the game starts itself again. From the pause menu it asks first, because you leave the level (progress since your last save is lost; your save file is untouched). In 2.3 the plain Save kept these changes for the next launch, so a mode switch seemed not to work until you quit the game. If you choose not to start again now, the toast says the change comes the next time the game starts. If a save is still being written, a small window says **Finishing saving... the game starts again as soon as it's done.** and the game starts again by itself when it is; **Later** (or Circle) keeps the change for the next start. Only if saving stops for 30 seconds or reports an error does it offer **Start Again Now** (your game save is protected by Safe Saves) or **Later**.
- **60 Assist** (Settings, under Picture, in Smooth Motion): **On** (the default, as in 2.3) shows 60 pictures a second by estimating every other one from the one before; thin moving edges can shimmer. **Off** shows only real pictures, so busy places look less smooth. It applies when the game starts: leaving Settings offers **Save and Start Again** (see below).
- **Safe Saves is now always on.** Your single-player save always goes through a checked temporary file and keeps the previous save as `GameData.bin.mpbak`. It uses about 100 KB more card space (the `.mpbak` is about 48 KiB, and a `.mptmp` exists while saving).
- **The game now starts in your console's language.** Language defaults to the Vita's system language when the disc has it. A console set to French will start the game in French even if 2.x ran it in English. Change it in **Settings > More**.
- **No multiplayer settings screen.** A game always has room for four, bumping is on, ordinary enemies are shared and other racers are ghosts. The only rule you are asked is what a fall costs (**In a Bubble** or **Try Again**), once.
- **Star Race results card.** After a race, a card on the star screen shows the places and a Series column of points that add up from race to race. The last winner starts the next race a few seconds late (3, 6 or 9), so the others can catch up. The leader chooses **Race Again**, **Next Star** or **Leave Race**; every other player can press **Leave Race** to leave on their own. The card shows no countdown, but if nobody touches the leader's card for 90 seconds the game starts **Race Again** (twice at most; the third time it chooses **Leave Race**). Guests can ask for a rematch with **Race Again?**; the leader sees "<name> wants to race again" and still decides. A race waits 3 minutes after the first player finishes.
- **Faces under the star banner.** In Play Together the players who have a Power Star stand under the game's own star banner; there is no separate Team Star card.
- **Boss fights are per console.** Each Vita runs its own boss. The first star ends the fight for everyone. This is said in the guide on purpose; sharing boss damage is possible later work.
- **Six characters:** Mario, Luigi, Toad, Yellow Toad, Cosmic Mario and Cosmic Luigi.
- **Bubbles:** a fallen player is carried in a bubble to a teammate. A friend who is still loading counts as not caught for up to 40 seconds, so a group is not restarted under them.
- **Star rules.** A second star won while you are already in a star celebration is recorded and announced instead of lost. A star that the game itself does not record is not shared. A star handed to you while you are on a Launch Star or Pull Star waits up to 12 seconds. On your own single-player file, another player's star counts only once it has appeared in your copy of the galaxy; hidden, boss and grand stars, which only the other console can make, count when they belong to the scenario you are playing and that player is in the same scene. A star that is finally not saved is never silent: both players see "<name>'s Power Star couldn't be saved this time. Sorry!".
- **Quick messages** (twelve phrases) and typed messages (up to 24 characters), on in every kind of game. The game does not filter typed words (names are filtered with a list shared with the online service). **Hide Messages** hides one player's messages and balloons on your console, and follows that player if they come back.
- **Waiting is explained.** When another console holds yours behind a closed screen for more than about 2 seconds (after a Power Star, until the leader chooses the next galaxy), a small line says **Waiting for <name>...** (also for a player in a bubble while a friend is still loading) and goes away by itself; it never takes a button. **Friends** refreshes by itself while it is on screen (every 30 seconds at most, it backs off after errors and stops after 3 minutes without a button press or 20 requests); **START** refreshes it by hand. The lists of consoles on the Wi-Fi or nearby already update live.
- **Reconnecting.** A Wi-Fi drop, a sleep or a quiet link no longer ends the game at once: the game shows **Reconnecting...** and puts you back in the same place for 30 to 75 seconds. If it cannot, **Continue <name>'s Game** is at the top of the Multiplayer menu for two minutes, and the messages say plainly what happened.
- **If the leader leaves,** the player in the lowest remaining place takes over and the game goes on. Seen with three copies on one computer; not tried on consoles.
- **Add Friend, Block and Played With** work in every kind of game. **Played With** keeps the last 20 players.
- **Languages:** English, French and Spanish, plus German and Italian (not yet reviewed by native speakers).
- **Update notice:** "A newer version of the game is available." is shown once per start when the online service says so (only in a version connected to it).
- **Who Can I Play With?** replaces the old Connection Test. It is offered after a connection fails and answers three questions (people in this room, a friend far away, anyone online).

### Online
- **The online service is live on `https://galaxy.psvita.dev`** (protected by Cloudflare WAF and rate limiting, with Cloudflare TURN relay active and `workers.dev` disabled). **Play with Anyone**, **Friends**, and **Star Race Leaderboards** (`https://galaxy.psvita.dev/times`) are active for Version `3.0.0`.
- **No sign-up form.** The online account is made quietly the first time something needs it, without a password or e-mail address: your console sends a display name (names do not have to be different) and solves a small puzzle first, so mass sign-ups cost time. The friend code is your identity.
- **The service dictates how often a game asks it anything,** so a game costs about 60 requests per player-hour instead of 354, and the daily allowance covers about 1,000 player-hours instead of 169 (computer tests, not a live service). Wrong room codes are limited per network address (ten in 10 minutes, 40 a day), and an invite gives out no address until the leader's console has accepted the joiner.
- **The service says when it is busy.** It keeps a daily allowance, stops taking new games at about 80 percent of it while games already going continue, and the game shows "Online play is busy right now" and stops asking for up to 10 minutes. New accounts are limited to 10,000 a day in launch week and 2,000 afterwards. Wi-Fi, nearby and code games never use the service.
- **Leaderboards check races.** A race time shows to other players only when a second player of the same game, on another network, with an account at least two days old, sent a matching time. A time that looks too good is hidden until an administrator looks at it. The service has a public web page of checked times.
- **A far-away code:** the leader chooses **Invite from Far Away** and the game shows a short code for the friend. This is being reworked, so how it reaches the leader's console can change. Tried only against pretend routers on a computer.
- **`server =` and `stun =`** settings, so you can use your own service or STUN server.
- **Wi-Fi** games and **nearby** (ad hoc, no router) games. Nearby has never been tried on real consoles.

### Sessions you can trust more
- **Sealed sessions.** In every kind of game, what the consoles send each other after the join is encrypted and checked, console by console. A message that does not come from the player it claims is thrown away. Joining uses a cookie step so a stranger who sends a join request leaves no trace on the host, and a console that dropped out takes its place back with a secret token that only it knows. A console that has been removed is told so and is refused if it tries again, even after the leader changes, while it keeps the identity it joined with. A returning player's place is held for that player alone, and a flood of fake or wrong join requests no longer keeps honest players out. Someone on the same Wi-Fi can still jam a game, list fake games, or answer a join before the real game does; there is no password and the gathering screen puts together every console on the Wi-Fi that is on it; a removed player can come back as a new console (removal is not a permanent ban). See [Playing with strangers](docs/MULTIPLAYER.md#playing-with-strangers), [Privacy](docs/PRIVACY.md) and [the session security notes](docs/MP-SESSION-SECURITY.md). Only tested on computers.

### Saves
- Multiplayer progress lives in its own Team Files. The game is built so that your single-player file is not changed unless you choose **Play This File**, which makes a backup first. In computer test runs, a guest's file and a leader's file were never changed. **Play This File** has only been tested by unit tests and computer runs. Back up `ux0:data/smg/saves` before your first multiplayer game.
- **Your ordinary single-player save is now written safely (Safe saves, always on).** It goes through a temporary file, is read back and checked, and keeps the previous save as `GameData.bin.mpbak` (about 48 KiB) beside it; a `.mptmp` exists only while saving. A power cut leaves the old save or the new one. In a computer test that cuts the power inside the write, 22 of 300 random sequences ended with a damaged file before, and none now. Cost on a computer: 4.5 to 6 ms a save instead of 1 to 2 (not measured on a Vita). `SMG_ATOMIC_SAVES=0` in `env.txt` turns it off (testers). A missing `GameData.bin` is put back at the next start only when a `.mptmp` is beside it; a lone `.mpbak` is not restored, so a save you delete by hand stays deleted.
- **Recovery checkpoints are checked.** A blank checkpoint is never offered; one with fewer stars than your file now has (saved later) is set aside; putting one into a file with more stars or a newer save asks first. This follows a random computer test where the recovery step left a single-player file blank; its causes were found and fixed.
- **Save-safety fixes.** Outside reviews found ways multiplayer could change your single-player file or lose a backup: a file select that showed multiplayer files while the single-player file was written, a game that ended at the wrong moment, backups that could be removed straight away when the clock was behind, and another player's progress that could be written after the leader left. These are fixed and tested on a computer. A multiplayer file the game cannot read is kept aside instead of being written over, and a file written by a newer game is left alone.
- **Safe Copies.** The first time a new version starts, the game makes one checked copy of your Team Files, settings and online sign-in in `ux0:data/smg/mp-backups/`. **Safe Copies** (**Make a Copy**, **Make a Copy to Share** with no Friend Code, and **Bring Back a Copy**) is under **How to Play** (**Triangle** on the Multiplayer menu, **OK**, **Yes**), and with **Triangle** on **Which File?**; **Bring Back a Copy** is also offered where a file cannot be read. A save that is waiting on the card for more than 15 seconds no longer holds the game: it stops waiting and says to try again. Tried only on a computer.
- While you play, the game writes recovery checkpoints, and is meant to offer to keep them after a crash or a lost connection ("Keep its progress?"). The checkpoints are written in computer test runs; the question itself has only been tried in unit tests.
- Team Files, copies, backups, recovery checkpoints and your single-player file are all written through a temporary file and renamed, so a cut does not leave half a file.

### An even 60 or an even 30 (Performance mode)
- **No more in-between 50 fps.** Both single player and multiplayer now target an even 60 fps and fall back cleanly to a locked even 30 fps only after sustained misses (two 5-second quiet windows below 52 fps), never snapping down on brief spikes and retrying 60 fps automatically (`10 -> 20 -> 30 s` backoff, with fast 3-second recovery when headroom returns). The user-facing 50 fps toggle is retired; `GXV_HRW_ALLOW50=1` in `env.txt` remains as a tester escape hatch.
- **Fresh CPU PGO profile + shader & GPU speed-ups (hardware verified on PS Vita at 498 MHz, 4 cores):**
  - **Shader FPS Boost & vitaGL vp34:** split branchless vertex shaders, half-precision fog, projective texture-coord optimization, early alpha-test + register-pressure cuts, exact 1-byte `TF_I8` (`GL_INTENSITY`) texture storage, fast ARMv7 display-list vertex welding, 2×2 tile-packed `SwizzleU8`, and vitaGL fast detach/write-copy/intensity paths.
  - **Fresh CPU PGO profile** (`tools/pgo/smg.profdata.gz`) re-recorded across 8 gameplay routes for zero profile mismatch warnings and extra CPU headroom on heavy stages.
  - **Measured real-Vita Performance 60 (`960×544`):** Honeyhive holds **59.9 fps native** (`600/600` frames, `100/100` cadence, 12.8 ms GPU); Melty Molten runs **55–59.6 fps** (`90–100%` ideal cadence); Dreadnought holds **55–57 fps** in normal play and steps cleanly to locked even 30 on its heaviest overlook.

### Quality mode (30 fps, hardware 2× MSAA)
- **Hardware 2× MSAA + crisp filtering at native 960×544** (`GXV_Q30_MSAA=1`, `GXV_Q30_MSAA_STENCIL=1`), trilinear + hardware anisotropic auto-mipmaps, sharp character LOD (`GXV_PLAYER_LODBIAS=-50`, `GXV_PLAYER_ANISO=3`), and seven exact Performance GPU speed-ups enabled in Quality too.
- **Measured real-Vita Quality 30:** Dreadnought and Melty Molten hold a locked **30.0 fps** (`300/300` exact 2-vblank frames, `98–100/100` cadence) at `960×544 2× MSAA`; Beach Bowl holds **28.6–30.2 fps** with native HUD; automatic rung step-down (`2× MSAA` -> `1×` native) protects the 30 fps lock under heavy load (`GXV_Q30_MSAA=0` in `env.txt` pins 1×).

### Complete 5,401-Shader Native PS Vita Seed Pack & Visual/Boot Fixes
- **Instant cold-boot shader loads (~0.4 s, zero cold compiles):** all **5,401** Wave 6 shaders were harvested natively on retail PS Vita hardware across all **134** Galaxy:Scenario stops, **18** boss fights, all **7** power-ups, multiplayer menus/puppets/bubbles, and in-game Settings (both Performance 60 and Quality 30), packed into `stages.pack` + `v3/seed.c182` (`15,996` stage-warm records across all 46 tour stage keys, `0` open closure). Cold-boot verification from an empty card cache preloaded all 5,401 shaders in **`404 ms`** with **0 cold shader compiles** across Title, Comet Observatory, Good Egg, Honeyhive, Beach Bowl, Melty Molten, and Dreadnought.
- **Black-hole visual fix:** fixed white flickering and crosshair artifact when Mario falls into a black hole (MIRROR wrap coordinate fix).
- **Faster start-up & cleaner boot feedback:** trimmed boot-time overhead and suppressed false "Taking longer than usual" stall warnings while shader compilation is actively making progress.
- **Fixed (console rounds, 25–27 November):**
  - **20-second periodic hitch:** spread thread checks across frames (well under 1 ms each).
  - **Galaxy map pointer:** planets whose center is slightly off-screen (Bowser's) can be targeted wherever their disc is visible.
  - **Multiplayer pause menu:** restored camera zoom row (`L`/`R`) with "The game keeps running." indicator.
  - **OLED-safe keep-awake:** console display stays awake cleanly without screen dimming during long sessions and shader runs.

### Smoother play (Performance mode)
Measured on a PS Vita at 498 MHz with four cores, Performance mode, scripted routes, each change against the same build without it.
- **No more getting stuck at 48 fps.** A stage that could not quite hold 60 used to lock at an even 48 because of a pacing rule. Beach Bowl now spends most of its time at 60 (median 48.0 -> 59.9 fps; visible stutters about a half to two thirds fewer). Good Egg has about two thirds fewer stutters, and Dreadnought gains 1 to 2 fps (48-49 -> 50-51) with fewer stutters. Hitches and input latency are unchanged. `GXV_PENDING_HOLD25=0` in `env.txt` brings the old rule back.
- **Less GPU work at Dreadnought.** One fewer GPU pass per picture where the game captures the screen for its heat-haze effects (`GXV_EFBSWAP2_BACKOFF`), and a cheaper pass for the corner effect (`GXV_CORNERPASS_ALT`). Same pixels; up to about 1.5 ms less GPU time a picture.
- **The picture goes straight to the screen more often.** While 60 Assist is on but not in use, the finished picture is now shown directly instead of being copied first (`GXV_DD_DYN`). Same pixels; about 0.3 to 0.5 ms less GPU work a picture. Dreadnought 50.4 -> 51.4 fps and Melty Molten 51.5 -> 53.1 fps on average, with about an eighth fewer stutters at Melty Molten.
- **More free video memory at Honeyhive** (8 to 10 MiB at stage load): the pieces 60 Assist needs are made only when it is about to start (`GXV_S68_PAIR_LAZY`).
- Dreadnought, Melty Molten and the final Bowser fight are still limited by the GPU's pixel work (about 18 ms a picture, 16.7 ms is needed for 60). They now run at an even 30 where 60 does not hold and at 60 where it does (with **Allow in-between rates** on: about 50-53 fps, as in the test builds); a smaller picture size was measured and did not help there.

### Under the hood
- **A quieter log.** `ux0:data/smg/log.txt` now keeps what helps with a bug report (start-up, settings, stage loads, hitches, first-use shader builds, errors) and leaves out the developer's periodic statistics, which saves a memory-card write every 100 ms. `GXV_LOG_LEVEL=2` in env.txt brings the full log back.
- A bridge (`mp_bridge.h`) joins the game side and the port side. Sessions are sealed with XChaCha20-Poly1305 and X25519 keys (Monocypher), and the connection to the service uses TLS (Mbed TLS).
- A link that goes silent is retried for up to 75 seconds (the leader keeps the place for 70). Smaller memory use for queued messages and the world tables, in-play panels redrawn only when they change, and a quality governor whose ceiling is level 0 by default.
- A support-report writer (`mp_report.cpp`, addresses, codes and names removed) exists, but no screen asks for it in this build.
- Unit tests for the update check and the report scrubber (`tests/mp/release3_test.cpp`), and a large set of tests for sealed sessions, saves and copies.
- On a link in a game, each player is sent a small note at least every 50 ms, meant to stop the Wi-Fi going to sleep. Tried only in a simulation, never on a real Wi-Fi network.
- Documentation: [Multiplayer](docs/MULTIPLAYER.md), [Privacy](docs/PRIVACY.md), [hardware test list](docs/MULTIPLAYER-HARDWARE-TEST.md).
- **Far things a star depends on are always drawn.** In Performance mode the far-speck cut (tiny models beyond 25 m, `GXV_FARDRAW`) could skip a far bunny, Toad, Rosalina, Luma, a switch or a boss, as well as anything with a stage switch or camera of its own. Those are never taken now (`GXV_FARDRAW_OBJECTIVE=0` in `env.txt` brings the old rule back). Host test only; no console run.

# Version 2.3 — November 2026

The crash-fix update. The Bee Mushroom and Comet Observatory crashes are fixed, 2.2's smoother play is back, and Performance mode gets lighter.

### Fixed
- **A power-up that can't be used is no longer lost.** If a form's models are not loaded (so Mario can't change into it), the Bee Mushroom, Ice Flower, Spring Mushroom, Boo Mushroom or Rainbow Star stays where it is, with no sound and no change, instead of being used up. For the Bee there is also a late retry that prepares the models once more in case they finished loading late; it is off until it has been tried on a console (`GXV_POWERUP_RETRY=1` in `env.txt` turns it on).
- **Surfing and the Star Ball with a dead motion sensor.** Some Vitas report a motion sensor that gives no readings, which left these levels without steering unless you found Settings > Controls > Tilt with > Left stick. Now, if the sensor's readings stay completely frozen while you move the left stick in one of these levels, or it doesn't answer a fully pushed left stick for a moment, the left stick steers instead. Your saved setting is not changed, and `log.txt` says when this happened. `GXV_TILT_AUTOSTICK=0` in `env.txt` turns it off.
- **A crash when Mario changes form.** Grabbing a Bee Mushroom could crash the game, and so could the other moments Mario switches bodies: an Ice Flower, a Spring Mushroom, a Rainbow Star, or a shock from an electric enemy. The game was finishing a graphics update for the body Mario had just left; now that update is skipped once he's in another body.
- **The Comet Observatory crash from 2.2.** Graphics memory was handed back while the Vita's graphics chip was still drawing into it. It's now handed back a few frames later, once the chip is done. The same fault is the likely cause of the crash reported in the **Kitchen dome**.
- **A black screen that never ended while a galaxy loaded in Performance mode.** At 60 FPS the loading work could wait forever for the graphics chip. It now waits for its own work only.
- **Fog and textures on some objects.** Since 2.0, the fog value inside the shaders had no fixed place, so, depending on the order your Vita first built its shaders, fog could go missing or a texture could pick up the wrong values. It now has a fixed place (all fog shaders are precompiled in the 3.0 seed pack).
- **Objects just off screen with the camera zoomed in.** At the default 1.5× zoom, coins, Star Bits, Launch Stars and Pull Stars a little outside the picture were treated as far away and frozen, so you couldn't collect them or point at them. They now act as they do at 1.0× and are only left undrawn while off screen. While a Pull Star is in reach, the zoom eases back to 1.0× so you can aim at it.
- **Fixed camera shots** (the dome rooms and other still, composed shots) ease the zoom back to 1.0×, so they're framed as the game intends.
- **Mario's ground shadow no longer blinks** on small planets and on the Dreadnought's start disc, where the set of ground triangles under him changed from one frame to the next. It now keeps the larger set steady (never less shadow than before). `GXV_COLSHADOW_STABLE=0` in `env.txt` goes back to the old selection.
- **A picture-size change right after a galaxy loads** no longer trusts what it learned before the load (it resamples instead of skipping), which closes a path to the 2.2 crash. `GXV_RUNG_SKIPRS_SETTLE=0` turns this off.
- **Settings could show "Controller disconnected" and not answer** when the Vita's pad query failed once; the menu now falls back to the plain read of the Vita's own controls. `GXV_PAD_RAWFALLBACK=0` turns this off.
- **If the game ever closes by itself,** `log.txt` now says why, and the Vita saves a crash report (`ux0:data/psp2core-….psp2dmp`) you can attach to an issue.

### Smoother play
- **The memory card can no longer hold up the music.** A long read (an archive of several MiB) is done in pieces of 512 KiB and a music-stream read goes in between, so a stream no longer queues behind a 300 ms archive read; each recently read file keeps its own read-ahead window. `log.txt` gets one `io:` line per stage (what the card did while it played, and the verdict `CLEAN` or what waited). `GXV_DVD_CHUNK_KIB=0` / `GXV_DVD_RA_SLOTS=1` / `GXV_IO_LINE=0` turn these off.
- **2.2's smoother play is back,** now that the crash that made 2.2.1 roll it back is fixed: galaxies prepare their graphics during the loading screen, picture-size changes are prepared ahead (about a millisecond instead of a visible skip), menus are ready at start-up, and Performance mode steps down within a fraction of a second when a scene gets heavy.
- **Shaders load from memory.** The package's ready-made shaders are read into memory once at start-up, so loading screens no longer open hundreds of small files on the memory card, and a change of picture size no longer waits for the graphics chip in the middle of play.
- **Fewer graphics passes for shadows and water.** Two screen copies no longer split the picture into extra passes on the graphics chip: in Good Egg that's about 2 to 3 ms less graphics work per picture.
- **Less game work every frame.** Hit checks between objects only compare the pairs that can actually touch (the same results, in the same order), and the busiest update loops fetch their data ahead.

### Performance mode
- **Fewer far-away details, for speed.** To get closer to 60 FPS, Performance mode switches distant objects to their simpler models a little sooner, thins far-away particles, flower patches and planet fur, leaves out shadows and plants in the far distance, and animates distant scenery every other frame. Flower patches outside the picture aren't animated or drawn at all. Nothing near Mario changes, and gameplay is the same. Quality and Locked 30 look exactly as before. `GXV_PERF_BUDGET=0` in `env.txt` turns it off.

### Under the hood
- More speed-ups are in the source but **off** until they've been checked on more consoles. [Technical notes](docs/TECHNICAL.md#version-23-switches) lists them and how to try them.

**Updating?** Install the new VPK over the old one. Your saves and settings stay. If the LiveArea still shows the old look or no Settings button, use VitaShell's Refresh LiveArea (Triangle on its home page), or delete the game and install fresh (your saves stay).

# Version 2.2.1 — November 7, 2026

A quick fix for 2.2.

### Fixed
- **2.2 could crash on entering the Comet Observatory.** 2.2.1 goes back to the proven game code of 2.1.1 while the cause is found; the smoother loading and picture-size changes of 2.2 will return in a later update once they're fixed.
- Keeps 2.2's new artwork and the larger Settings tile.

**Updating?** Install the new VPK over the old one. Your saves and settings stay.

# Version 2.2 — November 7, 2026

The smooth-play update, part two. Fewer hitches everywhere, quicker menus and a new look.

### Smoother play
- **Galaxies start ready.** Each galaxy finishes preparing its graphics during the loading screen (a few seconds longer the first time at most), so the first steps in a galaxy no longer stutter. On a 3-galaxy test, graphics prepared mid-play went from 25 to 0.
- **No more hitch when the picture size changes.** The next size is prepared ahead of time, so a change takes about a millisecond instead of a visible skip.
- **Menus prepare their graphics at start-up**, so the pause menu and star select open smoothly.
- **Performance mode reacts faster.** When a scene gets heavy it steps down within a fraction of a second instead of several seconds. Good Egg at the widest camera now holds 60 FPS.
- **Every packaged shader is compiled on a real Vita.**

### New look
- **New original artwork** for the bubble and LiveArea: a starry night sky over a glowing ocean.
- **The Settings button on the LiveArea** has the size the Vita expects. If you still don't see it after updating, use VitaShell's Refresh LiveArea (Triangle on its home page) or delete the game and install fresh (your saves stay).

### Fixed
- A guard against a crash if Bee Mario's model isn't loaded yet when you grab the Bee Mushroom.

**Updating?** Install the new VPK over the old one. Your saves and settings stay.

# Version 2.1.1 — November 7, 2026

A quick fix for 2.1.

### Fixed
- **Objects out of place and a crash on getting the Bee Mushroom.** A small number of the ready-made graphics added in 2.1 were built wrong, which could put things in the wrong place or crash the game the first time it needed them. Those have been taken out; the Vita now prepares them itself, correctly, the first time they're needed (mostly while a galaxy loads). Speed in play is the same as 2.1.

**Updating?** Install the new VPK over the old one. Your saves and settings stay. If you're on 2.1, please update.

# Version 2.1 — November 7, 2026

The smooth-play update. Far fewer pauses while the game prepares new graphics.

### Smoother play
- **Many more graphics ready out of the box.** The download now carries ready-made shaders gathered from every mission of every galaxy, not just the first, so the game almost never has to build a shader mid-play anymore. In our test of eight galaxies on a fresh install, only 4 shaders had to be built on the Vita, and those are in the download too. A short hitch can still appear in the first moments of a galaxy while its graphics are linked.
- **Galaxies warm up while they load.** Each galaxy prepares the graphics it's known to need during its loading screen, adding at most a second or so, so your first steps in a galaxy are as smooth as the rest.
- **The list of what each galaxy needs now ships with the game,** so even a fresh install gets that warm-up on its very first visit.

### Under the hood
- An optional background shader compiler is included for testing (`GXV_ASYNC_SHADERS=1` in `env.txt`). It's off by default while it's being tuned.
- The package no longer carries a stray macOS file.

**Updating?** Install the new VPK over the old one. Your saves and settings stay.

# Version 2.0 — November 7, 2026

The full-resolution update. Super Mario Galaxy now runs at the Vita's native 960×544 at a steady 30 FPS, with a new Performance mode that reaches for 60.

### Pick your picture
- **Quality (the default):** the sharpest picture at a steady 30 FPS, at up to the full 960×544. In the busiest moments it softens edges first, then sharpness a step at a time, and brings everything back as soon as there's room.
- **Performance:** as close to 60 FPS as each scene allows. When 60 isn't possible it settles on a smooth 30 rather than a choppy 40.
- **Locked 30:** always 960×544, always 30 FPS when the Vita can manage it.

### Smoother play
- **Honeyhive, Beach Bowl and the Bowser fights hold 30 FPS** in Quality mode. They used to drop into the teens and 20s.
- **All four CPU cores.** With the CapUnlocker plug-in, sound, animation and part of the graphics work move to the Vita's fourth core.
- **The game and the graphics work side by side,** so the game never waits on the renderer between frames.
- **Leaner graphics:** lighter shaders, cheaper water and glow effects, and nothing drawn that ends up off screen.
- **Even frame pacing,** with each frame shown right on time.

### Better picture
- **Widescreen picture sizes** and texture sharpness that follows the resolution.
- **Edge smoothing** across the whole picture, with the HUD kept crisp.
- **No more stray lines:** a 1-pixel line in Beach Bowl and under menu buttons, and a line under the star counter, are gone.
- **The unpowered Comet Observatory,** early in a new game, now has dim but visible floors.

### Controls and gameplay
- **New pause-menu options:** use the right stick as the Star Bit pointer (Square), and set Star Bit reach (Select) to collect from farther away.
- **Enemies that grab and release Mario hurt him again,** just like on the Wii.
- **Hidden-star missions** work properly.
- **Rear touch works right after the Settings menu.**
- **Spins come out every time,** even when you press Square right after a jump.

### Under the hood
- Shaders are prepared again after an update, graphics memory stays tidy in long sessions, and a 500 MHz PSVshell profile is left alone.
- The HD texture pack builder matches the game's colours exactly.
- Full details are in [Technical notes](docs/TECHNICAL.md) and [Source record](docs/SOURCE.md).

### Thanks
Several fixes and ideas come from Producdevity's fork of version 1.1: Star Bit reach, the right-stick pointer, the enemy-damage, hidden-star and rear-touch fixes, and some speed-ups. See [Credits](CREDITS.md).

**Updating?** Install the new VPK over the old one. Your saves and settings stay. Measured frame rates are in [Performance](docs/PERFORMANCE.md).

# Version 1.2 — October 31, 2026

The picture-perfect update: a sharper, correct picture, a 30 FPS floor in most of the game, and a real Settings menu.

### Better picture
- **Bowser no longer twists and spins** in his battle introductions (also fixed: the Bowser Jr. ending, three Polta scenes and a Dino Piranha scene).
- **Lumas have their colours back** instead of showing up as white blobs.
- **Ground-pound and black-hole trails are back,** with the right colours on about 85 other effects.
- **Matter Splatter's walkways appear as they should** when the light reaches them, instead of flashing black.
- **Mario's eyes in HD** with the optional HD textures, and **Queen Bee's fur** looks right.
- **Sparkles and rain at full size,** and textures as sharp or soft as the game asks for.
- **A sharper picture by default.** Most galaxies now stay at 640×456 or better, where 1.0 often stepped down.

### Smoother play
- **A 30 FPS floor.** The quality system now puts 30 FPS first: in a heavy scene it lowers the sharpness and the effects that matter least, keeps Mario at full quality, and brings everything back within seconds when there's room.
- **Locked 30.** Prefer an even, steady picture? Settings > Picture rate > **Locked 30** holds a smooth 30 every frame.
- **No first-visit freezes.** Every galaxy's graphics come ready-made in the package, so entering a galaxy for the first time no longer stops the game for seconds.
- **Much faster start.** The title screen comes up in about 20 seconds (1.0 took about 40), and the first launch after installing is just as quick.
- **Rock solid in long sessions.** A memory problem that could crash the game after many galaxies in one sitting is fixed (tested through all 45 galaxies in a row).
- **Movies on the Vita's video hardware,** and sound mixing on its own core.

### Settings
- **A full Settings menu,** from the game's LiveArea screen: picture presets, sharpness, anti-aliasing, effects, HD textures, depth of field, reduced motion, language, and a Controls page that shows what every button does. It's drawn in the game's own font, over your own title screen.
- **Tilt your way.** Tilt sensitivity on a simple 1–10 scale, and steer the Star Ball and Manta Ray with the left stick instead of tilting, if you prefer.
- **Mouse-style aiming** for the Star Bit pointer, as an option.
- **Reduced motion** now really works in play: much less camera shake and blur.

### Controls and gameplay
- **Music keeps playing** after sleep or the Home menu.
- **Dialogue no longer skips to the end** when a finger rests on the screen.
- **Spins answer at once,** even right after a jump.
- **PS TV with a PS3 or PS4 controller:** R2 shoots Star Bits, the right stick moves the pointer, the D-pad keeps the camera.
- **Tidier hints.** Rewritten prompts for the Vita's controls wrap at whole words.

### Your own title screen
- **No game artwork in the download.** The first time you reach the title screen, the game saves it on your memory card and uses it for the loading screen and the Settings background. The CBOC Vita Installer builds the home-screen bubble from your own game; a manual install keeps a plain star (the console doesn't let a game change its own bubble).

### Steadier start
- **The loading screen can't hang at 99%,** and a real stall says what it's waiting for.
- **Clearer errors** if the shader compiler or the graphics fail to start, and running out of graphics memory skips a frame instead of freezing the Vita.

Updating? Install the new VPK over the old one. Your saves and settings are kept. The full engineering list is in [docs/SOURCE.md](docs/SOURCE.md#version-12-galaxy-v12).

# Version 1.1 — October 26, 2026

Mario's eyes, a Settings menu, and a steadier start.

### New
- **Settings menu.** Tap **Settings** on the game's LiveArea screen, before launching or while playing. It is drawn in the game's own fonts. Choose:
  - **Controls.** Remap every button for the Vita or for a PlayStation controller on a PS TV, with a picture of the controller.
  - **Picture rate.** Up to 60 FPS, a fixed 30, or **Steady 30**: an even 30 FPS that lowers the resolution and effects quality when needed. For players who prefer a steady picture to the highest frame rate.
  - **Dynamic quality** and **reduced motion.**
  - **Game language,** from the languages your game files include.
  
  Choices are saved in `ux0:data/smg/player-settings.cfg`. Some apply after a restart, which the menu offers. Your saves are never touched.
- **Title-screen loading picture,** with a loading bar that shows real progress.

### Fixed
- **Mario's eyes.** Players with the optional HD textures saw his eyes white, or his eyelids closed all the time. Eyes now keep the game's own pictures, so they show and blink normally. The rest of the HD pack still applies.
- **Blue eyes without the HD pack too.** A colour calculation that the Wii wraps around was being clipped, which could leave his irises white. It now matches the Wii.
- **Start-up crash guarded.** A rare crash in the first seconds of a launch came from a file seek on a handle that was not open. That seek now fails safely.

### Faster
- **Quicker sound mixing.** The game's audio is now mixed with the Vita's vector unit, which frees a little time on the game's busiest thread. The sound is bit-for-bit the same.

### Easier to help with
- **A slow start tells you.** If loading takes more than 90 seconds, the screen says so and points you to the game files folder.
- **A fuller log.** `log.txt` (in `ux0:data/smg`) records each loading stage and when the title was reached. Each 5-second line shows how many shaders were prepared.

Updating? Install the new VPK over the old one. Your saves are kept. The first start after updating takes a little longer while the game prepares its updated shaders.

# Version 1.0 — October 2026

Super Mario Galaxy, running natively on the PS Vita.

### Measured on a PS Vita
- **51 fps** on average in Good Egg Galaxy, **43 fps** in the Comet Observatory (the busiest place in the game), a full 60 in quieter moments.
- **0** stutters longer than a tenth of a second while playing, and **0** picture-size changes in the middle of play, in every test run.

### Touch controls and gameplay
- **Rear touch Star Bit aiming.** Slide on the rear pad to move the Star Bit pointer, like a trackpad, with your thumbs still on the sticks. Resting fingers are ignored. Turn it on in the pause menu with Triangle.
- **Settings panel in the pause menu,** drawn in the game's own fonts and window style: camera zoom with L and R (1.0× to 2.0×, 1.5× by default) and rear touch aiming with Triangle, with the game's own menu sounds.
- **Touch everywhere you used to point.** Tap to collect and choose, and hold still to grab Pull Stars. On menus, the left stick and Cross work too.
- **Tilt steering** for the Star Ball and the Manta ray, levelled to how you hold the Vita. Select resets it.
- **Vita button prompts** throughout the game's text and pictures.

### Smoother play
- **No resolution hitches.** The picture saves its sharpness changes for pauses and screen fades, and each galaxy remembers what works best for it.
- **Three cores at work.** The game, the graphics preparation and the GPU feed each run on their own Vita core, so busy scenes like the Comet Observatory keep moving.
- **Faster graphics engine.** Repeated graphics state is remembered instead of re-read every frame, and big scenes need fewer GPU passes.
- **Effects ready ahead of time.** 1,131 graphics effects ship already compiled for the Vita, so new ones load instantly instead of pausing the game.

### Better picture
- **Sharper than the Wii.** The game renders at up to the Vita's full 960×544 when there's room, with anti-aliased edges on top, and a sharpened upscale when it renders smaller.
- **Optional HD characters and items.** Sharper textures for Mario, Luigi, Peach, Rosalina, the Lumas, Toads, Bowser, Bowser Jr., the Power Stars, launch stars and power-ups, made on your computer from your own game files. [How](tools/hdtex/README.md).
- **Full-screen 16:9** by default.

### Under the hood
- Shares its graphics engine work with our Mario Strikers Charged port: safe texture clean-up while a scene is drawing, a large shader-program cache, and careful video memory use.
- A short log in `ux0:data/smg/log.txt` (frame rate, stutters, freezes, picture changes, errors) to attach to bug reports.

The full engineering list is in [docs/TECHNICAL.md](docs/TECHNICAL.md#whats-in-version-10).

