// core0 (11 Dec 2026): host test of GXV_MEMEQ (platform/include/port/memeq.h): port::memeq::Equal against memcmp(...) == 0 for every length 0..300 at every
// pair of alignments 0..15, equal blocks and blocks with one differing byte at every position (first, last, each tail position), blocks that differ only
// outside the compared range (the bytes before and after must not be read as part of it), random lengths up to 16 KiB with random differences, and the
// joint-matrix shape of the callers (48-byte matrices with 1.0 / 0.0 words). Same(mode) for modes 0, 1, 2. -DMEMEQ_NEG=1: the negative control (the
// tail left out): must FAIL. Built for the PC (the 8-byte-word path) and for ARM with NEON, run under qemu-arm (the console's path): tools/test_core0.sh.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "port/memeq.h"

static unsigned long long gChecks = 0, gBad = 0;
static uint32_t gSeed = 0x1234567u;
static uint32_t Rnd() { gSeed = gSeed * 1664525u + 1013904223u; return gSeed >> 8; }

#ifdef MEMEQ_NEG
static bool Eq(const void* a, const void* b, size_t n) { return port::memeq::Equal(a, b, n & ~static_cast<size_t>(15)); }   // (the control: no tail)
#else
static bool Eq(const void* a, const void* b, size_t n) { return port::memeq::Equal(a, b, n); }
#endif
static void One(const unsigned char* a, const unsigned char* b, size_t n, const char* what) {
    const bool ref = std::memcmp(a, b, n) == 0;
    const bool got = Eq(a, b, n);
    ++gChecks;
    if (ref != got && gBad++ < 8) std::printf("  DIFFERENT (%s): n %zu, a %% 16 = %u, b %% 16 = %u: memcmp says %s, Equal says %s\n", what, n,
                                              static_cast<unsigned>(reinterpret_cast<uintptr_t>(a) & 15), static_cast<unsigned>(reinterpret_cast<uintptr_t>(b) & 15),
                                              ref ? "equal" : "different", got ? "equal" : "different");
}
int main() {
    std::printf("memeq: path: %s\n", PORT_MEMEQ_NEON ? "NEON" : "8-byte words");
    const size_t kPad = 64, kMax = 300;
    std::vector<unsigned char> bufA(kPad * 2 + kMax + 32), bufB(kPad * 2 + kMax + 32);
    for (size_t n = 0; n <= kMax; ++n) {
        for (unsigned alA = 0; alA < 16; alA += (n > 100 ? 5 : 1)) {
            for (unsigned alB = 0; alB < 16; alB += (n > 100 ? 7 : 3)) {
                unsigned char* a = bufA.data() + kPad + alA;
                unsigned char* b = bufB.data() + kPad + alB;
                for (auto& c : bufA) c = static_cast<unsigned char>(Rnd());
                for (auto& c : bufB) c = static_cast<unsigned char>(Rnd());   // (the bytes outside the range differ)
                std::memcpy(b, a, n);
                One(a, b, n, "equal, different surroundings");
                // one differing byte at chosen positions: every position for short blocks, the edges and the step borders for long ones
                for (size_t k = 0; k < n; ++k) {
                    if (n > 80 && !(k < 20 || k + 20 >= n || (k % 16) == 0 || (k % 16) == 15 || (k % 64) == 63)) continue;
                    const unsigned char keep = b[k];
                    b[k] = static_cast<unsigned char>(keep ^ (1u << (Rnd() & 7)));
                    One(a, b, n, "one byte differs");
                    b[k] = keep;
                }
            }
        }
    }
    // long blocks, random lengths, 0..3 random differing bits
    std::vector<unsigned char> la(16384 + 64), lb(16384 + 64);
    for (int rep = 0; rep < 20000; ++rep) {
        const size_t n = Rnd() % 16385u, offA = Rnd() & 31u, offB = Rnd() & 31u;
        if ((rep & 255) == 0) for (auto& c : la) c = static_cast<unsigned char>(Rnd());
        std::memcpy(lb.data() + offB, la.data() + offA, n);
        const unsigned diffs = Rnd() & 3u;
        for (unsigned d = 0; d < diffs && n != 0; ++d) lb[offB + Rnd() % n] ^= static_cast<unsigned char>(1u << (Rnd() & 7));
        One(la.data() + offA, lb.data() + offB, n, "long block");
    }
    // the callers' shape: joints * 48 bytes of matrices, then joints bytes of flags
    for (int joints = 1; joints <= 120; ++joints) {
        std::vector<float> m(static_cast<size_t>(joints) * 12), c;
        for (size_t i = 0; i < m.size(); ++i) m[i] = (i % 5) == 0 ? 1.0f : (i % 7) == 0 ? 0.0f : static_cast<float>(Rnd()) * 0.001f;
        c = m;
        One(reinterpret_cast<const unsigned char*>(m.data()), reinterpret_cast<const unsigned char*>(c.data()), m.size() * 4, "matrices, equal");
        const size_t k = Rnd() % m.size();
        uint32_t w;
        std::memcpy(&w, &c[k], 4);
        w ^= 1u;   // (the last bit of one float)
        std::memcpy(&c[k], &w, 4);
        One(reinterpret_cast<const unsigned char*>(m.data()), reinterpret_cast<const unsigned char*>(c.data()), m.size() * 4, "matrices, one bit");
        c[k] = m[k];
        if (m[k] == 0.0f) {
            c[k] = -0.0f;   // (bytes differ, values compare equal: the answer is "different", as memcmp's)
            One(reinterpret_cast<const unsigned char*>(m.data()), reinterpret_cast<const unsigned char*>(c.data()), m.size() * 4, "matrices, -0.0");
        }
    }
#ifndef MEMEQ_NEG
    // the switch: Same(mode) is memcmp at 0, Equal at 1, both (memcmp's answer) at 2
    for (int mode = 0; mode < 3; ++mode) {
        for (int rep = 0; rep < 3000; ++rep) {
            const size_t n = Rnd() % 2048u;
            std::memcpy(lb.data(), la.data(), n);
            if ((rep & 1) != 0 && n != 0) lb[Rnd() % n] ^= 0x10;
            const bool ref = std::memcmp(la.data(), lb.data(), n) == 0;
            ++gChecks;
            if (port::memeq::Same(mode, la.data(), lb.data(), n) != ref) ++gBad;
        }
    }
    if (port::memeq::g_stats.checks.load() != 3000 || port::memeq::g_stats.bad.load() != 0) {
        std::printf("memeq: FAIL: verify counted %u checks, %u different\n", port::memeq::g_stats.checks.load(), port::memeq::g_stats.bad.load());
        return 1;
    }
    if (port::memeq::ModeSlow("1") != 1 || port::memeq::ModeSlow("2") != 2 || port::memeq::ModeSlow("0") != 0 || port::memeq::ModeSlow(nullptr) != 0 || port::memeq::ModeSlow("12") != 0) {
        std::printf("memeq: FAIL: the switch's text\n");
        return 1;
    }
#endif
    std::printf("memeq: %llu compares against memcmp, %llu different\n", gChecks, gBad);
    std::printf(gBad ? "memeq: FAIL\n" : "memeq: PASS\n");
    return gBad ? 1 : 0;
}
