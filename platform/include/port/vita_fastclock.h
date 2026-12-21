// Cheap clock and an accurate short sleep for the console build (PS Vita, 500 MHz Cortex-A9).
// Measured on hardware (GTA VCS port, 7 Dec 2026): newlib's std::chrono::steady_clock::now() / gettimeofday / clock_gettime cost ~5.8 us a
// call; std::this_thread::sleep_for(50 us) sleeps ~378 us, sceKernelDelayThread(50) does not.
// On Vita, SteadyNow() uses sceKernelGetProcessTimeLow() (~376 ns vs 678 ns for Wide) extended to monotonic 64-bit microseconds via a lock-free CAS loop.
// Off the console both fall back to the standard calls, so host builds and tests behave as before.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#if defined(__vita__)
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace port {

namespace fastclock_detail {
// RC-10: g_last_us on its own 64-byte cache line (read-mostly anchor; only CAS-advanced every ~33.5 s
// so 4-core readers keep the line Shared in L1 without ldrexd/strexd bouncing across all 21 call sites).
alignas(64) inline std::atomic<uint64_t> g_last_us{0};
alignas(64) inline std::atomic<uint32_t> g_reseed_req{0};
inline std::atomic<uint32_t> g_reseed_done{0};

// Maximum negative 32-bit delta treated as a preempted reader behind a concurrent updater (2 s).
// Anything more negative (e.g. a 35.8..71.55 min gap without a resume callback) reseeds from Wide.
static constexpr int32_t kMaxStaleLagUs = -2000000;
// Read-mostly anchor advance threshold (~33.55 s): avoids CAS-storing on every call while keeping
// the anchor fresh well ahead of 32-bit wrap (~35.8 min signed) and 1-minute gap checks.
static constexpr uint32_t kAnchorAdvanceUs = (1u << 25);

template <typename ReadWide>
inline uint64_t reseed_process_time_us(std::atomic<uint64_t>& last_us, ReadWide read_wide) {
    const uint64_t wide = static_cast<uint64_t>(read_wide());
    uint64_t prev = last_us.load(std::memory_order_relaxed);
    while (wide > prev &&
           !last_us.compare_exchange_weak(prev, wide, std::memory_order_relaxed,
                                            std::memory_order_relaxed)) {
    }
    return (wide > prev) ? wide : prev;
}

template <typename ReadLow, typename ReadWide>
inline uint64_t extend_process_time_us(std::atomic<uint64_t>& last_us,
                                       ReadLow read_low,
                                       ReadWide read_wide,
                                       std::atomic<uint32_t>* reseed_req = nullptr,
                                       std::atomic<uint32_t>* reseed_done = nullptr) {
    if (reseed_req && reseed_done) {
        const uint32_t req = reseed_req->load(std::memory_order_acquire);
        if (__builtin_expect(req != reseed_done->load(std::memory_order_acquire), 0)) {
            const uint64_t wide = reseed_process_time_us(last_us, read_wide);
            uint32_t done = reseed_done->load(std::memory_order_relaxed);
            while (static_cast<int32_t>(req - done) > 0 &&
                   !reseed_done->compare_exchange_weak(done, req, std::memory_order_release,
                                                       std::memory_order_relaxed)) {
            }
            return wide;
        }
    }
    uint64_t prev = last_us.load(std::memory_order_relaxed);
    if (__builtin_expect(prev == 0, 0)) {
        const uint64_t seed = static_cast<uint64_t>(read_wide());
        uint64_t expected = 0;
        if (last_us.compare_exchange_strong(expected, seed, std::memory_order_relaxed)) {
            prev = seed;
        } else {
            prev = expected;
        }
    }
    const uint32_t low = static_cast<uint32_t>(read_low());
    for (;;) {
        const int32_t delta = static_cast<int32_t>(low - static_cast<uint32_t>(prev));
        if (__builtin_expect(delta > 0, 1)) {
            const uint64_t cand = prev + static_cast<uint64_t>(delta);
            if (__builtin_expect(static_cast<uint32_t>(delta) < kAnchorAdvanceUs, 1)) {
                // Read-mostly fast path: verify anchor didn't advance (e.g., concurrent resume reseed)
                // without issuing an exclusive store / CAS.
                const uint64_t cur = last_us.load(std::memory_order_relaxed);
                if (__builtin_expect(cur == prev, 1)) {
                    return cand;
                }
                prev = cur;
                continue;
            }
            if (last_us.compare_exchange_weak(prev, cand, std::memory_order_relaxed,
                                              std::memory_order_relaxed)) {
                return cand;
            }
            continue;
        }
        if (delta == 0) {
            return prev;
        }
        if (__builtin_expect(delta >= kMaxStaleLagUs, 1)) {
            // Another thread already advanced last_us past our low read (or tiny jitter): clamp
            // to prev so time stays strictly monotonic and can never underflow to 0.
            return prev;
        }
        return reseed_process_time_us(last_us, read_wide);
    }
}
}  // namespace fastclock_detail

// Lock-free signal from ScePower resume callback: forces the next SteadyNow() to reseed from Wide.
inline void NoteSteadyClockResume() {
    fastclock_detail::g_reseed_req.fetch_add(1, std::memory_order_release);
}

// Proactive reseed from Wide (called from the resume watcher thread outside the power callback).
inline void ReseedSteadyClock() {
    const uint32_t req = fastclock_detail::g_reseed_req.load(std::memory_order_acquire);
#if defined(__vita__)
    (void)fastclock_detail::reseed_process_time_us(
        fastclock_detail::g_last_us,
        [] { return static_cast<uint64_t>(sceKernelGetProcessTimeWide()); });
#endif
    uint32_t done = fastclock_detail::g_reseed_done.load(std::memory_order_relaxed);
    while (static_cast<int32_t>(req - done) > 0 &&
           !fastclock_detail::g_reseed_done.compare_exchange_weak(done, req, std::memory_order_release,
                                                                  std::memory_order_relaxed)) {
    }
}

// A steady_clock::time_point (so existing time_point/duration code keeps compiling) read from the process timer on the console.
// All time_points that are compared with one another must come from this function (or all from steady_clock::now()), never a mix.
inline std::chrono::steady_clock::time_point SteadyNow() {
#if defined(__vita__)
    const uint64_t us = fastclock_detail::extend_process_time_us(
        fastclock_detail::g_last_us,
        [] { return static_cast<uint32_t>(sceKernelGetProcessTimeLow()); },
        [] { return static_cast<uint64_t>(sceKernelGetProcessTimeWide()); },
        &fastclock_detail::g_reseed_req,
        &fastclock_detail::g_reseed_done);
    return std::chrono::steady_clock::time_point(
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::microseconds(us)));
#else
    return std::chrono::steady_clock::now();
#endif
}

// A real sleep of about `us` microseconds (never 0: sceKernelDelayThread(0) is a bare yield).
inline void NapUs(uint32_t us) {
#if defined(__vita__)
    sceKernelDelayThread(us ? us : 1);
#else
    std::this_thread::sleep_for(std::chrono::microseconds(us));
#endif
}

}  // namespace port
