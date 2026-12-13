// Strong Vita replacement for newlib gettimeofday(tv, tz) built on
// sceKernelGetProcessTimeWide() + FastRatio64(1, 1000000) so callers never pay
// a slow RTC/libc gettimeofday round-trip on hot wall-clock reads.
#ifdef __vita__

#ifndef GXV_FAST_GETTIMEOFDAY
#define GXV_FAST_GETTIMEOFDAY 1
#endif

#if GXV_FAST_GETTIMEOFDAY

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <reent.h>
#include <sys/time.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <ctime>

extern "C" unsigned port_resume_generation(void) __attribute__((weak));

namespace {

constexpr uint64_t MulHi64(uint64_t a, uint64_t b) noexcept {
    const uint64_t al = static_cast<uint32_t>(a);
    const uint64_t ah = a >> 32;
    const uint64_t bl = static_cast<uint32_t>(b);
    const uint64_t bh = b >> 32;

    const uint64_t ll = al * bl;
    const uint64_t lh = al * bh;
    const uint64_t hl = ah * bl;
    const uint64_t hh = ah * bh;

    const uint64_t mid = (ll >> 32) + static_cast<uint32_t>(lh) + static_cast<uint32_t>(hl);
    return hh + (lh >> 32) + (hl >> 32) + (mid >> 32);
}

struct FastRatio64 {
    uint64_t mul;
    uint32_t shift;

    static consteval FastRatio64 Make(uint64_t num, uint64_t den) noexcept {
        // Compute floor((2^(64 + shift) * num + den - 1) / den) without __int128
        // (unavailable on 32-bit ARMv7 Clang). For num=1, den=1000000, shift=19
        // keeps mul < 2^54 and exact for all delta_us < 2^63 (~292,471 years).
        uint32_t s = 0;
        uint64_t thresh = 1;
        while ((thresh << 1) <= den && s < 63) {
            thresh <<= 1;
            ++s;
        }
        // Long division of (num * 2^(64 + s)) by den, plus 1 if remainder != 0.
        uint64_t q = 0;
        uint64_t r = 0;
        const uint32_t shiftBits = 64u + s;
        const uint32_t totalBits = shiftBits + 64u;
        for (uint32_t bit = totalBits; bit > 0; --bit) {
            const uint32_t p = bit - 1u;
            const uint64_t carry = (p >= shiftBits) ? ((num >> (p - shiftBits)) & 1ull) : 0ull;
            // Shift (r, carry) left by 1; r < den < 2^63 so r << 1 never overflows.
            r = (r << 1) | carry;
            q <<= 1;
            if (r >= den) {
                r -= den;
                q |= 1ull;
            }
        }
        if (r != 0) {
            ++q;
        }
        return FastRatio64{q, s};
    }

    constexpr uint64_t Apply(uint64_t x) const noexcept {
        return MulHi64(x, mul) >> shift;
    }
};

constexpr FastRatio64 kUsToSec = FastRatio64::Make(1, 1000000);
constexpr uint64_t kUsPerSec = 1000000ull;

static_assert(std::atomic<uint64_t>::is_always_lock_free);
static_assert(std::atomic<int64_t>::is_always_lock_free);

constinit std::atomic<uint32_t> sReady{0};
constinit std::atomic<int32_t> sEnabled{0};
constinit std::atomic<uint32_t> sSeq{0};
constinit std::atomic<uint32_t> sRebaseBusy{0};
constinit std::atomic<unsigned> sSeenResumeGen{0};
constinit std::atomic<uint64_t> sBootProcUs{0};
constinit std::atomic<uint64_t> sLastProcUs{0};
constinit std::atomic<uint64_t> sLastWallUs{0};
constinit std::atomic<int64_t> sBootSec{0};
constinit std::atomic<int64_t> sBootUsec{0};

bool ValidRtc(const struct timeval& tv) noexcept {
    return tv.tv_sec >= 0 && tv.tv_usec >= 0 && tv.tv_usec < static_cast<suseconds_t>(kUsPerSec);
}

void SplitUs(uint64_t totalUs, int64_t& sec, int64_t& usec) noexcept {
    uint64_t s = kUsToSec.Apply(totalUs);
    if (s * kUsPerSec > totalUs) {
        --s;
    }
    uint64_t u = totalUs - s * kUsPerSec;
    while (u >= kUsPerSec) {
        u -= kUsPerSec;
        ++s;
    }
    sec = static_cast<int64_t>(s);
    usec = static_cast<int64_t>(u);
}

__attribute__((constructor(101))) void InitFastGettimeofday() {
    struct timeval tv{};
    if (_gettimeofday_r(_REENT, &tv, nullptr) != 0 || !ValidRtc(tv)) {
        return;
    }
    const uint64_t nowUs = static_cast<uint64_t>(sceKernelGetProcessTimeWide());
    const int64_t sec = static_cast<int64_t>(tv.tv_sec);
    const int64_t usec = static_cast<int64_t>(tv.tv_usec);
    sBootSec.store(sec, std::memory_order_relaxed);
    sBootUsec.store(usec, std::memory_order_relaxed);
    sBootProcUs.store(nowUs, std::memory_order_relaxed);
    sLastWallUs.store(static_cast<uint64_t>(sec) * kUsPerSec + static_cast<uint64_t>(usec), std::memory_order_relaxed);
    sLastProcUs.store(nowUs, std::memory_order_relaxed);
    sReady.store(1u, std::memory_order_release);
}

uint64_t MonotonicProcUs() noexcept {
    const uint64_t sample = static_cast<uint64_t>(sceKernelGetProcessTimeWide());
    uint64_t prev = sLastProcUs.load(std::memory_order_relaxed);
    while (sample > prev) {
        if (sLastProcUs.compare_exchange_weak(prev, sample, std::memory_order_relaxed, std::memory_order_relaxed)) {
            return sample;
        }
    }
    return prev;
}

void MaybeRebaseOnResume() noexcept {
    if (!port_resume_generation) {
        return;
    }
    const unsigned gen = port_resume_generation();
    if (gen == sSeenResumeGen.load(std::memory_order_acquire)) {
        return;
    }
    if (sRebaseBusy.exchange(1u, std::memory_order_acquire) != 0u) {
        return;
    }
    if (gen != sSeenResumeGen.load(std::memory_order_relaxed)) {
        struct timeval realTv{};
        if (_gettimeofday_r(_REENT, &realTv, nullptr) == 0 && ValidRtc(realTv)) {
            const uint64_t nowProcUs = MonotonicProcUs();
            const uint64_t realWallUs = static_cast<uint64_t>(realTv.tv_sec) * kUsPerSec +
                                        static_cast<uint64_t>(realTv.tv_usec);
            const uint64_t minWallUs = sLastWallUs.load(std::memory_order_relaxed);
            const uint64_t chosenUs = (realWallUs > minWallUs) ? realWallUs : minWallUs;
            int64_t newSec = 0;
            int64_t newUsec = 0;
            SplitUs(chosenUs, newSec, newUsec);
            sSeq.fetch_add(1u, std::memory_order_acq_rel);
            sBootSec.store(newSec, std::memory_order_relaxed);
            sBootUsec.store(newUsec, std::memory_order_relaxed);
            sBootProcUs.store(nowProcUs, std::memory_order_relaxed);
            sSeq.fetch_add(1u, std::memory_order_release);
        }
        sSeenResumeGen.store(gen, std::memory_order_release);
    }
    sRebaseBusy.store(0u, std::memory_order_release);
}

}  // namespace

