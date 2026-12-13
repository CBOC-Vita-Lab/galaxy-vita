// Run the production splash teardown and CPU picture paths against a deterministic clock and mock card.
#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <string>
#include "loading_screen.h"
#include "vgx_boot_screen.h"

using namespace vgx::bootscreen;
using SceUInt = unsigned;
using SceSize = unsigned;
using SceUID = int;
constexpr int SCE_O_WRONLY = 1, SCE_O_CREAT = 2, SCE_O_TRUNC = 4;
enum { kStart, kUnpack, kGraphics, kGame, kShaders, kTitle, kStageCount };
static const char* kTimesFile = "loadtimes.txt";
static double g_expect[kStageCount] = {1, 2, 3, 4, 5, 6};
static uint64_t g_durUs[kStageCount] = {1234567}, clockUs = 0;
static std::atomic<uint64_t> g_titleSeenUs{7000000}, g_stageStartUs{1000000}, g_directLastShowUs{0};
static std::atomic<int> g_phase{kGl}, g_stage{kTitle};
static std::atomic<bool> g_directBusy{false}, g_failed{false}, g_seedFallbackOn{false};
static std::atomic<unsigned> g_seedFallbackHits{0}, g_seedFallbackMisses{0}, g_shaderPackHits{0};
static const char g_seedFallback[] = "";
static int g_thread = 1;
static unsigned g_frames = 1, writes = 0, closes = 0, releases = 0, sleeps = 0;
static uint32_t* g_pic[2]{};
static uint64_t g_beginUs, g_shownSinceUs, g_freeBlockAtUs, g_presented, g_upUs, g_drawUs, g_swapUs;
static uint64_t g_renderUsSum, g_renderUsWorst, g_lastUpUs, g_lastDrawUs, g_lastSwapUs;
static bool interrupt = false, timedOut = false;
static std::string card, timing;
uint64_t NowUs() { return clockUs; }
unsigned NowMs() { return unsigned(clockUs / 1000); }
void sceKernelDelayThread(SceUInt us) {
    ++sleeps;
    clockUs += us;
    if (interrupt) g_phase.store(kDone);
}
int sceKernelWaitThreadEnd(int, int*, SceUInt* timeout) {
    assert(g_phase == kDone && *timeout == 2000000u);
    clockUs += 12;
    return timedOut ? -1 : 0;
}
void sceKernelDeleteThread(int) { assert(!timedOut); }
int sceIoOpen(const char* name, int mode, int permissions) {
    assert(!std::strcmp(name, kTimesFile) && mode == 7 && permissions == 0666);
    return 1;
}
void sceIoWrite(int, const char* data, SceSize len) { ++writes; card.assign(data, len); clockUs += 34; }
void sceIoClose(int) {}
void port_log(const char* fmt, ...) {
    if (std::strncmp(fmt, "loading-finish:", 15)) return;
    char text[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    timing = text;
}
#define GXV_BASIC_LOG port_log
namespace port::bootdialog { void Enable(bool on) { assert(!on); } }
namespace portpic { void Shown(const char*, uint64_t, int, const char*) {} }
namespace loading::direct { void* g_base = &clockUs; void Close() { ++closes; g_base = nullptr; } }
namespace vgx::backend {
void SetProgressHostDraws(bool on) { assert(!on); }
void ReleasePicture() { ++releases; clockUs += 23; }
}
#include "splash_finish.inc"

int main() {
    assert(loading::Init());
    for (auto& p : g_pic) {
        p = static_cast<uint32_t*>(std::malloc(loading::detail::kBackgroundBytes));
        assert(p);
    }
    static uint32_t reference[loading::W * loading::H];
    loading::State s;
    s.caption = "Ready";
    bool black[2] = {};
    int back = 0;
    for (float fade : {0.f, .1f, .7f, .999f, 1.f, 1.f, 1.f, 1.f, 0.f, .8f, 1.f, 1.f}) {
        s.fade = fade;
        s.alert = fade == 0.f;
        loading::Render(reference, 0., s);
        RenderTickerPicture(g_pic[back], 0., s, black[back]);
        assert(!std::memcmp(reference, g_pic[back], sizeof reference));
        assert(black[back] == (fade == 1.f));
        back = 1 - back;
    }
    auto* background = loading::detail::g_bg;
    loading::detail::g_bg = nullptr;
    RenderTickerPicture(g_pic[back], 0., s, black[back]);
    assert(!black[back]);  // a missing background never authorises a reused upload
    loading::detail::g_bg = background;
    TickerDelay(33000, false);
    assert(sleeps == 1 && clockUs == 33000);
    TickerDelay(33000, true);
    assert(clockUs == 66000);
    interrupt = true;
    TickerDelay(33000, true);
    assert(clockUs == 70000);
    g_phase = kGl;
    g_directBusy = timedOut = true;
    g_failed = true;
    Finish();
    assert(g_pic[0] && g_pic[1] && loading::detail::g_bg && !closes && !writes);
    g_phase = kGl;
    g_thread = 1;
    g_directBusy = timedOut = false;
    g_failed = false;
    Finish();
    Finish();
    assert(!g_pic[0] && !g_pic[1] && !loading::detail::g_bg && closes == 1 && releases == 2);
    assert(writes == 1 && card == "SMGL1 1234 2000 3000 4000 5000 6000");
    assert(timing.find("join 12 (joined 1), GPU release 23") != std::string::npos);
    assert(timing.find("SaveTimes 34 (attempted 1)") != std::string::npos);
    std::puts("PASS splash frames, black delay, timeout retention, teardown, loadtimes bytes and timing");
}
