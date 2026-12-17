// Host test for platform/include/port/vita_fastclock.h (extend_process_time_us / reseed_process_time_us):
// verifies normal advances, small negative jitter / preempted reader monotonicity, 54-71 min gaps
// without a resume callback, and >71.58 min 32-bit wraparound with resume reseeding, plus a
// 4-thread concurrent monotonicity stress.
#include "port/vita_fastclock.h"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

using port::fastclock_detail::extend_process_time_us;
using port::fastclock_detail::reseed_process_time_us;

namespace {

constexpr uint64_t kSec = 1000000ull;
constexpr uint64_t kMin = 60ull * kSec;

void TestNormalAdvancesAndWrapInSmallSteps() {
    std::atomic<uint64_t> last{0};
    std::atomic<uint32_t> req{0}, done{0};
    uint64_t now = (1ull << 32) - 5ull * kSec;  // 5 s before 32-bit wrap
    auto rLow = [&] { return static_cast<uint32_t>(now); };
    auto rWide = [&] { return now; };

    uint64_t t = extend_process_time_us(last, rLow, rWide, &req, &done);
    assert(t == now);

    // Advance in 16 ms steps across the 32-bit boundary.
    for (int i = 0; i < 600; ++i) {
        now += 16667ull;
        const uint64_t next = extend_process_time_us(last, rLow, rWide, &req, &done);
        assert(next == now);
        assert(next > t);
        t = next;
    }
    assert(t > (1ull << 32));
}

void TestSmallNegativeJitterMonotonic() {
    std::atomic<uint64_t> last{0};
    std::atomic<uint32_t> req{0}, done{0};
    uint64_t wideNow = 10ull * kMin;
    uint32_t lowNow = static_cast<uint32_t>(wideNow);
    auto rLow = [&] { return lowNow; };
    auto rWide = [&] { return wideNow; };

    const uint64_t t0 = extend_process_time_us(last, rLow, rWide, &req, &done);
    assert(t0 == wideNow);

    // Simulate preempted reader / minor negative jitter (1 us, 500 us, 1.9 s): must stay monotonic, never 0.
    for (uint32_t lag : {1u, 500u, 50000u, 1900000u}) {
        lowNow = static_cast<uint32_t>(wideNow - lag);
        const uint64_t t = extend_process_time_us(last, rLow, rWide, &req, &done);
        assert(t == t0);
        assert(t != 0);
    }

    // Even when process time is very small (< lag), clamping to prev never returns 0.
    std::atomic<uint64_t> lastSmall{0};
    wideNow = 100000ull;  // 0.1 s
    lowNow = static_cast<uint32_t>(wideNow);
    const uint64_t s0 = extend_process_time_us(lastSmall, rLow, rWide, &req, &done);
    assert(s0 == 100000ull);
    lowNow = static_cast<uint32_t>(wideNow - 500000u);  // -0.5 s wrap
    const uint64_t s1 = extend_process_time_us(lastSmall, rLow, rWide, &req, &done);
    assert(s1 == s0 && s1 != 0);
}

void TestGapSweepWithoutResumeCallback() {
    // Process is 10 minutes old (same setup as the audit repro that returned 0 for 54..65 min gaps).
    const uint64_t base = 10ull * kMin;
    for (uint64_t gapMin : {1ull, 20ull, 35ull, 40ull, 50ull, 54ull, 60ull, 65ull, 70ull, 71ull}) {
        std::atomic<uint64_t> last{0};
        std::atomic<uint32_t> req{0}, done{0};
        uint64_t now = base;
        auto rLow = [&] { return static_cast<uint32_t>(now); };
        auto rWide = [&] { return now; };

        const uint64_t t0 = extend_process_time_us(last, rLow, rWide, &req, &done);
        assert(t0 == base);

        now += gapMin * kMin;
        const uint64_t t1 = extend_process_time_us(last, rLow, rWide, &req, &done);
        assert(t1 == now);
        assert(t1 > t0);
        assert(last.load() == now);

        // Next frame (+16 ms) must advance by +16 ms, not stick at 0!
        now += 16000ull;
        const uint64_t t2 = extend_process_time_us(last, rLow, rWide, &req, &done);
        assert(t2 == now);
        assert(t2 - t1 == 16000ull);
    }
}

void TestLongSleepBeyond32BitWrapWithResume() {
    const uint64_t base = 5ull * kMin;
    // Test gaps beyond 71.58 min (2^32 us = 4294.967296 s) via both NoteSteadyClockResume and proactive reseed.
    for (uint64_t gapMin : {72ull, 75ull, 100ull, 143ull, 200ull, 480ull}) {
        // Case A: power callback sets reseed_req before SteadyNow() runs.
        {
            std::atomic<uint64_t> last{0};
            std::atomic<uint32_t> req{0}, done{0};
            uint64_t now = base;
            auto rLow = [&] { return static_cast<uint32_t>(now); };
            auto rWide = [&] { return now; };

            assert(extend_process_time_us(last, rLow, rWide, &req, &done) == base);
            now += gapMin * kMin;
            req.fetch_add(1, std::memory_order_release);
            const uint64_t t1 = extend_process_time_us(last, rLow, rWide, &req, &done);
            assert(t1 == now);
            assert(done.load() == req.load());

            now += 16000ull;
            const uint64_t t2 = extend_process_time_us(last, rLow, rWide, &req, &done);
            assert(t2 == now);
        }
        // Case B: proactive reseed from power_resume_tick before SteadyNow() runs.
        {
            std::atomic<uint64_t> last{0};
            std::atomic<uint32_t> req{0}, done{0};
            uint64_t now = base;
            auto rLow = [&] { return static_cast<uint32_t>(now); };
            auto rWide = [&] { return now; };

            assert(extend_process_time_us(last, rLow, rWide, &req, &done) == base);
            now += gapMin * kMin;
            const uint64_t r = reseed_process_time_us(last, rWide);
            assert(r == now);
            now += 5000ull;
            const uint64_t t1 = extend_process_time_us(last, rLow, rWide, &req, &done);
            assert(t1 == now);
        }
    }
}

void TestConcurrentMonotonicity() {
    std::atomic<uint64_t> fakeNow{(1ull << 32) - 500000ull};
    std::atomic<uint64_t> last{0};
    std::atomic<uint32_t> req{0}, done{0};
    auto rLow = [&] { return static_cast<uint32_t>(fakeNow.load(std::memory_order_relaxed)); };
    auto rWide = [&] { return fakeNow.load(std::memory_order_relaxed); };

    std::atomic<bool> stop{false};
    std::thread driver([&] {
        for (int i = 0; i < 40000; ++i) {
            fakeNow.fetch_add(100, std::memory_order_relaxed);
            if ((i & 4095) == 4095) {
                // Simulate occasional 80-minute sleep + resume
                fakeNow.fetch_add(80ull * kMin, std::memory_order_relaxed);
                req.fetch_add(1, std::memory_order_release);
            }
        }
        stop.store(true, std::memory_order_release);
    });

    std::vector<std::thread> readers;
    for (int t = 0; t < 4; ++t) {
        readers.emplace_back([&] {
            uint64_t prev = 0;
            while (!stop.load(std::memory_order_acquire)) {
                const uint64_t cur = extend_process_time_us(last, rLow, rWide, &req, &done);
                assert(cur >= prev);
                assert(cur > 0);
                prev = cur;
            }
        });
    }
    driver.join();
    for (auto& th : readers) th.join();
}

}  // namespace

int main() {
    TestNormalAdvancesAndWrapInSmallSteps();
    TestSmallNegativeJitterMonotonic();
    TestGapSweepWithoutResumeCallback();
    TestLongSleepBeyond32BitWrapWithResume();
    TestConcurrentMonotonicity();
    std::printf("PASS: vita_fastclock_test (normal, jitter, 54-71m gaps, >71.58m wrap+resume, 4-thread stress)\n");
    return 0;
}
