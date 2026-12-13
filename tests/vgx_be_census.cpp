// (be312 census; derived from vgx_uni_shadow.cpp) GXV_UNI_SHADOW and GXV_BE_FAST2 (platform/vgx/src/vgx_backend_gl.cpp, agent be8): the real Draw over the GL stub, with a model of
// vitaGL's uniform handling in place of glUseProgram / glUniform4fv / glUniformMatrix4fv / vglDrawElementsDirect and of the two
// calls of be8's vgl.diff (vglGetUniformShadow, vglUniformShadowWritten). The model keeps, as custom_shaders.c does, a vertex and
// a fragment buffer per program (the "shadows"), the dirty flags that glUseProgram and every uniform write set, the ring copy each
// upload makes (re-used while the program's values are unchanged: GXV_VGL_UNIREUSE), and the buffer the GPU context points at
// (lost at a scene change). At every draw it checks that the bytes the GPU would read for each of the draw's uniform blocks are
// the draw's own (the arena's), and prints a digest of what the GPU reads, so that two runs (glUniform*, shadow) can be compared.
// A third of the programs say their u_tev is not F32 (a half precision shader), so that block keeps glUniform4fv in shadow mode.
// Run with tools/test_vgx_uni_shadow.sh. Compare the digest and number of checks,
// not the per-path counters, which must differ between runs.
#include <GLES2/gl2.h>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace model {
struct Uni { unsigned prog; std::string name; bool frag; uint32_t off; uint32_t vec4s; };
struct Prog {
    std::vector<float> v, f;          // vitaGL's shadow buffers (unif_vbuffer / unif_fbuffer)
    std::vector<float> ringV, ringF;  // the ring copy of the last upload
    bool ringVOk = false, ringFOk = false;
    uint32_t vUsed = 0, fUsed = 0;    // floats handed out
};
std::map<unsigned, Prog> progs;
std::vector<Uni> unis;                // location = index + 1
unsigned cur = 0;
bool dirtyV = true, dirtyF = true, sceneDue = false;
const std::vector<float>*ctxV = nullptr, *ctxF = nullptr; // what the GPU context points at
unsigned fbo = 0;
uint64_t copiesV = 0, copiesF = 0, uniCalls = 0, shadowCalls = 0;
bool halfTev(unsigned prog) { return prog % 3 == 0; }
void Fail(const char* why) {
    std::fprintf(stderr, "FAIL: %s\n", why);
    std::exit(1);
}
void InvalidateAll() {
    for (auto& kv : progs) kv.second.ringVOk = kv.second.ringFOk = false;
}
void Write(int loc, int n, const float* data) {
    if (loc <= 0 || static_cast<size_t>(loc) > unis.size()) Fail("bad location");
    const Uni& u = unis[loc - 1];
    Prog& p = progs[u.prog];
    if (static_cast<uint32_t>(n) > u.vec4s) Fail("upload beyond the uniform");
    std::vector<float>& b = u.frag ? p.f : p.v;
    std::memcpy(b.data() + u.off, data, static_cast<size_t>(n) * 16u);
    (u.frag ? dirtyF : dirtyV) = true;
    if (u.prog == cur) (u.frag ? p.ringFOk : p.ringVOk) = false;
    else InvalidateAll();
    ++uniCalls;
}
} // namespace model

extern "C" {
void m_glUseProgram(GLuint prog) {
    if (prog == model::cur) return;
    model::cur = prog;
    model::dirtyV = model::dirtyF = true;
}
void m_glUniform4fv(GLint loc, GLsizei n, const GLfloat* v) { model::Write(loc, n, v); }
void m_glUniformMatrix4fv(GLint loc, GLsizei n, GLboolean transpose, const GLfloat* v) {
    if (transpose || n != 1) model::Fail("matrix upload");
    model::Write(loc, 4, v);
}
void m_glBindFramebuffer(GLenum, GLuint f) {
    if (f != model::fbo) model::sceneDue = true;
    model::fbo = f;
}
}

