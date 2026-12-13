// Compact vertex formats (GXV_VTXPACK): the arithmetic that makes keeping 16- and 8-bit whole numbers on the GPU exact.
// Host only; it checks the mathematics, not the console's int -> float conversion (that needs the console A/B).
//   1. every s16 / u16 / s8 / u8 value q and every GX fraction shift k (0..31): the float the front end decodes (float(q) * 2^-k) is
//      the exact real number q * 2^-k (no rounding: |q| < 2^24, a power of two scales without rounding);
//   2. every s16 value: float(q) is q (what an exact GPU int -> float conversion gives), and the pack search (ShiftOf) and Quant's
//      check recover the very q for the smallest shift, with the same float bits back;
//   3. the fold: (m * 2^-k) * q and m * (q * 2^-k) are the same float for every q and every matrix element m whose scaled value
//      is a normal float, also summed in a dot product (plain and fused multiply-add);
//   4. the boundary: when m * 2^-k is subnormal the fold can differ (the counted "tiny" case of VtxPackDrawCounters).
// Build: g++ -std=c++20 -O2 -Iplatform/vgx/src tests/vgx_vtxconv_exact.cpp -o vgx_vtxconv_exact
#include "vgx_vtxpack_shift.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace {
unsigned g_fail = 0;
void Fail(const char* what, long a, long b) {
    if (g_fail++ < 20) std::printf("FAIL: %s (%ld, %ld)\n", what, a, b);
}
uint32_t Bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
float Pow2(int e) { return std::ldexp(1.0f, e); }
uint32_t g_r = 99;
uint32_t Rnd() { g_r = g_r * 1664525u + 1013904223u; return g_r >> 8; }
// A float from a seeded stream with exponents over the normal range (sign, 23 random mantissa bits).
float RandFloat(int expLo, int expHi) {
    const uint32_t e = static_cast<uint32_t>(127 + expLo + static_cast<int>(Rnd() % static_cast<uint32_t>(expHi - expLo + 1)));
    const uint32_t u = ((Rnd() & 1u) << 31) | (e << 23) | (((Rnd() << 7) ^ Rnd()) & 0x7FFFFFu);
    float f; std::memcpy(&f, &u, 4); return f;
}
} // namespace

