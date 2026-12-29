// Galaxy Vita 3.0.4 comprehensive unit tests (host + ARM64 NEON Docker):
//   1. Galaxy Map / SphereSelector touch-to-select fix with game-frame-synchronized hover settle
//   2. Boot-to-Title Launch Guard (launch_guard.h)
//   3. Two-strike SceShaccCg shader crash sentinel (shader_sentinel.h)
//   4. Fast stereo L/R swap & Catmull-Rom resampler NEON/scalar parity (audio_resampler.h)
//   5. fast_tls_walk.h fast_emutls_peek
//   6. vita_lwcond.h cross-thread wait/notify/timeout
#ifdef NDEBUG
#error "needs assert()"
#endif
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include <psp2/ctrl.h>
#include <psp2/motion.h>
#include <psp2/touch.h>

#include "../vita/runtime/input.h"
#include "port/audio_resampler.h"
#include "port/launch_guard.h"
#include "port/shader_sentinel.h"
#include "port/vita_lwcond.h"
#include "../vita/vgx-game/fast_tls_walk.h"

static SceCtrlData gCtrl{};
static SceTouchData gFront{}, gRear{};
static int gMenus = 0, gDragMode = 0, gTapJump = 1;
static unsigned long long gGameFrames = 100;

extern "C" {
int sceCtrlSetSamplingMode(SceCtrlPadInputMode) { return 0; }
int sceCtrlPeekBufferPositive(int, SceCtrlData* d, int) { *d = gCtrl; return 1; }
int sceCtrlPeekBufferPositive2(int, SceCtrlData* d, int) { *d = gCtrl; return 1; }
int sceCtrlGetControllerPortInfo(SceCtrlPortInfo* info) { *info = {}; info->port[0] = SCE_CTRL_TYPE_PHY; return 0; }
int sceMotionStartSampling(void) { return -1; }
int sceMotionStopSampling(void) { return 0; }
int sceMotionGetState(SceMotionState*) { return -1; }
int sceMotionGetSensorState(SceMotionSensorState*, int) { return -1; }
int sceTouchGetPanelInfo(SceUInt32 port, SceTouchPanelInfo* p) {
    std::memset(p, 0, sizeof(*p));
    p->minDispX = 0; p->minDispY = 0;
    p->maxDispX = 1919; p->maxDispY = port == SCE_TOUCH_PORT_FRONT ? 1087 : 889;
    return 0;
}
int sceTouchSetSamplingState(SceUInt32, SceTouchSamplingState) { return 0; }
int sceTouchPeek(SceUInt32 port, SceTouchData* d, SceUInt32) { *d = port == SCE_TOUCH_PORT_FRONT ? gFront : gRear; return 1; }
int port_input_tilt_active(void) { return 0; }
int port_pointer_on_menus(void) { return gMenus; }
int port_zoom_menu_active(void) { return 0; }
int port_zoom_adjust(int) { return 15; }
int port_rear_aim_enabled(void) { return 0; }
int port_rear_aim_toggle(void) { return 0; }
int port_stick_pointer_enabled(void) { return 0; }
int port_stick_pointer_toggle(void) { return 0; }
int port_star_bit_reach_next(void) { return 1; }
int port_tap_jump_enabled(void) { return gTapJump; }
int port_settings_hint_visible(void) { return 0; }
void port_settings_open_request(void) {}
int port_pointer_drag_mode(void) { return gDragMode; }
unsigned long long port_game_frames(void) { return gGameFrames; }
int port_input_rumble(int) { return 0; }
}

static PortPadState pollStep(float dt, bool touched, float x = 0, float y = 0, int id = 1) {
    gFront = {};
    if (touched) {
        gFront.reportNum = 1;
        gFront.report[0].id = static_cast<uint8_t>(id);
        gFront.report[0].x = static_cast<uint16_t>(x);
        gFront.report[0].y = static_cast<uint16_t>(y);
    }
    PortPadState pad{};
    port_vita_input_poll(dt, &pad);
    return pad;
}

