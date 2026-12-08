// Full-size NEON memcpy / memmove / memset / sceClibMemcpy link wrappers with
// a 2-instruction uncached CDRAM guard (0x60000000..0x7FFFFFFF).
//
// Preconditions verified against VitaSDK libc.a:
//   * __aeabi_memcpy* are wrapped in pure integer Thumb-2 assembly
//     (smallcopy_aeabi.S) so NEON registers q0-q15 are never touched inside
//     RTABI __aeabi_memcpy* calls.
//   * __wrap_memcpy / __wrap_memmove / __wrap_memset / __wrap_sceClibMemcpy
//     execute full-size NEON transfers for cached RAM and forward uncached
//     CDRAM accesses to __real_sceClibMemcpy / __real_memmove / __real_memset.

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "port/smallcopy.h"

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

extern "C" void port_log_summary(const char* fmt, ...) __attribute__((weak));

extern "C" {
void* __real_sceClibMemcpy(void* dst, const void* src, size_t n);
void* __real_memmove(void* dst, const void* src, size_t n);
void* __real_memset(void* dst, int c, size_t n);
}

namespace smallcopy {

enum Kind : unsigned { kCopy, kMove, kSet, kKinds };
const char* const kKindName[kKinds] = {"memcpy", "memmove", "memset"};
constexpr unsigned kBuckets = 10, kThreads = 24, kSites = 512, kTop = 10;

struct ThreadSlot {
    std::atomic<int> tid{0};
    std::atomic<uint32_t> n{0};
    std::atomic<uint32_t> inlineN{0};
    char name[32] = {};
};
struct SiteSlot {
    std::atomic<uintptr_t> at{0};
    std::atomic<uint32_t> n{0};
};

std::atomic<int> g_enabled{1};
std::atomic<int> g_initOnce{0};
std::atomic<int> g_census{0};
std::atomic<uint32_t> g_kinds{7};
std::atomic<uint64_t> g_calls[kKinds][kBuckets];
std::atomic<uint64_t> g_bytes[kKinds][kBuckets];
std::atomic<uint32_t> g_inlined[kKinds];
std::atomic<uint32_t> g_refusedUncached[kKinds];
std::atomic<uint32_t> g_otherThreads{0}, g_otherSites{0};
ThreadSlot g_thread[kThreads];
SiteSlot g_site[kSites];
int g_render = 0;
uint32_t g_pictures = 0;
uint64_t g_windowUs = 0;
uint64_t g_reportEveryUs = 5000000;

static inline bool IsUncachedCdram(const void* p) noexcept {
    return (reinterpret_cast<uintptr_t>(p) - 0x60000000u) < 0x20000000u;
}

static inline bool KindAllowed(Kind k) noexcept {
    return g_enabled.load(std::memory_order_relaxed) != 0 &&
           ((g_kinds.load(std::memory_order_relaxed) >> k) & 1u) != 0;
}

unsigned Bucket(size_t n) noexcept {
    if (n == 0) return 0;
    if (n <= 8) return 1;
    if (n <= 16) return 2;
    if (n <= 32) return 3;
    if (n <= 64) return 4;
    if (n <= 128) return 5;
    if (n <= 256) return 6;
    if (n <= 1024) return 7;
    if (n <= 4096) return 8;
    return 9;
}

ThreadSlot* FindOrAddThreadSlot(int tid) {
    if (tid <= 0) return nullptr;
    for (unsigned i = 0; i < kThreads; ++i) {
        int seen = g_thread[i].tid.load(std::memory_order_acquire);
        if (seen == tid) {
            return &g_thread[i];
        }
        if (seen == 0 && g_thread[i].tid.compare_exchange_strong(seen, -1, std::memory_order_acq_rel)) {
            SceKernelThreadInfo info{};
            info.size = sizeof(info);
            if (sceKernelGetThreadInfo(tid, &info) >= 0) {
                size_t j = 0;
                for (; j + 1 < sizeof(g_thread[i].name) && j < sizeof(info.name) && info.name[j]; ++j) {
                    g_thread[i].name[j] = info.name[j];
                }
                g_thread[i].name[j] = '\0';
            }
            g_thread[i].tid.store(tid, std::memory_order_release);
            return &g_thread[i];
        }
    }
    return nullptr;
}

void CountThread(Kind k, unsigned c) {
    (void)k;
    if (ThreadSlot* slot = FindOrAddThreadSlot(sceKernelGetThreadId())) {
        slot->n.fetch_add(c, std::memory_order_relaxed);
        return;
    }
    g_otherThreads.fetch_add(c, std::memory_order_relaxed);
}

void CountInlineThread() {
    if (ThreadSlot* slot = FindOrAddThreadSlot(sceKernelGetThreadId())) {
        slot->inlineN.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    g_otherThreads.fetch_add(1, std::memory_order_relaxed);
}

void CountSite(uintptr_t at) {
    if (!at) return;
    unsigned h = static_cast<unsigned>(at ^ (at >> 13)) % kSites;
    for (unsigned step = 0; step < 8; ++step) {
        const unsigned idx = (h + step) % kSites;
        uintptr_t seen = g_site[idx].at.load(std::memory_order_relaxed);
        if (seen == at) {
            g_site[idx].n.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (seen == 0 && g_site[idx].at.compare_exchange_strong(seen, at, std::memory_order_relaxed)) {
            g_site[idx].n.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_otherSites.fetch_add(1, std::memory_order_relaxed);
}

void Count(Kind k, size_t n, void* at) {
    const unsigned b = Bucket(n);
    g_calls[k][b].fetch_add(1, std::memory_order_relaxed);
    g_bytes[k][b].fetch_add(n, std::memory_order_relaxed);
    CountThread(k, 1);
    CountSite(reinterpret_cast<uintptr_t>(at));
}

void Report(double seconds) {
    if (!port_log_summary || seconds <= 0.0) return;
    if (!g_census.load(std::memory_order_relaxed)) return;
    const uint32_t pics = g_pictures ? g_pictures : 1;
    g_pictures = 0;

    uint64_t total = 0, totalB = 0;
    uint64_t kindTotal[kKinds] = {}, kindB[kKinds] = {};
    for (unsigned k = 0; k < kKinds; ++k) {
        for (unsigned b = 0; b < kBuckets; ++b) {
            const uint64_t c = g_calls[k][b].exchange(0, std::memory_order_relaxed);
            const uint64_t y = g_bytes[k][b].exchange(0, std::memory_order_relaxed);
            kindTotal[k] += c;
            kindB[k] += y;
        }
        total += kindTotal[k];
        totalB += kindB[k];
    }
    uint32_t inl = 0, ref = 0;
    for (unsigned k = 0; k < kKinds; ++k) {
        inl += g_inlined[k].exchange(0, std::memory_order_relaxed);
        ref += g_refusedUncached[k].exchange(0, std::memory_order_relaxed);
    }
    port_log_summary(
        "copy-census: %u pics in %.1fs | %llu/pic (%.1f KiB/pic) | memcpy %llu memmove %llu memset %llu | neon %u uncached %u",
        pics, seconds,
        static_cast<unsigned long long>(total / pics),
        static_cast<double>(totalB) / (1024.0 * pics),
        static_cast<unsigned long long>(kindTotal[kCopy] / pics),
        static_cast<unsigned long long>(kindTotal[kMove] / pics),
        static_cast<unsigned long long>(kindTotal[kSet] / pics),
        inl / pics, ref / pics);

    for (unsigned i = 0; i < kThreads; ++i) {
        g_thread[i].n.exchange(0, std::memory_order_relaxed);
        g_thread[i].inlineN.exchange(0, std::memory_order_relaxed);
    }
    g_otherThreads.exchange(0, std::memory_order_relaxed);
    for (unsigned i = 0; i < kSites; ++i) {
        g_site[i].n.exchange(0, std::memory_order_relaxed);
    }
    g_otherSites.exchange(0, std::memory_order_relaxed);
}

struct __attribute__((packed)) UnalignedU32 {
    uint32_t v;
};

static inline uint32_t Load32(const void* p) noexcept {
    return reinterpret_cast<const UnalignedU32*>(p)->v;
}

static inline void Store32(void* p, uint32_t v) noexcept {
    reinterpret_cast<UnalignedU32*>(p)->v = v;
}

static inline void CopySmall(uint8_t* d, const uint8_t* s, size_t n) noexcept {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if (n >= 16u) {
        if (n <= 32u) {
            const uint8x16_t head = vld1q_u8(s);
            const uint8x16_t tail = vld1q_u8(s + n - 16u);
            vst1q_u8(d, head);
            vst1q_u8(d + n - 16u, tail);
            return;
        }
        const uint8x16_t q0 = vld1q_u8(s);
        const uint8x16_t q1 = vld1q_u8(s + 16u);
        const uint8x16_t q2 = vld1q_u8(s + n - 32u);
        const uint8x16_t q3 = vld1q_u8(s + n - 16u);
        vst1q_u8(d, q0);
        vst1q_u8(d + 16u, q1);
        vst1q_u8(d + n - 32u, q2);
        vst1q_u8(d + n - 16u, q3);
        return;
    }
#else
    if (n >= 16u) {
        portsc::Copy(d, s, n);
        return;
    }
#endif
    if (n >= 8u) {
        const uint32_t a0 = Load32(s);
        const uint32_t a1 = Load32(s + 4u);
        const uint32_t b0 = Load32(s + n - 8u);
        const uint32_t b1 = Load32(s + n - 4u);
        Store32(d, a0);
        Store32(d + 4u, a1);
        Store32(d + n - 8u, b0);
        Store32(d + n - 4u, b1);
        return;
    }
    if (n >= 4u) {
        const uint32_t a = Load32(s);
        const uint32_t b = Load32(s + n - 4u);
        Store32(d, a);
        Store32(d + n - 4u, b);
        return;
    }
    if (n != 0u) {
        d[0] = s[0];
        if (n >= 2u) d[1] = s[1];
        if (n >= 3u) d[2] = s[2];
    }
}

static inline void CopyForward(uint8_t* d, const uint8_t* s, size_t n) noexcept {
    if (n <= 64u) {
        CopySmall(d, s, n);
        return;
    }
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if (n <= 128u) {
        // 65..128: first 64 B + last 64 B (overlapping), all loaded before any store, no loop.
        const uint8x16_t a0 = vld1q_u8(s);
        const uint8x16_t a1 = vld1q_u8(s + 16u);
        const uint8x16_t a2 = vld1q_u8(s + 32u);
        const uint8x16_t a3 = vld1q_u8(s + 48u);
        const uint8x16_t b0 = vld1q_u8(s + n - 64u);
        const uint8x16_t b1 = vld1q_u8(s + n - 48u);
        const uint8x16_t b2 = vld1q_u8(s + n - 32u);
        const uint8x16_t b3 = vld1q_u8(s + n - 16u);
        vst1q_u8(d, a0);
        vst1q_u8(d + 16u, a1);
        vst1q_u8(d + 32u, a2);
        vst1q_u8(d + 48u, a3);
        vst1q_u8(d + n - 64u, b0);
        vst1q_u8(d + n - 48u, b1);
        vst1q_u8(d + n - 32u, b2);
        vst1q_u8(d + n - 16u, b3);
        return;
    }
    if (n < 160u) {
        // 129..159: first 64 B + middle 32 B + last 64 B (overlapping), all loaded before any store, no loop.
        const uint8x16_t a0 = vld1q_u8(s);
        const uint8x16_t a1 = vld1q_u8(s + 16u);
        const uint8x16_t a2 = vld1q_u8(s + 32u);
        const uint8x16_t a3 = vld1q_u8(s + 48u);
        const uint8x16_t m0 = vld1q_u8(s + 64u);
        const uint8x16_t m1 = vld1q_u8(s + 80u);
        const uint8x16_t b0 = vld1q_u8(s + n - 64u);
        const uint8x16_t b1 = vld1q_u8(s + n - 48u);
        const uint8x16_t b2 = vld1q_u8(s + n - 32u);
        const uint8x16_t b3 = vld1q_u8(s + n - 16u);
        vst1q_u8(d, a0);
        vst1q_u8(d + 16u, a1);
        vst1q_u8(d + 32u, a2);
        vst1q_u8(d + 48u, a3);
        vst1q_u8(d + 64u, m0);
        vst1q_u8(d + 80u, m1);
        vst1q_u8(d + n - 64u, b0);
        vst1q_u8(d + n - 48u, b1);
        vst1q_u8(d + n - 32u, b2);
        vst1q_u8(d + n - 16u, b3);
        return;
    }
    // >= 160 B: save unaligned 32 B head and 64 B tail up front, align dst to 32 B (L1 cache line),
    // stream 64 B/iter with :256-aligned 32 B stores (avoiding Cortex-A9 write-allocate RFOs),
    // then store saved head and tail branchlessly. Overlap-safe for dst < src as well.
    const uint8x16_t h0 = vld1q_u8(s);
    const uint8x16_t h1 = vld1q_u8(s + 16u);
    const uint8x16_t t0 = vld1q_u8(s + n - 64u);
    const uint8x16_t t1 = vld1q_u8(s + n - 48u);
    const uint8x16_t t2 = vld1q_u8(s + n - 32u);
    const uint8x16_t t3 = vld1q_u8(s + n - 16u);
    uint8_t* const dhead = d;
    uint8_t* const dtail = d + n - 64u;
    const size_t adv = (0u - reinterpret_cast<uintptr_t>(d)) & 31u;
    d += adv;
    s += adv;
    size_t rem = n - adv;  // >= 129
#if defined(__arm__) && !defined(__aarch64__)
    if (rem >= 320u) {
        uint32_t k_pf = static_cast<uint32_t>((rem - 256u) >> 6);
        rem -= static_cast<size_t>(k_pf) << 6;
        __asm__ volatile(
            "1:\n\t"
            "pld [%[s], #256]\n\t"
            "pld [%[s], #288]\n\t"
            "vld1.8 {d16, d17, d18, d19}, [%[s]]!\n\t"
            "vld1.8 {d20, d21, d22, d23}, [%[s]]!\n\t"
            "vst1.64 {d16, d17, d18, d19}, [%[d] :256]!\n\t"
            "vst1.64 {d20, d21, d22, d23}, [%[d] :256]!\n\t"
            "subs %[k], %[k], #1\n\t"
            "bne 1b\n\t"
            : [s] "+r"(s), [d] "+r"(d), [k] "+r"(k_pf)
            :
            : "q8", "q9", "q10", "q11", "cc", "memory");
    }
    uint32_t k64 = static_cast<uint32_t>(rem >> 6);
    __asm__ volatile(
        "1:\n\t"
        "vld1.8 {d16, d17, d18, d19}, [%[s]]!\n\t"
        "vld1.8 {d20, d21, d22, d23}, [%[s]]!\n\t"
        "vst1.64 {d16, d17, d18, d19}, [%[d] :256]!\n\t"
        "vst1.64 {d20, d21, d22, d23}, [%[d] :256]!\n\t"
        "subs %[k], %[k], #1\n\t"
        "bne 1b\n\t"
        : [s] "+r"(s), [d] "+r"(d), [k] "+r"(k64)
        :
        : "q8", "q9", "q10", "q11", "cc", "memory");
#else
    if (rem >= 320u) {
        do {
            __builtin_prefetch(s + 256, 0, 0);
            __builtin_prefetch(s + 288, 0, 0);
            const uint8x16_t q0 = vld1q_u8(s);
            const uint8x16_t q1 = vld1q_u8(s + 16u);
            const uint8x16_t q2 = vld1q_u8(s + 32u);
            const uint8x16_t q3 = vld1q_u8(s + 48u);
            vst1q_u8(d, q0);
            vst1q_u8(d + 16u, q1);
            vst1q_u8(d + 32u, q2);
            vst1q_u8(d + 48u, q3);
            s += 64u;
            d += 64u;
            rem -= 64u;
        } while (rem >= 320u);
    }
    do {
        const uint8x16_t q0 = vld1q_u8(s);
        const uint8x16_t q1 = vld1q_u8(s + 16u);
        const uint8x16_t q2 = vld1q_u8(s + 32u);
        const uint8x16_t q3 = vld1q_u8(s + 48u);
        vst1q_u8(d, q0);
        vst1q_u8(d + 16u, q1);
        vst1q_u8(d + 32u, q2);
        vst1q_u8(d + 48u, q3);
        s += 64u;
        d += 64u;
        rem -= 64u;
    } while (rem >= 64u);
#endif
    vst1q_u8(dhead, h0);
    vst1q_u8(dhead + 16u, h1);
    vst1q_u8(dtail, t0);
    vst1q_u8(dtail + 16u, t1);
    vst1q_u8(dtail + 32u, t2);
    vst1q_u8(dtail + 48u, t3);
#else
    __real_sceClibMemcpy(d, s, n);
#endif
}

// 32-byte aligned, strictly non-overlapping write-combining burst copy for cached RAM -> uncached CDRAM (n >= 64).
// Avoids uncached CDRAM reads and avoids overlapping tail stores.
static inline void CopyToUncachedCdramWC(uint8_t* d, const uint8_t* s, size_t n) noexcept {
    const uintptr_t mis = reinterpret_cast<uintptr_t>(d) & 31u;
    if (mis != 0u) {
        size_t pre = 32u - mis;
        n -= pre;
        while (pre > 0u && (reinterpret_cast<uintptr_t>(d) & 3u) != 0u) {
            *d++ = *s++;
            --pre;
        }
        while (pre >= 4u) {
            *reinterpret_cast<uint32_t*>(d) = Load32(s);
            d += 4u;
            s += 4u;
            pre -= 4u;
        }
        while (pre > 0u) {
            *d++ = *s++;
            --pre;
        }
    }
#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && defined(__arm__)
    size_t chunks = n >> 6;
    if (chunks != 0u) {
        n &= 63u;
        __asm__ volatile(
            "1:\n"
            "pld [%1, #256]\n"
            "vld1.8 {d0-d3}, [%1]!\n"
            "vld1.8 {d4-d7}, [%1]!\n"
            "vst1.64 {d0-d3}, [%0:256]!\n"
            "vst1.64 {d4-d7}, [%0:256]!\n"
            "subs %2, %2, #1\n"
            "bne 1b\n"
            : "+r"(d), "+r"(s), "+r"(chunks)
            :
            : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "cc", "memory"
        );
    }
    while (n >= 16u) {
        vst1q_u8(d, vld1q_u8(s));
        d += 16u;
        s += 16u;
        n -= 16u;
    }
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    while (n >= 64u) {
        const uint8x16_t q0 = vld1q_u8(s);
        const uint8x16_t q1 = vld1q_u8(s + 16u);
        const uint8x16_t q2 = vld1q_u8(s + 32u);
        const uint8x16_t q3 = vld1q_u8(s + 48u);
        vst1q_u8(d, q0);
        vst1q_u8(d + 16u, q1);
        vst1q_u8(d + 32u, q2);
        vst1q_u8(d + 48u, q3);
        d += 64u;
        s += 64u;
        n -= 64u;
    }
    while (n >= 16u) {
        vst1q_u8(d, vld1q_u8(s));
        d += 16u;
        s += 16u;
        n -= 16u;
    }
#endif
    while (n >= 4u) {
        *reinterpret_cast<uint32_t*>(d) = Load32(s);
        d += 4u;
        s += 4u;
        n -= 4u;
    }
    while (n > 0u) {
        *d++ = *s++;
        --n;
    }
}

static inline bool TryCopyFast(void* d, const void* s, size_t n, bool census) noexcept {
    if (!KindAllowed(kCopy) || IsUncachedCdram(s)) return false;
    if (!IsUncachedCdram(d)) {
        CopyForward(static_cast<uint8_t*>(d), static_cast<const uint8_t*>(s), n);
    } else if (n >= 64u) {
        CopyToUncachedCdramWC(static_cast<uint8_t*>(d), static_cast<const uint8_t*>(s), n);
    } else {
        return false;
    }
    if (__builtin_expect(census, 0)) {
        g_inlined[kCopy].fetch_add(1, std::memory_order_relaxed);
        CountInlineThread();
    }
    return true;
}

static inline void CopyBackward(uint8_t* d, const uint8_t* s, size_t n) noexcept {
    uint8_t* de = d + n;
    const uint8_t* se = s + n;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    while (n >= 64u) {
        de -= 64u;
        se -= 64u;
        const uint8x16_t q0 = vld1q_u8(se);
        const uint8x16_t q1 = vld1q_u8(se + 16u);
        const uint8x16_t q2 = vld1q_u8(se + 32u);
        const uint8x16_t q3 = vld1q_u8(se + 48u);
        vst1q_u8(de, q0);
        vst1q_u8(de + 16u, q1);
        vst1q_u8(de + 32u, q2);
        vst1q_u8(de + 48u, q3);
        n -= 64u;
    }
    while (n >= 16u) {
        de -= 16u;
        se -= 16u;
        vst1q_u8(de, vld1q_u8(se));
        n -= 16u;
    }
#endif
    while (n >= 4u) {
        de -= 4u;
        se -= 4u;
        Store32(de, Load32(se));
        n -= 4u;
    }
    while (n > 0u) {
        *--de = *--se;
        --n;
    }
}

static inline void FillSmall(uint8_t* d, uint8_t b, size_t n) noexcept {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if (n >= 16u) {
        const uint8x16_t v = vdupq_n_u8(b);
        if (n <= 32u) {
            vst1q_u8(d, v);
            vst1q_u8(d + n - 16u, v);
            return;
        }
        vst1q_u8(d, v);
        vst1q_u8(d + 16u, v);
        vst1q_u8(d + n - 32u, v);
        vst1q_u8(d + n - 16u, v);
        return;
    }
#else
    if (n >= 16u) {
        portsc::Fill(d, b, n);
        return;
    }
#endif
    const uint32_t w = static_cast<uint32_t>(b) * 0x01010101u;
    if (n >= 8u) {
        Store32(d, w);
        Store32(d + 4u, w);
        Store32(d + n - 8u, w);
        Store32(d + n - 4u, w);
        return;
    }
    if (n >= 4u) {
        Store32(d, w);
        Store32(d + n - 4u, w);
        return;
    }
    if (n != 0u) {
        d[0] = b;
        if (n >= 2u) d[1] = b;
        if (n >= 3u) d[2] = b;
    }
}

static inline void FillBytes(uint8_t* d, int c, size_t n) noexcept {
    const uint8_t b = static_cast<uint8_t>(c);
    if (n <= 64u) {
        FillSmall(d, b, n);
        return;
    }
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    const uint8x16_t v = vdupq_n_u8(b);
    if (n <= 128u) {
        vst1q_u8(d, v);
        vst1q_u8(d + 16u, v);
        vst1q_u8(d + 32u, v);
        vst1q_u8(d + 48u, v);
        vst1q_u8(d + n - 64u, v);
        vst1q_u8(d + n - 48u, v);
        vst1q_u8(d + n - 32u, v);
        vst1q_u8(d + n - 16u, v);
        return;
    }
    uint8_t* const dtail = d + n - 64u;
    vst1q_u8(d, v);
    vst1q_u8(d + 16u, v);
    const size_t adv = (0u - reinterpret_cast<uintptr_t>(d)) & 31u;
    d += adv;
    size_t rem = n - adv;  // >= 98
#if defined(__arm__) && !defined(__aarch64__)
    const uint32_t byte = static_cast<uint32_t>(b);
    uint32_t k64 = static_cast<uint32_t>(rem >> 6);
    __asm__ volatile(
        "vdup.8 q8, %[b]\n\t"
        "vmov q9, q8\n\t"
        "1:\n\t"
        "vst1.64 {d16, d17, d18, d19}, [%[d] :256]!\n\t"
        "vst1.64 {d16, d17, d18, d19}, [%[d] :256]!\n\t"
        "subs %[k], %[k], #1\n\t"
        "bne 1b\n\t"
        : [d] "+r"(d), [k] "+r"(k64)
        : [b] "r"(byte)
        : "q8", "q9", "cc", "memory");
#else
    do {
        vst1q_u8(d, v);
        vst1q_u8(d + 16u, v);
        vst1q_u8(d + 32u, v);
        vst1q_u8(d + 48u, v);
        d += 64u;
        rem -= 64u;
    } while (rem >= 64u);
#endif
    vst1q_u8(dtail, v);
    vst1q_u8(dtail + 16u, v);
    vst1q_u8(dtail + 32u, v);
    vst1q_u8(dtail + 48u, v);
#else
    __real_memset(d, c, n);
#endif
}

static void ConfigureFromEnv() {
    if (g_initOnce.exchange(1, std::memory_order_acq_rel) != 0) return;
    auto env = [](const char* name, int def) {
        const char* e = std::getenv(name);
        return (e && *e) ? std::atoi(e) : def;
    };
    const int mode = env("GXV_SMALLCOPY", 1);
    const int census = env("GXV_COPY_CENSUS", 0);
    const int kinds = env("GXV_SMALLCOPY_KINDS", 7);
    g_enabled.store(mode > 0 ? 1 : 0, std::memory_order_release);
    g_kinds.store(static_cast<uint32_t>(kinds), std::memory_order_release);
    g_census.store(census > 0 ? 1 : 0, std::memory_order_release);
    g_render = sceKernelGetThreadId();
    g_windowUs = sceKernelGetProcessTimeWide();
    if (port_log_summary) {
        port_log_summary(
            "smallcopy: GXV_SMALLCOPY=%d (full-size NEON + 2-insn CDRAM guard, kinds %d), GXV_COPY_CENSUS=%d",
            mode, kinds, census);
    }
}

}  // namespace smallcopy

extern "C" {

void port_smallcopy_init(void) {
    smallcopy::ConfigureFromEnv();
}

int port_smallcopy_active(void) {
    return smallcopy::g_enabled.load(std::memory_order_relaxed);
}

void vgxvita_copyCensusPicture_v1(void) {
    using namespace smallcopy;
    ConfigureFromEnv();
    if (!g_census.load(std::memory_order_relaxed)) return;
    ++g_pictures;
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (now - g_windowUs < g_reportEveryUs) return;
    Report(static_cast<double>(now - g_windowUs) / 1e6);
    g_windowUs = now;
}

void* __wrap_sceClibMemcpy(void* d, const void* s, size_t n) {
    using namespace smallcopy;
    const bool census = g_census.load(std::memory_order_relaxed) != 0;
    if (__builtin_expect(census, 0)) Count(kCopy, n, __builtin_return_address(0));
    if (n == 0u) return d;
    if (TryCopyFast(d, s, n, census)) return d;
    if (__builtin_expect(census, 0)) g_refusedUncached[kCopy].fetch_add(1, std::memory_order_relaxed);
    return __real_sceClibMemcpy(d, s, n);
}

void* __wrap_memcpy(void* d, const void* s, size_t n) {
    using namespace smallcopy;
    const bool census = g_census.load(std::memory_order_relaxed) != 0;
    if (__builtin_expect(census, 0)) Count(kCopy, n, __builtin_return_address(0));
    if (n == 0u) return d;
    if (TryCopyFast(d, s, n, census)) return d;
    if (__builtin_expect(census, 0)) g_refusedUncached[kCopy].fetch_add(1, std::memory_order_relaxed);
    // Forward directly to __real_sceClibMemcpy because libc.a's memcpy is a tail jump to sceClibMemcpy.
    return __real_sceClibMemcpy(d, s, n);
}

void* __wrap_memmove(void* d, const void* s, size_t n) {
    using namespace smallcopy;
    const bool census = g_census.load(std::memory_order_relaxed) != 0;
    if (__builtin_expect(census, 0)) Count(kMove, n, __builtin_return_address(0));
    if (n == 0u || d == s) return d;
    if (KindAllowed(kMove) && !IsUncachedCdram(s)) {
        const uintptr_t du = reinterpret_cast<uintptr_t>(d);
        const uintptr_t su = reinterpret_cast<uintptr_t>(s);
        if (!IsUncachedCdram(d)) {
            if (du > su && du - su < n) {
                CopyBackward(static_cast<uint8_t*>(d), static_cast<const uint8_t*>(s), n);
            } else {
                CopyForward(static_cast<uint8_t*>(d), static_cast<const uint8_t*>(s), n);
            }
            if (__builtin_expect(census, 0)) {
                g_inlined[kMove].fetch_add(1, std::memory_order_relaxed);
                CountInlineThread();
            }
            return d;
        }
        const bool overlaps = (du - su) < n || (su - du) < n;
        if (!overlaps && n >= 64u) {
            CopyToUncachedCdramWC(static_cast<uint8_t*>(d), static_cast<const uint8_t*>(s), n);
            if (__builtin_expect(census, 0)) {
                g_inlined[kMove].fetch_add(1, std::memory_order_relaxed);
                CountInlineThread();
            }
            return d;
        }
    }
    if (__builtin_expect(census, 0)) g_refusedUncached[kMove].fetch_add(1, std::memory_order_relaxed);
    return __real_memmove(d, s, n);
}

void* __wrap_memset(void* d, int c, size_t n) {
    using namespace smallcopy;
    const bool census = g_census.load(std::memory_order_relaxed) != 0;
    if (__builtin_expect(census, 0)) Count(kSet, n, __builtin_return_address(0));
    if (n == 0u) return d;
    if (KindAllowed(kSet) && !IsUncachedCdram(d)) {
        FillBytes(static_cast<uint8_t*>(d), c, n);
        if (__builtin_expect(census, 0)) {
            g_inlined[kSet].fetch_add(1, std::memory_order_relaxed);
            CountInlineThread();
        }
        return d;
    }
    if (__builtin_expect(census, 0)) g_refusedUncached[kSet].fetch_add(1, std::memory_order_relaxed);
    return __real_memset(d, c, n);
}

}  // extern "C"
