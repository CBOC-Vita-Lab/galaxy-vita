// GXV_BE_PREP on the console's path (platform/vgx/src/vgx_be_prep.inc, prepgl): the real Draw over the GL stub with a model of the shipped vitaGL's uniform
// handling (custom_shaders.c upload_uniforms / glUseProgram / vglUseProgramClean, gxm_utils.c's two-arena ring, gxm.c scene_reset), its globals under their own
// names, and a real helper thread. At every draw the bytes the GPU context points at must be the draw's own for each of its blocks (F32, or the half floats
// glUniform4fv would have stored); at the end of the picture they must still be there. Pictures have target changes, pending lazy clears, ring rollovers in the
// middle, programs with uniforms in no block, draws without a block, changed copies of records.
//   vgx_be_prep <GXV_BE_PREP> <uniform shadows 0|1>      run by tools/test_vgx_be_prep.sh; built with VGX_BEPREP_NEG=1 it must fail
#include <GLES2/gl2.h>
#include <atomic>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <sys/mman.h>
#include <thread>
#include <vector>

extern "C" { // vitaGL's globals
uint32_t vgl_unif_pool_gen = 1, vgl_def_vert_buf_size = 0, vgl_def_frag_buf_size = 0, vgl_lc_pending = 0;
void *vgl_def_vert_buf = nullptr, *vgl_def_frag_buf = nullptr, *in_use_framebuffer = nullptr, *active_write_fb = nullptr;
unsigned int cur_program = 0;
unsigned char dirty_shader_vert_unifs = 1, dirty_shader_frag_unifs = 1, needs_scene_reset = 1, dirty_framebuffer = 0, dirty_query = 0;
const void *gxm_sc_vunif_ptr = nullptr, *gxm_sc_funif_ptr = nullptr;
SceGxmContext* gxm_context = reinterpret_cast<SceGxmContext*>(16);
}
namespace model {
struct Uni { const SceGxmProgramParameter* ptr; uint8_t* fptr; uint8_t* vptr; }; // (custom_shaders.c `uniform`, its first words)
struct Info { unsigned prog; std::string name; uint32_t rows; bool frag, half; uint32_t off; };
struct Prog { uint8_t *buf[2]; uint32_t used[2] = {0, 0}; const uint8_t* ring[2] = {nullptr, nullptr}; uint32_t gen[2] = {0, 0}; };
std::map<unsigned, Prog> progs;
std::map<int, Info> infos; // by location
constexpr uint32_t kPool = 2048 * 1024;
alignas(16) uint8_t pool[2][kPool];
uint32_t at = 0, which = 0, rollovers = 0, copies = 0, scenes = 0;
uint8_t* low = nullptr; // memory below 2 GiB: a location is minus an address
uint32_t lowAt = 0;
uint8_t* Low(uint32_t n) {
    if (!low) low = static_cast<uint8_t*>(mmap(nullptr, 8 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    lowAt = (lowAt + 15u) & ~15u;
    uint8_t* p = low + lowAt;
    lowAt += n;
    return p;
}
[[noreturn]] void Fail(const char* why) { std::fprintf(stderr, "FAIL: %s\n", why); std::_Exit(1); }
void HalfRows(uint8_t* d, const float* s, uint32_t rows) { for (uint32_t i = 0; i < rows * 4; ++i) { const _Float16 h = static_cast<_Float16>(s[i]); std::memcpy(d + i * 2, &h, 2); } }
void Write(int loc, int n, const float* v) {
    const auto it = infos.find(loc);
    if (it == infos.end() || static_cast<uint32_t>(n) > it->second.rows) Fail("bad upload");
    const Info& u = it->second;
    uint8_t* d = progs[u.prog].buf[u.frag] + u.off;
    if (u.half) HalfRows(d, v, n); else std::memcpy(d, v, n * 16u);
    (u.frag ? dirty_shader_frag_unifs : dirty_shader_vert_unifs) = 1;
    progs[u.prog].gen[u.frag] = 0;
}
void Point(int stage, const uint8_t* b, uint32_t n) {
    if (stage) { vgl_def_frag_buf = const_cast<uint8_t*>(b); vgl_def_frag_buf_size = n; gxm_sc_funif_ptr = b; sceGxmSetFragmentDefaultUniformBuffer(gxm_context, b); }
    else { vgl_def_vert_buf = const_cast<uint8_t*>(b); vgl_def_vert_buf_size = n; gxm_sc_vunif_ptr = b; sceGxmSetVertexDefaultUniformBuffer(gxm_context, b); }
}
} // namespace model
extern "C" {
void* vglReserveUniformCircularPoolBuffer(uint32_t size) {
    using namespace model;
    size = (size + 15u) & ~15u;
    if (size > kPool - at) { // vglRolloverUniformPool: the buffers in use move to the other arena
        which ^= 1; at = 0; ++rollovers;
        const uint32_t nv = vgl_def_vert_buf_size, nf = vgl_def_frag_buf_size;
        if (vgl_def_vert_buf) { std::memcpy(pool[which] + at, vgl_def_vert_buf, nv); Point(0, pool[which] + at, nv); at += (nv + 15u) & ~15u; }
        if (vgl_def_frag_buf) { std::memcpy(pool[which] + at, vgl_def_frag_buf, nf); Point(1, pool[which] + at, nf); at += (nf + 15u) & ~15u; }
        ++vgl_unif_pool_gen;
    }
    void* r = pool[which] + at;
    at += size;
    return r;
}
void vglSetUniformData(uint8_t* d, SceGxmParameterType t, int offset, uint32_t n, uint32_t comps, const void* s, SceGxmParameterType st) {
    if (t != SCE_GXM_PARAMETER_TYPE_F16 || st != SCE_GXM_PARAMETER_TYPE_F32 || offset || comps != 4) model::Fail("vglSetUniformData");
    model::HalfRows(d, static_cast<const float*>(s), n);
}
void m_glUseProgram(GLuint prog) { if (prog == cur_program) return; cur_program = prog; dirty_shader_vert_unifs = dirty_shader_frag_unifs = 1; }
void m_glUniform4fv(GLint loc, GLsizei n, const GLfloat* v) { model::Write(loc, n, v); }
void m_glUniformMatrix4fv(GLint loc, GLsizei n, GLboolean transpose, const GLfloat* v) { if (transpose || n != 1) model::Fail("matrix"); model::Write(loc, 4, v); }
void m_glBindFramebuffer(GLenum, GLuint f) { active_write_fb = reinterpret_cast<void*>(static_cast<uintptr_t>(f)); }
}
#define glUseProgram m_glUseProgram
#define glUniform4fv m_glUniform4fv
#define glUniformMatrix4fv m_glUniformMatrix4fv
#define glBindFramebuffer m_glBindFramebuffer

#include "../platform/vgx/src/vgx_backend_gl.cpp"

namespace {
std::vector<std::string> lines;
const vgx::CmdBuf* g_buf = nullptr;
const vgx::DrawRec* g_rec = nullptr;
uint64_t g_checked = 0;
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
// vitaGL's link: every data uniform gets its place in its stage's buffer (u_tev in the fragment one; half floats in a third of the programs)
int glGetUniformLocation(unsigned prog, const char* name) {
    using namespace model;
    for (const auto& kv : infos)
        if (kv.second.prog == prog && kv.second.name == name) return kv.first;
    if (!std::strncmp(name, "u_tex", 5)) return -1;
    uint32_t n = 1;
    for (const VgxStubUniform& u : vgx_stub_uni_[prog])
        if (u.name == name) n = static_cast<uint32_t>(u.size);
    if (!std::strcmp(name, "u_proj")) n = 4;
    Prog& p = progs[prog];
    if (!p.used[0] && !p.used[1]) for (int s = 0; s < 2; ++s) { p.buf[s] = Low(2048); std::memset(p.buf[s], 0x3C, 2048); }
    const bool frag = !std::strcmp(name, "u_tev"), half = frag && prog % 3 == 0;
    const uint32_t off = p.used[frag];
    p.used[frag] += n * (half ? 8u : 16u);
    auto* par = new SceGxmProgramParameter{half ? SCE_GXM_PARAMETER_TYPE_F16 : SCE_GXM_PARAMETER_TYPE_F32, 4, n, off / 4u};
    Uni* u = reinterpret_cast<Uni*>(Low(sizeof(Uni)));
    *u = Uni{par, frag ? p.buf[1] + off : nullptr, frag ? nullptr : p.buf[0] + off};
    const int loc = -static_cast<int>(reinterpret_cast<uintptr_t>(u));
    infos[loc] = Info{prog, name, n, frag, half, off};
    return loc;
}
unsigned char vglGetUniformShadow(unsigned int prog, int loc, void** v, void** f, uint32_t* bytes) {
    const auto it = model::infos.find(loc);
    if (it == model::infos.end() || it->second.prog != prog || it->second.half) return 0;
    const auto* u = reinterpret_cast<const model::Uni*>(static_cast<uintptr_t>(-loc));
    *v = u->vptr; *f = u->fptr; *bytes = it->second.rows * 16u;
    return 1;
}
void vglUniformShadowWritten(unsigned int prog, uint32_t stages) {
    if (prog != cur_program) model::Fail("shadow written for another program");
    if (stages & 1) { dirty_shader_vert_unifs = 1; model::progs[prog].gen[0] = 0; }
    if (stages & 2) { dirty_shader_frag_unifs = 1; model::progs[prog].gen[1] = 0; }
}
struct Seen { const uint8_t* at; std::vector<uint8_t> want; uint32_t gen; };
static std::vector<Seen> g_seen;
static uint64_t g_submitted = 0;
unsigned char vglDrawElementsDirect(unsigned, int, uint32_t, unsigned, uint32_t, const void*) {
    using namespace model;
    ++g_submitted;
    vgl_lc_pending = 0;
    if (needs_scene_reset || dirty_framebuffer || dirty_query || in_use_framebuffer != active_write_fb) { // scene_reset: a new scene has no uniform buffers
        needs_scene_reset = dirty_framebuffer = dirty_query = 0;
        in_use_framebuffer = active_write_fb;
        gxm_sc_vunif_ptr = gxm_sc_funif_ptr = g_stubVertexUniforms = g_stubFragmentUniforms = nullptr;
        dirty_shader_vert_unifs = dirty_shader_frag_unifs = 1;
        ++scenes;
    }
    Prog& p = progs[cur_program];
    for (int s = 0; s < 2; ++s) { // upload_uniforms (GXV_VGL_UNIREUSE on)
        unsigned char& dirty = s ? dirty_shader_frag_unifs : dirty_shader_vert_unifs;
        if (!dirty || !p.used[s]) continue;
        if (!p.ring[s] || p.gen[s] != vgl_unif_pool_gen) {
            uint8_t* b = static_cast<uint8_t*>(vglReserveUniformCircularPoolBuffer(p.used[s]));
            std::memcpy(b, p.buf[s], p.used[s]);
            p.ring[s] = b; p.gen[s] = vgl_unif_pool_gen;
            ++copies;
        }
        Point(s, p.ring[s], p.used[s]);
        dirty = 0;
    }
    // what the GPU reads for each block of the draw must be the draw's own values
    using namespace vgx;
    const DrawRec& r = *g_rec;
    static const struct { const char* name; int b; uint32_t skip; } kU[] = {{"u_proj", UB_PROJ, 0}, {"u_mv", UB_MV, 0}, {"u_tm", UB_TEXM, 0}, {"u_ptm", UB_TEXM, 96}, {"u_pal", UB_PAL, 0}, {"u_lt", UB_LIGHT, 0}, {"u_tev", UB_TEV, 0}};
    for (const auto& kv : infos) {
        const Info& u = kv.second;
        if (u.prog != cur_program) continue;
        for (const auto& k : kU) {
            if (u.name != k.name || r.ublock[k.b] == kNoBlock) continue;
            const uint8_t* ctx = static_cast<const uint8_t*>(u.frag ? g_stubFragmentUniforms : g_stubVertexUniforms);
            if (!ctx) Fail("no uniform buffer in this scene");
            std::vector<uint8_t> want(u.rows * (u.half ? 8u : 16u));
            const float* src = g_buf->uni.data() + r.ublock[k.b] + k.skip;
            if (u.half) HalfRows(want.data(), src, u.rows); else std::memcpy(want.data(), src, want.size());
            if (std::memcmp(ctx + u.off, want.data(), want.size())) Fail("the GPU would read another value");
            g_seen.push_back({ctx + u.off, std::move(want), vgl_unif_pool_gen});
            ++g_checked;
        }
    }
    return 1;
}
// the helper thread
static std::mutex h_m; static std::condition_variable h_cv; static int h_wake = 0; static bool h_quit = false; static void (*h_work)(void) = nullptr; static std::thread h_thread; static bool h_there = true;
int vgx_be_prep_helper(void (*work)(void)) {
    if (!h_there) return 0; // (three cores)
    if (!h_work) {
        h_work = work;
        h_thread = std::thread([] { for (;;) { { std::unique_lock<std::mutex> l(h_m); h_cv.wait(l, [] { return h_wake > 0 || h_quit; }); if (h_quit) return; --h_wake; } h_work(); } });
    }
    return 1;
}
void vgx_be_prep_wake(void) { { std::lock_guard<std::mutex> l(h_m); ++h_wake; } h_cv.notify_one(); }
int vgx_be_prep_turn(uint32_t) { std::this_thread::yield(); return 1; }
void vgx_be_prep_tick(void) { static unsigned n = 0; if (++n % 5 == 0) std::this_thread::sleep_for(std::chrono::microseconds(100)); }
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

int main(int argc, char** argv) {
    const int mode = argc > 1 ? std::atoi(argv[1]) : 1;
    setenv("GXV_BE_PREP", argc > 1 ? argv[1] : "1", 1);
    h_there = !std::getenv("NO_HELPER");
    g_beFast2 = true;
    g_uniShadow = argc > 2 && argv[2][0] == '1';
    g_uniSmall = 1;
    g_gxmDirect = 1;
    g_rtW = 640;
    g_rtH = 528;
    g_streamVbo.assign(1, 77);
    // shaders: vertex ones with different uniform sets, fragment ones with u_tev of different sizes
    std::vector<ShaderSource> vs(6), fs(4);
    for (int i = 0; i < 6; ++i) {
        ShaderSource& s = vs[i];
        s.id = static_cast<uint16_t>(i + 1);
        s.nMv = 6;
        s.nLt = (i % 2) ? 24 : 9;
        s.nTm = (i % 3 == 1) ? 6 : 0;
        s.nPtm = (i == 4) ? 6 : 0;
        s.nPal = (i == 5) ? 30 : 0;
        s.text = "uniform mat4 u_proj;\nuniform vec4 u_mv[6];\nuniform vec4 u_lt[" + std::to_string(s.nLt) + "];\n";
        if (s.nTm) s.text += "uniform vec4 u_tm[" + std::to_string(s.nTm) + "];\n";
        if (s.nPtm) s.text += "uniform vec4 u_ptm[" + std::to_string(s.nPtm) + "];\n";
        if (s.nPal) s.text += "uniform vec4 u_pal[" + std::to_string(s.nPal) + "];\n";
        s.text += "attribute vec4 a_pos;\n";
        RegisterShader(&s);
    }
    for (int i = 0; i < 4; ++i) {
        ShaderSource& s = fs[i];
        s.fragment = true;
        s.id = static_cast<uint16_t>(i + 1);
        s.nTev = static_cast<uint8_t>(4 + 2 * i);
        s.text = "uniform vec4 u_tev[" + std::to_string(s.nTev) + "];\n";
        RegisterShader(&s);
    }
    std::mt19937 rng(1234);
    CmdBuf bufs[2];
    uint64_t draws = 0;
    beprepx::Sum all;
    for (int frame = 0; frame < 400; ++frame) {
        ++g_serial;
        CmdBuf& buf = bufs[frame % 2];
        buf.uni.clear();
        buf.draws.clear();
        std::vector<uint32_t> last[UB_COUNT];
        auto block = [&](int b) -> uint32_t {
            const uint32_t size = kUbSize[b];
            const int pick = static_cast<int>(rng() % 10);
            if (pick < 3 && !last[b].empty()) return last[b][rng() % last[b].size()]; // the same arena block again
            const uint32_t off = static_cast<uint32_t>(buf.uni.size());
            buf.uni.resize(off + size);
            const uint32_t from = pick < 6 && !last[b].empty() ? last[b][rng() % last[b].size()] : ~0u; // same values, new offset
            for (uint32_t i = 0; i < size; ++i) buf.uni[off + i] = from != ~0u ? buf.uni[from + i] : static_cast<float>(rng() % 4001) * 0.0371f - 60.0f;
            last[b].push_back(off);
            return off;
        };
        const int n = frame % 9 == 8 ? 20 : 60 + static_cast<int>(rng() % 200);
        for (int d = 0; d < n; ++d) {
            DrawRec r{};
            r.vsId = static_cast<uint16_t>(1 + rng() % 6);
            r.fsId = static_cast<uint16_t>(1 + rng() % 4);
            r.idxCount = 3;
            r.prim = PRIM_TRIANGLES;
            for (int b : {UB_PROJ, UB_MV, UB_LIGHT, UB_TEV, UB_TEXM, UB_PAL}) r.ublock[b] = block(b);
            if (frame > 200 && r.vsId == 2 && r.fsId == 2 && rng() % 4 == 0) r.ublock[UB_TEXM] = kNoBlock; // (a program whose draws leave a block out now and then)
            buf.draws.push_back(r);
        }
        g_buf = &buf;
        g_seen.clear();
        beprepx::Begin(buf);
        bool pushed = false; // (at most one turn-over a picture is provoked: the console's arenas are 8 MiB, a picture takes a tenth of that)
        if (frame % 3 == 0) std::this_thread::sleep_for(std::chrono::microseconds(300)); // (the plan passes)
        for (size_t i = 0; i < buf.draws.size(); ++i) {
            const DrawRec& r = buf.draws[i];
            const int what = static_cast<int>(rng() % 40);
            if (what == 0) BindFbo(static_cast<GLuint>(1 + rng() % 3));                       // a target change: a new scene
            if (what == 1) needs_scene_reset = 1;                                            // a scene ended by the library
            if (what == 2) vgl_lc_pending = 1;                                               // a lazy clear whose state is still in the context
            if (what == 3 && !pushed && rng() % 4 == 0) { pushed = true; (void)vglReserveUniformCircularPoolBuffer(500 * 1024); } // the ring turns over soon
            if (rng() % 7 == 0) { DrawRec c = r; c.rs.colorWrite = 0; g_rec = &c; Draw(buf, c); ++draws; }  // a changed copy of the record (a depth prepass)
            g_rec = &r;
            Draw(buf, r);
            ++draws;
        }
        const beprepx::Sum& s = beprepx::g_s;
        if (beprepx::g_mode & 3) { if (s.wrong) model::Fail("the check found a wrong image"); }
        beprepx::End();
        for (const Seen& x : g_seen) // (the GPU reads later: nothing of this picture was written over; its arenas are at most two)
            if (vgl_unif_pool_gen - x.gen < 2 && std::memcmp(x.at, x.want.data(), x.want.size())) model::Fail("an image was written over while the GPU may still read it");
        if (s.used < all.used) all.used = 0; // (a report cleared the sums)
        all = s;
    }
    if (h_thread.joinable()) { { std::lock_guard<std::mutex> l(h_m); h_quit = true; } h_cv.notify_one(); h_thread.join(); }
    if (g_submitted != draws || !g_checked) model::Fail("not all draws were checked");
    beprepx::Report();
    std::printf("mode %d shadows %d: %llu draws, %llu blocks checked, %u scenes, %u rollovers, %u ring copies; images used %u (by the back end %u), late %u, scene start %u, rolled %u, checked %u wrong %u\n", mode, g_uniShadow,
                (unsigned long long)draws, (unsigned long long)g_checked, model::scenes, model::rollovers, model::copies, all.used, all.self, all.late, all.scene, all.rolled, all.checked, all.wrong);
    if ((mode & 4) ? !all.checked : (mode & 3) && h_there && !all.used) model::Fail("no image was used");
    if ((mode & 3) && !(mode & 4) && h_there && !all.scene) model::Fail("no draw that begins a scene was met");
    if (!(mode & 3) && (all.used || all.pics)) model::Fail("off is not off");
    if (std::getenv("LINES")) for (const std::string& l : lines) if (l.find("be-prep") != std::string::npos) std::printf("%s\n", l.c_str());
    return 0;
}