static void testGalaxyMapTouchAndGameFrameSync() {
    assert(port_vita_input_init());
    for (int i = 0; i < 10; ++i) pollStep(0.016f, false);

    // 1. Dome Galaxy Map (dragMode == 2): cursor starts at Planet A (-0.5),
    //    player taps Planet B (+0.5) in an ultra-fast 12 ms tap (3 polls at 250 Hz = 0 game frames elapsed!).
    gMenus = 1;
    gDragMode = 2;
    gTapJump = 1;
    gGameFrames = 500;
    // Move cursor to Planet A first (touch & release, settle)
    pollStep(0.004f, true, 480, 544, 1);
    gGameFrames += 5;
    for (int i = 0; i < 40; ++i) pollStep(0.016f, false);

    // Ultra-fast 12 ms tap on Planet B (x=1440 -> pointerX = +0.5):
    // 3 polls at 4 ms while gGameFrames stays 505 (0 frames elapsed!).
    PortPadState pad{};
    for (int p = 0; p < 3; ++p) {
        pad = pollStep(0.004f, true, 1440, 544, 2);
        assert(std::fabs(pad.pointerX - 0.5f) < 0.02f);
        assert((pad.buttons & 0x0800) == 0); // MUST NOT assert A on touchdown!
    }
    // Finger lifts on frame 505 (same game frame as touchdown!).
    // A MUST wait until gGameFrames >= 505 + 3 (508) so SphereSelector updates mPointingTarget to Planet B!
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) == 0);
    gGameFrames = 506;
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) == 0);
    gGameFrames = 507;
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) == 0);
    // Game frame 508: mPointingTarget is now Planet B -> A fires cleanly at Planet B!
    gGameFrames = 508;
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) != 0);
    assert(std::fabs(pad.pointerX - 0.5f) < 0.02f);
    for (int i = 0; i < 30; ++i) pollStep(0.016f, false);

    // 2. Dome Galaxy Map normal 80 ms tap (5 game frames pass before lift): A fires IMMEDIATELY on lift (0 extra delay)!
    gGameFrames = 600;
    for (int f = 0; f < 5; ++f) {
        pad = pollStep(0.016f, true, 1440, 544, 3);
        assert((pad.buttons & 0x0800) == 0);
        ++gGameFrames;
    }
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) != 0);
    for (int i = 0; i < 30; ++i) pollStep(0.016f, false);

    // 3. Dome Galaxy Map drag-to-spin globe: moving > 0.08 after 2 game frames latches A continuously!
    gGameFrames = 700;
    pad = pollStep(0.004f, true, 960, 544, 4);
    assert((pad.buttons & 0x0800) == 0);
    pad = pollStep(0.004f, true, 1200, 544, 4); // still frame 700 -> hover not settled yet!
    assert((pad.buttons & 0x0800) == 0);
    gGameFrames = 702;
    pad = pollStep(0.004f, true, 1250, 544, 4); // >= 2 game frames + touchMoved -> spins globe!
    assert((pad.buttons & 0x0800) != 0);
    assert((pollStep(0.004f, false).buttons & 0x0800) == 0);

    // 4. 2D Grand Galaxy Map (menus == 1, dragMode == 0): fast 12 ms tap defers A until +3 game frames!
    gMenus = 1;
    gDragMode = 0;
    gGameFrames = 800;
    pollStep(0.004f, true, 1440, 300, 5);
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) == 0);
    gGameFrames = 802;
    assert((pollStep(0.004f, false).buttons & 0x0800) == 0);
    gGameFrames = 803;
    assert((pollStep(0.004f, false).buttons & 0x0800) != 0);
    for (int i = 0; i < 30; ++i) pollStep(0.016f, false);

    // 5. Sling Pod / Pull Star (dragMode == 1): 4 polls in same game frame (250 Hz) do NOT latch A
    //    until 2 game frames elapse, preventing stale hover false-latch!
    gMenus = 0;
    gDragMode = 1;
    gGameFrames = 900;
    for (int p = 0; p < 4; ++p) {
        pad = pollStep(0.004f, true, 960, 544, 6);
        assert((pad.buttons & 0x0800) == 0);
    }
    gGameFrames = 902;
    pad = pollStep(0.004f, true, 960, 544, 6);
    assert((pad.buttons & 0x0800) != 0);
    // Keep dragging across screen -> A stays held
    pad = pollStep(0.016f, true, 500, 700, 6);
    assert((pad.buttons & 0x0800) != 0);
    assert((pollStep(0.016f, false).buttons & 0x0800) == 0);

    // 6. Regular gameplay tap-to-jump (menus == 0, dragMode == 0): fires A IMMEDIATELY on lift (0 frame delay)!
    gMenus = 0;
    gDragMode = 0;
    gGameFrames = 1000;
    pollStep(0.004f, true, 960, 544, 7);
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) != 0);
    for (int i = 0; i < 30; ++i) pollStep(0.016f, false);

    // 7. 3D Dome Map dragging starting ON a planet (dragMode == 3): MUST NOT press A while over the planet,
    //    and once the finger slides off onto empty globe space (dragMode == 2) it latches A to spin the globe!
    gMenus = 1;
    gDragMode = 3;
    gGameFrames = 1100;
    pad = pollStep(0.004f, true, 960, 544, 8);
    assert((pad.buttons & 0x0800) == 0);
    gGameFrames = 1103;
    // Dragging while still hovering planet (dragMode == 3) -> MUST NOT assert A!
    pad = pollStep(0.016f, true, 1200, 544, 8);
    assert((pad.buttons & 0x0800) == 0);
    // Finger moves off planet onto empty globe (dragMode == 2) -> NOW latches A to spin!
    gDragMode = 2;
    pad = pollStep(0.016f, true, 1300, 544, 8);
    assert((pad.buttons & 0x0800) != 0);
    assert((pollStep(0.016f, false).buttons & 0x0800) == 0);

    // 8. 2D Grand Galaxy Map with mDraw3D == false (port_pointer_on_menus() expired -> gMenus == 0, dragMode == 4):
    //    stick/D-pad cursor stays active, fast 12 ms touch tap still defers A until +3 game frames,
    //    and touching a different planet cancels a stale pending tap!
    gMenus = 0;
    gDragMode = 4;
    gGameFrames = 1200;
    gCtrl = {};
    gCtrl.lx = 255; gCtrl.ly = 128; gCtrl.rx = 128; gCtrl.ry = 128;
    const float beforeStickX = pollStep(0.016f, false).pointerX;
    const float afterStickX = pollStep(0.016f, false).pointerX;
    assert(afterStickX > beforeStickX + 0.01f); // left stick still moves cursor!
    gCtrl = {};
    gCtrl.lx = 128; gCtrl.ly = 128; gCtrl.rx = 128; gCtrl.ry = 128;
    // Ultra-fast 12 ms tap at Planet A -> lift -> defers A until frame 1203
    pollStep(0.004f, true, 480, 544, 9);
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) == 0);
    // Before 1203 arrives, player taps Planet B (+0.5) -> cancels pending Planet A tap!
    gGameFrames = 1201;
    pad = pollStep(0.004f, true, 1440, 544, 10);
    assert((pad.buttons & 0x0800) == 0);
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) == 0);
    gGameFrames = 1203;
    assert((pollStep(0.004f, false).buttons & 0x0800) == 0); // Planet A's 1203 did NOT fire!
    gGameFrames = 1204;
    pad = pollStep(0.004f, false);
    assert((pad.buttons & 0x0800) != 0); // Planet B's 1201+3 fires cleanly at +0.5!
    assert(std::fabs(pad.pointerX - 0.5f) < 0.02f);
    for (int i = 0; i < 30; ++i) pollStep(0.016f, false);
}

