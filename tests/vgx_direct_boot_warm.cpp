// Exercise the renderer's real RunWarm and StageTallyBackground against the Vita GL stub.
#define main stage_warm_fixture_main
#include "vgx_stage_warm.cpp"
#undef main

namespace splash {
using namespace vgx::bootscreen;
std::atomic<int> g_phase{kGl};
std::atomic<bool> g_failed{false}, g_titleSeen{false};
bool Active() { return g_phase.load() == kGl; }
}
static bool directPlay = false, logo = false;
extern "C" int port_boot_play_has_begun() { return directPlay; }
extern "C" int port_boot_title_is_visible() { return logo; }
extern "C" int port_vgx_vita_splash_active() { return splash::Active() || splash::g_phase == splash::kYielded; }
#include "direct_boot_fade.inc"

static void QueueProgram(unsigned fs) {
    DeferWarm(CmdBuf{}, Cmd{CMD_PROGRAM, (1u << 16) | fs});
}
static bool Fresh() {
    return g_sbCache.Fresh(g_stageRecs, g_stageSets.size(), StageTallyGeneration());
}
static void NewRecord(unsigned fs) {
    Require(StageAdd(scene, StageRec{0x1001, 0x2000 + fs, 0}), "new stage record");
    Require(!Fresh(), "new record invalidates the shared tally");
}

int main() {
    setenv("GXV_STAGEBUILD_FAST", "1", 1);
    setenv("GXV_STAGEBUILD_SLICE_QUIET_MS", "0", 1);
    setenv("GXV_STAGEWARM", "1", 1);
    Require(Init(32, 32), "Vita stub initialises");
    RegisterAll();
    SetWarmBudget(1000.0);
    scene = g_stageRecKey = 17;
    quiet = 0;
    g_screenLive = false;
    splash::g_titleSeen = true;
    logo = true;
    QueueProgram(1);
    RunWarm();
    NewRecord(1);
    StageTallyBackground();
    Require(!WarmPending() && Fresh(), "real title retains both kinds of preparation");

    logo = false;
    directPlay = true;
    splash::g_titleSeen = false;
    QueueProgram(2);
    RunWarm();
    Require(!WarmPending(), "outstanding startup warm hold can still make progress");
    splash::g_titleSeen = true;
    splash::g_phase = splash::kYielded;
    Require(!port_vgx_vita_direct_boot_fading(), "the startup dialog is not a fade");
    splash::g_phase = splash::kGl;
    Require(port_vgx_vita_direct_boot_fading(), "direct play has reached the startup fade");
    QueueProgram(3);
    const auto head = g_warm.front().identity;
    const auto slices = g_warmSlices.load();
    RunWarm();
    WarmIdle();
    Require(WarmPending() == 2 && g_warm.front().identity == head && g_warmSlices.load() == slices,
            "neither frame nor idle replay consumes the generic queue in the fade");
    NewRecord(3);
    StageTallyBackground();
    Require(!Fresh() && !g_sbCache.Building(), "the fade does not start the next stage's shared tally");
    splash::g_phase = splash::kDone;
    g_screenLive = true;
    RunWarm();
    StageTallyBackground();
    Require(WarmPending() == 2 && !Fresh(), "no catch-up slice in live gameplay");
    quiet = 1;
    g_screenLive = false;
    RunWarm();
    StageTallyBackground();
    Require(!WarmPending() && Fresh(), "the next cover accepts both jobs");

    splash::g_phase = splash::kGl;
    quiet = 0;
    QueueProgram(4);
    g_stageHoldStampMs = NowMs();
    RunWarm();
    Require(!WarmPending(), "the held stage is not blocked");
    g_stageHoldStampMs = 0.0;
    QueueProgram(5);
    CmdBuf batch;
    batch.variants.push_back({1, 6, 0, 0});
    DeferWarm(batch, Cmd{CMD_VARIANT, kPrewarmVarBit});
    RunWarm();
    Require(!g_prewarmLeft.load() && !WarmPending(), "a prewarm variant behind a generic item is not stranded");

    NewRecord(4);
    StageTallyBackground();
    Require(!Fresh(), "second fade still protected");
    splash::g_phase = splash::kDone;
    g_screenLive = true;
    NewRecord(5);
    StageTallyBackground();
    Require(Fresh(), "a newer live tally generation is not suppressed");
    uint32_t black[16], image[16];
    std::fill_n(black, 16, 0xff000000u);
    std::fill_n(image, 16, 0xff010002u);
    Require(EnsureCopyProgram(), "picture program");
    SetProgressDisplay(0,32,32,nullptr);
    Require(SetBootPicture(image, 4, 4, false) && !g_picBlack, "normal upload");
    const int first = g_picCur;
    Require(SetBootPicture(black, 4, 4, true) && g_picCur != first && g_picBlack, "first black uploaded");
    const int dark = g_picCur;
    for (int i = 0; i < 4; ++i)
        Require(SetBootPicture(black, 4, 4, true) && g_picCur == dark && DrawPicture(), "same black texture drawn again");
    Require(!SetBootPicture(nullptr, 4, 4, true), "null picture still refused");
    Require(SetPicture(image, 4, 4) && !g_picBlack && g_picCur != dark, "intervening host picture invalidates black");
    Require(SetBootPicture(black, 4, 4, true) && g_picCur == dark, "dark upload restored");
    Require(SetBootPicture(black, 2, 2, true) && g_picW == 2 && g_picH == 2, "dimensions invalidate reuse");
    ReleasePicture();
    Require(!g_picBlack && g_picCur < 0 && !DrawPicture(), "released picture is never reused");
    std::puts("PASS direct boot: fade, live, quiet, title, held warm, queued prewarm, tally generation");
}
