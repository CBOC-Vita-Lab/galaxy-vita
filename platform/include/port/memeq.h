// GXV_MEMEQ (core0, 11 Dec; default 0): "are these two blocks the same bytes?" for the game thread's memo tests, 64 bytes a step.
//
// The joint and view memos (decomp/src/Game/LiveActor/ModelManager.cpp: MemoSame, the key compares of the joint memo, the view memo
// and par-anim's take) ask memcmp(...) == 0 over a model's whole joint matrix array (48 bytes a joint, 1-3 KiB a model, two cold
// streams) for every model of every turn, and for a still model the answer is "equal", so the whole array is read. The C library's
// memcmp compares one word a step; it was 1.7 % of the game thread in the Beach Bowl sampling profile of 11 Dec. port::memeq::Equal
// returns exactly what memcmp(a, b, n) == 0 returns (bytes compared as bytes: no floating-point operation, nothing rounded, the FPSCR
// not read) with NEON on the console (four 16-byte pairs a step, the next lines of both blocks asked for ahead), and with 8-byte
// words elsewhere.
//
//   0 off: memcmp. 1 on. 2 verify: both, memcmp's answer used, differences counted (g_stats; the "memeq:" line in perf.cpp).
// Header-only; tests/memeq.cpp (tools/test_core0.sh: on the PC, and the NEON path under qemu-arm).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define PORT_MEMEQ_NEON 1
#else
#define PORT_MEMEQ_NEON 0
#endif

namespace port {
namespace memeq {

// Bytes one by one (the tail, and the reference of the tests).
inline bool EqualBytes(const unsigned char* a, const unsigned char* b, size_t n) {
    unsigned char d = 0;
    for (size_t i = 0; i < n; ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
    return d == 0;
}

#if PORT_MEMEQ_NEON
// true: the 16 bytes at a and at b are the same
inline uint8x16_t Diff16(const unsigned char* a, const unsigned char* b) { return veorq_u8(vld1q_u8(a), vld1q_u8(b)); }
inline bool Zero(uint8x16_t v) {
    const uint64x2_t q = vreinterpretq_u64_u8(v);
    const uint64x1_t d = vorr_u64(vget_low_u64(q), vget_high_u64(q));
    const uint32x2_t w = vreinterpret_u32_u64(d);
    return (vget_lane_u32(w, 0) | vget_lane_u32(w, 1)) == 0;
}
inline bool Equal(const void* pa, const void* pb, size_t n) {
    const unsigned char* a = static_cast<const unsigned char*>(pa);
    const unsigned char* b = static_cast<const unsigned char*>(pb);
    if (n < 16) return EqualBytes(a, b, n);
    while (n >= 64) {
        __builtin_prefetch(a + 192);
        __builtin_prefetch(b + 192);
        const uint8x16_t d0 = Diff16(a, b), d1 = Diff16(a + 16, b + 16), d2 = Diff16(a + 32, b + 32), d3 = Diff16(a + 48, b + 48);
        if (!Zero(vorrq_u8(vorrq_u8(d0, d1), vorrq_u8(d2, d3)))) return false;
        a += 64, b += 64, n -= 64;
    }
    uint8x16_t acc = vdupq_n_u8(0);
    while (n >= 16) {
        acc = vorrq_u8(acc, Diff16(a, b));
        a += 16, b += 16, n -= 16;
    }
    if (n != 0) {
        // (the last n < 16 bytes: the 16 bytes that end at the block's end; the ones looked at twice are inside the block, n was >= 16)
        acc = vorrq_u8(acc, Diff16(a + n - 16, b + n - 16));
    }
    return Zero(acc);
}
#else
inline bool Equal(const void* pa, const void* pb, size_t n) {
    const unsigned char* a = static_cast<const unsigned char*>(pa);
    const unsigned char* b = static_cast<const unsigned char*>(pb);
    while (n >= 32) {
        uint64_t x[4], y[4];
        std::memcpy(x, a, 32);
        std::memcpy(y, b, 32);
        if (((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3])) != 0) return false;
        a += 32, b += 32, n -= 32;
    }
    uint64_t acc = 0;
    while (n >= 8) {
        uint64_t x, y;
        std::memcpy(&x, a, 8);
        std::memcpy(&y, b, 8);
        acc |= x ^ y;
        a += 8, b += 8, n -= 8;
    }
    return acc == 0 && EqualBytes(a, b, n);
}
#endif

struct Stats {
    std::atomic<uint32_t> calls{0}, checks{0}, bad{0};
    std::atomic<uint64_t> bytes{0};
};
inline Stats g_stats;
inline std::atomic<int> g_mode{-1};   // GXV_MEMEQ, set once by the first caller (ModeSlow); -1 not read yet

__attribute__((noinline)) inline int ModeSlow(const char* text) {
    const int m = text != nullptr && text[0] == '1' && text[1] == 0 ? 1 : text != nullptr && text[0] == '2' && text[1] == 0 ? 2 : 0;
    g_mode.store(m, std::memory_order_relaxed);
    return m;
}
// (mode 2) both, memcmp's answer returned
__attribute__((noinline)) inline bool Verify(const void* a, const void* b, size_t n) {
    const bool ref = std::memcmp(a, b, n) == 0;
    const bool got = Equal(a, b, n);
    g_stats.checks.fetch_add(1, std::memory_order_relaxed);
    if (ref != got) g_stats.bad.fetch_add(1, std::memory_order_relaxed);
    return ref;
}
// memcmp(a, b, n) == 0 under the switch (`mode`: 0, 1 or 2, read by the caller's file once).
inline bool Same(int mode, const void* a, const void* b, size_t n) {
    if (__builtin_expect(mode == 0, 1)) return std::memcmp(a, b, n) == 0;
    if (__builtin_expect(mode == 2, 0)) return Verify(a, b, n);
    return Equal(a, b, n);
}

}  // namespace memeq
}  // namespace port
