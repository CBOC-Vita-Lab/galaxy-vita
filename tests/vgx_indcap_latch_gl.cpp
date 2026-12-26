// GXV_INDCAP_DECAY / GXV_INDCAP_HALF_PRE (gpucut324; vgx_draw.cpp MarkTransientCopies) through the production front end and GLES back end on Mesa, no game data.
// tools/test_vgx_indcap_latch_gl.sh runs it with the switches off and on and compares every picture. The run (GXV_INDCAP_WARMUP=3 GXV_INDCAP_PREDICT=4):
//   0..4     a reader of the previous picture's capture is on screen (the opening camera's crystal): the stage is learned
//   5..44    nothing reads the capture: with GXV_INDCAP_DECAY=4 it is left out but for every 8th picture; off: made every time
//   45..56   the reader is back: only its first picture may differ, and only inside the reader's own rectangle (plus the feedback of its own output)
//   57..76   (TEST_OWNLESS=1) a picture with the reader but without a capture of its own: the latch stays for good
#define main indcap_base_main
#include "vgx_indcap_gl.cpp"
#undef main
static int g_testTurn = 0;
extern "C" int port_camera_turning(void) { return g_testTurn; }
int main() {
    const bool off = std::getenv("TEST_OFF") != nullptr, ownless = std::getenv("TEST_OWNLESS") != nullptr, pair = std::getenv("TEST_PAIR") != nullptr, hub = std::getenv("TEST_HUB") != nullptr;
    const bool halfPre = std::getenv("GXV_INDCAP_HALF_PRE") != nullptr, decay = std::getenv("GXV_INDCAP_DECAY") != nullptr;
    const int cutAt = std::getenv("TEST_CUT") ? std::atoi(std::getenv("TEST_CUT")) : -1;
    const int turnFrom = std::getenv("TEST_TURN") ? std::atoi(std::getenv("TEST_TURN")) : -1;
    Check(host::CreateContext(), "GLES context");
    Check(backend::Init(64, 64), "production backend init");
    if (failures) return 1;
    ResetState();
    g.efbW = g.efbH = 64;
    QueueSetTarget();
    BP(0x43, 1); BP(0x20, 342u | (342u << 12)); BP(0x21, 405u | (405u << 12)); BP(0x59, 171u | (171u << 10));
    const uint32_t m[] = {f2u(1),0,0,0, 0,f2u(1),0,0, 0,0,f2u(1),0};
    WriteXF(0, 12, m);
    const uint32_t proj[] = {f2u(1),0,f2u(1),0,f2u(1),0,1};
    WriteXF(0x1020, 7, proj);
    Viewport();
    uint64_t left[2] = {}, half[2] = {}, stale[2] = {}, a[8], d[3];
    const int kEnd = 77;
    std::FILE* dump = std::getenv("LATCH_DUMP") ? std::fopen(std::getenv("LATCH_DUMP"), "wb") : nullptr;
    int hubLeft = 0, runLeft = 0, maxRun = 0;
    for (int f = 0; f < kEnd; ++f) {
        const bool reader = f < 5 || (f >= 45 && f < 57) || (ownless && f == 20);
        if (f == cutAt) ++g_testCuts;
        g_testTurn = turnFrom >= 0 && f >= turnFrom && f < turnFrom + 10;
        Floor(20 + 3 * f, 230 - 2 * f, (f * 37) & 255);
        if (reader) Reader(-1, -0.5f);
        if (hub) { MarkedCapture(7); Reader(0.25f, 1); }
        if (pair && f >= 20 && f < 40) Pending().hrwId = 1000 + f; // (every picture opens a 60 Assist pair)
        const bool own = !hub && !(ownless && f == 20);
        if (own) MarkedCapture(7);
        IndCapDecayCounters(d); IndCapCounters(a);
        const uint64_t l0 = d[0] + d[2] + (hub ? a[4] : 0);
        unsigned scenes = 0;
        const auto p = ReadAndFlush(scenes);
        IndCapDecayCounters(d); IndCapCounters(a);
        const bool wasLeft = d[0] + d[2] + (hub ? a[4] : 0) != l0;
        hubLeft += hub && wasLeft;
        runLeft = wasLeft ? runLeft + 1 : 0;
        if (runLeft > maxRun) maxRun = runLeft;
        if (pair && f >= 20 && f < 41) Check(!wasLeft, "60 Assist pair: the capture is made");
        if (g_testTurn) Check(!wasLeft, "the camera turns: the half rate makes every capture");
        if (cutAt == f) Check(!wasLeft || !halfPre, "camera cut: the half rate makes its capture");
        std::printf("picture %d left=%d scenes=%u stale=%llu hash=%016llx\n", f, wasLeft ? 1 : 0, scenes, static_cast<unsigned long long>(a[5]), static_cast<unsigned long long>(Hash(p)));
        if (dump) std::fwrite(p.data(), 1, p.size(), dump);
        if (f == 44) { left[0] = d[0]; half[0] = d[2]; stale[0] = a[5]; }
        if (f == kEnd - 1) { left[1] = d[0]; half[1] = d[2]; stale[1] = a[5]; }
    }
    if (dump) std::fclose(dump);
    std::printf("info left %llu/%llu half %llu/%llu stale %llu/%llu longest run left out %d\n", (unsigned long long)left[0], (unsigned long long)left[1], (unsigned long long)half[0],
                (unsigned long long)half[1], (unsigned long long)stale[0], (unsigned long long)stale[1], maxRun);
    if (hub) Check(off ? hubLeft == 0 : hubLeft >= 30 && maxRun == 1, off ? "GXV_INDCAP_HALF_HUB=0: every capture made" : "hub: every other capture made");
    else if (off) Check(left[1] == 0 && half[1] == 0 && stale[1] == 0, "off: the latch keeps every capture (as 3.2.3)");
    else if (ownless) Check(left[1] <= 11 && stale[1] <= 1, "a reader in a picture without a capture of its own: latched for good from there");
    else {
        if (decay && !pair) Check(left[0] >= 25, "the latch ended: most unread captures left out");
        if (decay) Check(stale[1] <= 1 && maxRun <= 7, "at most one stale first picture; never more than 7 pictures in a row left out");
        if (halfPre && !decay) Check(half[1] >= (turnFrom >= 0 ? 28u : 30u) && maxRun == 1 && stale[1] == 0, "half rate: every other picture, never two in a row");
    }
    Check(glGetError() == GL_NO_ERROR, "no GL error");
    return failures ? 1 : 0;
}
