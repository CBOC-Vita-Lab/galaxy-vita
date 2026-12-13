// rgraph (3.1.2): GXV_RG_ZCLEAR in the real back end, on the GL stub, built as the console builds it (__VGX_VITA__, PORT_RUNTIME_DIAGNOSTICS=0; the harness of
// tests/keepdepth31_backend.cpp), checked against a model of the console's depth memory that is independent of the plan:
//   - every scene begin tells the model its load / store (vglSetNextSceneDepthModes, the call the console's vitaGL gets); the scene on the EFB before it ends there
//     and stores or does not; the new one starts with the memory's depth or with garbage;
//   - every draw and clear the back end issues is seen through the GL stub's glDrawElements / glDrawArrays / glClear with the back end's own state cache: a whole
//     depth clear makes the scene's depth right, a depth test with a function other than ALWAYS READS it: reading depth that is not what an always-load /
//     always-store console would hold is a VIOLATION.
// Pictures shaped like the logged ones (Beach Bowl, Quality: 3.2 EFB scenes and 2.2 EFB depth loads a picture): clearEfb's quad, 3D, a capture, more 3D, a second
// capture, the effect's composite (no depth), MR::clearZBuffer's quad, the HUD's one depth-tested draw, 2D, the display copy.
//   rgraph_backend <case>      (one case a process: the switches are read once)
//     off       GXV_RG_ZCLEAR=0: the loads / stores of the rules in force; no violation
//     on        =1: one EFB depth load and one store fewer a picture, the clear made by the clear itself, never by the fallback; no violation
//     census    =2: as off, and the clears are counted as "would be"
//     drop      =1 and the depth clear's draw is left out before it reaches the clear (GXV_DROP_FS's path): the back end makes the clear itself; no violation
//     drop-off  =0 and the same draw left out: nothing is made (the rules in force never relied on it)
//     drop-ctl  the control of `drop`: the model ignores the fallback's clear -> violations (the plan did rely on the clear: the fallback is what keeps it exact)
//     inpass    =1 and the picture's depth clear comes while a pass is open: not planned (counted "would" 0, planned 0): nothing changes
//     stencil   =1 and stencil work spans the second capture: the scene before it keeps its store, the one after it its load
#include <GLES2/gl2.h>
namespace rgt { void Clear(unsigned bits); void Draw(int count); void SceneBegin(bool load, bool store); }
#undef glClear
#undef glDrawElements
#undef glDrawArrays
#define glClear(bits) rgt::Clear(bits)
#define glDrawElements(mode, count, type, indices) rgt::Draw(count)
#define glDrawArrays(mode, first, count) rgt::Draw(count)
#include "../platform/vgx/src/vgx_backend_gl.cpp"
#include <cstdarg>
#include <string>

