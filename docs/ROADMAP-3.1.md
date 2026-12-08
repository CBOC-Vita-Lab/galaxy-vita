# Super Mario Galaxy Vita — 3.1 Master Roadmap

Items scoped for **3.1** following the **3.0.4** maintenance release (`v3.0.4`, shipped on the Wave 6 `b4d4c2a9` 5,401-shader seed pack). Work is grouped into clear waves so **zero-rebake bug fixes and CPU/sync wins** can be validated independently before locking the single **Wave 7 shader re-harvest**. Every performance item below requires a hardware A/B benchmark and visual-exactness check on real PS Vita hardware before promotion to default.

---

## 1. Immediate Bug Fixes & Open Community Issues / PRs (Zero Shader Re-Bake)

### 1.1 Confirmed Code Bugs in 3.0.4
1. **Live `%zu` printf format bug (`vita/vgx-game/wait_wrap.cpp:76`):**
   - `"sentinel: active (%zu blacklisted..."` uses C99 `%zu`, which VitaSDK newlib does not support (prints malformed output / corrupts varargs).
   - **Fix:** Change to `%u` with `(unsigned)bad`, and add an automated CI printf format-specifier check (`check_printf_args.py`) blocking `%zu`/`%zd`/`%jd` across all Vita TUs.
2. **Cortex-A9 MHz probe loop alignment (`vita/vgx-game/entry.cpp:430,443`):**
   - `MeasureArmMHz()` and `MeasureArmMHzQuick()` currently use `.balign 4`.
   - **Fix:** Upgrade both loops to `.balign 8` to eliminate Cortex-A9 dual-issue alignment jitter (~990 vs ~496 MHz misreads) that can distort `DeferredArmClockRequest()` decisions.

### 1.2 High-Priority Open GitHub Issues & PRs
3. **Issue `#50` — Extreme 1 FPS lag in Freezeflame Galaxy cold water (ROOT-CAUSED):**
   - `MarioActor::drawColdWaterDamage()` (`decomp/src/Game/Player/MarioActorSpecialDraw.cpp:561-608`) was missed when `MarioActor::drawRasterScroll()` (lines `659-700`) received its `#ifdef TARGET_PC` single-EFB-copy fast path.
   - Whenever Mario enters cold water, `drawColdWaterDamage()` runs the legacy Wii/GC strip loop: **2× `GXDrawDone()` stalls + 115× 4-pixel-tall `GXCopyTex()` EFB copies + 456× `GXBegin(GX_LINES)` draws every single frame**, cratering performance to ~1 FPS.
   - **Fix:** Give `drawColdWaterDamage()` the single-EFB-copy `sRasterImage` fast path, and batch all scanline strips in both `drawColdWaterDamage()` and `drawRasterScroll()` into **1 single `GX_QUADS` (or strip) draw call** instead of 456 separate `GXBegin`/`GXEnd` calls per frame (**1 FPS → full-speed 60 FPS**).
4. **PR `#40` & Issues `#31`, `#32`, `#38`, `#39` — Bee Mushroom transformation crash (Mario & Luigi):**
   - `DisplayListMaker` allocates `mPrgFlag`/`mCurFlag` for 9 materials, then encounters a 10th material → out-of-bounds read in `DisplayListMaker::diff()` plus a 448-byte write into a 64-byte display-list buffer.
   - PR `#40` adds a bounds check in `diff()` and `J3DDisplayListObj::regrowForDiff()`. For 3.1, diagnose *why* the material count grows from 9 to 10 during Bee transformation (model/material table swap) and fix cleanly without leaking or unbounded reallocation.
5. **Issue `#43` — Good Egg Galaxy Star 2 glass capsule glare:**
   - Multiple 3.0.3 reports of blinding, mostly opaque glare inside the glass capsule.
   - **Investigation leads:** Check `decomp/src/Game/MapObj/BrightObj.cpp:58` (`BrightOpaqueTriangleFilter` skipping `CollisionFloorCode_Glass` / `GlassIce`), indirect EFB capture scale, bloom fold intensity, and additive rim-light specular inside enclosed glass spheres.