static void testLaunchGuard() {
    using namespace port::launchguard;
    assert(ParseCount(nullptr) == 0);
    assert(ParseCount("") == 0);
    assert(ParseCount("  \t0\n") == 0);
    assert(ParseCount("1") == 1);
    assert(ParseCount("2\n") == 2);
    assert(ParseCount("-5") == 0);
    assert(ParseCount("999") == kMaxCount);
    assert(Decide(0) == Mode::Normal);
    assert(Decide(1) == Mode::Safe);
    assert(Decide(kSafeMax) == Mode::Safe);
    assert(Decide(kSafeMax + 1) == Mode::GaveUp);
    assert(NextCount(0) == 1);
    assert(NextCount(kMaxCount) == kMaxCount);
    assert(!IsStable(kClearFrames - 1));
    assert(IsStable(kClearFrames));
    bool hasArena = false, hasSmallcopy = false, hasStream = false, hasCrash = false, hasCtrlExt = false;
    for (const char* k : kSafeDisableKeys) {
        if (std::strcmp(k, "GXV_MALLOC_ARENA") == 0) hasArena = true;
        if (std::strcmp(k, "GXV_SMALLCOPY") == 0) hasSmallcopy = true;
        if (std::strcmp(k, "GXV_VGL_STREAM_CACHED") == 0) hasStream = true;
        if (std::strcmp(k, "GXV_CRASH_HANDLER") == 0) hasCrash = true;
        if (std::strcmp(k, "GXV_CTRL_EXT") == 0) hasCtrlExt = true;
    }
    assert(hasArena && hasSmallcopy && hasStream && hasCrash && hasCtrlExt);
    // every switch that 3.2.4 adds with a default that changes behaviour is turned off by safe mode, and no key is listed twice
    for (const char* want : {"GXV_NPOT_MIRROR", "GXV_DD_SCANOUT", "GXV_AUDIO_LOADQ_MS", "GXV_CAPTURE_FRESH", "GXV_HRW_COPY_CARRY", "GXV_DECOR_KEEP", "GXV_FP_EYES",
                             "GXV_BLOOM_GATE", "GXV_PTCL_SMALLFADE", "GXV_PLANT_MERGE", "GXV_INDCAP_DECAY", "GXV_INDCAP_HALF_PRE", "GXV_INDCAP_HALF_HUB",
                             "GXV_CONSOLE_PROFILE", "GXV_PENDING_PAY", "GXV_TURN_ELASTIC", "GXV_EVEN60_TRIAL_MEAN", "GXV_WATERPLANT_BATCH", "GXV_FISH_POSE",
                             "GXV_FIX_SUSCALE", "GXV_HUD_NULL", "GXV_PTCL_CULLCB", "GXV_PTCL_IDLE", "GXV_POSE_HOLD", "GXV_DL_SHARE", "GXV_DL_FAR",
                             "GXV_SHV_REPEAT", "GXV_SHV_JOIN", "GXV_REC_SIG", "GXV_DRAIN33_REST", "GXV_EVEN30_FLOOR", "GXV_PLANT_PARK", "GXV_ZOOMBLUR_FIX", "GXV_SEAM_FILL",
                             "GXV_HALO_CLIP", "GXV_INDCAP_COVER", "GXV_OCEAN_LIVE", "GXV_WATERCAM_BLEND", "GXV_WATER_GLOW", "GXV_EFBSWAP2_ADEAD", "GXV_DD_DYN_SWAP", "GXV_DD_CHARA", "GXV_J3D_MERGEHEAP"}) {
        int n = 0;
        for (const char* k : kSafeDisableKeys) n += std::strcmp(k, want) == 0;
        assert(n == 1);
    }
    for (const char* a : kSafeDisableKeys) {
        int n = 0;
        for (const char* b : kSafeDisableKeys) n += std::strcmp(a, b) == 0;
        assert(n == 1);
    }
}

