# Super Mario Galaxy for PS Vita — 3.2.3 Release Notes

> **Faster on stock Vitas, smoother stage starts, sharper Quality bloom, and graphics & stability fixes.** 3.2.3 fixes Rosalina's white eyes and missing eyelids (#56), fixes Gateway Galaxy's skybox clouds, eliminates display-list stutter spikes on stage entry, turns on direct EFB colour-load reuse by default (giving stock 444 MHz / 3-core Vitas a large boost in Beach Bowl), and upgrades `libvitaGL` (`vdeps-323`) with six rendering and safety fixes.

Install `Galaxy-Vita.vpk` over any 2.x or 3.x install. Your saves, settings and `hdtex.pack` stay untouched, and multiplayer remains cross-compatible with 3.0–3.2.2 (build id `3.0.0`, protocol 5).

## Picture fixes (#56 and Quality mode)

- **Rosalina's white eyes and missing eyelids fixed (#56):** automatic mipmap coverage preservation previously scaled opaque alpha texels downward when a texture's alpha coverage exceeded 50%, crushing `Rosetta_eye_Lid` and `Rosetta_eyeball` mips below the game's alpha-test threshold. Opaque mip texels are now preserved intact while thin foliage/weave cutouts still keep their coverage.
- **Gateway Galaxy skybox clouds fixed (#56):** extended the linear base-level cloud sampler fix (`C183`) to `VROrbit.bdl` (`Cloud01k`), matching the Comet Observatory's skybox fix.
- **Full-resolution Quality bloom (`GXV_PASSHALF=0` in Quality):** Quality mode now keeps full-resolution bloom passes while staying locked at 30 fps (`29.65–30.11 fps` across all five test stages, `0` shader compiles).
- **Per-build Quality fallback tracking (`q30lock`):** `ux0:data/smg/q30lock.txt` is now stamped with the release version so upgrades start clean instead of carrying over cuts remembered from older builds.

## Performance and stutter reduction

Measured on a real PS Vita (`0` crashes, `0` core dumps, `0` shader compiles across all five test stages):

- **Stock PS Vita (442 MHz, 3 cores, no overclock or 4th core):**
  - **Beach Bowl:** `37.57 → 46.04 fps` (`+8.47 fps`, `36%` fewer missed frames)
  - **Comet Observatory:** `51.96 → 52.56 fps` (`0` hitches)
  - **Good Egg:** `58.06 → 58.63 fps` (`-29%` missed frames, `0` hitches, worst frame `83–117 → 50.1 ms`)
  - **Freezeflame:** `57.61 → 57.86 fps` (`-9%` missed frames)
  - **Honeyhive:** `53.02 fps` (vs `53.29`)
- **Overclocked PS Vita (500 MHz, 4 cores):**
  - **Freezeflame:** `58.44 → 58.90 fps` (`-29%` missed frames vs 3.2.2)
  - **Good Egg:** `59.65–59.69 fps` (`0` hitches, worst frame `33.4 ms`)
  - **Comet Observatory:** `57.70–57.77 fps` (`0` hitches, worst frame `33.4 ms`)
  - **Honeyhive:** `54.46 fps`; **Beach Bowl:** `43.0–48.2 fps` (`0` hitches, worst `50.1 ms`; varies with when the 30 fps floor engages)
- **Quality mode (30 fps, 2× MSAA, full-size bloom):** Observatory `30.04 fps` (`0` missed, `100%` best quality), Good Egg `30.11 fps` (`100%` best quality, `GPU p95 17.6 ms`), Honeyhive `30.00 fps`, Beach Bowl `29.65 fps`, Freezeflame `29.94 fps`, `0` shader compiles.
- **Under the hood:**
  - Pre-builds stage display lists behind loading wipes (`GXV_PREWARM312=1`) with `3 MiB` disc prefetch (`GXV_IO_PREFETCH_MB=3`).
  - Loads swapped EFB colour buffers directly on the next GXM scene instead of drawing full-screen quads (`GXV_VGL_LOADFROM=1`: ~12,000 scene loads per tour, `0` fallbacks).
  - ARM NEON 16-bit indexed vertex attribute decoding, 3-stage back-end software prefetch (`GXV_BE_UPF`), zero-allocation opaque/atlas sorts, native-LE `0x5D` particle XF encoding, `MTXDELTA` dirty bitmasks, and tuned GPU timer watcher priority (`0xA1`).

## Graphics library (`vdeps-323`) and stability hardening

- **Upgraded `libvitaGL` ([patch 0061](../tools/vitagl/patches-post/0061-vp49-direct-tex-stale-mip-sync-dd-vram-dcache-oom.patch)):**
  - Persistent stale-unit mask for direct-draw shaders with sampler-unit gaps (`vgl_direct_tex_stale`).
  - Synchronised GXM transfer downscaling and CPU fallback D-cache flush in `gpu_alloc_mipmaps_ex`.
  - VRAM validation for direct-display textures and lock-free display-flip failure counting (`vglGetDisplayFlipFailures`).
  - `STRICT_DRAW_COMPLIANCE` packed/attribute-0 fix, 64-byte aligned `vgl_dcache_flush`, `vglSetAllowKubridgeFlush`, compiler-init failure latch, and `glNamedBufferSubData` bounds checks.
- **Star Ball and camera audit fixes:** fixed a potential stale-pointer access in `BallGoalDbg` (debug log now defaults off), fixed `BallOpener` / `JumpHole` velocity ordering, hardened `Tamakoro` quaternion/vector checks, and guarded `CameraDirector` `farZ` / target-matrix and `FreeCamera` `baseUp` finiteness.
- **VitaOS, audio, sleep/resume, and Safe Mode:**
  - Preserves a 444 MHz floor after resume when a 500 MHz profile is active.
  - Audio port reopen drains DMA cleanly with a 1 s cooldown, 8 ms fade-in, and watchdog guard; `SfpLock` uses a single bounded 3 s deadline; `crash.txt` rotates to `crash.prev.txt`; `fd_guard` self-tests `lseek` layout once at boot.
  - Play by Address uses UDP port `24120` on PS Vita (avoiding VitaOS rejecting `41100`) while staying protocol-compatible with `41100` bare-IP peers.
  - All 10 new `3.2.3` performance/vitaGL switches are wired into Launch Guard Safe Mode (`59` suppressed keys total, verified to boot and clear cleanly on hardware).

## Unchanged

- The 5,651-shader `8ab5b3ee` package (ABI `36a1ddf20df1d2e6`), saves, settings, `hdtex.pack`, and multiplayer (build id `3.0.0`, protocol 5) are unchanged from 3.2–3.2.2.
- Engineering details: [TECHNICAL.md](TECHNICAL.md#version-323-changes).