extern "C" void port_fast_gettimeofday_init(void) {
    const char* env = std::getenv("GXV_FAST_GETTIMEOFDAY");
    if (env && env[0] == '0') {
        sEnabled.store(0, std::memory_order_release);
        return;
    }
    if (sReady.load(std::memory_order_acquire) == 0u) {
        InitFastGettimeofday();
    }
    if (sReady.load(std::memory_order_acquire) != 0u) {
        sEnabled.store(1, std::memory_order_release);
    }
}

extern "C" int gettimeofday(struct timeval* __restrict tv, void* __restrict tz) {
    if (!tv || tz || sEnabled.load(std::memory_order_acquire) == 0 ||
        sReady.load(std::memory_order_acquire) == 0u) {
        return _gettimeofday_r(_REENT, tv, tz);
    }
    MaybeRebaseOnResume();
    uint64_t baseProcUs = 0;
    int64_t baseSec = 0;
    int64_t baseUsec = 0;
    for (;;) {
        const uint32_t seq0 = sSeq.load(std::memory_order_acquire);
        if (seq0 & 1u) {
            sceKernelDelayThread(0);
            continue;
        }
        baseProcUs = sBootProcUs.load(std::memory_order_relaxed);
        baseSec = sBootSec.load(std::memory_order_relaxed);
        baseUsec = sBootUsec.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (sSeq.load(std::memory_order_relaxed) == seq0) {
            break;
        }
        sceKernelDelayThread(0);
    }
    const uint64_t nowUs = MonotonicProcUs();
    const uint64_t deltaUs = (nowUs >= baseProcUs) ? (nowUs - baseProcUs) : 0ull;
    int64_t dSec = 0;
    int64_t dUsec = 0;
    SplitUs(deltaUs, dSec, dUsec);
    int64_t sec = baseSec + dSec;
    int64_t usec = baseUsec + dUsec;
    if (usec >= static_cast<int64_t>(kUsPerSec)) {
        usec -= static_cast<int64_t>(kUsPerSec);
        ++sec;
    }
    if (sec >= 0 && usec >= 0) {
        const uint64_t candidateUs = static_cast<uint64_t>(sec) * kUsPerSec + static_cast<uint64_t>(usec);
        uint64_t prevWall = sLastWallUs.load(std::memory_order_relaxed);
        uint64_t finalUs = candidateUs;
        while (finalUs > prevWall) {
            if (sLastWallUs.compare_exchange_weak(prevWall, finalUs, std::memory_order_relaxed, std::memory_order_relaxed)) {
                break;
            }
        }
        if (finalUs < prevWall) {
            SplitUs(prevWall, sec, usec);
        }
    }
    tv->tv_sec = static_cast<time_t>(sec);
    tv->tv_usec = static_cast<suseconds_t>(usec);
    return 0;
}

#else
extern "C" void port_fast_gettimeofday_init(void) {}
#endif  // GXV_FAST_GETTIMEOFDAY
#endif  // __vita__
