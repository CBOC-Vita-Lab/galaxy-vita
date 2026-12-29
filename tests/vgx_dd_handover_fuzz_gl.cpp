// The hand-overs of the EFB's colour buffer (GXV_EFBSWAP, GXV_EFBSWAP2, GXV_DD_DYN_SWAP) and the direct display (GXV_DD_DYN) on one set of buffers, in the console's
// configuration (GXV_SEAM68=1 GXV_SEAM72=1), driven by a seed: 0 to 3 captures a picture into six textures, some made the ordinary way, read in the same or in later pictures
// (some with their alpha); free video memory from 32 MiB down to 7 (DD_LOWEST=1: 4, where a capture's alpha may stay unconverted for a picture: the pictures are not compared); times when 60 Assist holds the display; flips refused; changes of the render size (DD_RUNGS=1).
// The display has a queue here (g_lag pictures) and the scan-out log the console's callback writes. Checked: a buffer the screen has, or will get, keeps its picture and stays a
// texture until another has taken its place. tools/test_vgx_dd_handover_fuzz_gl.sh compares the shown pictures with a run of the same seed without either feature.
//   DD_FUZZ=<seed> DD_PICTURES=<n>          the random run
//   DD_RECOVER=1                            three captures a picture; video memory short for a while, then not: the direct display must be back at the end
#define main direct_display_main
#include "vgx_direct_display_gl.cpp"
#undef main
#include "vgx_directdisplay.h"
#include <deque>
namespace {
vgx::dd::ScanoutLog g_log;
uint32_t g_now = 100;     // the vblank count: one a picture
unsigned g_lag = 2;       // pictures between the swap and the callback
int g_hold = 0;
struct Entry { uint32_t addr; };
std::deque<Entry> g_queue;
struct Held { GLuint tex; uint64_t hash; uint32_t until; }; // (until: the vblank from which another picture is on the screen; ~0: none queued yet)
std::vector<Held> g_held;
uint64_t Hash(const std::vector<uint8_t>& px) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i + 3 < px.size(); i += 4) { uint32_t v; std::memcpy(&v, &px[i], 4); h = (h ^ (v & 0xFFFFFFu)) * 1099511628211ull; } // (the display has no alpha)
    return h;
}
uint32_t g_rng = 1;
unsigned Rnd(unsigned n) { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return (g_rng >> 5) % n; }
// One present has been made: the queue moves on by one, the held buffers are looked at.
void Present(int picture) {
    ++g_now;
    for (Held& h : g_held) if (h.until == ~0u) h.until = g_now + g_lag + 1; // (this picture's entry replaces it: shown g_lag pictures on, read from the vblank after)
    g_queue.push_back(Entry{g_shown ? g_shown : 0xD1500000u});
    if (g_queue.size() > g_lag) { g_log.Note(g_queue.front().addr, g_now + 1); g_queue.pop_front(); }
    for (size_t i = 0; i < g_held.size();) {
        if (static_cast<int32_t>(g_now - g_held[i].until) >= 0 && g_held[i].until != ~0u) { g_held[i] = g_held.back(); g_held.pop_back(); continue; }
        if (!g_displayTex.count(g_held[i].tex)) { std::printf("FAIL: picture %d: buffer %u went while the screen has it\n", picture, g_held[i].tex); ++failures; g_held[i] = g_held.back(); g_held.pop_back(); continue; }
        if (Hash(ReadTex(g_held[i].tex)) != g_held[i].hash) { std::printf("FAIL: picture %d: buffer %u was written while the screen has it\n", picture, g_held[i].tex); ++failures; g_held[i] = g_held.back(); g_held.pop_back(); continue; }
        ++i;
    }
}
void Shown(int picture) {
    const uint64_t h = Hash(ReadDisplay());
    if (g_shown) g_held.push_back(Held{g_shown, h, ~0u});
    std::printf("shown %d %016llx\n", picture, static_cast<unsigned long long>(h));
}
void* Dest(int k) { return copyDest + static_cast<size_t>(k) * 4096; }
void ReadCapture(int k, unsigned fmt, int x, int y, bool alpha) {
    LayoutState();
    BindCopy(Dest(k), kEfbW, kEfbH, fmt);
    BP(0xC0, (8u << 12) | (15u << 8) | (15u << 4) | 15u | (1u << 19));
    if (alpha) BP(0xC1, (4u << 13) | (7u << 10) | (7u << 7) | (7u << 4) | (1u << 19)); // (the texture's own alpha)
    BP(0xF3, (7u << 16) | (7u << 19));
    BlendReg(alpha ? kAlphaBlend | kAU : kCU | kAU);
    Color(0, 0, 0, 255);
    Viewport(static_cast<float>(x), static_cast<float>(y), 120, 90);
    Scissor(x, y, 120, 90);
    QuadRect(-1, 1, -1, 1, 0.5f, true);
    Full();
}
void Mark(int i, int k) {
    LayoutState();
    Color((i * 37 + k * 80) & 255, (i * 11 + k) & 255, 255 - (i & 255), 90 + ((i * 7 + k * 50) & 127));
    Rect(20 + (5 * i + 60 * k) % 560, 100 + 90 * k, 80 + (5 * i + 60 * k) % 560, 160 + 90 * k);
}
int Fuzz(int pictures, uint32_t seed, bool rungs) {
    const bool lowest = std::getenv("DD_LOWEST") != nullptr;
    g_rng = seed * 2654435761u + 12345u;
    if (!g_rng) g_rng = 1;
    unsigned fmt[6] = {}, vram = 32;
    int noFlip = 0, holdFor = 0, rungFor = 0, coldFor = 0;
    for (int i = 0; i < pictures; ++i) {
        if (Rnd(25) == 0) { static const unsigned v[] = {32, 32, 24, 14, 12, 8, 7, 5, 4}; vram = v[Rnd(lowest ? 9 : 7)]; }
        if (Rnd(40) == 0) g_lag = 1 + Rnd(3);
        if (holdFor == 0 && Rnd(60) == 0) holdFor = 5 + static_cast<int>(Rnd(20));
        if (noFlip == 0 && Rnd(50) == 0) noFlip = 1 + static_cast<int>(Rnd(4));
        if (coldFor == 0 && Rnd(30) == 0) coldFor = 10 + static_cast<int>(Rnd(30));
        if (rungs && rungFor == 0 && Rnd(70) == 0) { rungFor = 3 + static_cast<int>(Rnd(12)); static const int r[] = {4, 5, 3, 2}; backend::ForceQualityRung(r[Rnd(4)]); }
        else if (rungs && rungFor > 0 && --rungFor == 0) backend::ForceQualityRung(6);
        g_hold = holdFor > 0 ? 1 : 0; holdFor -= holdFor > 0;
        g_refuseFlip = noFlip > 0; noFlip -= noFlip > 0;
        g_freeVram = static_cast<size_t>(vram) << 20;
        const bool gameWay = Rnd(4) != 0; // (the game's pictures do not clear at the copy; they start with a covering quad)
        if (gameWay) GameClear(true);
        World();
        if (Rnd(3) == 0) { const int k = static_cast<int>(Rnd(6)); if (fmt[k]) ReadCapture(k, fmt[k], 20 + static_cast<int>(Rnd(400)), 20, Rnd(3) == 0); } // (an earlier picture's)
        const int n = coldFor > 0 ? 3 : static_cast<int>(Rnd(3));
        coldFor -= coldFor > 0;
        for (int c = 0; c < n; ++c) {
            Mark(i, c);
            if (Rnd(3) == 0) HudA();
            const int k = coldFor > 0 ? c : static_cast<int>(Rnd(6));
            static const unsigned f[] = {4, 4, 6, 4, 1, 5};
            fmt[k] = f[Rnd(6)];
            Full();
            Copy(Dest(k), fmt[k], EfbRect{0, 0, kEfbW, kEfbH}, false);
            if (Rnd(3) != 0) ReadCapture(k, fmt[k], 130 * c + 30, 340, Rnd(4) == 0);
        }
        Mark(i, 1);
        if (gameWay) FinishNoClear(); else Finish();
        const unsigned flips0 = g_flips;
        FrontPresent(false, nullptr);
        Shown(i);
        Present(i);
        if (std::getenv("DD_TRACE")) std::fprintf(stderr, "picture %d: vram %u hold %d refuse %d lag %u captures %d flip %u shown %u display textures %zu held by plain ones %u\n", i, vram, g_hold, g_refuseFlip ? 1 : 0, g_lag, n, g_flips - flips0, g_shown,
                                                  g_displayTex.size(), backend::DebugDisplayHeldByPlainTextures());
    }
    std::printf("fuzz: seed %u, %d pictures, %u flips, %u hand-overs, %u converted, display textures %zu, vitaGL refusals %u\n", seed, pictures, g_flips, backend::DebugEfbSwaps(), backend::DebugRawConverts(), g_displayTex.size(), g_capRefused);
    return failures ? 1 : 0;
}
// Three captures a picture, each in a texture of its own. Pictures 40 to 99 have 12 MiB of video memory free (no new display texture), the others 32. The first five of them write six
// textures the ordinary way, as a stage's first pictures do: the display buffers in them become their own storage. From then on the hand-overs need plain buffers. Counted: the
// pictures shown directly among the last 100, 160 pictures (one cool-down is 120) after the memory is back.
int Recover() {
    unsigned last = 0;
    for (int i = 0; i < 360; ++i) {
        const bool low = i >= 40 && i < 100, ordinary = i >= 40 && i < 45;
        g_freeVram = static_cast<size_t>(low ? 12 : 32) << 20;
        GameClear(true);
        World();
        for (int c = 0; c < (ordinary ? 6 : 3); ++c) {
            Mark(i, c % 3);
            Full();
            Copy(Dest(c), ordinary ? 1 : 4, EfbRect{0, 0, kEfbW, kEfbH}, false);
            if (!ordinary) ReadCapture(c, 4, 130 * c + 30, 340, false);
        }
        FinishNoClear();
        const unsigned f0 = g_flips, s0 = backend::DebugEfbSwaps();
        FrontPresent(false, nullptr);
        Shown(i);
        Present(i);
        if (i >= 260) last += g_flips - f0;
        if (std::getenv("DD_TRACE")) std::fprintf(stderr, "picture %d: %zu MiB, hand-overs %u, flip %u, display textures %zu, held by plain ones %u\n", i, g_freeVram >> 20, backend::DebugEfbSwaps() - s0, g_flips - f0, g_displayTex.size(), backend::DebugDisplayHeldByPlainTextures());
    }
    std::printf("recover: %u of the last 100 pictures shown directly\n", last);
    return failures ? 1 : 0;
}
} // namespace
extern "C" uint32_t port_dd_scanout_seq(void) { return g_log.Seq(); }
extern "C" int port_dd_scanout_busy(uint32_t addr, uint32_t since) { return g_log.Busy(addr, since, g_now) ? 1 : 0; }
extern "C" int port_hrw_dd_hold(void) { return g_hold; }
int main() {
    if (direct_display_main() != 0) return 1; // (the context, the hook, a first round of pictures: shaders and buffers made)
    vgx::backend::slow24::g_slowHook = &FakeFree;
    for (int i = 0; i < 8; ++i) { World(); Finish(); FrontPresent(false, nullptr); ReadDisplay(); Present(-1); } // (what the first round had in flight is back)
    g_held.clear();
    g_flips = 0;
    failures = 0;
    if (std::getenv("DD_RECOVER")) return Recover();
    const char* s = std::getenv("DD_FUZZ");
    const char* n = std::getenv("DD_PICTURES");
    return Fuzz(n ? std::atoi(n) : 400, s ? static_cast<uint32_t>(std::atoi(s)) : 1u, std::getenv("DD_RUNGS") != nullptr);
}
