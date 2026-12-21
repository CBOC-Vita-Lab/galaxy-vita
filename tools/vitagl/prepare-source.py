#!/usr/bin/env python3
"""Prepare the patched vitaGL source tree from an upstream vitaGL git clone.

Applies the Galaxy port's full vitaGL patch stack (upstream 9bf3e3f + patches/0001-0042 +
gpu_timers.py + fbo_msaa.py + build-vitagl.sh inline option transforms +
GXV_SHADER_CACHE_READER hook + patches-post/0038-0061) cleanly with zero rejects.

Usage:
    python3 -I tools/vitagl/prepare-source.py --upstream <vitaGL-clone> --out <dest-dir>
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

DEFAULT_BASE_COMMIT = "9bf3e3f4e55efd1f4a191b179144f7f9a98cd925"


def norm_path(rest):
    if rest.startswith("src/"):
        return "source/" + rest[4:]
    if rest.startswith("source/"):
        return rest
    return "source/" + rest


def apply_patch_text(work, text, label):
    def sub_diff(m):
        return (
            f"{m.group(1)}{m.group(2)}/{norm_path(m.group(3))} "
            f"{m.group(4)}/{norm_path(m.group(5))}"
        )

    def sub_hdr(m):
        return f"{m.group(1)}{m.group(2)}/{norm_path(m.group(3))}"

    normalized = re.sub(
        r"^(diff --git )([ab])/([^\s]+) ([ab])/([^\s]+)",
        sub_diff,
        text,
        flags=re.M,
    )
    normalized = re.sub(
        r"^((?:---|\+\+\+) )([ab])/([^\t\n]+)",
        sub_hdr,
        normalized,
        flags=re.M,
    )

    proc = subprocess.run(
        ["patch", "-p1", "-f", "--no-backup-if-mismatch"],
        input=normalized,
        text=True,
        cwd=work,
        capture_output=True,
    )
    if proc.returncode != 0:
        sys.stderr.write(f"ERROR: patch failed: {label}\n")
        if proc.stdout:
            sys.stderr.write(proc.stdout)
        if proc.stderr:
            sys.stderr.write(proc.stderr)
        raise RuntimeError(f"patch failed: {label}")


def apply_patch(work, patch_path):
    with open(patch_path, "r", encoding="utf-8") as f:
        text = f.read()
    apply_patch_text(work, text, os.path.basename(patch_path))


def sub(path, old, new, count=1):
    with open(path, "r", encoding="utf-8") as f:
        s = f.read()
    c = s.count(old)
    if c != count:
        raise RuntimeError(
            f"{path}: expected {count} occurrences of {old[:80]!r}, found {c}"
        )
    with open(path, "w", encoding="utf-8") as f:
        f.write(s.replace(old, new))


def apply_inline_transforms(src_dir):
    # 1. vgl_log -> msc_vgl_printf (provided by the Galaxy host)
    sub(
        os.path.join(src_dir, "utils/debug_utils.h"),
        "#define vgl_log sceClibPrintf",
        '#ifdef __cplusplus\nextern "C"\n#endif\n'
        "int msc_vgl_printf(const char* format, ...);\n"
        "#define vgl_log msc_vgl_printf",
    )

    # 2. ALIGNED_POOL (16-byte alignment for circular data pool reservations)
    sub(
        os.path.join(src_dir, "vgl.c"),
        "uint8_t *vgl_reserve_data_pool(uint32_t size) {",
        "uint8_t *vgl_reserve_data_pool(uint32_t size) {\n"
        "\tsize = (size + 15u) & ~15u; /* ALIGNED_POOL */",
    )

    # 3. DEPTH_HINT (per-scene depth/stencil force load/store hints)
    g = os.path.join(src_dir, "gxm.c")
    sub(
        g,
        "static GLboolean scene_not_flushed = GL_FALSE; // Flag for when a scene had been forcibly flushed as last operation\n",
        """static GLboolean scene_not_flushed = GL_FALSE; // Flag for when a scene had been forcibly flushed as last operation
