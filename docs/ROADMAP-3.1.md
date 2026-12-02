# Super Mario Galaxy Vita — 3.1 Roadmap

Items deliberately deferred out of the **3.0.4** maintenance release so 3.0.4 stays 100% compatible with the shipped **Wave 6 (`b4d4c2a9`) 5,401-shader seed pack**, pure userland (zero kernel modules inside the VPK), and low risk. Each item below is scheduled for **3.1** with its own hardware A/B benchmark and visual-exactness verification pass.

---

## 1. Wave 7 Shader Pack & GPU Fragment Optimizations (Requires Full Re-Harvest)

These changes alter generated `.gxp` shader binaries or `GXV_VGL_ID` and therefore belong together in a single **Wave 7** hardware shader harvest so players only download one new seed pack:

1. **Fragment-only `fastprecision` / `fastint` (`compiler_fastprecision = 1`, `compiler_fastint = 1`) + `vglMul(half)` overloads:**
   - Enable `SHARK_ENABLE` for `compiler_fastprecision` and `compiler_fastint` on **fragment shaders only** (never vertex shaders — keeping vertex projection, skinning, and fog at full FP32 to prevent jitter or seam cracks).
   - Add `half` / `half2` / `half3` / `half4` overloads for `vglMul` in `vitaGL` `utils/glsl_utils.c` so FP16 (`GXV_FS_HALF=2`) TEV stages stay in SGX543 USSE native half-precision ALU pipelines without silently widening back to `float`.
   - **Expected gain:** **~1.5–3.0 ms/frame GPU** on fill-rate-heavy stages (Observatory, Honeyhive, Beach Bowl, Melty Molten, Quality 30 2× MSAA), unlocking higher sustained native `960×544` 60 FPS headroom.
   - **Verification gate:** Visual diff against Wave 6 float reference on eyes, water, refraction, shadows, and lighting; full Wave 7 hardware tour across all galaxies, bosses, power-ups, and multiplayer menus.

2. **`libvitaGL.a` built with `NO_DEBUG=1`:**
   - Strips runtime GL error-tracking overhead from hot draw calls (~0.2–0.4 ms/frame render-thread CPU).
   - Alters `GXV_VGL_ID`, so bundle directly into the Wave 7 `libvitaGL.a` build alongside item 1.

3. **Tiled Render Targets (`GXV_VGL_TILED_RT=1`) + Tiled Depth/Stencil A/B:**
   - Patch `0044-vp34-aniso-scope-tiled-targets.patch` already wires `vglSetRenderTargetTiled` in `libvitaGL.a`.
   - Benchmark tiled color + depth/stencil surfaces (`SCE_GXM_COLOR_SURFACE_TILED` / `SCE_GXM_DEPTH_STENCIL_SURFACE_TILED`) on real Vita hardware for SGX543 TBDR bandwidth savings (~0.5–1.5 ms/frame GPU), checking EFB copies, depth sampling, bloom, and MSAA downscale for any alignment or readback regressions.

---

## 2. CPU, Memory & Hardware-Gated Engine Upgrades

4. **NEON Small-Copy Interceptor (`GXV_SMALLCOPY=1` + `__aeabi_memcpy*` / `__aeabi_memset*` / `__aeabi_memclr*`):**
   - `vita/vgx-game/smallcopy_wrap.cpp` already exists (`default 0`) and bypasses VitaOS's `sceClibMemcpy` syscall overhead (~190 ns/call) for small copies.
   - Resolve the earlier `sc70` stability investigation, extend coverage to `__aeabi_memcpy`, `__aeabi_memcpy4`, `__aeabi_memcpy8`, `__aeabi_memset`, `__aeabi_memclr`, and verify with a 30-minute multi-galaxy hardware soak.
   - **Expected gain:** **~0.5–1.5 ms/frame CPU** across game, front-end, and render threads.

5. **Cached Vertex/Index Streaming (`VGL_STREAM_CACHED`) + `kuKernelFlushCaches`:**
   - Switch dynamic per-frame vertex/index ring memory from uncached `SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW` to cached memory with explicit cache flush via `kubridge` (`kuKernelFlushCaches`), falling back automatically to uncached memory if `kubridge.skprx` is not installed.
   - **Expected gain:** **~0.5–1.0 ms/frame CPU** on geometry-heavy scenes (Observatory, Bowser stages).

6. **Lock-Free Render-Thread `malloc` Arena:**
   - Route small render-thread transient allocations away from newlib's global heap lock (`__malloc_lock`) to eliminate cross-core contention between the game thread, front-end worker, and render thread.
   - Requires a dedicated 30-minute memory fragmentation & soak verification on console.

---

## 3. Optional Kernel Module Policy & Hardware UX

7. **Optional Bundled `core3.skprx` (Automatic 4th-Core Unlock Without Manual `CapUnlocker`):**
   - Evaluate whether to ship an opt-in or bundled ~2 KiB `app0:module/core3.skprx` (loaded via `taiLoadStartKernelModule` with a persistent boot-loop pending guard and kept resident across restarts) so every HENkaku/Enso Vita without `CapUnlocker` automatically unlocks the 4th CPU core.
   - **Policy decision required:** Keep the release VPK 100% userland (requiring user-installed `CapUnlocker`), or adopt a signed/documented kernel helper with explicit user consent and kill-switch (`GXV_CORE3_AUTO=0`).

8. **2-Player Co-Star Luma on PS TV (Multi-Controller Support):**
   - Port multi-port DS3/DS4 polling (`np_vita_multipad`) so a second paired DualShock 3 / DualShock 4 controller on PlayStation TV drives Super Mario Galaxy's native 2P Co-Star Luma pointer (collect/shoot Star Bits, freeze enemies, assist jumps).

---

## 4. Open Issue Retests & Follow-Ups

- **Issue #43 (Sound glitch / crash during late-game / credits transitions):** Reproduce with a full playthrough save and verify whether 3.0.4's NEON resampler + `SceKernelLwCondWork` AI clock + `hdtex` resume reopen resolves it, or isolate any remaining JAudio2 / BGM stream edge case.
- **Issue #8 (Remaining edge-case visual/audio reports):** Retest on 3.1 Wave 7 hardware build and close any items confirmed resolved.
- **Fresh Full-Route Hardware PGO Profile:** Record an updated `smg.profdata.gz` directly on hardware once Wave 7 / `GXV_SMALLCOPY=1` / tiled RT land, feeding both Clang IR PGO and `tools/pgo/gen_section_order.py`.
