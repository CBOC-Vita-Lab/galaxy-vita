// patch 0052 (tools/vitagl/patches-post/0052-vp40-unihist-neon-compare.patch): vitaGL's uni_hist_eq with the NEON compare, built on x86 with a
// scalar stand-in for the handful of NEON intrinsics it uses. The function text is cut out of the patch by tools/test_vgl_unihist_eq.sh
// (UNIHIST_EQ_FN), so what is tested is what is shipped. It must equal memcmp(a, b, n) == 0 for every size and every single-word difference.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

struct uint32x4_t { uint32_t v[4]; };
struct uint32x2_t { uint32_t v[2]; };
static inline uint32x4_t vld1q_u32(const uint32_t* p) { uint32x4_t r; std::memcpy(r.v, p, 16); return r; }
static inline uint32x4_t veorq_u32(uint32x4_t a, uint32x4_t b) { uint32x4_t r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] ^ b.v[i]; return r; }
static inline uint32x4_t vorrq_u32(uint32x4_t a, uint32x4_t b) { uint32x4_t r; for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] | b.v[i]; return r; }
static inline uint32x2_t vget_low_u32(uint32x4_t a) { return {{a.v[0], a.v[1]}}; }
static inline uint32x2_t vget_high_u32(uint32x4_t a) { return {{a.v[2], a.v[3]}}; }
static inline uint32x2_t vorr_u32(uint32x2_t a, uint32x2_t b) { return {{a.v[0] | b.v[0], a.v[1] | b.v[1]}}; }
#define vget_lane_u32(a, lane) ((a).v[lane])

#include UNIHIST_EQ_FN

int main() {
    int checks = 0;
    for (uint32_t n = 0; n <= 4096; n += 4) {
        std::vector<uint32_t> a(n / 4 + 8), b(n / 4 + 8);
        for (size_t i = 0; i < a.size(); ++i) a[i] = b[i] = static_cast<uint32_t>(0x9e3779b9u * (i + 1 + n));
        // unaligned-by-words start (the history copies sit at i * n inside one block, so any multiple of 4 bytes)
        for (size_t off = 0; off < 2; ++off) {
            const void* pa = a.data() + off;
            const void* pb = b.data() + off;
            if (!uni_hist_eq(pa, pb, n)) { std::printf("FAIL: equal buffers of %u bytes at word offset %zu\n", n, off); return 1; }
            ++checks;
            for (uint32_t w = 0; w < n / 4; ++w) {
                for (uint32_t bit : {0u, 17u, 31u}) {
                    b[off + w] ^= 1u << bit;
                    const bool same = std::memcmp(pa, pb, n) == 0;
                    if (uni_hist_eq(pa, pb, n) != (same ? 1 : 0) || same) { std::printf("FAIL: %u bytes, word %u bit %u differs but compare says %d\n", n, w, bit, uni_hist_eq(pa, pb, n)); return 1; }
                    b[off + w] ^= 1u << bit;
                    ++checks;
                }
            }
        }
    }
    std::printf("uni_hist_eq NEON compare: %d checks, all equal to memcmp\n", checks);
    return 0;
}
