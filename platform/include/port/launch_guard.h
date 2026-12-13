#pragma once
// Boot-to-Title Launch Guard (3.0.4, adapted from Strikers np_launch_guard.h).
// Tracks consecutive launches that crashed before presenting kClearFrames (300) frames (~5-10 s into boot).
// Clearing on presented frames (not just clean exit) ensures Vita PS-button / LiveArea closes during play
// never falsely trigger safe mode, while genuine early boot crashes recover automatically on launches 1-2
// and stop at launch 3 (kGaveUp) so no console is ever trapped.
#include <cstdint>
#include <cstdlib>

namespace port::launchguard {

enum class Mode : uint8_t {
    Normal = 0,   // previous == 0: normal defaults
    Safe   = 1,   // previous in [1, kSafeMax]: disable optional parallel/core defaults for this boot
    GaveUp = 2,   // previous > kSafeMax: stop overriding so repeated early quits don't trap
};

constexpr int kSafeMax = 2;
constexpr int kMaxCount = 99;
constexpr uint32_t kClearFrames = 300;

inline int ParseCount(const char* text) {
    if (!text) return 0;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') ++text;
    if (*text < '0' || *text > '9') return 0;
    long v = std::strtol(text, nullptr, 10);
    if (v < 0) return 0;
    if (v > kMaxCount) return kMaxCount;
    return static_cast<int>(v);
}

inline Mode Decide(int previous) {
    if (previous <= 0) return Mode::Normal;
    if (previous <= kSafeMax) return Mode::Safe;
    return Mode::GaveUp;
}

inline int NextCount(int previous) {
    if (previous < 0) previous = 0;
    return previous < kMaxCount ? previous + 1 : kMaxCount;
}

inline bool IsStable(uint32_t frames) {
    return frames >= kClearFrames;
}

// Optional parallel/core and 3.1 runtime switches cleared during a Safe boot
// (ONLY when the previous launch crashed before presenting 300 frames, and ONLY if not explicitly set by env.txt).
constexpr const char* kSafeDisableKeys[] = {
    "GXV_PAR_VIEW",
    "GXV_PAR_ANIM",
    "GXV_SPLIT",
    "GXV_CORE3",
    "GXV_MALLOC_ARENA",
    "GXV_SMALLCOPY",
    "GXV_VGL_STREAM_CACHED",
    "GXV_CRASH_HANDLER",
    "GXV_CTRL_EXT",
    "GXV_FAST_GETTIMEOFDAY",
    "GXV_VGL_LAZY_SHARK",
};

} // namespace port::launchguard