// ---- the call census: every GL entry the back end uses per draw is counted, and compared with a model of GL's own state
// (a call is "redundant" when it sets what GL already holds). The back end's own caches should leave none.
namespace cen {
std::map<std::string, uint64_t> calls, redundant;
std::map<GLenum, int> enabled; GLenum blendEq = 0, blendS = 0, blendD = 0, blendSa = 0, blendDa = 0, depthFunc = 0, cullFace = 0;
int depthMask = -1, colorMask = -1; GLuint arrBuf = ~0u, elBuf = ~0u, texUnit = ~0u; GLuint bound[8]; float zn = -1, zf = -1;
int vp[4] = {-1, -1, -1, -1}, sc[4] = {-1, -1, -1, -1};
uint64_t texPar = 0, drawNo = 0;
std::map<std::pair<unsigned, unsigned>, int> tparam; // (texture name, pname) -> value
bool attrOn[16]; void Reset() { std::memset(attrOn, 0, sizeof attrOn); for (auto& b : bound) b = ~0u; }
void Note(const char* n, bool red) { ++calls[n]; if (red) ++redundant[n]; }
}
extern "C" {
void c_glEnable(GLenum c) { bool r = cen::enabled[c] == 1; cen::enabled[c] = 1; cen::Note("glEnable", r); }
void c_glDisable(GLenum c) { auto it = cen::enabled.find(c); bool r = it != cen::enabled.end() && it->second == 0; if (r) std::fprintf(stderr, "redundant glDisable(0x%x) at draw %llu\n", c, (unsigned long long)cen::drawNo); cen::enabled[c] = 0; cen::Note("glDisable", r); }
void c_glBlendEquation(GLenum e) { cen::Note("glBlendEquation", cen::blendEq == e); cen::blendEq = e; }
void c_glBlendFunc(GLenum s, GLenum d) { cen::Note("glBlendFunc", cen::blendS == s && cen::blendD == d && cen::blendSa == s && cen::blendDa == d); cen::blendS = cen::blendSa = s; cen::blendD = cen::blendDa = d; }
void c_glBlendFuncSeparate(GLenum s, GLenum d, GLenum sa, GLenum da) { cen::Note("glBlendFuncSeparate", cen::blendS == s && cen::blendD == d && cen::blendSa == sa && cen::blendDa == da); cen::blendS = s; cen::blendD = d; cen::blendSa = sa; cen::blendDa = da; }
void c_glDepthFunc(GLenum f) { cen::Note("glDepthFunc", cen::depthFunc == f); cen::depthFunc = f; }
void c_glDepthMask(GLboolean m) { cen::Note("glDepthMask", cen::depthMask == m); cen::depthMask = m; }
void c_glCullFace(GLenum f) { cen::Note("glCullFace", cen::cullFace == f); cen::cullFace = f; }
void c_glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { int m = r | (a << 1); cen::Note("glColorMask", cen::colorMask == m); cen::colorMask = m; }
void c_glDepthRangef(GLfloat n, GLfloat f) { cen::Note("glDepthRangef", cen::zn == n && cen::zf == f); cen::zn = n; cen::zf = f; }
void c_glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { bool r = cen::vp[0] == x && cen::vp[1] == y && cen::vp[2] == w && cen::vp[3] == h; cen::Note("glViewport", r); cen::vp[0] = x; cen::vp[1] = y; cen::vp[2] = w; cen::vp[3] = h; }
void c_glScissor(GLint x, GLint y, GLsizei w, GLsizei h) { bool r = cen::sc[0] == x && cen::sc[1] == y && cen::sc[2] == w && cen::sc[3] == h; cen::Note("glScissor", r); cen::sc[0] = x; cen::sc[1] = y; cen::sc[2] = w; cen::sc[3] = h; }
void c_glActiveTexture(GLenum u) { cen::Note("glActiveTexture", cen::texUnit == u - 0x84C0); cen::texUnit = u - 0x84C0; }
void c_glBindTexture(GLenum, GLuint t) { bool r = cen::texUnit < 8 && cen::bound[cen::texUnit] == t; cen::Note("glBindTexture", r); if (cen::texUnit < 8) cen::bound[cen::texUnit] = t; }
void c_glTexParameteri(GLenum, GLenum pn, GLint v) { GLuint t = cen::texUnit < 8 ? cen::bound[cen::texUnit] : 0; auto k = std::make_pair(t, (unsigned)pn); auto it = cen::tparam.find(k); cen::Note("glTexParameteri", it != cen::tparam.end() && it->second == v); cen::tparam[k] = v; }
void c_glBindBuffer(GLenum tg, GLuint b) { GLuint& cur = tg == 0x8892 ? cen::arrBuf : cen::elBuf; cen::Note("glBindBuffer", cur == b); cur = b; }
void c_glVertexAttribPointer(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) { cen::Note("glVertexAttribPointer", false); }
void c_glEnableVertexAttribArray(GLuint i) { cen::Note("glEnableVertexAttribArray", cen::attrOn[i]); cen::attrOn[i] = true; }
void c_glDisableVertexAttribArray(GLuint i) { cen::Note("glDisableVertexAttribArray", !cen::attrOn[i]); cen::attrOn[i] = false; }
void c_glVertexAttrib4f(GLuint, GLfloat, GLfloat, GLfloat, GLfloat) { cen::Note("glVertexAttrib4f", false); }
void c_glDrawElements(GLenum, GLsizei, GLenum, const void*) { cen::Note("glDrawElements(fallback)", false); }
}
#define glEnable c_glEnable
#define glDisable c_glDisable
#define glBlendEquation c_glBlendEquation
#define glBlendFunc c_glBlendFunc
#define glBlendFuncSeparate c_glBlendFuncSeparate
#define glDepthFunc c_glDepthFunc
#define glDepthMask c_glDepthMask
#define glCullFace c_glCullFace
#define glColorMask c_glColorMask
#define glDepthRangef c_glDepthRangef
#define glViewport c_glViewport
#define glScissor c_glScissor
#define glActiveTexture c_glActiveTexture
#define glBindTexture c_glBindTexture
#define glTexParameteri c_glTexParameteri
#define glBindBuffer c_glBindBuffer
#define glVertexAttribPointer c_glVertexAttribPointer
#define glEnableVertexAttribArray c_glEnableVertexAttribArray
#define glDisableVertexAttribArray c_glDisableVertexAttribArray
#define glVertexAttrib4f c_glVertexAttrib4f
#define glDrawElements c_glDrawElements
#define glUseProgram m_glUseProgram
#define glUniform4fv m_glUniform4fv
#define glUniformMatrix4fv m_glUniformMatrix4fv
#define glBindFramebuffer m_glBindFramebuffer