int main() {
    // 1. decode value = the real number, for every 16- and 8-bit value and every shift
    uint64_t checks1 = 0;
    for (int k = 0; k <= 31; ++k) {
        const float scale = 1.0f / static_cast<float>(1u << k) ; // (the decoder's scale: 1 / (1 << frac))
        if (scale != Pow2(-k)) Fail("scale is 2^-k", k, 0);
        for (int q = -32768; q <= 65535; ++q) { // s16 over -32768..32767, u16 over 0..65535
            const float x = static_cast<float>(q) * scale;
            if (static_cast<double>(x) != std::ldexp(static_cast<double>(q), -k)) Fail("decode is exact", q, k);
            ++checks1;
        }
        for (int q = -128; q <= 255; ++q) { // s8 / u8
            const float x = static_cast<float>(q) * scale;
            if (static_cast<double>(x) != std::ldexp(static_cast<double>(q), -k)) Fail("decode8 is exact", q, k);
            ++checks1;
        }
    }
    // 2. float(q) is q, and the pack search finds q again (for the smallest k)
    uint64_t checks2 = 0;
    for (int k : {0, 1, 5, 8, 12, 14, 15, 24, 30}) {
        for (int q = -32768; q <= 32767; ++q) {
            if (static_cast<int>(static_cast<float>(q)) != q) Fail("int -> float -> int", q, 0);
            const float x = static_cast<float>(q) * Pow2(-k);
            uint32_t u = Bits(x);
            int f = -1;
            const bool ok = vgx_vtxpack::FracBits(u, f);
            if (!ok || f > k) { Fail("FracBits", q, k); continue; }
            // quantise at the found shift as vgx_dlcache.cpp Quant does and compare the float bits back
            const int32_t qq = static_cast<int32_t>(std::ldexp(static_cast<double>(x), f));
            const float back = static_cast<float>(qq) * Pow2(-f);
            if (Bits(back) != u) Fail("Quant roundtrip bits", q, k);
            if (static_cast<double>(qq) != std::ldexp(static_cast<double>(q), f - k)) Fail("Quant value", q, k);
            ++checks2;
        }
    }
    // ShiftOf on one-value sets across the whole s16 range, bound included: -32768 and 32767 pack, 32768 and -32769 do not
    {
        uint8_t buf[16] = {};
        for (int q = -32768; q <= 32767; ++q) {
            const float v[3] = {static_cast<float>(q), 0.0f, 0.0f};
            std::memcpy(buf, v, 12);
            if (vgx_vtxpack::ShiftOf(buf, 1, 16, 0, 3, -32768, 32767) != 0) Fail("ShiftOf whole numbers", q, 0);
        }
        const float hi[3] = {32768.0f, 0.0f, 0.0f}, lo[3] = {-32769.0f, 0.0f, 0.0f};
        std::memcpy(buf, hi, 12);
        if (vgx_vtxpack::ShiftOf(buf, 1, 16, 0, 3, -32768, 32767) != -1) Fail("ShiftOf above range", 32768, 0);
        std::memcpy(buf, lo, 12);
        if (vgx_vtxpack::ShiftOf(buf, 1, 16, 0, 3, -32768, 32767) != -1) Fail("ShiftOf below range", -32769, 0);
    }
    // 3. the fold, for every s16 q: m*(q*2^-k) == (m*2^-k)*q, and in sums (plain and fused)
    uint64_t checks3 = 0, tiny = 0;
    for (int trial = 0; trial < 160; ++trial) {
        const int k = trial % 31;
        const float m0 = RandFloat(-60, 60), m1 = RandFloat(-20, 20), m2 = RandFloat(-60, 60), mt = RandFloat(-20, 20);
        const float s0 = m0 * Pow2(-k), s1 = m1 * Pow2(-k), s2 = m2 * Pow2(-k);
        const bool normal = std::fpclassify(s0) == FP_NORMAL && std::fpclassify(s1) == FP_NORMAL && std::fpclassify(s2) == FP_NORMAL;
        if (!normal) { ++tiny; continue; }
        for (int q = -32768; q <= 32767; ++q) {
            const float fq = static_cast<float>(q), x = fq * Pow2(-k);
            if (Bits(m0 * x) != Bits(s0 * fq)) Fail("product fold", q, k);
            // a dot product x*m0 + y*m1 + z*m2 + t with y = z = another quantity, as in the shader (eye = u_mv rows . (x, y, z, 1))
            const int qy = -q ^ 0x5A5A, qz = (q * 7) & 0x7FFF;
            const float y = static_cast<float>(qy) * Pow2(-k), z = static_cast<float>(qz) * Pow2(-k);
            const float plainA = ((x * m0 + y * m1) + z * m2) + mt;
            const float plainB = ((fq * s0 + static_cast<float>(qy) * s1) + static_cast<float>(qz) * s2) + mt;
            if (Bits(plainA) != Bits(plainB)) Fail("dot fold", q, k);
            const float fmaA = std::fma(z, m2, std::fma(y, m1, std::fma(x, m0, mt)));
            const float fmaB = std::fma(static_cast<float>(qz), s2, std::fma(static_cast<float>(qy), s1, std::fma(fq, s0, mt)));
            if (Bits(fmaA) != Bits(fmaB)) Fail("fma fold", q, k);
            ++checks3;
        }
    }
    // 4. the boundary the code counts: a scaled element that falls below 2^-126 can round differently
    uint64_t differ = 0;
    {
        const int k = 30;
        const float m = Pow2(-100) * 1.2345f; // m * 2^-30 = ~2^-130: subnormal
        for (int q = -32768; q <= 32767; ++q) {
            const float fq = static_cast<float>(q);
            if (Bits(m * (fq * Pow2(-k))) != Bits((m * Pow2(-k)) * fq)) ++differ;
        }
    }
    std::printf("decode exact: %llu values; round trip: %llu; fold: %llu q x (k, m) cases (%llu random matrices skipped as subnormal); "
                "subnormal case differs for %llu of 65536 q (why it is counted and refused)\n",
                static_cast<unsigned long long>(checks1), static_cast<unsigned long long>(checks2), static_cast<unsigned long long>(checks3),
                static_cast<unsigned long long>(tiny), static_cast<unsigned long long>(differ));
    if (!differ) Fail("expected the subnormal boundary to matter", 0, 0);
    std::printf("%s\n", g_fail ? "FAIL" : "vtxconv exactness: PASS");
    return g_fail ? 1 : 0;
}