static void testShaderSentinel() {
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / ("smg_sentinel_test_" + std::to_string(std::rand()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);

    const char* src = "float4 main() : COLOR { return float4(1,0,0,1); }";
    const uint64_t hv = port::shadersentinel::HashSource(0, src, static_cast<uint32_t>(std::strlen(src)));
    const uint64_t hf = port::shadersentinel::HashSource(1, src, static_cast<uint32_t>(std::strlen(src)));
    assert(hv != 0 && hf != 0 && hv != hf);

    // Boot 1: clean compile removes pending, 0 strikes
    {
        port::shadersentinel::Sentinel s;
        s.Init(tmp.c_str());
        assert(s.Enabled() && s.BadCount() == 0 && s.PromotedOnBoot() == 0);
        assert(s.BeginCompile(hf));
        s.EndCompile();
    }
    // Boot 2: crash during compile (BeginCompile without EndCompile)
    {
        port::shadersentinel::Sentinel s;
        s.Init(tmp.c_str());
        assert(s.BadCount() == 0 && s.PromotedOnBoot() == 0);
        assert(s.BeginCompile(hf));
        // simulated crash: no EndCompile()
    }
    // Boot 3: strike 1 recorded, still allowed to try once more; crashes a second time
    {
        port::shadersentinel::Sentinel s;
        s.Init(tmp.c_str());
        assert(s.BadCount() == 0 && s.PromotedOnBoot() == 0);
        assert(s.BeginCompile(hf));
        // simulated second crash
    }
    // Boot 4: promoted to bad_shaders.txt -> BeginCompile returns false!
    {
        port::shadersentinel::Sentinel s;
        s.Init(tmp.c_str());
        assert(s.BadCount() == 1 && s.PromotedOnBoot() == 1);
        assert(s.IsBad(hf));
        assert(!s.BeginCompile(hf));
        assert(s.BeginCompile(hv)); // other shader unaffected
        s.EndCompile();
    }
    fs::remove_all(tmp);
}

struct RefResampler {
    int16_t hist[3][2] = {};
    double pos = 1.0;
    void process(const int16_t* in, uint32_t frames, double step, std::vector<int16_t>& out) {
        auto at = [&](int k, int c) -> float { return k < 3 ? hist[k][c] : in[(k - 3) * 2 + c]; };
        int total = static_cast<int>(frames) + 3;
        for (;;) {
            int i = static_cast<int>(pos);
            if (i + 2 >= total) break;
            float t = static_cast<float>(pos - i);
            for (int c = 0; c < 2; ++c) {
                float p0 = at(i - 1, c), p1 = at(i, c), p2 = at(i + 1, c), p3 = at(i + 2, c);
                float v = p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + t * (3.0f * (p1 - p2) + p3 - p0)));
                out.push_back(static_cast<int16_t>(v < -32768.0f ? -32768.0f : v > 32767.0f ? 32767.0f : v));
            }
            pos += step;
        }
        int16_t last[3][2];
        for (int k = 0; k < 3; ++k) {
            last[k][0] = static_cast<int16_t>(at(total - 3 + k, 0));
            last[k][1] = static_cast<int16_t>(at(total - 3 + k, 1));
        }
        std::memcpy(hist, last, sizeof(hist));
        pos -= frames;
    }
};

