// GXV_GLARE_BISECT=<seconds> (test only, default unset = off): one run that shows where a glare or a wrong patch comes from. On the input script's play clock
// (PETARI_SCRIPT_ANCHOR=play, the clock of GXV_SHOTS) the picture goes through the steps below, each for that many seconds, over and over; at each change the log
// says "glare-bisect: ...". Take a still at the end of every step (GXV_SHOTS) and compare it with step 0: the step whose still loses the fault names its source.
// Every step but 0 changes the picture on purpose. Off: one relaxed load at each place.
#pragma once
#include <atomic>
#include <cstdlib>

namespace port {
namespace glarebisect {

enum Step : int { kShipped = 0, kWarp, kNoEarly, kNoFlare, kNoImageEffect, kGlassWall, kNoPlanetXlu, kNoMapXlu, kNoIndirect, kNoAir, kNoClipField, kNoShadow, kSteps };
inline const char* Name(int s) {
    static const char* const n[kSteps] = {
        "as shipped",
        "every warp kept (GXV_IND_FLAT=0)",
        "draws that read the last picture's screen capture left out",
        "lens flare hidden (GXV_LENSFLARE=0)",
        "image effects left out (bloom, blur, haze)",
        "glass hides the sun (GXV_BRIGHT_GLASS=0)",
        "translucent planet models left out",
        "translucent map objects left out",
        "models and effects after the screen capture left out",
        "air (atmosphere) models left out",
        "clip field (dark matter, Matter Splatter) left out",
        "shadow volumes and surfaces left out"};
    return s >= 0 && s < kSteps ? n[s] : "?";
}
inline float Seconds() {
    static const float v = [] {
        const char* e = std::getenv("GXV_GLARE_BISECT");
        const float s = e && *e ? static_cast<float>(std::atof(e)) : 0.0f;
        return s > 0.0f && s < 0.5f ? 0.5f : s;
    }();
    return v;
}
inline std::atomic<int> g_step{kShipped};
inline int Now() { return g_step.load(std::memory_order_relaxed); }
inline bool Is(Step s) { return __builtin_expect(Now() == s, 0); }
inline int StepAt(double playS, float each) { return each > 0.0f && playS >= 0.0 ? static_cast<int>(playS / each) % kSteps : 0; }
// Game thread, once a turn of the play clock. True at a change of step.
inline bool Turn(double playS) {
    if (Seconds() <= 0.0f) return false;
    const int s = StepAt(playS, Seconds());
    return g_step.exchange(s, std::memory_order_relaxed) != s;
}

} // namespace glarebisect
} // namespace port
