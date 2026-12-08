// Strong Vita replacement for newlib gettimeofday(tv, tz) built on
// sceKernelGetProcessTimeWide() + FastRatio64(1, 1000000) so callers never pay
// a slow RTC/libc gettimeofday round-trip on hot wall-clock reads.
#ifdef __vita__

#ifndef GXV_FAST_GETTIMEOFDAY
#define GXV_FAST_GETTIMEOFDAY 1
#endif

#if GXV_FAST_GETTIMEOFDAY

#include <psp2/kernel/processmgr.h>
#include <reent.h>
#include <sys/time.h>

#include <cstdint>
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

constinit uint32_t sReady = 0;
constinit uint32_t sSeq = 0;
constinit uint32_t sRebaseBusy = 0;
constinit unsigned sSeenResumeGen = 0;
constinit uint64_t sBootProcUs = 0;
constinit uint64_t sLastProcUs = 0;
constinit uint64_t sLastWallUs = 0;
constinit int64_t sBootSec = 0;
constinit int64_t sBootUsec = 0;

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
    if (_gettimeofday_r(_REENT, &tv, nullptr) != 0) {
        return;
    }
    const uint64_t nowUs = static_cast<uint64_t>(sceKernelGetProcessTimeWide());
    sBootSec = static_cast<int64_t>(tv.tv_sec);
    sBootUsec = static_cast<int64_t>(tv.tv_usec);
    sBootProcUs = nowUs;
    if (sBootSec >= 0 && sBootUsec >= 0) {
        __atomic_store_n(&sLastWallUs,
                         static_cast<uint64_t>(sBootSec) * kUsPerSec + static_cast<uint64_t>(sBootUsec),
                         __ATOMIC_RELAXED);
    }
    __atomic_store_n(&sLastProcUs, nowUs, __ATOMIC_RELAXED);
    __atomic_store_n(&sReady, 1u, __ATOMIC_RELEASE);
}

uint64_t MonotonicProcUs() noexcept {
    const uint64_t sample = static_cast<uint64_t>(sceKernelGetProcessTimeWide());
    uint64_t prev = __atomic_load_n(&sLastProcUs, __ATOMIC_RELAXED);
    while (sample > prev) {
        if (__atomic_compare_exchange_n(&sLastProcUs, &prev, sample, true,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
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
    if (gen == __atomic_load_n(&sSeenResumeGen, __ATOMIC_ACQUIRE)) {
        return;
    }
    if (__atomic_exchange_n(&sRebaseBusy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        return;
    }
    if (gen != __atomic_load_n(&sSeenResumeGen, __ATOMIC_RELAXED)) {
        struct timeval realTv{};
        if (_gettimeofday_r(_REENT, &realTv, nullptr) == 0 && realTv.tv_sec >= 0 && realTv.tv_usec >= 0) {
            const uint64_t nowProcUs = MonotonicProcUs();
            const uint64_t realWallUs = static_cast<uint64_t>(realTv.tv_sec) * kUsPerSec +
                                        static_cast<uint64_t>(realTv.tv_usec);
            const uint64_t minWallUs = __atomic_load_n(&sLastWallUs, __ATOMIC_RELAXED);
            const uint64_t chosenUs = (realWallUs > minWallUs) ? realWallUs : minWallUs;
            int64_t newSec = 0;
            int64_t newUsec = 0;
            SplitUs(chosenUs, newSec, newUsec);
            __atomic_fetch_add(&sSeq, 1u, __ATOMIC_ACQ_REL);
            sBootSec = newSec;
            sBootUsec = newUsec;
            sBootProcUs = nowProcUs;
            __atomic_fetch_add(&sSeq, 1u, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&sSeenResumeGen, gen, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&sRebaseBusy, 0u, __ATOMIC_RELEASE);
}

}  // namespace

extern "C" int gettimeofday(struct timeval* __restrict tv, void* __restrict tz) {
    if (!tv || tz || __atomic_load_n(&sReady, __ATOMIC_ACQUIRE) == 0u) {
        return _gettimeofday_r(_REENT, tv, tz);
    }
    MaybeRebaseOnResume();
    uint64_t baseProcUs = 0;
    int64_t baseSec = 0;
    int64_t baseUsec = 0;
    for (;;) {
        const uint32_t seq0 = __atomic_load_n(&sSeq, __ATOMIC_ACQUIRE);
        if (seq0 & 1u) {
            continue;
        }
        baseProcUs = sBootProcUs;
        baseSec = sBootSec;
        baseUsec = sBootUsec;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&sSeq, __ATOMIC_RELAXED) == seq0) {
            break;
        }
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
        uint64_t prevWall = __atomic_load_n(&sLastWallUs, __ATOMIC_RELAXED);
        uint64_t finalUs = candidateUs;
        while (finalUs > prevWall) {
            if (__atomic_compare_exchange_n(&sLastWallUs, &prevWall, finalUs, true,
                                            __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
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

#endif  // GXV_FAST_GETTIMEOFDAY
#endif  // __vita__