static void testAudioResamplerAndSwap() {
    // SwapStereoRL exactness (including non-multiple-of-4 tail)
    std::vector<int16_t> rl(23 * 2), lr(23 * 2);
    for (int i = 0; i < 23; ++i) {
        rl[i * 2] = static_cast<int16_t>(1000 + i);
        rl[i * 2 + 1] = static_cast<int16_t>(-2000 - i);
    }
    port::audio::SwapStereoRL(rl.data(), lr.data(), 23);
    for (int i = 0; i < 23; ++i) {
        assert(lr[i * 2] == rl[i * 2 + 1]);
        assert(lr[i * 2 + 1] == rl[i * 2]);
    }
    // In-place SwapStereoRL safety (including odd scalar tail)
    std::vector<int16_t> inplace = rl;
    port::audio::SwapStereoRL(inplace.data(), inplace.data(), 23);
    assert(inplace == lr);

    // Resampler parity across multiple rates, block sizes (incl. 0, 1, 3, 160, 320), and full-scale saturation
    const double steps[] = {32000.0 / 48000.0, 32028.0 / 48000.0, 1.0, 1.5};
    const uint32_t chunks[] = {0, 1, 3, 17, 160, 320, 2, 161};
    for (double step : steps) {
        port::audio::Resampler fast;
        RefResampler ref;
        uint32_t phase = 0;
        for (uint32_t n : chunks) {
            std::vector<int16_t> in(n * 2);
            for (uint32_t i = 0; i < n; ++i, ++phase) {
                const double sL = std::sin(phase * 0.17) * 32760.0;
                const double sR = (phase & 4) ? 32767.0 : -32768.0; // sharp square wave -> tests overshoot clamping!
                in[i * 2] = static_cast<int16_t>(sL);
                in[i * 2 + 1] = static_cast<int16_t>(sR);
            }
            std::vector<int16_t> outFast, outRef;
            fast.process(in.data(), n, step, outFast);
            ref.process(in.data(), n, step, outRef);
            assert(outFast.size() == outRef.size());
            int maxDiff = 0;
            for (size_t k = 0; k < outFast.size(); ++k) {
                int d = std::abs(static_cast<int>(outFast[k]) - static_cast<int>(outRef[k]));
                if (d > maxDiff) maxDiff = d;
            }
            assert(maxDiff <= 1);
        }
    }
}

static void testFastEmutlsPeek() {
    int a = 11, b = 22;
    void* arr[4] = {reinterpret_cast<void*>(static_cast<uintptr_t>(2)), &a, &b, nullptr};
    assert(fast_emutls_peek(nullptr, 1) == nullptr);
    assert(fast_emutls_peek(arr, 0) == nullptr);
    assert(fast_emutls_peek(arr, 1) == &a);
    assert(fast_emutls_peek(arr, 2) == &b);
    assert(fast_emutls_peek(arr, 3) == nullptr);
}

static void testVitaLwCond() {
    port::LwMutex mtx("test_m");
    port::LwCond cv(mtx, "test_c");
    bool ready = false;
    {
        std::unique_lock<port::LwMutex> lk(mtx);
        assert(!cv.wait_for(lk, std::chrono::milliseconds(5), [&] { return ready; }));
    }
    std::thread producer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        {
            std::lock_guard<port::LwMutex> lk(mtx);
            ready = true;
        }
        cv.notify_all();
    });
    {
        std::unique_lock<port::LwMutex> lk(mtx);
        assert(cv.wait_for(lk, std::chrono::milliseconds(500), [&] { return ready; }));
    }
    producer.join();
}

int main() {
    testGalaxyMapTouchAndGameFrameSync();
    testLaunchGuard();
    testShaderSentinel();
    testAudioResamplerAndSwap();
    testFastEmutlsPeek();
    testVitaLwCond();
    std::puts("PASS: galaxy304_unit_test (Galaxy Map touch, launch guard, shader sentinel, NEON resampler, emutls peek, lwcond)");
    return 0;
}