6. **Remaining open player reports to reproduce, fix, or close on 3.1 hardware:**
   - **Visual/Stage:** `#21` Matter Spatter Galaxy flashing/black ground, `#18` Bowser's Dark Matter Plant (2nd Bowser battle), `#17` Dusty Dune Star 2, `#16` Ghostly Galaxy Star 1 (floor reveal), `#8` Observatory Terrace/Fountain dome floor textures, `#5` Mario eyes edge cases.
   - **Crashes/Audio/Input:** `#12`/`#13`/`#19`/`#23` Beach Bowl & Sea Slide underwater crashes, `#7` game music stopping (retest against 3.0.4's `SceKernelLwCondWork` AI clock + NEON resampler + 3.1 audio port reopen), `#36` stick communication blocked on launch/settings, `#9` dialogue frame skips, `#11` 1st Bowser cutscene, `#14` misc bugs.
   - **Triage / Close if already resolved:** `#10` joystick pointer aiming (shipped in 3.0.x), **PR `#41`** loading-screen livelock (already superseded by `GXV_DRAWDONE_OTHER=1` default in 3.0.4), and **PR `#42`** Cloudflare DO reset short-retry + error logging (already live in `server/src/worker.js:262-272`).

---

## 2. No-Rebake Performance, Pacing, CPU & Memory Wave

All items in Section 2 preserve full binary compatibility with the Wave 6 shader cache and can be A/B tested on hardware right away.

### 2.1 Fast Clocks & Native Microsecond Waits
1. **Validate in-tree fast-clock & native-wait patches (`tmp/claude-1207/` `01`–`03`):**
   - `01-fastclock-steady-now.diff`: Adds `platform/include/port/vita_fastclock.h` (`port::SteadyNow()` / `port::NapUs()`) and replaces `std::chrono::steady_clock::now()` (`~5.8 µs`/call on Vita) across `vgx_backend_gl.cpp`, `vgx_texcache.cpp`, `vgx_hdtex.cpp`, and `vgx_texcomp.cpp` (~30 µs/picture + ~4 ms per 300-texture stage load).
   - `02-galaxy-nap-and-clock.diff`: Replaces `sleep_for(50us)` (~378 µs real sleep on VitaOS) in `platform/src/gx/vgx_galaxy.cpp:3969,4002` with `port::NapUs(50)` (`sceKernelDelayThread`), and routes `HrwFeelNowMs()` through `SteadyNow()`. **Hardware A/B watch:** polling frequency increases ~7×; check Core-0 CPU and `WakePlayer()` syscall overhead when the player thread sleeps.
   - `03-os-timer-native-sema.diff`: Replaces `sTimerCv.wait_for()` (~500 µs floor) in `platform/src/os/os_alarm.cpp:255-282` with a Vita-native `SceUID sTimerSema` timed wait. **Hardware A/B watch:** verify alarm-driven retrace/audio stability and 5-second hitch counters.
2. **Global libc `gettimeofday()` override (supersedes per-file clock patches):**
   - Provide a strong Vita `gettimeofday()` backed by `sceKernelGetProcessTimeWide()` + a one-time boot wall-clock epoch (resynced on resume).
   - Automatically accelerates *every* `steady_clock::now()`, `system_clock::now()`, `sleep_for`, `wait_for`, `q30lock.h:268` (~1.5–2.0 ms/s wasted in Quality 30), `core3_budget.h`, `par_exec.h`, `thp_video.cpp`, and `os_thread.cpp` (`5.8 µs → 0.3–1.0 µs`; **~0.1–0.5 ms/frame**).

### 2.2 Lock-Free Fast-TLS & Hot Synchronization Primitives
3. **Strip both `dmb ish` barriers from `__wrap___emutls_get_address` (`vita/vgx-game/fast_tls.c:79,85`):**
   - Replace the two `__ATOMIC_ACQUIRE` loads with a single-word relaxed `g_emu_gate` (1 `ldr` + 1 `cbz` fast path after one-time init), saving **~33–66 ns per `thread_local` lookup** across all hot threads.
4. **Convert remaining hot `std::mutex` / `std::condition_variable` sites to `port::LwMutex` / `port::LwCond`:**
   - `platform/src/audio/ai_dsp.cpp:158-245` (`sJobMutex`/`sJobCv`/`sDoneCv` — ~1,500+ pthread mutex/CV ops/sec with `GXV_AUDIO_THREAD=1` default). **Contract reminder:** always hold the `LwMutex` across `notify_one()` / `notify_all()`.
   - `platform/src/gx/vgx_galaxy.cpp:3608-3773` (`sPlMtx`/`sPlCv` — pairs directly with `02-galaxy-nap-and-clock.diff`).
   - `platform/src/os/os_thread.cpp:1223` (`cpu1Wait` `wait_for(200us)`).
   - Benchmark `vgx_twocore_impl.h:204` / `vgx_twocore_b.cpp:142` `Nap(20)` separately on hardware (only switch from `sleep_for` if Core-B time-slicing stays balanced).

### 2.3 Upgraded NEON Small-Copy Interceptor (`GXV_SMALLCOPY=1`)
5. **Overhaul `vita/vgx-game/smallcopy_wrap.cpp` and enable `GXV_SMALLCOPY=1` (~0.5–1.5 ms/frame CPU):**
   - Replace the 20 KiB `g_gran`/`g_page` address table + `sceKernelGetMemBlockInfoByAddr` + `sceKernelAlloc/FreeMemBlock` wrap with a **2-instruction uncached CDRAM address range check**:
     ```c
     ((uintptr_t)p - 0x60000000u) < 0x20000000u
     ```
     This preserves the `sc55` uncached-CDRAM HUD-flicker safety guard with zero lookup-table maintenance or stale-mapping races.
   - Wrap `memcpy`, `memmove`, `memset`, and `sceClibMemcpy` with **64-byte unrolled NEON (`vld1`/`vst1`) + `__builtin_prefetch(src + 256)`** and a safe backward-overlap `memmove` path.
   - **CRITICAL ARM RTABI RULE (supersedes earlier roadmap note):** **NEVER use NEON inside `__aeabi_memcpy*`, `__aeabi_memset*`, or `__aeabi_memclr*`!** ARM RTABI §5.3.4 requires `__aeabi_mem*` helpers to preserve all VFP/NEON registers (`q0–q15`); clobbering them corrupts compiler-scheduled FP/NEON code. Leave `__aeabi_mem*` integer-only or unwrapped.
   - Gate promotion on a 30-minute multi-galaxy hardware soak.

### 2.4 Compiler Flags, Segregated Allocator & Untapped Engine Switches
6. **`-fno-threadsafe-statics` for single-threaded `decomp/` (`vita/CMakeLists.txt`, 1,834 TUs):**
   - Eliminates `__cxa_guard_acquire` + `dmb` overhead on function-local statics and shrinks `.text` (~1–2% game-thread CPU).
   - Apply **only to `decomp/`** — do **not** enable globally on multi-threaded `vita/vgx-game/` or `platform/` (where `fd_guard.cpp` and cross-thread singletons rely on guarded static initialization).
7. **Lock-Free 3-Owner Segregated Slab `malloc` Arena + Large-Block Pool + `std::new_handler` Reserve:**
   - Route small transient heap allocations (16 B–4096 B) on the game, front-end, and render threads to per-owner lock-free slabs, removing contention on newlib's global `__malloc_lock` (targets **0 global heap allocs/frame** in steady gameplay).
   - **CRITICAL NEWLIB TRAP:** Uniformly intercept `_free_r` / `setvbuf` (or exclude `FILE*` stdio buffers from the slab arena) so `fclose()` never passes an arena-allocated buffer to unwrapped `_free_r()`.
   - Gate on a 30-minute fragmentation & multi-galaxy soak.
8. **Hardware A/B on existing `0`-default `GXV_*` switches (all include `=2` verification modes):**
   - `GXV_FEPLAN=1` — front-end draw-plan batching (~0.5–1.5 ms FE CPU on mixed display lists).
   - `GXV_AREA_GRID=1` & `GXV_GRAV_GRID=1` — spatial grids for `AreaObj` and `GravityVector` lookups (~0.1–0.4 ms game CPU).
   - `GXV_TEX_COMPRESS=1` — async Core-3 DXT1/DXT5 texture compression for large runtime textures.
   - Quality-mode `GXV_SILH_GATE=1` + `GXV_SILH_OCC=1` — silhouette occlusion gating (~0.5–0.8 ms GPU on Quality 30 fallback stages).
   - Stack-allocate `warp31::FindProjection`'s `[64]` histogram array to eliminate a per-first-picture `std::vector` heap allocation.

### 2.5 Cortex-A9 Microarchitecture & Cold-Boot Optimization
9. **Hot-path Cortex-A9 cleanup:**
   - Replace integer `%` (`__aeabi_uldivmod` / `__udivsi3`, 80–200 cycles on Cortex-A9) in draw/job ring buffers with power-of-2 bitmasks (`RingIndex`), and clean up constant 64-bit divides in `os_alarm.cpp:76-77`.
   - Replace hot per-draw `std::unordered_map` lookups with power-of-2 open-addressing tables or a 256-entry direct-mapped L1 cache (`HotFind<Map>`).
   - Audit `std::atomic<uint64_t>` and `memory_order_seq_cst` double-`dmb` patterns; align cross-core shared structs to `alignas(64)` (eliminating ~110 ns Cortex-A9 cacheline ping-pong); coalesce scattered `thread_local` variables; CAS-publish lazy singletons; pre-fault large arena allocations at boot (`mem_touch_pages`).
10. **Faster cold boot (~1.5–2.5 s saved):**
    - Temporarily boost render-thread priority to `0x4E` around `vglInit` and overlap `hdtex::Install` initialization.

### 2.6 Full-Pipeline PGO & Live-Vita Sampler Linker Ordering
11. **Multi-layer PGO + I-cache layout:**
    - Record a fresh full-route hardware Clang IR PGO profile (`smg.profdata.gz`) after Wave 7 / `GXV_SMALLCOPY=1` / tiled RT land.
    - Add **GCC 15 PGO (`-fprofile-generate` / `-fprofile-use` with lightweight Vita profile runtime)** specifically for `libvitaGL.a`, which is currently unprofiled.
    - Add a **live-Vita PC/stack sampler (`GXVSAMP1`, READY-vs-RUNNING thread state)** to feed `tools/pgo/gen_section_order.py` so the hottest game, front-end, and `vitaGL` functions pack into contiguous 32 KiB L1 I-cache pages.

---

## 3. Wave 7 Shader Pack, GPU & Upstream `vitaGL` Bundle (Single Re-Harvest)

These changes modify generated `.gxp` shader binaries, `libvitaGL.a`, or `GXV_VGL_ID`, so they ship together in **one cohesive Wave 7 shader harvest** (one seed-pack update for players).

### 3.1 Fragment-Only FP16 Shader Compiler Upgrade (~1.5–3.0 ms/frame GPU)
1. **`compiler_fastprecision = 1`, `compiler_fastint = 1` (fragment shaders only) + `vglMul(half)` overloads:**
   - Enable `SHARK_ENABLE` for `compiler_fastprecision` and `compiler_fastint` on **fragment shaders only** — NEVER vertex shaders (keeps projection, skinning, and fog at full FP32 to prevent vertex jitter or seam cracks).
   - Add `half` / `half2` / `half3` / `half4` overloads for `vglMul` in `vitaGL` `utils/glsl_utils.c` so `GXV_FS_HALF=2` TEV stages remain in native SGX543 USSE FP16 ALU pipelines instead of silently widening to `float`.
   - **Numeric precision guards:**
     - Apply a `6.1e-5h` epsilon floor (`--half-eps`) to `log2` and `rsq` inputs to prevent FP16 NaN/Inf black or white pixel speckles.
     - Keep normal/tangent transforms and Fresnel `exp2(fres * log2(fa))` expressions in **FP32** (zero CPU cost; eliminates FP16 Fresnel blow-out on water, glass, and glossy metals).
     - Emit `tex2Dlod(..., float4(uv, 0, 0))` for non-mipmapped and LUT texture lookups to eliminate unused SGX543 screen-space gradient ALU ops.
   - **MANDATORY cache isolation guard:** `vitaGL` hashes shader cache entries by GLSL source text only, NOT compiler flags. Wave 7 **MUST rotate `GXV_VGL_ID` / shader cache directory key** so FP16 Wave 7 `.gxp` files never mix with Wave 6 FP32 binaries.
   - **Baker/cache hardening:** Suppress CG warning `7203` on register-spill retries, add `opt=1` fallback on compile spill, and write cache files atomically (`.tmp` → `fsync` → rename + `.bak`).
   - **Full Wave 7 harvest coverage:** Include all standard tour galaxies plus action/edge routes (`CosmosGardenGalaxy` Gusty Garden, `PeachCastleGardenGalaxy`, `FreezeflameGalaxy` cold water, bosses, Bee/Boo/Ice/Fire/Spring power-ups, and MP avatars/menus).

### 3.2 Upstream `Rinnegatamante/vitaGL` Cherry-Picks (Oct 30 → Nov 30, 2026)
2. **Pull verified upstream `vitaGL` fixes & optimizations since `9bf3e3f`:**
   - `f9990d6` + `9da8357`: Double-buffered GC purge queue, full GC drain in unsafe allocator, and synchronous `frame_purge_idx` advance in `vglSwapBuffers` (eliminates VRAM/CDRAM reclaim hitches).
   - `38e5967`: Fix potential use-after-free of framebuffer textures.
   - `c5f2359`, `a5c5448`, `7fac544`: Optimizations and fixes for `STRICT_DRAW_COMPLIANCE` (used by Galaxy).
   - `fcf8497`: Skip index buffer scanning for disabled vertex attributes in `glDrawElements`.
   - `ee07531`: Faster builtin `memset` in custom heap headers.
   - `8647920`: Fix `GL_FRONT`/`GL_CW` cull mode; `8f53fee`: stale colorsurface check in `glReadPixels`; `a226645`: VBO `mapped` init in `glGenBuffers`; `ae11edd`/`64402e4`: VBO double-free & spec compliance; `e2c088f`: unlinked `glGetUniformLocation` crash fix; `12f2867`: dirty-only `textureSize` uniform uploads; `74c5a4a`: `glFinish` deadlock fix.
   - **CRITICAL `NO_DEBUG=1` WARNING (supersedes earlier roadmap note):** Do **NOT** blindly compile `libvitaGL.a` with `NO_DEBUG=1` — `tools/vitagl/README.md:171` warns that `NO_DEBUG=1` enables `-DSKIP_ERROR_HANDLING`, stripping OOM and out-of-handles early-outs that Galaxy relies on. Instead, disable only `HAVE_SHARK_LOG` / `LOG_ERRORS` unless every skipped error path is explicitly audited.

### 3.3 Tiled Render Targets & Tiled Offscreen Depth/Stencil (~0.5–1.5 ms/frame GPU)
3. **Wire `GXV_VGL_TILED_RT=1` + add Tiled Offscreen Depth/Stencil:**
   - Patch `0044-vp34-aniso-scope-tiled-targets.patch` already exposes `vglSetRenderTargetTiled` in `libvitaGL.a`, but `vgx` does not wire it yet.
   - Enable tiled color surfaces (`SCE_GXM_COLOR_SURFACE_TILED`) and tiled offscreen depth/stencil (`SCE_GXM_DEPTH_STENCIL_SURFACE_TILED` with `VGL_ALIGN(h, 32)` height alignment) for SGX543 TBDR bandwidth savings.
   - **Constraint:** Keep `LINEAR` layout strictly for shader-sampled EFB depth textures; verify EFB copies, indirect capture, bloom, and 2× MSAA downscale for zero visual or alignment regressions.

### 3.4 Advanced `vitaGL` Upload, Streaming & Draw-Cache Upgrades
4. **`vglReserveCompressedMips` (zero-stall DXT1/DXT5 uploads):**
   - Replace patch `0045`'s blocking `sceGxmTransferFinish()` path with pre-reserved compressed mip allocations (**~10–15 ms saved per compressed upload**, removing mid-stage upload hitches).
5. **Cached Vertex/Index Streaming (`VGL_STREAM_CACHED`) + `kuKernelFlushCaches` (~0.5–1.0 ms/frame CPU):**
   - Add `vglSetupCachedStream` + `vglSetStreamFlushAtScene` to allocate dynamic per-frame vertex/index rings in cached memory and explicitly flush via `kubridge` (`kuKernelFlushCaches`), automatically falling back to uncached CDRAM when `kubridge.skprx` is not installed.
   - **Audit requirement:** Verify `vglAllocFromScratch()` bypass paths so scratch-ring draws cannot skip the cache flush.
6. **Uniform History Ring (`VGL_DRAWCACHE_UNIHIST`, 4-slot):**
   - Track the last 4 bound uniform snapshots to cut redundant `sceGxmReserveFragmentDefaultUniformBuffer` / uniform re-uploads across alternating draws.
7. **`SceGxmPrecomputedDraw` 2-way cache (`VGL_PC_INFLIGHT=4`, 256-byte aligned):**
   - Cache precomputed GXM draw packets for repeated static geometry draws; benchmark specifically on Observatory, Honeyhive, and Bowser stages.
8. **Idle FBO Eviction (`GL_TARGET_BUDGET_MB`) & FP16 VS-UV CAS Sharpen:**
   - Evict unused offscreen render targets under a configurable CDRAM budget during long multi-galaxy sessions.
   - Move 5-tap CAS sharpen neighbor UV offsets into vertex-shader varyings with FP16 fragment math to trim post-process ALU cost.

---

## 4. Stability, Watchdog, Audio, I/O & UX Polish

### 4.1 Watchdog, Crash Forensics & Runtime Hardening
1. **Harden `HangWatchMain` (`vita/runtime/memory.cpp:727-787`):**
   - Add an **F2 `>2 s` wall-clock jump guard** so PS-button pauses and Vita sleep/resume never trigger false hang traps.
   - Pin the watchdog to Core 2 at high priority (`0x38`), call `sceIoSyncByFd()` before exiting on dump, and query `sceKernelGetLwMutexInfoById()` to log the exact locked LW-mutex owner/name on deadlocks.
2. **Boot-truncated `crash.txt` + Guest MEM1/MEM2 FAR Decoder:**
   - Truncate stale crash dumps cleanly at boot and decode Guest MEM1/MEM2 Fault Address Register (FAR) addresses into readable arena/heap names in crash logs.
3. **Thread-Safe Newlib Stdio & Pthread Stack Floor:**
   - Wrap `__sfp` / `__sfp_lock_acquire` / `__sfp_lock_release` so concurrent `FILE*` opens across main, audio, HDtex, and logging threads cannot race newlib's global `FILE` pool.
   - Wrap `pthread_create` to enforce a **128 KiB minimum stack** (up from 32 KiB default — directly protects `mp_core_sys.cpp:252` and helper threads).
   - Route diagnostic logging through an async `fopencookie` ring buffer so `--logging` A/B builds do not distort frame-time measurements.

### 4.2 Audio & Storage I/O Resilience
4. **Vita Audio Output Hardening:**
   - Probe `sceAudioOutGetRestSample()` after suspend/resume and run a 3-attempt port reopen if VitaOS invalidated the audio handle.
   - Apply a 2 ms linear fade-out/fade-in across underruns and resume boundaries to eliminate pops/clicks.
   - Add a **250 ms gap filter** to the audio PI rate follower and a **3–4 frame underrun recovery margin** to prevent pitch warble or oscillation after loading hitches.
5. **Storage I/O Resilience & `uma0:` Fallback:**
   - Switch hot ISO/FST/HDtex reads to single-syscall raw `sceIoPread` with automatic retry on SD2Vita wake `ENODEV` (`0x80010013`) after sleep/resume.
   - Support `uma0:data/smg/` fallback alongside `ux0:data/smg/` for players keeping ISOs and HD texture packs on secondary storage.

### 4.3 Controls, UI, Localization & Console QA Harness
6. **Controls & Accessibility:**
   - Hardware A/B **`SCE_CTRL_MODE_ANALOG_WIDE`** for finer 360° movement and pointer precision.
   - Evaluate optional **gyroscope fine-aim assist** and soft **Pull-Star magnetic target-assist** toggle for handheld play.
7. **LiveArea & Localization (`#3`, `#20`, `#22`):**
   - Add clean LiveArea asset sync (`app_livearea_sync`) and evaluate community LiveArea themes (`#3`, `#20`).
   - Add Spanish/French localization for the custom Vita settings/online UI (`#22`) and clearer PAL/NTSC ISO guidance.
8. **Automated Console QA Harness (`tmp/claude-1207/04-console31-oled-lock.diff` + relay hardening):**
   - Apply `04-console31-oled-lock.diff` to `tools/console31/make_jobs.py` (30 s periodic OLED `screen off` + `../.vita-lock` guard — never sending `screen off` before `t = 6 s`).
   - Delete `ux0:/data/vitacompanion/plane0.bmp` over FTP before `capture` and fail on missing capture files to eliminate stale-screenshot false passes.
   - Add a vblank-gap present-window histogram to `fps:` / `stutter-5s` diagnostic logs to catch single-frame pacing hitches.

---

## 5. Multiplayer, Online Ops & Kernel Module Policy

1. **2-Player Co-Star Luma on PlayStation TV (Multi-Controller Support):**
   - Port multi-port DS3/DS4 polling (`RefreshSlots(true)` + `sync_hotplug()`) so a second paired DualShock 3 or DualShock 4 controller on PS TV drives Super Mario Galaxy's native 2P Co-Star Luma pointer (collect/shoot Star Bits, freeze enemies, assist jumps).
2. **Two-Vita Physical Hardware Multiplayer QA Pass:**
   - Execute full 2-Vita physical test matrix: Nearby Adhoc + Online room codes, late join/leave, boss sync, 4P heavy scenes, and post-sleep reconnect recovery.
3. **Piggybacked Live Lobby Activity Telemetry (Zero Extra Requests):**
   - Return `{ online, searching, inMatch, lastMatchMs }` piggybacked on existing `/v1/info` and queue poll responses so players can see live online activity without increasing Cloudflare Worker traffic.
4. **Cloudflare Free-Tier Durable Object Budget Rebalance (`F2`):**
   - Rebalance shared daily DO request caps across hosted Vita online services so aggregate daily usage stays comfortably under the 100k/day free-tier ceiling (`35k` SMG / `35k` (`38k` DO) MSC / `6k` Adhoc).
5. **Optional Bundled `core3.skprx` Policy Decision:**
   - Evaluate keeping 3.1 100% pure userland (requiring user-installed `CapUnlocker`) vs shipping an opt-in ~2 KiB `app0:module/core3.skprx` loaded via `taiLoadStartKernelModule` with:
     - Persistent `core3_unlock.pending` boot-loop guard;
     - Physical path resolution via `sceAppMgrAppParamGetString`;
     - Never-unload policy + post-resume `core3_reprobe()` + automatic Core-2 dynamic fallback;
     - Explicit user opt-in and `GXV_CORE3_AUTO=0` kill-switch.

---

## 6. Confirmed Hardware Dead Ends & Guardrails (Do Not Port / Watch Out)

Documented from prior PS Vita hardware testing so 3.1 development does not waste time or introduce regressions:

- **NEVER enable `FPSCR.FZ` (flush-to-zero):** `fpbits.h:4` requires IEEE-754 gradual underflow.
- **NEVER use NEON inside `__aeabi_mem*`:** Violates ARM RTABI §5.3.4 (`q0–q15` must be preserved).
- **NEVER blindly enable `NO_DEBUG=1` in `libvitaGL.a`:** Turns on `-DSKIP_ERROR_HANDLING` and strips OOM/handle early-outs Galaxy needs.
- **NEVER enable `GXV_COLOR_LOADSKIP`:** Causes GXM error `0x805B0000` on retail Vita hardware.
- **NEVER enable `compiler_fastprecision=1` on Vertex Shaders:** Causes vertex jitter, seam cracks, and skinning/fog artifacts.
- **NEVER emit `aligned(8)` / `vst1.64 :64` on unaligned guest pointers:** Triggers Cortex-A9 alignment data abort (DFSR `0x801`).
- **Watch GCC 15 codegen edge cases:** Audit `-O3` auto-vectorization (`vld4.32 :256` alignment) and GCC 15.2 `vsetq_lane_f32` miscompiles when building `libvitaGL.a` or C/C++ runtime modules.
- **NEVER ship a kernel PL310 L2 prefetch plugin:** Hardware-measured *slower* on PS Vita (28.3 vs 28.7 fps due to L2 cache thrashing).
- **NEVER call `sceKernelGetThreadRunStatus`:** VitaSDK 2-arg header mismatch causes a data abort.
- **NEVER send `screen off` before `t = 6 s`** in automated Vita console test jobs (causes display/capture race).
- **NEVER place `std::atomic` variables in uncached CDRAM:** Cortex-A9 `ldrex`/`strex` stalls or faults on uncached memory.
- **NEVER use `sceDmacMemcpy` for small or cached copies:** Syscall + cache-maintenance overhead loses to CPU/NEON.
- **Previously rejected Galaxy switches (confirmed negative or unstable):** `GXV_GX_DEDUP`, `GXV_FE_TWOCORE`, `GXV_PAR_DL_VIEW`, `GXV_VTXPACK`, `GXV_EFBSWAP2`, `GXV_J3DNATIVE`.