namespace kdt { std::vector<std::string> g_lines; }
extern "C" {
uint32_t port_scene_key(void) { return 0xA; }
uint32_t port_scene_loading_key(void) { return 0; }
int port_scene_loading_active(void) { return 0; }
int port_screen_quiet(void) { return 0; }
void port_log(const char*, ...) {}
void port_log_summary(const char* fmt, ...) {
    char text[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    kdt::g_lines.emplace_back(text);
}
int64_t port_host_time_ns(void) { static int64_t t = 0; return t += 1000; }
int64_t port_thread_cpu_us(void) { static int64_t t = 0; return t += 1; }
}
namespace vgx { bool LogEnabled() { return false; } }
#include <psp2/kernel/threadmgr.h>
extern "C" {
unsigned vgx_stub_name_ = 0;
unsigned glCreateShader(unsigned) { return ++vgx_stub_name_; }
unsigned vglGetFreeProgramSlots(void) { return 512; }
unsigned glCreateProgram(void) { return ++vgx_stub_name_; }
int glGetUniformLocation(unsigned, const char*) { return 1; }
unsigned glCheckFramebufferStatus(unsigned) { return 0x8CD5; }
unsigned glGetError(void) { return 0; }
const unsigned char* glGetString(unsigned name) {
    return reinterpret_cast<const unsigned char*>(name == 0x1F03 ? "GL_OES_depth24 GL_EXT_texture_compression_s3tc" : "stub");
}
size_t vglMemFree(int) { return 64u << 20; }
size_t vglMemTotal(int) { return 128u << 20; }
void* (vglGetTexDataPointer)(GLenum) { return reinterpret_cast<void*>(1); }  // (emufix31: the stub declares it as vitaGL does, void* (d73df8c4))
void sceGxmFinish(SceGxmContext*) {}
void vglSetNextSceneDepthModes(unsigned char load, unsigned char store) { rgt::SceneBegin(load != 0, store != 0); }
void vglUseLowPrecisionFragmentOnly(unsigned char) {}
int vglFramebufferDepthTexture(unsigned) { return 0; }
unsigned char vgxvita_maskGuardOn = 0, vgxvita_maskGuardDue = 0;
void vgxvita_maskGuard(void) {}
std::uint64_t sceKernelGetProcessTimeWide() { static std::uint64_t t = 0; return t += 3; }
SceUID sceKernelCreateSema(const char*, unsigned, int, int, const void*) { return -1; }
int sceKernelWaitSema(SceUID, int, SceUInt*) { std::abort(); }
int sceKernelSignalSema(SceUID, int) { std::abort(); }
SceUID sceKernelCreateThread(const char*, int (*)(SceSize, void*), int, SceSize, unsigned, int, const void*) { std::abort(); }
int sceKernelStartThread(SceUID, SceSize, void*) { std::abort(); }
int sceKernelDelayThread(SceUInt) { std::abort(); }
}
namespace vgx::host { bool CreateContext() { return true; } }
namespace vgx {
bool VtxPackOn() { return false; }
void VtxPackCounters(uint64_t out[7]) { for (int i = 0; i < 7; ++i) out[i] = 0; }
void VtxPackDrawCounters(uint64_t out[4]) { for (int i = 0; i < 4; ++i) out[i] = 0; }
bool PrepassAny() { return false; }
bool PrepassPair(uint16_t, uint16_t&, uint16_t&) { return false; }
void PrepassCounters(uint64_t out[9]) { for (int i = 0; i < 9; ++i) out[i] = 0; }
// (d851336a / 5aa0ea4d, 21 Nov: the back end now asks vgx_draw.cpp for GXV_HRW and GXV_TAILFOLD; the harness does not link vgx_draw.cpp. Both off, as the back end's own pair flow
// is not run here: the keepdepth/halo plans are made by the harness's own calls.)
int HrwMode() { return 0; }
int TailFoldMode() { return 0; }
int ClearQMode() { return 1; } // (GXV_CLEARQ=1, as the game runs: the proven clears are made by glClear)
}
extern "C" int vgxvita_asyncShaderInCache_v1(const char*, int) { return 1; }

using namespace vgx;
using namespace vgx::backend;

// ---- the model -----------------------------------------------------------------------------------------------------------------------------------
namespace rgt {
bool g_on = false;            // (after the warm-up)
bool g_efbOpen = false;       // an EFB scene is open
bool g_sceneOk = true;        // its depth is what an always-load / always-store console holds
bool g_sceneStore = true, g_sceneWrote = false;
bool g_memOk = true;          // the depth memory is that
bool g_ignoreDepthOnly = false; // (control) depth-only whole clears are not seen
unsigned g_loads = 0, g_stores = 0, g_scenes = 0, g_violations = 0, g_reads = 0, g_depthOnlyClears = 0;
static void EndEfbScene() {
    if (!g_efbOpen) return;
    if (g_sceneStore) g_memOk = g_sceneOk;
    else if (g_sceneWrote) g_memOk = false; // (the memory keeps the older depth)
    g_efbOpen = false;
}
void SceneBegin(bool load, bool store) {
    EndEfbScene(); // (any new scene ends the one before)
    if (S.fbo != g_efbFbo) return;
    g_efbOpen = true;
    g_sceneOk = load && g_memOk;
    g_sceneStore = store;
    g_sceneWrote = false;
    if (g_on) { ++g_scenes; g_loads += load ? 1u : 0u; g_stores += store ? 1u : 0u; }
}
void Clear(unsigned bits) {
    if (S.fbo != g_efbFbo || !(bits & GL_DEPTH_BUFFER_BIT)) return;
    const bool depthOnly = !(bits & GL_COLOR_BUFFER_BIT);
    if (depthOnly && g_on) ++g_depthOnlyClears;
    if (depthOnly && g_ignoreDepthOnly) return;
    g_sceneWrote = true;
    if (!S.scissorOn) g_sceneOk = true; // (a clear of all of it)
}
void Draw(int count) {
    if (S.fbo != g_efbFbo || !S.depthTest) return;
    if (S.depthFunc != GL_ALWAYS) {
        if (g_on) { ++g_reads; if (!g_sceneOk) ++g_violations; }
    }
    if (S.depthMask) {
        g_sceneWrote = true;
        if (S.depthFunc == GL_ALWAYS && count == 6 && !S.scissorOn) g_sceneOk = true; // (the harness's covering quads drawn as quads)
    }
}
} // namespace rgt

static ShaderSource g_vsrc[4], g_fsrc[12];
static int g_fail = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

enum Kind { kClearEfb, k3D, kZClear, k2D, kHudReader, kCapture, kPassBegin, kPassDraw, kPassCopy, kStOpen, kStOp, kStTest };
static void Add(CmdBuf& b, Kind k) {
    if (k == kPassBegin) {
        PassCmd p;
        p.rect = {0, 0, 16, 16};
        b.cmds.push_back({CMD_PASS_BEGIN, static_cast<uint32_t>(b.passes.size())});
        b.passes.push_back(p);
        return;
    }
    if (k == kCapture || k == kPassCopy) {
        CopyTexCmd t;
        t.texId = k == kCapture ? 900 : 901;
        t.src = {0, 0, 16, 16};
        t.dstW = 16; t.dstH = 16;
        for (int r = 0; r < 4; ++r) t.mat[r][r] = 1.0f;
        if (k == kPassCopy) t.fromPass = true;
        b.cmds.push_back({CMD_COPY_TEX, static_cast<uint32_t>(b.copyTex.size())});
        b.copyTex.push_back(t);
        return;
    }
    DrawRec d;
    d.vsId = 0;
    d.fsId = static_cast<uint16_t>(k);
    const bool cover = k == kClearEfb || k == kZClear;
    d.idxCount = cover ? 6 : 3;
    d.vtxCount = cover ? 4 : 3;
    d.ublock[UB_PROJ] = 0;
    d.layoutMask = 0;
    RenderState& rs = d.rs;
    rs.scX = 0; rs.scY = 0; rs.scW = 4096; rs.scH = 4096;
    if (cover) { d.coverCull = 1; d.exX = 0; d.exY = 0; d.exW = 4096; d.exH = 4096; rs.cull = CULL_BACK; }
    else { d.exX = 8; d.exY = 8; d.exW = 16; d.exH = 16; }
    switch (k) {
    case kClearEfb: rs.depthTest = 1; rs.depthWrite = 1; rs.depthFunc = CMP_ALWAYS; rs.zNear = rs.zFar = 1.0f; d.clearQ = 1; break;                       // (the front end's mark: colour + depth)
    case kZClear: rs.depthTest = 1; rs.depthWrite = 1; rs.depthFunc = CMP_ALWAYS; rs.colorWrite = 0; rs.alphaWrite = 0; rs.zNear = rs.zFar = 1.0f;
                  d.coverCull = 0; d.depthMark = 2; d.clearQ = 1 | 2; break;                                                                              // (depth only)
    case k3D: case kPassDraw: rs.depthTest = 1; rs.depthWrite = 1; rs.depthFunc = CMP_LEQUAL; break;
    case k2D: rs.depthTest = 0; rs.depthWrite = 0; rs.blend = 1; rs.blendSrc = BF_SRC_ALPHA; rs.blendDst = BF_INV_SRC_ALPHA; d.hud = 1; break;
    case kHudReader: rs.depthTest = 1; rs.depthWrite = 1; rs.depthFunc = CMP_LEQUAL; rs.blend = 1; rs.blendSrc = BF_SRC_ALPHA; rs.blendDst = BF_INV_SRC_ALPHA; d.hud = 1; break;
    case kStOpen: rs.depthTest = 0; rs.colorWrite = 0; rs.alphaWrite = 0; d.stOp = ST_INCR | ST_WINBEGIN; break;  // (not a clear of the whole stencil: an unknown beginning)
    case kStOp: rs.depthTest = 0; rs.colorWrite = 0; rs.alphaWrite = 0; d.stOp = ST_INCR; break;
    case kStTest: rs.depthTest = 0; d.stOp = ST_TEST; break;
    default: break;
    }
    b.cmds.push_back({CMD_DRAW, static_cast<uint32_t>(b.draws.size())});
    b.draws.push_back(d);
}
static CmdBuf Picture(uint64_t frame, const std::vector<Kind>& kinds) {
    CmdBuf b;
    b.frame = frame;
    const float positions[][4] = {{-0.8f, -0.8f, 0, 1}, {0.8f, -0.8f, 0, 1}, {0, 0.8f, 0, 1}, {-1, -1, 0, 1}, {1, -1, 0, 1}, {1, 1, 0, 1}};
    b.vtx.resize(sizeof positions);
    std::memcpy(b.vtx.data(), positions, sizeof positions);
    b.idx = {0, 1, 2, 3, 4, 5};
    for (int i = 0; i < 16; ++i) b.uni.push_back(i % 5 == 0 ? 1.0f : 0.0f);
    for (Kind k : kinds) Add(b, k);
    b.copyDisp.push_back({{0, 0, 32, 32}, {}, false});
    b.cmds.push_back({CMD_COPY_DISP, 0});
    b.cmds.push_back({CMD_PRESENT, 0});
    return b;
}
// clearEfb, 3D, a capture, more 3D, a second capture, the composite, the depth clear, the HUD's depth-tested draw, 2D
static std::vector<Kind> GameKinds(const std::string& test) {
    std::vector<Kind> v{kClearEfb};
    for (int i = 0; i < 6; ++i) v.push_back(k3D);
    v.push_back(kCapture);
    for (int i = 0; i < 6; ++i) v.push_back(k3D);
    if (test == "stencil") { v.push_back(kStOpen); v.push_back(kStOp); }
    v.push_back(kCapture);
    v.push_back(k2D);
    if (test == "stencil") v.push_back(kStTest);
    if (test == "inpass") { v.push_back(kPassBegin); v.push_back(kZClear); v.push_back(kPassDraw); v.push_back(kPassCopy); }
    else v.push_back(kZClear);
    v.push_back(kHudReader);
    for (int i = 0; i < 3; ++i) v.push_back(k2D);
    return v;
}

int main(int argc, char** argv) {
    const std::string test = argc > 1 ? argv[1] : "on";
    setenv("GXV_STAGEWARM", "0", 1);
    setenv("GXV_ASYNC_LINK", "0", 1);
    unsetenv("GXV_ASYNC_SHADERS");
    setenv("GXV_HRW_KEEPDEPTH", "0", 1);
    setenv("GXV_RGRAPH", "1", 1);
    const bool off = test == "off" || test == "drop-off";
    setenv("GXV_RG_ZCLEAR", off ? "0" : test == "census" ? "2" : "1", 1);
    if (!Init(32, 32)) { std::fprintf(stderr, "FAIL: Init\n"); return 1; }
    for (uint16_t i = 0; i < 4; ++i) {
        g_vsrc[i].id = i; g_vsrc[i].keyHash = 0x1000 + i;
        g_vsrc[i].text = "attribute vec4 a_pos; uniform mat4 u_proj; void main(){gl_Position=u_proj*a_pos;} // vs " + std::to_string(i);
        RegisterShader(&g_vsrc[i]);
    }
    for (uint16_t i = 0; i < 12; ++i) {
        g_fsrc[i].id = i; g_fsrc[i].fragment = true; g_fsrc[i].keyHash = 0x2000 + i;
        g_fsrc[i].text = "precision mediump float; void main(){gl_FragColor=vec4(1.0);} // fs " + std::to_string(i);
        g_fsrc[i].nTev = 28;
        RegisterShader(&g_fsrc[i]);
    }
    g_screenLive = true;
    uint64_t frame = 1;
    const std::vector<Kind> kinds = GameKinds(test);
    for (int i = 0; i < 6; ++i) Execute(Picture(frame++, kinds)); // (warm-up: programs link, targets are made)
    const bool drop = test == "drop" || test == "drop-off" || test == "drop-ctl";
    if (drop) { hsrx::g_dropOn = true; hsrx::g_dropIds.push_back(static_cast<uint16_t>(kZClear)); } // (the depth clear's draw is left out before ClearQTry)
    rgt::g_ignoreDepthOnly = test == "drop-ctl";
    for (int i = 0; i < 2; ++i) Execute(Picture(frame++, kinds)); // (the drop is in force; the model is settled)
    rgt::g_on = true;
    rg::g_c = rg::Counts{};
    const int n = 8;
    for (int i = 0; i < n; ++i) Execute(Picture(frame++, kinds));
    rgt::g_on = false;
    const rg::Counts c = rg::g_c;
    std::printf("%s: a picture: EFB scenes %.2f, depth loads %.2f, stores %.2f; depth reads %u, VIOLATIONS %u; depth-only clears %.2f | planned %.2f would %.2f made %.2f paid %.2f waited %llu "
                "lost %llu | loads left out %.2f stores %.2f | kept for the stencil: loads %.2f stores %.2f | tally: base %.2f/%.2f, zclear %.2f/%.2f, sink %.2f/%.2f (places %.2f)\n",
                test.c_str(), rgt::g_scenes / double(n), rgt::g_loads / double(n), rgt::g_stores / double(n), rgt::g_reads, rgt::g_violations, rgt::g_depthOnlyClears / double(n),
                c.planned / double(n), c.would / double(n), c.made / double(n), c.paid / double(n), static_cast<unsigned long long>(c.waited), static_cast<unsigned long long>(c.lost),
                c.savedLoad / double(n), c.savedStore / double(n), c.stKeptLoad / double(n), c.stKeptStore / double(n), c.baseL / double(n), c.baseS / double(n), c.zcL / double(n),
                c.zcS / double(n), c.sinkL / double(n), c.sinkS / double(n), c.sinks / double(n));
    const unsigned L = rgt::g_loads, St = rgt::g_stores;
    Check(rgt::g_reads >= static_cast<unsigned>(n) * 12u, "the model saw the picture's depth-tested draws");
    if (test == "off" || test == "census") {
        Check(rgt::g_violations == 0, "the rules in force: no stale depth is read");
        Check(L == 2u * n && St == 3u * n, "the rules in force: 2 EFB depth loads and 3 stores a picture (the two scenes after the captures load; all three store)");
        Check(c.planned == 0 && c.paid == 0 && c.made == 0, "nothing planned, nothing made by the rule");
        Check(c.would == 2u * static_cast<uint64_t>(n), "the picture's two proven clears (clearEfb's and the depth clear) are counted as ones the rule would take");
        Check(c.baseL == 2u * n && c.baseS == 3u * n && c.zcL == 1u * n && c.zcS == 2u * n, "the census agrees with the model: 2 / 3 now, 1 / 2 with the rule");
    } else if (test == "on") {
        Check(rgt::g_violations == 0, "GXV_RG_ZCLEAR=1: no stale depth is read");
        Check(L == 1u * n && St == 2u * n, "one EFB depth load and one store fewer a picture (1 and 2)");
        Check(c.planned == 2u * static_cast<uint64_t>(n) && c.made == 2u * static_cast<uint64_t>(n) && c.paid == 0 && c.waited == 0 && c.lost == 0,
              "the planned clear is made by the clear itself every picture; the fallback never runs");
        Check(c.savedLoad == static_cast<uint64_t>(n) && c.savedStore == static_cast<uint64_t>(n), "the rule's own counters agree: one load and one store left out a picture");
    } else if (test == "drop") {
        Check(rgt::g_violations == 0, "the clear's draw left out: no stale depth is read");
        Check(c.paid == static_cast<uint64_t>(n) && c.lost == 0, "the back end made the planned clear itself, every picture");
        Check(L == 1u * n && St == 2u * n, "the loads and stores stay left out");
    } else if (test == "drop-off") {
        Check(rgt::g_violations == 0 && c.paid == 0 && rgt::g_depthOnlyClears == 0, "switch off: nothing is made for a draw that was left out");
        Check(L == 2u * n && St == 3u * n, "the rules in force");
    } else if (test == "drop-ctl") {
        Check(rgt::g_violations >= static_cast<unsigned>(n), "control: without the fallback's clear the HUD's draw reads depth that was never loaded (the model notices)");
    } else if (test == "inpass") {
        Check(rgt::g_violations == 0, "a depth clear inside a pass: no stale depth is read");
        Check(c.planned == static_cast<uint64_t>(n) && c.made == static_cast<uint64_t>(n) && c.paid == 0, "it is not the EFB's: only clearEfb's quad is planned, nothing is owed");
        Check(L == 2u * n, "and the loads are those of the rules in force");
    } else if (test == "stencil") {
        Check(rgt::g_violations == 0, "stencil work across the capture: no stale depth is read");
        Check(c.stKeptLoad == static_cast<uint64_t>(n) && c.stKeptStore == static_cast<uint64_t>(n), "the boundary inside the stencil's span keeps its store and its load");
        Check(L == 2u * n && St == 3u * n, "so the picture loads and stores as before");
    }
    // the lines (600 more pictures: the census period)
    for (int i = 0; i < 600; ++i) Execute(Picture(frame++, kinds));
    bool l1 = false, l2 = false, l3 = false, l4 = false, fits = true;
    for (const std::string& l : kdt::g_lines) {
        if (l.rfind("rgraph: ", 0) != 0) continue;
        if (l.size() >= 1000) fits = false;
        if (l.find("a picture: scenes EFB") != std::string::npos) l1 = true;
        if (l.rfind("rgraph: plan,", 0) == 0) l2 = true;
        if (l.rfind("rgraph: sample picture", 0) == 0) l3 = true;
        if (l.rfind("rgraph: GXV_RG_ZCLEAR=", 0) == 0) l4 = true;
        if (test == "on") std::printf("%s\n", l.c_str());
    }
    Check(l1 && l2 && l3 && l4 && fits, "the four rgraph lines are written");
    Check(rg::g_c.lost == 0 && !rg::g_latched, "never latched off");
    return g_fail ? 1 : 0;
}
