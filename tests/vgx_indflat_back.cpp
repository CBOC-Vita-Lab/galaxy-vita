// GXV_IND_FLAT_BACK (platform/vgx/src/vgx_indflat.h) through the real front end: which draws keep their warp in Performance mode (GXV_IND_FLAT=1).
// Usage: vgx_indflat_back <0|1|2> (the switch's value, also in the environment).
#include "../platform/vgx/src/vgx_draw.cpp"
#include <chrono>
#include <cstdarg>
extern "C" int64_t port_host_time_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" int64_t port_thread_cpu_us() { return 0; }
extern "C" void port_log(const char*, ...) {}
extern "C" void port_log_summary(const char* f, ...) { va_list a; va_start(a, f); std::vprintf(f, a); std::printf("\n"); va_end(a); }
namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}
using namespace vgx;
namespace {
int fails = 0;
void Check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }
void BP(unsigned reg, unsigned v) { WriteBP(reg << 24 | v); }
alignas(32) uint8_t g_mem[3][640 * 480 * 2];
void Slot(int m, const void* p, int w, int h, uint32_t fmt) {
    TexSlot& s = g.tex[m];
    s.valid = true; s.avail = sizeof g_mem[0];
    s.obj.data = p; s.obj.width = static_cast<uint16_t>(w); s.obj.height = static_cast<uint16_t>(h); s.obj.format = fmt;
    s.obj.wrapS = s.obj.wrapT = WRAP_CLAMP; s.obj.minFilter = FILT_LINEAR; s.obj.magFilter = 1;
    g.texDirty = true; g.texSlotDirty = 0xFF;
}
// The glass: one TEV stage, gain x (map 0, warped by map 1) + add, blended over the scene.
void Glass(bool blend) {
    BP(0x00, 2u | (0u << 10) | (1u << 16));                        // 2 texgens, 1 stage, 1 indirect stage
    BP(0x28, 0u | (0u << 3) | (1u << 6) | (7u << 7));              // stage 0: map 0, coordinate 0
    BP(0x27, 1u | (1u << 3));                                      // the lookup: map 1, coordinate 1
    BP(0x10, (7u << 4) | (1u << 9));                               // bias STU, matrix 0: a simple warp
    BP(0xC0, 2u | (14u << 4) | (8u << 8) | (15u << 12) | (1u << 19)); // TEXC x KONST + C0
    BP(0x41, (blend ? 1u : 0u) | (1u << 3) | (5u << 5) | (4u << 8));  // SRCALPHA, INVSRCALPHA
}
void Quit(const char* w) { std::fprintf(stderr, "FAIL: %s\n", w); std::exit(1); }
// Indirect stages of the key a draw resolves to (1: the warp is there). model: as a run of a cached display list, else streamed vertices.
int Warp(bool model) {
    g_staticRunNow = model;
    ResolveState(1u << 1, 0xFFFFFFFFu);
    g_staticRunNow = false;
    // (the memo says the same as a key built anew)
    g_staticRunNow = model;
    FsKey k; BuildFsKey(k);
    g_staticRunNow = false;
    if (k.numIndStages != cur.fs.numIndStages) Quit("the key memo returned another draw's key");
    return cur.fs.numIndStages;
}
// The same through a shape's key template (GXV_DIRECT_J3D): what the draw resolves to when its template was made with `t`.
int WarpTemplated(const dj::Keys& t) {
    dj::g_armed = &t;
    g_staticRunNow = true;
    dj::Resolve(1u << 1);
    g_staticRunNow = false;
    dj::g_armed = nullptr;
    dj::SyncKeys();
    return cur.fs.numIndStages;
}
dj::Keys Template() {
    dj::Keys t;
    const uint32_t before = dj::g_resolves++;
    Warp(true);
    if (!dj::Capture(t, before)) Quit("no template was made");
    return t;
}
} // namespace
int main(int argc, char** argv) {
    const int back = argc > 1 ? std::atoi(argv[1]) : 0;
    ResetState();
    g.bpTexStale = 0;
    Glass(true);
    Slot(0, g_mem[0], 640, 456, 4); Slot(1, g_mem[1], 32, 32, 3);
    Check(Warp(true) == 0, "no copy at the address yet: flat, as any texture");
    QueueCopyTex(g_mem[0], false); // picture 1 captures the screen there
    Check(Warp(true) == 0, "picture 1, after its own capture (water, haze): flat");
    ++g_frame;
    Check(Warp(true) == (back >= 1), back ? "picture 2, before its capture, a model: the warp is kept" : "GXV_IND_FLAT_BACK=0: flat");
    Check(Warp(false) == (back >= 2), back >= 2 ? "... a particle: kept (2)" : "... a particle: flat");
    Slot(0, g_mem[2], 64, 64, 4);
    Check(Warp(true) == 0, "the same registers with an ordinary texture: flat");
    Slot(0, g_mem[0], 640, 456, 4);
    Check(Warp(true) == (back >= 1), "the capture bound again: as before it");
    QueueCopyTex(g_mem[0], false);
    Check(Warp(true) == 0, "picture 2, after its capture: flat");
    ++g_frame;
    Glass(false);
    Check(Warp(true) == 1, "an opaque draw is never flattened by mode 1");
    Glass(true);
    Check(Warp(true) == (back >= 1), "picture 3, before its capture: kept again");
    const dj::Keys early = Template();
    Check(WarpTemplated(early) == (back >= 1), "its template, before the capture");
    QueueCopyTex(g_mem[0], false);
    Check(WarpTemplated(early) == 0, "the same template after the capture: not used, flat");
    const dj::Keys late = Template();
    Check(WarpTemplated(late) == 0, "a template made after the capture");
    ++g_frame;
    Check(WarpTemplated(late) == (back >= 1), "that template in the next picture, before its capture: not used where the warp is kept");
    // GXV_IND_FLAT_KEEP: Good Egg's glass capsule. Streamed or not, the clamped highlight keeps its warp; any part of the rule missing, and it is flat again.
    const char* ke = std::getenv("GXV_IND_FLAT_KEEP");
    const int keep = ke && *ke == '0' ? 0 : 1;
    const auto Mtx = [](unsigned a, unsigned b, unsigned c) { BP(0x06, a); BP(0x07, b); BP(0x08, c); };
    Slot(0, g_mem[2], 128, 128, 1);
    Check(Warp(true) == 0, "a clamped highlight with a matrix of zero: flat");
    Mtx(0xC00200, 0xDB3800, 0);
    Check(Warp(true) == keep, keep ? "the capsule's matrix: the warp is kept" : "GXV_IND_FLAT_KEEP=0: flat");
    Check(Warp(false) == keep, "... for streamed vertices too");
    const dj::Keys glass = Template();
    Check(WarpTemplated(glass) == keep, "... and through a shape's template");
    Mtx(0xC00020, 0xC01000, 0);
    Check(Warp(true) == 0, "a small wobble: flat (only the matrix changed)");
    Check(WarpTemplated(glass) == 0, "... and the template of the large one is not used");
    Mtx(0xC00200, 0xDB3800, 0);
    Check(Warp(true) == keep, "the large one again");
    g.tex[0].obj.wrapS = g.tex[0].obj.wrapT = WRAP_REPEAT; g.texDirty = true; g.texSlotDirty = 0xFF;
    Check(Warp(true) == 0, "a repeating texture (water): flat");
    Slot(0, g_mem[0], 128, 128, 4);
    Check(Warp(true) == (back >= 1), "the screen capture: GXV_IND_FLAT_BACK's rule");
    std::printf("%s\n", fails ? "FAILED" : "PASS");
    return fails ? 1 : 0;
}