#ifdef DEPTH_HINT
static GLboolean depth_hint_valid = GL_FALSE;
static GLboolean depth_hint_load = GL_TRUE, depth_hint_store = GL_TRUE;
static framebuffer *depth_hint_fb = NULL;
void vglSetNextSceneDepthModes(GLboolean load, GLboolean store) {
	depth_hint_valid = GL_TRUE;
	depth_hint_load = load;
	depth_hint_store = store;
	depth_hint_fb = active_write_fb;
}
// Called right before sceGxmBeginScene with the scene's depth/stencil surface.
static void apply_depth_hint(SceGxmDepthStencilSurface *ds, framebuffer *fb) {
	GLboolean load = GL_TRUE, store = GL_TRUE;
	if (depth_hint_valid && depth_hint_fb == fb) {
		load = depth_hint_load;
		store = depth_hint_store;
	}
	depth_hint_valid = GL_FALSE;
	if (!ds)
		return;
	sceGxmDepthStencilSurfaceSetForceLoadMode(ds, load ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
	sceGxmDepthStencilSurfaceSetForceStoreMode(ds, store ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
}
#endif
""",
    )
    sub(
        g,
        """\t\t\tint r = sceGxmBeginScene(gxm_context, 0, gxm_render_target,
\t\t\t\tNULL, NULL,
\t\t\t\tgxm_sync_objects[gxm_back_buffer_index],
\t\t\t\t&gxm_color_surfaces[gxm_back_buffer_index],
\t\t\t\t&gxm_depth_stencil_surface);
#ifdef LOG_ERRORS""",
        """#ifdef DEPTH_HINT
\t\t\tapply_depth_hint(&gxm_depth_stencil_surface, NULL);
#endif
\t\t\tint r = sceGxmBeginScene(gxm_context, 0, gxm_render_target,
\t\t\t\tNULL, NULL,
\t\t\t\tgxm_sync_objects[gxm_back_buffer_index],
\t\t\t\t&gxm_color_surfaces[gxm_back_buffer_index],
\t\t\t\t&gxm_depth_stencil_surface);
#ifdef LOG_ERRORS""",
    )
    sub(
        g,
        """#ifdef HAVE_SHARED_RENDERTARGETS
\t\t\trender_target *fbo_rt = (render_target *)active_write_fb->target;
#ifdef RECYCLE_RENDERTARGETS
\t\t\tfbo_rt->last_frame = vgl_framecount;
#endif
\t\t\tint r = sceGxmBeginScene(""",
        """#ifdef DEPTH_HINT
\t\t\tapply_depth_hint(active_write_fb->depthbuffer_ptr, active_write_fb);
#endif
#ifdef HAVE_SHARED_RENDERTARGETS
\t\t\trender_target *fbo_rt = (render_target *)active_write_fb->target;
#ifdef RECYCLE_RENDERTARGETS
\t\t\tfbo_rt->last_frame = vgl_framecount;
#endif
\t\t\tint r = sceGxmBeginScene(""",
    )
    sub(
        os.path.join(src_dir, "vitaGL.h"),
        "void vglUseTripleBuffering(GLboolean usage);\n",
        "void vglUseTripleBuffering(GLboolean usage);\nvoid vglSetNextSceneDepthModes(GLboolean load, GLboolean store); /* DEPTH_HINT builds */\n",
    )

    # 4. UNIFORM_PINGPONG (two-arena uniform ring rollover without GPU drain)
    p = os.path.join(src_dir, "utils/gxm_utils.c")
    with open(p, "r", encoding="utf-8") as f:
        s = f.read()
    old_vars = "static uint32_t unif_rollovers = 0;\n"
    if s.count(old_vars) != 1:
        raise RuntimeError(f"{p}: expected 1 occurrence of unif_rollovers")
    s = s.replace(
        old_vars,
        old_vars
        + """#ifdef UNIFORM_PINGPONG
extern uint32_t vgl_unif_pool_gen;
static uint8_t *unif_spare = NULL;       // the other arena, kept allocated
static uint32_t unif_spare_fence = 0;    // the spare may be written once the GPU's notification value has reached this
static uint32_t unif_pp_fast = 0, unif_pp_waits = 0;
#endif
""",
    )
    old_setup = """\t\tunif_pool = vglAllocUniformPool();
\t\tvgl_log("[VGL_UNIFORM_LIFETIME] active=scene-retire-cache-migrate-v1 arena_bytes=%u peak_arenas=2\\n", UNIFORM_CIRCULAR_POOL_SIZE);"""
    if s.count(old_setup) != 1:
        raise RuntimeError(f"{p}: expected 1 occurrence of unif_pool setup")
    s = s.replace(
        old_setup,
        """\t\tunif_pool = vglAllocUniformPool();
#ifdef UNIFORM_PINGPONG
\t\tunif_spare = vglAllocUniformPool();
\t\tunif_spare_fence = 0;
\t\tvgl_log("[VGL_UNIFORM_LIFETIME] active=pingpong-v1 arena_bytes=%u arenas=2 (the scene is not ended at a rollover unless the GPU is behind)\\n", UNIFORM_CIRCULAR_POOL_SIZE);
#else
\t\tvgl_log("[VGL_UNIFORM_LIFETIME] active=scene-retire-cache-migrate-v1 arena_bytes=%u peak_arenas=2\\n", UNIFORM_CIRCULAR_POOL_SIZE);
#endif""",
    )
    a = s.index("static __attribute__((noinline, cold)) void vglRolloverUniformPool(")
    b = s.index("void *vglReserveUniformCircularPoolBuffer(")
    old_fn = s[a:b]
    new_fn = (
        """#ifdef UNIFORM_PINGPONG
static __attribute__((noinline, cold)) void vglRolloverUniformPool(uint32_t size, uint32_t reserved_size) {
	uint32_t vert_size = vgl_def_vert_buf ? VGL_ALIGN(vgl_def_vert_buf_size, 16) : 0;
	uint32_t frag_size = vgl_def_frag_buf ? VGL_ALIGN(vgl_def_frag_buf_size, 16) : 0;
	if (vert_size > UNIFORM_CIRCULAR_POOL_SIZE - reserved_size ||
		frag_size > UNIFORM_CIRCULAR_POOL_SIZE - reserved_size - vert_size) {
		vgl_log("[VGL_UNIFORM_LIFETIME] fatal: cache/request exceed backing capacity\\n");
		abort();
	}
	GLboolean resume = GL_FALSE;
	uint32_t leaving_fence;
	if ((int32_t)(*(volatile uint32_t *)query_fence.address - unif_spare_fence) < 0) {
		// The GPU is still working on scenes that use the spare arena: wait for everything, as the stock code does.
		resume = vglFinishUniformPoolScene();
		unif_pp_waits++;
		leaving_fence = query_fence.value;
	} else {
		unif_pp_fast++;
		leaving_fence = query_fence.value + 1;  // (the scene open now, or the next one, ends with this value)
	}
	uint8_t *next_pool = unif_spare;
	uint32_t next_idx = 0;
	if (vgl_def_vert_buf) {
		vgl_fast_memcpy(next_pool, vgl_def_vert_buf, vgl_def_vert_buf_size);
		vgl_def_vert_buf = next_pool;
		next_idx = vert_size;
	}
	if (vgl_def_frag_buf) {
		vgl_fast_memcpy(next_pool + next_idx, vgl_def_frag_buf, vgl_def_frag_buf_size);
		vgl_def_frag_buf = next_pool + next_idx;
		next_idx += frag_size;
	}
	uint8_t *old_pool = unif_pool;
	uint32_t old_idx = unif_idx;
	unif_pool = next_pool;
	unif_idx = next_idx;
	unif_spare = old_pool;
	unif_spare_fence = leaving_fence;
	vglResumeUniformPoolScene(resume);
	vglRestoreVertexUniformBuffer();
	vglRestoreFragmentUniformBuffer();
	if (++vgl_unif_pool_gen == 0) vgl_unif_pool_gen = 1;
	unif_rollovers++;
	if (unif_rollovers <= 8 || unif_rollovers % 600 == 0) {
		vgl_log("[VGL_UNIFORM_LIFETIME] rollover=%u frame=%u old_bytes=%u cached_bytes=%u request=%u resumed=%u pingpong fast=%u waits=%u\\n",
			unif_rollovers, vgl_framecount, old_idx, next_idx, size, resume, unif_pp_fast, unif_pp_waits);
	}
}
#else
"""
        + old_fn
        + """#endif

"""
    )
    with open(p, "w", encoding="utf-8") as f:
        f.write(s[:a] + new_fn + s[b:])

    # 5. DEPTH_SAMPLE (vglFramebufferDepthTexture)
    sub(
        os.path.join(src_dir, "framebuffers.c"),
        "/* vgl* */\n",
        """/* vgl* */

#ifdef DEPTH_SAMPLE
GLint vglFramebufferDepthTexture(GLuint fb) {
	THREAD_SAFE()
	framebuffer *f = (framebuffer *)fb;
	if (!f || !f->active || !f->depthbuffer_ptr || !(f->depthbuffer_state & DEPTHBUFFER_READY) || !f->depthbuffer_ptr->depthData)
		return 0;
	if (msaa_mode != SCE_GXM_MULTISAMPLE_NONE)
		return 0;
#ifdef FB_MSAA
	if (FB_MSAA(f) != SCE_GXM_MULTISAMPLE_NONE) /* FBO_MSAA builds: this object's own mode */
		return 0;
#endif
	texture_unit *tex_unit = &texture_units[server_texture_unit];
	texture *tex = &texture_slots[tex_unit->tex_id[0]];
	if (tex->data || tex->palette_data)
		return 0;
	const int row = VGL_ALIGN(f->width, SCE_GXM_TILE_SIZEX);
	if (sceGxmTextureInitLinear(&tex->gxm_tex, f->depthbuffer_ptr->depthData, SCE_GXM_TEXTURE_FORMAT_DF32M, row, f->height, 0) < 0)
		return 0;
	tex->min_filter = tex->mag_filter = SCE_GXM_TEXTURE_FILTER_POINT;
	tex->u_mode = tex->v_mode = SCE_GXM_TEXTURE_ADDR_CLAMP;
	tex->use_mips = GL_FALSE;
	vglSetTexMinFilter(&tex->gxm_tex, tex->min_filter);
	vglSetTexMagFilter(&tex->gxm_tex, tex->mag_filter);
	vglSetTexUMode(&tex->gxm_tex, tex->u_mode);
	vglSetTexVMode(&tex->gxm_tex, tex->v_mode);
	vglSetTexMipmapCount(&tex->gxm_tex, 0);
	tex->status = TEX_VALID;
	return row;
}
#endif
""",
    )
    sub(
        os.path.join(src_dir, "vitaGL.h"),
        "void vglUseTripleBuffering(GLboolean usage);\n",
        "void vglUseTripleBuffering(GLboolean usage);\nGLint vglFramebufferDepthTexture(GLuint fb); /* DEPTH_SAMPLE builds: the row width in samples, 0 when refused */\n",
    )

    # 6. MASK_SKIP (skip redundant full-target mask clear when depth/stencil is not loaded)
    sub(
        g,
        "\tdepth_hint_valid = GL_FALSE;\n\tif (!ds)\n\t\treturn;\n",
        "\tdepth_hint_valid = GL_FALSE;\n#ifdef MASK_SKIP\n\tvgl_mask_skip_next = ds && !load;\n#endif\n\tif (!ds)\n\t\treturn;\n",
    )
    sub(
        g,
        "#ifdef DEPTH_HINT\nstatic GLboolean depth_hint_valid = GL_FALSE;\n",
        """#ifdef MASK_SKIP
GLboolean vgl_mask_skip_next = GL_FALSE; // tests.c update_scissor_test: the scene began without loading its mask
uint32_t vgl_mask_skips = 0;
uint32_t vglGetMaskSkips(void) { return vgl_mask_skips; }
#endif
#ifdef DEPTH_HINT
static GLboolean depth_hint_valid = GL_FALSE;
""",
    )
    sub(
        g,
        """\tif (dirty_scissor_state) {
\t\tupdate_scissor_test();
\t}
\treturn GL_TRUE;
}
""",
        """\tif (dirty_scissor_state) {
\t\tupdate_scissor_test();
\t}
#ifdef MASK_SKIP
\tvgl_mask_skip_next = GL_FALSE; // (only for the update at the start of the scene that set it)
#endif
\treturn GL_TRUE;
}
""",
    )
    sub(
        os.path.join(src_dir, "tests.c"),
        """#ifdef STORE_DEPTH_STENCIL
\tif (scissor_test_state) {
#else""",
        """#ifdef STORE_DEPTH_STENCIL
#ifdef MASK_SKIP
\textern GLboolean vgl_mask_skip_next;
\textern uint32_t vgl_mask_skips;
\tif (vgl_mask_skip_next) {
\t\tvgl_mask_skip_next = GL_FALSE;
\t\tif (scissor_test_state) {
\t\t\tvgl_mask_skips++;
\t\t\tvector4f_convert_to_local_space(scissor_test_vertices, region.x, region.y, region.w, region.h);
\t\t}
\t} else
#endif
\tif (scissor_test_state) {
#else""",
    )
    sub(
        os.path.join(src_dir, "vitaGL.h"),
        "void vglUseTripleBuffering(GLboolean usage);\n",
        "void vglUseTripleBuffering(GLboolean usage);\nuint32_t vglGetMaskSkips(void); /* MASK_SKIP builds */\n",
    )


def prepare(upstream, vitagl_dir, out_dir, base_commit=DEFAULT_BASE_COMMIT, verbose=False):
    if os.path.exists(out_dir):
        shutil.rmtree(out_dir)
    os.makedirs(out_dir)

    proc = subprocess.run(
        ["git", "-C", upstream, "archive", "--format=tar", base_commit],
        stdout=subprocess.PIPE,
        check=True,
    )
    subprocess.run(["tar", "-x", "-C", out_dir], input=proc.stdout, check=True)

    patches_dir = os.path.join(vitagl_dir, "patches")
    post_dir = os.path.join(vitagl_dir, "patches-post")
    patches = sorted(f for f in os.listdir(patches_dir) if f.endswith(".patch"))

    applied = 0
    for name in patches:
        num = int(name[:4])
        if 1 <= num <= 24:
            if verbose:
                print(f"Applying patches/{name}", flush=True)
            apply_patch(out_dir, os.path.join(patches_dir, name))
            applied += 1

    subprocess.run(
        [sys.executable, "-I", os.path.join(vitagl_dir, "gpu_timers.py"), out_dir],
        check=True,
    )
    subprocess.run(
        [sys.executable, "-I", os.path.join(vitagl_dir, "fbo_msaa.py"), out_dir],
        check=True,
    )

    for name in patches:
        num = int(name[:4])
        if 25 <= num <= 27:
            if verbose:
                print(f"Applying patches/{name}", flush=True)
            apply_patch(out_dir, os.path.join(patches_dir, name))
            applied += 1

    apply_inline_transforms(os.path.join(out_dir, "source"))

    for name in patches:
        num = int(name[:4])
        if num == 28:
            if verbose:
                print(f"Applying patches/{name}", flush=True)
            apply_patch(out_dir, os.path.join(patches_dir, name))
            applied += 1
            # Align VGL_COLOR_SKIP_DISPLAY_BEGIN order for 0029
            sub(
                os.path.join(out_dir, "source/gxm.c"),
                """\t\t\tVGL_COLOR_SKIP_DISPLAY_BEGIN();
#ifdef DEPTH_HINT
\t\t\tapply_depth_hint(&gxm_depth_stencil_surface, NULL);
#endif
\t\t\tint r = sceGxmBeginScene(gxm_context, 0, gxm_render_target,""",
                """#ifdef DEPTH_HINT
\t\t\tapply_depth_hint(&gxm_depth_stencil_surface, NULL);
#endif
\t\t\tVGL_COLOR_SKIP_DISPLAY_BEGIN();
\t\t\tint r = sceGxmBeginScene(gxm_context, 0, gxm_render_target,""",
            )
        elif num == 40:
            if verbose:
                print(f"Applying patches/{name}", flush=True)
            # 0031 added #ifdef VP29_SLOW24 right after case GL_COLOR_ATTACHMENT0:; place 0040's block before it.
            sub(
                os.path.join(out_dir, "source/shared.h"),
                "\tcase GL_COLOR_ATTACHMENT0:\n#ifdef VP29_SLOW24\n",
                """\tcase GL_COLOR_ATTACHMENT0:
\t\t// patch 0040: detaching (texture id 0) used to read the sizes of texture slot 0 into fb->width / fb->height BEFORE looking at tex_id and drop the render target at once.
\t\t// With vgl_fb_detach_keep the detach only releases the texture: width, height, target and depth surface stay for a later attach of the same size.
\t\tif (tex_id == 0 && vgl_fb_detach_keep) {
\t\t\tif (fb->tex) {
\t\t\t\tfb->tex->ref_counter--;
\t\t\t\tif (fb->tex->dirty && fb->tex->ref_counter == 0) {
\t\t\t\t\tgpu_free_texture(fb->tex);
\t\t\t\t}
\t\t\t}
\t\t\tfb->tex = NULL;
\t\t\tfb->data = NULL;
\t\t\tif (in_use_framebuffer == fb)
\t\t\t\tdirty_framebuffer = GL_TRUE;
\t\t\treturn;
\t\t}
#ifdef VP29_SLOW24
""",
            )
            p40 = os.path.join(patches_dir, name)
            with open(p40, "r", encoding="utf-8") as f:
                s40 = f.read()
            cut = s40.index("@@ -1371,6 +1372,21 @@")
            end = s40.index("diff --git a/source/vitaGL.h")
            apply_patch_text(out_dir, s40[:cut] + s40[end:], name)
            applied += 1
        elif num >= 29:
            if verbose:
                print(f"Applying patches/{name}", flush=True)
            apply_patch(out_dir, os.path.join(patches_dir, name))
            applied += 1

    if os.path.isdir(post_dir):
        post_patches = sorted(f for f in os.listdir(post_dir) if f.endswith(".patch"))
        for name in post_patches:
            p = os.path.join(post_dir, name)
            if verbose:
                print(f"Applying patches-post/{name}", flush=True)
            if name.startswith("0043-"):
                with open(p, "r", encoding="utf-8") as f:
                    s43 = f.read()
                cut = s43.index("@@ -345,7 +469,7 @@")
                end = s43.index("@@ -840,7 +964,7 @@")
                apply_patch_text(out_dir, s43[:cut] + s43[end:], name)
                sub(
                    os.path.join(out_dir, "source/gxm.c"),
                    "\t\t\t\tsceGxmDestroyRenderTarget(frame_rt_purge_list[frame_purge_clean_idx][i]);\n",
                    "\t\t\t\tvgl_rtp_release(frame_rt_purge_list[frame_purge_clean_idx][i]); // patch 0043 (GXV_VGL_RT_POOL)\n",
                )
            elif name.startswith("0047-"):
                # Insert GXV_SHADER_CACHE_READER hook (in-memory shader cache reader) before 0047/0049
                sub(
                    os.path.join(out_dir, "source/custom_shaders.c"),
                    """void glCompileShader(GLuint handle) {
\tTHREAD_SAFE()
\tif (!handle || handle > MAX_CUSTOM_SHADERS || !shaders[handle - 1])
\t\treturn;
\tshader *s = shaders[handle - 1];
\tif (s->prog || !s->source)
\t\treturn;

\t// If vitaShaRK is not enabled, we try to initialize it
\tif (!is_shark_online && !start_shader_compiler()) {
\t\tSET_GL_ERROR(GL_INVALID_OPERATION)
\t}
\t
\t// If we use VGL_MODE_POSTPONED, we compile shaders in glLinkProgram
\tif (s->is_glsl && glsl_sema_mode == VGL_MODE_POSTPONED)
\t\treturn;
\t
#ifdef HAVE_SHADER_CACHE
\tchar fname[256];
\tuint64_t hash = XXH3_64bits(s->source, s->size);
\tuint8_t subdir_hash = hash >> 56;
\tsprintf(fname, "%s/%s/%02X/%llX.gxp", vgl_shader_cache_path, s->type == GL_VERTEX_SHADER ? "v" : "f", subdir_hash, hash);
\tif (load_shader_cache(sceIoOpen(fname, SCE_O_RDONLY, 0777), s, GL_FALSE)) {""",
                    """#ifdef GXV_SHADER_CACHE_READER
#include "vgx_shader_reader.h"
void port_vgx_shader_cache_reader_driver_v1(void) {}
#endif

void glCompileShader(GLuint handle) {
\tTHREAD_SAFE()
\tif (!handle || handle > MAX_CUSTOM_SHADERS || !shaders[handle - 1])
\t\treturn;
\tshader *s = shaders[handle - 1];
\tif (s->prog || !s->source)
\t\treturn;

\t// If vitaShaRK is not enabled, we try to initialize it
\tif (!is_shark_online && !start_shader_compiler()) {
\t\tSET_GL_ERROR(GL_INVALID_OPERATION)
\t}
\t
\t// If we use VGL_MODE_POSTPONED, we compile shaders in glLinkProgram
\tif (s->is_glsl && glsl_sema_mode == VGL_MODE_POSTPONED)
\t\treturn;
\t
#ifdef HAVE_SHADER_CACHE
\tchar fname[256];
\tuint64_t hash = XXH3_64bits(s->source, s->size);
\tuint8_t subdir_hash = hash >> 56;
\tsprintf(fname, "%s/%s/%02X/%llX.gxp", vgl_shader_cache_path, s->type == GL_VERTEX_SHADER ? "v" : "f", subdir_hash, hash);
#ifdef GXV_SHADER_CACHE_READER
\tconst void *cached_bytes = NULL;
\tsize_t cached_size = 0;
\tif (glsl_sema_mode == VGL_MODE_GLOBAL && vgxvita_shaderCacheRead_v1(fname, &cached_bytes, &cached_size)) {
\t\tvoid *copy = vglMalloc(cached_size);
\t\tif (copy) {
\t\t\tvgl_fast_memcpy(copy, cached_bytes, cached_size);
\t\t\tGLboolean restored = unserialize_shader(copy, cached_size, s, GL_FALSE);
\t\t\tvgl_free(copy);
\t\t\tif (restored) {
\t\t\t\tvgl_free(s->source);
\t\t\t\ts->source = NULL;
\t\t\t\treturn;
\t\t\t}
\t\t}
\t}
#endif
\tif (load_shader_cache(sceIoOpen(fname, SCE_O_RDONLY, 0777), s, GL_FALSE)) {""",
                )
                apply_patch(out_dir, p)
            else:
                apply_patch(out_dir, p)
            applied += 1

    # Sanity-check zero reject files anywhere in out_dir
    rejs = []
    for root, _, files in os.walk(out_dir):
        for f in files:
            if f.endswith(".rej"):
                rejs.append(os.path.join(root, f))
    if rejs:
        raise RuntimeError(f"Patch rejects found: {rejs}")

    print(f"Prepared vitaGL source in {out_dir}/source ({applied} patches applied cleanly, 0 rejects)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--upstream",
        default=os.environ.get("VGL_UPSTREAM"),
        required="VGL_UPSTREAM" not in os.environ,
        help="Path to upstream Rinnegatamante/vitaGL git clone",
    )
    parser.add_argument(
        "--vitagl-dir",
        default=os.path.dirname(os.path.abspath(__file__)),
        help="Path to tools/vitagl directory",
    )
    parser.add_argument(
        "--out",
        required=True,
        help="Destination directory for prepared vitaGL tree",
    )
    parser.add_argument(
        "--base",
        default=DEFAULT_BASE_COMMIT,
        help="Upstream vitaGL base commit (default: %(default)s)",
    )
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()
    prepare(args.upstream, args.vitagl_dir, args.out, args.base, args.verbose)


if __name__ == "__main__":
    main()
