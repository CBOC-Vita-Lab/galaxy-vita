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

// Optional parallel/core and 3.1/3.1.2 runtime switches cleared during a Safe boot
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
    "GXV_RENDER_ASYNC",
    "GXV_ENVCACHE",
    "GXV_FAST_TLS",
    "GXV_PERF312",
    "GXV_SHADERPACK",
    "GXV_TEXUP_SCRATCH",
    "GXV_VITA_CLOCKS",
    "GXV_VGL_FBO_KEEP",
    "GXV_VGL_RT_POOL",
    "GXV_VGL_WRCOPY",
    "GXV_VGL_TEXCOPY_DMA",
    "GXV_VGL_TILED_RT",
    "GXV_VGL_TILED_DEPTH",
    "GXV_VGL_RES_COMPMIPS",
    "GXV_AUDIO_CPU1",
    // 3.2 runtime switches
    "GXV_VGL_STATE_CACHE",
    "GXV_VGL_LAZY_CLEAR",
    "GXV_VGL_RING_MEM_CDRAM",
    "GXV_VGL_DIRECT_FAST",
    "GXV_VGL_PRECOMP",
    "GXV_VITA_USSE_CDRAM",
    "GXV_STATIC_ARENA",
    "GXV_BE_OPA_SORT",
    "GXV_TEV_CACHE",
    "GXV_DEFER_DISP_CLEAR",
    "GXV_MASKFULL_RGB8_FAST",
    "GXV_PASSDIRECT2_R4R8",
    "GXV_NATIVE_XF",
    "GXV_MTXDELTA",
    "GXV_TEXBAKE_POST",
    "GXV_GLUE_SPSC",
    "GXV_SLPOOL",
    "GXV_FE_ORDER",
    "GXV_VITA_FPU_FZ",
    "GXV_FS_HALF_MINOR",
    "GXV_STATICBUF_SMALL",
    "GXV_VGL_FRAGMEMO",
    "GXV_VGL_UNIREUSE",
    "GXV_VGL_UNIHIST",
    // 3.2.3 runtime switches
    "GXV_PREWARM312",
    "GXV_TEXWARM",
    "GXV_TEXWARM_ENUM",
    "GXV_DL_KEEP_MIB",
    "GXV_IO_PREFETCH_MB",
    "GXV_VGL_LOADFROM",
    "GXV_VGL_KUFLUSH",
    "GXV_BE_UPF",
    "GXV_BE_PREP",
    "GXV_BE_PLANPF",
    "GXV_LATEDIRECT_MEMO",
    // 3.2.4 runtime switches (0 = as 3.2.3 for every one of them)
    "GXV_NPOT_MIRROR",
    "GXV_DD_SCANOUT",
    "GXV_AUDIO_LOADQ_MS",
    "GXV_CAPTURE_FRESH",
    "GXV_HRW_COPY_CARRY",
    "GXV_DECOR_KEEP",
    "GXV_PLANT_MERGE",
    "GXV_PLANT_PARK",
    "GXV_FP_EYES",
    "GXV_ZOOMBLUR_FIX",
    "GXV_SEAM_FILL",
    "GXV_HALO_CLIP",
    "GXV_BLOOM_GATE",
    "GXV_PTCL_SMALLFADE",
    "GXV_INDCAP_DECAY",
    "GXV_INDCAP_HALF_PRE",
    "GXV_INDCAP_HALF_HUB",
    "GXV_CONSOLE_PROFILE",
    "GXV_PENDING_PAY",
    "GXV_TURN_ELASTIC",
    "GXV_EVEN60_TRIAL_MEAN",
    "GXV_EVEN60_TRIAL_RECOVER",
    "GXV_WATERPLANT_BATCH",
    "GXV_FISH_POSE",
    "GXV_FIX_SUSCALE",
    "GXV_HUD_NULL",
    "GXV_PTCL_CULLCB",
    "GXV_PTCL_IDLE",
    "GXV_POSE_HOLD",
    "GXV_DL_SHARE",
    "GXV_DL_FAR",
    "GXV_SHV_REPEAT",
    "GXV_SHV_JOIN",
    "GXV_REC_SIG",
    "GXV_DRAIN33_REST",
    "GXV_EVEN30_FLOOR",
    "GXV_ASYNC_PACKED",
    "GXV_STANDIN_SHAPE",
    "GXV_FE_KEEP",
    // water after 3.2.4 (0 = as 3.2.4)
    "GXV_INDCAP_COVER",
    "GXV_OCEAN_LIVE",
    "GXV_WATERCAM_BLEND",
    "GXV_WATER_GLOW",
    // 3.2.5 runtime switches (0 = as 3.2.4)
    "GXV_IND_FLAT_BACK",
    "GXV_IND_FLAT_KEEP",
    "GXV_NPOT_WRAP",
    "GXV_EFBSWAP2_ADEAD",
    "GXV_DD_DYN_SWAP",
    "GXV_DD_CHARA",
    "GXV_J3D_MERGEHEAP",
};

} // namespace port::launchguard