#include "../platform/vgx/src/vgx_backend_gl.cpp"

namespace {
std::vector<std::string> lines;
const vgx::CmdBuf* g_buf = nullptr;
const vgx::DrawRec* g_rec = nullptr;
uint64_t g_digest = 1469598103934665603ull, g_checked = 0;
void Mix(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) g_digest = (g_digest ^ b[i]) * 1099511628211ull;
}
}
extern "C" {
uint32_t port_scene_key(void) { return 1; }
uint32_t port_scene_loading_key(void) { return 0; }
int port_scene_loading_active(void) { return 0; }
int port_screen_quiet(void) { return 0; }
int64_t port_host_time_ns(void) { static int64_t t = 0; return t += 1000; }
int64_t port_thread_cpu_us(void) { static int64_t t = 0; return t += 1; }
void port_log(const char*, ...) {}
void port_log_summary(const char* fmt, ...) {
    char text[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    lines.emplace_back(text);
}
}
namespace vgx {
bool LogEnabled() { return false; }
bool VtxPackOn() { return false; }
bool PrepassAny() { return false; }
bool PrepassPair(uint16_t, uint16_t&, uint16_t&) { return false; }
int HrwMode() { return 0; }
int TailFoldMode() { return 0; }
}
#include <psp2/kernel/threadmgr.h>
extern "C" {
std::uint64_t sceKernelGetProcessTimeWide() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
unsigned vglGetFreeProgramSlots(void) { return 512; }
unsigned vgx_stub_name_ = 0;
unsigned glCreateShader(unsigned) { return ++vgx_stub_name_; }
unsigned glCreateProgram(void) { return ++vgx_stub_name_; }
// vitaGL's link: every data uniform gets its place in its stage's buffer (u_tev in the fragment one), as large as the GL reports
int glGetUniformLocation(unsigned prog, const char* name) {
    for (size_t i = 0; i < model::unis.size(); ++i)
        if (model::unis[i].prog == prog && model::unis[i].name == name) return static_cast<int>(i + 1);
    if (!std::strncmp(name, "u_tex", 5)) return -1;
    uint32_t n = 1;
    for (const VgxStubUniform& u : vgx_stub_uni_[prog])
        if (u.name == name) n = static_cast<uint32_t>(u.size);
    if (!std::strcmp(name, "u_proj")) n = 4;
    model::Prog& p = model::progs[prog];
    const bool frag = !std::strcmp(name, "u_tev");
    uint32_t& used = frag ? p.fUsed : p.vUsed;
    model::unis.push_back({prog, name, frag, used, n});
    used += n * 4;
    (frag ? p.f : p.v).assign(used, -7.0f); // (never-written values: the check below would see them)
    return static_cast<int>(model::unis.size());
}
unsigned char vglGetUniformShadow(unsigned int prog, int loc, void** vptr, void** fptr, uint32_t* bytes) {
    ++model::shadowCalls;
    if (loc <= 0 || static_cast<size_t>(loc) > model::unis.size()) return 0;
    const model::Uni& u = model::unis[loc - 1];
    if (u.prog != prog) return 0;
    if (u.frag && model::halfTev(prog)) return 0; // (an F16 u_tev: glUniform4fv converts it)
    model::Prog& p = model::progs[prog];
    *vptr = u.frag ? nullptr : p.v.data() + u.off;
    *fptr = u.frag ? p.f.data() + u.off : nullptr;
    *bytes = u.vec4s * 16u;
    return 1;
}
void vglUniformShadowWritten(unsigned int prog, uint32_t stages) {
    ++model::shadowCalls;
    if (stages & 1) model::dirtyV = true;
    if (stages & 2) model::dirtyF = true;
    if (prog == model::cur) {
        if (stages & 1) model::progs[prog].ringVOk = false;
        if (stages & 2) model::progs[prog].ringFOk = false;
    } else {
        model::InvalidateAll();
    }
}
// vitaGL's draw: a scene begun since the last draw has lost the context's uniform buffers; dirty stages are uploaded (or re-pointed)
#ifdef __APPLE__
// The backend imports this exact linker name, without Mach-O's C prefix.
unsigned char vglDrawElementsDirect(unsigned, int, uint32_t, unsigned, uint32_t, const void*) __asm__("vglDrawElementsDirect");
#endif
unsigned char vglDrawElementsDirect(unsigned, int, uint32_t, unsigned, uint32_t, const void*) {
    using namespace model;
    if (sceneDue) { ctxV = ctxF = nullptr; sceneDue = false; }
    Prog& p = progs[cur];
    if (dirtyV) {
        if (!p.ringVOk) { p.ringV = p.v; p.ringVOk = true; ++copiesV; }
        ctxV = &p.ringV;
        dirtyV = false;
    }
    if (dirtyF) {
        if (!p.ringFOk) { p.ringF = p.f; p.ringFOk = true; ++copiesF; }
        ctxF = &p.ringF;
        dirtyF = false;
    }
    // what the GPU reads for each block of the draw must be the draw's own values
    using namespace vgx;
    const DrawRec& r = *g_rec;
    const float* arena = g_buf->uni.data();
    auto check = [&](const char* name, int b, size_t skip, const char* what) {
        if (r.ublock[b] == kNoBlock) return;
        for (const Uni& u : unis) {
            if (u.prog != cur || u.name != name) continue;
            const std::vector<float>* ctx = u.frag ? ctxF : ctxV;
            if (!ctx) Fail("the GPU context has no uniform buffer for this scene");
            if (std::memcmp(ctx->data() + u.off, arena + r.ublock[b] + skip, u.vec4s * 16u) != 0) Fail(what);
            Mix(ctx->data() + u.off, u.vec4s * 16u);
            ++g_checked;
        }
    };
    check("u_proj", UB_PROJ, 0, "u_proj is not the draw's");
    check("u_mv", UB_MV, 0, "u_mv is not the draw's");
    check("u_tm", UB_TEXM, 0, "u_tm is not the draw's");
    check("u_ptm", UB_TEXM, 96, "u_ptm is not the draw's");
    check("u_pal", UB_PAL, 0, "u_pal is not the draw's");
    check("u_lt", UB_LIGHT, 0, "u_lt is not the draw's");
    check("u_tev", UB_TEV, 0, "u_tev is not the draw's");
    return 1;
}
void* vglGetTexDataPointer(unsigned) { return reinterpret_cast<void*>(1); }
#ifdef __VGX_VITA__
void sceGxmFinish(SceGxmContext*) {}
#endif
void vglSetNextSceneDepthModes(unsigned char, unsigned char) {}
void vglUseLowPrecisionFragmentOnly(unsigned char) {}
int vglFramebufferDepthTexture(unsigned) { return 0; }
size_t vglMemFree(int) { return 64u << 20; }
size_t vglMemTotal(int) { return 128u << 20; }
unsigned glCheckFramebufferStatus(unsigned) { return 0x8CD5; }
unsigned glGetError(void) { return 0; }
const unsigned char* glGetString(unsigned name) {
    return reinterpret_cast<const unsigned char*>(name == 0x1F03 ? "GL_OES_depth24 GL_EXT_texture_compression_s3tc" : "stub");
}
SceUID sceKernelCreateSema(const char*, unsigned, int, int, const void*) { return -1; }
int sceKernelWaitSema(SceUID, int, SceUInt*) { std::abort(); }
int sceKernelSignalSema(SceUID, int) { std::abort(); }
SceUID sceKernelCreateThread(const char*, int (*)(SceSize, void*), int, SceSize, unsigned, int, const void*) { std::abort(); }
int sceKernelStartThread(SceUID, SceSize, void*) { std::abort(); }
int sceKernelDelayThread(SceUInt) { std::abort(); }
unsigned char vgxvita_maskGuardOn = 0, vgxvita_maskGuardDue = 0;
void vgxvita_maskGuard(void) {}
}

using namespace vgx;
using namespace vgx::backend;

using namespace vgx;
using namespace vgx::backend;

// A frame of the heavy kind (Honey Hive: ~590 draws): runs of the same program / buffer layout / render state of the lengths the
// "be-merge:" census saw (a pair differs in program 20 %, layout 26 %, render state 24 %, uniform block 29 %), 1-2 textures per draw,
// a new modelview per draw, a new u_tev in half of them.
int main(int argc, char** argv) {
    const bool shadow = true;
    g_beFast2 = argc > 1 && argv[1][0] == '1';
    g_beFast = g_beFast2;
    g_uniShadow = shadow;
    g_uniSmall = 1;
    g_gxmDirect = 1;
    g_rtW = 640;
    g_rtH = 528;
    g_streamVbo.assign(1, 77);
    g_tex.resize(41);
    for (int i = 1; i < 41; ++i) { g_tex[i].id = 100 + i; g_tex[i].w = g_tex[i].h = 128; g_tex[i].mips = true; }
    g_whiteTex = 99;
    std::vector<ShaderSource> vs(8), fs(6);
    for (int i = 0; i < 8; ++i) {
        ShaderSource& s = vs[i];
        s.id = static_cast<uint16_t>(i + 1);
        s.nMv = 6; s.nLt = (i % 2) ? 24 : 9; s.nTm = (i % 3 == 1) ? 6 : 0; s.nPtm = (i == 4) ? 6 : 0; s.nPal = (i == 5) ? 30 : 0;
        s.text = "uniform mat4 u_proj;\nuniform vec4 u_mv[6];\nuniform vec4 u_lt[" + std::to_string(s.nLt) + "];\n";
        if (s.nTm) s.text += "uniform vec4 u_tm[" + std::to_string(s.nTm) + "];\n";
        if (s.nPtm) s.text += "uniform vec4 u_ptm[" + std::to_string(s.nPtm) + "];\n";
        if (s.nPal) s.text += "uniform vec4 u_pal[" + std::to_string(s.nPal) + "];\n";
        s.text += "attribute vec4 a_pos;\n";
        RegisterShader(&s);
    }
    for (int i = 0; i < 6; ++i) {
        ShaderSource& s = fs[i];
        s.fragment = true; s.id = static_cast<uint16_t>(i + 1); s.nTev = static_cast<uint8_t>(4 + 2 * i);
        s.text = "uniform vec4 u_tev[" + std::to_string(s.nTev) + "];\n";
        RegisterShader(&s);
    }
    RenderState states[6];
    for (int i = 0; i < 6; ++i) {
        RenderState& s = states[i];
        s.depthTest = 1; s.depthWrite = i < 3; s.depthFunc = CMP_LEQUAL; s.cull = i % 3 == 0 ? CULL_BACK : CULL_NONE;
        s.blend = i >= 3; s.blendSrc = BF_SRC_ALPHA; s.blendDst = BF_INV_SRC_ALPHA;
        s.vpX = 0; s.vpY = 0; s.vpW = 640; s.vpH = 528;
    }
    const uint32_t layouts[4] = {VL_TEX0, VL_TEX0 | VL_NRM, VL_TEX0 | VL_COL0 | VL_NRM, VL_TEX0 | (VL_TEX0 << 1) | VL_NRM};
    std::mt19937 rng(77);
    CmdBuf bufs[2];
    uint64_t draws = 0;
    const int frames = argc > 2 ? std::atoi(argv[2]) : 60;
    cen::Reset();
    for (int frame = 0; frame < frames; ++frame) {
        ++g_serial;
        CmdBuf& buf = bufs[frame % 2];
        buf.uni.clear();
        std::vector<DrawRec> recs;
        int vsI = 1, fsI = 1, lay = 0, st = 0, tex0 = 1, tex1 = 2;
        uint32_t projOff = static_cast<uint32_t>(buf.uni.size());
        buf.uni.resize(projOff + kUbSize[UB_PROJ]);
        for (auto& f : buf.uni) f = static_cast<float>(rng() % 5);
        uint32_t lastTev = kNoBlock, lastLt = kNoBlock;
        for (int d = 0; d < 590; ++d) {
            if (rng() % 100 < 20) { vsI = 1 + rng() % 8; fsI = 1 + rng() % 6; }
            if (rng() % 100 < 26) lay = rng() % 4;
            if (rng() % 100 < 24) st = rng() % 6;
            if (rng() % 100 < 50) { tex0 = 1 + rng() % 40; tex1 = 1 + rng() % 40; }
            DrawRec r{};
            r.vsId = static_cast<uint16_t>(vsI);
            r.fsId = static_cast<uint16_t>(fsI);
            r.idxCount = 30 + rng() % 200;
            r.idxOffset = rng() % 1000;
            r.vtxOffset = (rng() % 100) * 32;
            r.prim = PRIM_TRIANGLES;
            r.layoutMask = layouts[lay];
            r.rs = states[st];
            r.texMask = (layouts[lay] & (VL_TEX0 << 1)) ? 3u : 1u;
            // (a texture is sampled with one sampler setting nearly always: its state follows its id)
            for (int m = 0; m < 2; ++m) { const int id = m ? tex1 : tex0; r.tex[m] = TexBind(); r.tex[m].texId = id; r.tex[m].wrapS = r.tex[m].wrapT = id % 3 ? WRAP_REPEAT : WRAP_CLAMP; r.tex[m].minFilter = FILT_LIN_MIP_LIN; r.tex[m].magFilter = FILT_LINEAR; }
            r.ublock[UB_PROJ] = projOff;
            auto fresh = [&](int b) { uint32_t o = static_cast<uint32_t>(buf.uni.size()); buf.uni.resize(o + kUbSize[b]); for (uint32_t i = 0; i < kUbSize[b]; ++i) buf.uni[o + i] = static_cast<float>(rng() % 1000) * 0.01f; return o; };
            r.ublock[UB_MV] = fresh(UB_MV);
            if (lastLt == kNoBlock || rng() % 100 < 25) lastLt = fresh(UB_LIGHT);
            r.ublock[UB_LIGHT] = lastLt;
            if (lastTev == kNoBlock || rng() % 100 < 50) lastTev = fresh(UB_TEV);
            r.ublock[UB_TEV] = lastTev;
            if (vsI % 3 == 1 || vsI == 5) r.ublock[UB_TEXM] = fresh(UB_TEXM);
            if (vsI == 6) r.ublock[UB_PAL] = fresh(UB_PAL);
            recs.push_back(r);
        }
        for (const DrawRec& r : recs) {
            g_buf = &buf; g_rec = &r;
            cen::drawNo = draws;
            Draw(buf, r);
            ++draws;
        }
    }
    std::printf("draws %llu, digest %016llx checks %llu\n", (unsigned long long)draws, (unsigned long long)g_digest, (unsigned long long)g_checked);
    uint64_t tot = 0, red = 0;
    for (auto& kv : cen::calls) { uint64_t r = cen::redundant[kv.first]; std::printf("  %-26s %9llu  (%.2f / draw)  redundant %llu\n", kv.first.c_str(), (unsigned long long)kv.second, (double)kv.second / draws, (unsigned long long)r); tot += kv.second; red += r; }
    std::printf("  GL state/bind calls: %llu (%.2f / draw), redundant %llu; glUniform %llu shadow %llu; ring copies V %llu F %llu; direct draws %llu\n",
                (unsigned long long)tot, (double)tot / draws, (unsigned long long)red, (unsigned long long)model::uniCalls, (unsigned long long)model::shadowCalls,
                (unsigned long long)model::copiesV, (unsigned long long)model::copiesF, (unsigned long long)g_directDraws.load());
    return red ? 1 : 0;
}
