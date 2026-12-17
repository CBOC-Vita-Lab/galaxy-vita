# Historical note: how the 3.1.x libvitaGL.a was built (9 Dec 2026)

> **For 3.2 (`vdeps-32`):** use `tools/vitagl/build-release.sh vdeps-32` (backed by `tools/vitagl/prepare-source.py`), which applies the entire patch stack (`patches/0001`–`0042` + `gpu_timers.py` + `fbo_msaa.py` + inline option transforms + `GXV_SHADER_CACHE_READER` + `patches-post/0038`–`0060`) cleanly onto upstream `9bf3e3f4e55efd1f4a191b179144f7f9a98cd925` with zero rejects and reproduces `vdeps-32`. The files in this `dec9/` folder are preserved as the historical reproducibility record for 3.1.0–3.1.2.

In 3.1.x, the older `tools/vitagl/build-release.sh` no longer applied cleanly to `9bf3e3f` (`patches/0020` and several later ones failed under strict `git apply` before the inline option transforms ran). The 3.1 library (9 Dec 2026, used by 3.1.0 and 3.1.1) was built from an already-patched source tree instead (the "Dec 8 tree": upstream + the series as it stood on 8 Dec), with the flags of `build-vitagl.sh` and the Wave 7 option list of `build-release.sh`.

* `dec8-to-dec9-full.patch`: everything between the Dec 8 tree and the source of the 9 Dec library (the rest of patch 0050, plus the
  edits below).
* `0050b-dec9-handedits.patch`: the edits that were in the 9 Dec library but in no patch file, recovered by disassembling the 9 Dec
  archive members (glClear's depth-write handling, the 0046/0047 forms in buffers.c / gpu_utils.c / custom_shaders.c). With both, a
  rebuild of the Dec 8 tree gives all 32 archive members byte-identical to the 9 Dec library (only the `ar` time stamps differ).
* 3.1.2 adds `patches-post/0051` (Strikers hardening: texture-unit gap sampler, failed render-target creation, frame delete) and `0052`
  (the uniform-history compare in NEON) on top of that.
