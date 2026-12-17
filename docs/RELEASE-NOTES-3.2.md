# Super Mario Galaxy for PS Vita — Version 3.2

> **A faster engine, a big lift for stock PS Vitas, and a long list of reliability fixes.**

Version 3.2 rebuilds the layer between the game and the PS Vita's graphics chip. It ships an upgraded graphics library, a leaner renderer, and a compiler profile recorded on the 3.2 code. It looks the same as 3.1.4: no shader was changed, and all 5,651 precompiled shaders are still in the package. Your saves, settings and `hdtex.pack` carry over, and multiplayer still uses build id `3.0.0` (protocol 5), the same as 3.0–3.1.4.

---

## What's new for players

### Stock PS Vitas: Comet Observatory no longer drops to 30
On a PS Vita with no overclock plug-in (444 MHz, 3 cores), 3.2 is clearly faster in the Comet Observatory and Good Egg:
- **Comet Observatory: 45.2 → 52.0 FPS (+6.8).** 3.1.4 fell back to the steady 30 FPS mode in every run; 3.2 never did. Missed frames were cut almost in half.
- **Good Egg Galaxy: 56.5 → 58.1 FPS (+1.5)**, with 45% fewer missed frames.
- Honeyhive (53.3 FPS) and Freezeflame (57.6 FPS) run about the same as 3.1.4.

### Overclocked PS Vitas: smoother where it was already fast
At 500 MHz with the 4th core unlocked, 3.2 trims missed frames in every stage we tested:
- **Beach Bowl: 44.1 → 48.5 FPS on average.** This stage varies a lot from run to run (3.2: 45–52 FPS, 3.1.4: 40–49 FPS), depending on when the game steps down to its steady 30 FPS mode.
- **Comet Observatory: 57.6 → 58.0 FPS**, with 16% fewer missed frames.
- **Good Egg: 59.3 → 59.5 FPS**, with 31% fewer missed frames.
- **Freezeflame: 58.6 → 58.7 FPS**, with 10% fewer missed frames.
- **Honeyhive: 54.4 → 54.7 FPS**, with 5% fewer missed frames.

### Quality mode (30 FPS with 2× anti-aliasing)
Held 29.5–30.1 FPS in all five test stages, starting with no saved quality settings. Comet Observatory ran its whole 55-second visit at 30.0 FPS without missing a frame.

### Fixes
- **Settings restart no longer puts the next boot in Safe Mode.** Choosing Play or Restart in Settings right after launch used to leave the crash guard armed, so the next start ran with optimisations off.
- **Possible crash in the display-list cache fixed.** A rare sequence after a cache clean-up could read a null pointer. It is reproduced and fixed in a 1,500-frame host test.
- **Clock fix after long sleeps.** After about an hour asleep, the game's internal timer could jump backwards. It is now re-synchronised when the Vita wakes.
- **Online keep-alive stall fixed.** A 10-second stall when the server sent a TLS 1.3 session ticket is gone.
- **Stencil state is reset before full-screen copies**, so a copy can no longer be masked out by a leftover shadow setting.
- **Safe Mode checked on a console.** If the game fails to start twice, the next boot turns off 49 optional speed-ups. This was tested on a real PS Vita and booted cleanly.

---

## How we measured

All numbers come from one PS Vita on the same day, playing the same scripted route through five stages, alternating between 3.2 and 3.1.4:
- **Performance (500 MHz, 4 cores):** 3 runs of each version.
- **Stock (442 MHz measured, 3 cores, 4th core not used):** 2 runs of each version. The overclock profile was set to stock for these runs, and every log was checked for the clock speed and for no 4th-core use.
- **Quality:** 1 run of 3.2, starting from an empty quality file.
- **Every run:** the frame rate is the average over every 5-second window in the stage, none dropped. No run had a crash, a new crash dump, or a shader compiled during Performance play.

| Galaxy | 3.1.4 Performance | **3.2 Performance** | 3.1.4 Stock | **3.2 Stock** | **3.2 Quality** |
|---|---|---|---|---|---|
| Comet Observatory | 57.6 | **58.0** | 45.2 | **52.0** | **30.0** |
| Good Egg | 59.3 | **59.5** | 56.5 | **58.1** | **30.1** |
| Honeyhive | 54.4 | **54.7** | 52.9 | **53.3** | **29.9** |
| Beach Bowl | 44.1 | **48.5** | 43.8 ¹ | **37.6** | **29.5** |
| Freezeflame | 58.6 | **58.7** | 57.8 | **57.6** | **29.9** |

¹ The two stock 3.1.4 Beach Bowl runs measured 37.0 and 50.6 FPS. The 50.6 run never stepped down to 30. Comparing runs that both stepped down, 3.1.4 and 3.2 are the same (37–38 FPS).

---

## Known issues
- **Quality mode, Comet Observatory:** 2 rarely used shaders are still missing from the package, which causes one short pause (about 60 ms) the first time they are drawn. They will be added in 3.2.1.
- **60 Assist** is on by default in Performance, as in 3.1.4. Thin moving edges can shimmer when it fills in frames; turn it off in Settings > Picture if you prefer.
- Older reports (#8, #12, #17, #18, #21, #43) have not been re-checked on 3.2. See [KNOWN-ISSUES.md](https://github.com/CBOC-Vita-Lab/galaxy-vita/blob/main/KNOWN-ISSUES.md).

---

## How to update or install
- **From any 2.x or 3.x version:** install `Galaxy-Vita.vpk` over your existing install with VitaShell, or update through the CBOC Vita Installer. Your saves, settings, `env.txt` and `hdtex.pack` are kept.
- **First-time install:** you need your own USA Wii copy of *Super Mario Galaxy* (`RMGE01`) and `libshacccg.suprx`. `kubridge` is optional. See the [Install Guide](https://github.com/CBOC-Vita-Lab/galaxy-vita/blob/main/MANUAL-INSTALL.md).

---

<details>
<summary><strong>Under the hood</strong></summary>

- **Graphics library (vitaGL `vdeps-32`):**
  - GXM state cache, lazy clears, a direct-draw fast stream path and precompiled static direct draws (6-frame in-flight tracking, full 16-stream invalidation, bounds check, D-cache flush).
  - `vglUseProgramClean`, sampler-switch skip, a 4-entry constant-attribute program MRU, and a uniform history capped at 256 B.
  - OOM, memory-pool and mipmap guards.
  - The full source is published as patches `0053`–`0060` in `tools/vitagl/patches-post/`. They rebuild a library whose code is instruction-identical to the shipped one (LGPL-3.0-or-later).
- **Renderer:**
  - Render state split into independent tracks, a TEV uniform cache, an MRU program, and packed texture-bind tracking.
  - Stencil and alpha-to-coverage state caching, opaque draw sorting, and a deferred display clear.
  - The texture memo grew from 256 to 1,024 entries and now checks live remaps.
- **Front end:**
  - Little-endian XF writes, a thread-safe fog memo, and texture-matrix bake and matrix-delta checks.
  - A Quality-mode lock-free hand-off ring.
  - The command publish step is configurable (`GXV_PUBLISH_STEP_KIB`, default 32), so Beach Bowl's ocean is sent as one grid again.
- **Build:**
  - ThinLTO across the renderer and GX layers.
  - A compiler profile recorded on the 3.2 code under an emulator (21 routes, 19,028 functions), with hot-function link ordering.
- **Runtime:**
  - Flush-to-zero floating point off the game thread only, so multiplayer lockstep is unchanged.
  - A lock-free 64-bit fast clock, condition-variable waiter coalescing, and safer file seeks, stdio locks and thread-local storage.
  - Non-blocking HTTPS polling.
- **Diagnostics:**
  - New `vitagl32:` start-up log line showing which graphics-library options are on.
  - `GXV_STOCK_SIM=1` now really turns the 4th core off.

</details>

---

## Checksums (SHA-256)

| File | SHA-256 |
|---|---|
| `Galaxy-Vita.vpk` (`SMGV00001` / `03.20`) | `0a09394b44bc86e6c64ee2db089203607299d6e892b74fbbcdeaffcaf85ecd11` |
| `eboot.bin` (inside the VPK) | `f7e06d247c3c2589440e1ba1e78725f9c0d888d24f94bb472d540b71a38ddf7f` |
