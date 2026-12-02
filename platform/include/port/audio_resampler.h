#pragma once
// Fast stereo L/R swap and 4-point Catmull-Rom audio resampler (3.0.4).
// Uses ARM NEON SIMD when available (vrev32q_s16 + 2-frame float32x4_t Catmull-Rom)
// and eliminates per-sample vector push_back and history-boundary branches.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

namespace port::audio {

inline void SwapStereoRL(const int16_t* rightLeft, int16_t* leftRight, uint32_t frames) {
    uint32_t i = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    for (; i + 4 <= frames; i += 4) {
        const int16x8_t v = vld1q_s16(rightLeft + i * 2);
        vst1q_s16(leftRight + i * 2, vrev32q_s16(v));
    }
#endif
    for (; i < frames; ++i) {
        const int16_t r = rightLeft[i * 2];
        const int16_t l = rightLeft[i * 2 + 1];
        leftRight[i * 2] = l;
        leftRight[i * 2 + 1] = r;
    }
}

struct Resampler {
    int16_t hist[3][2] = {};  // the previous block's last 3 frames
    double pos = 1.0;         // next output position; index 0 = hist[0]
    std::vector<int16_t> work;

    static inline int16_t ClampS16(float v) {
        return static_cast<int16_t>(v < -32768.0f ? -32768.0f : (v > 32767.0f ? 32767.0f : v));
    }

    void process(const int16_t* in, uint32_t frames, double step, std::vector<int16_t>& out) {
        if (frames == 0 || step <= 0.0) return;
        const size_t total = static_cast<size_t>(frames) + 3u;
        work.resize(total * 2u);
        std::memcpy(work.data(), hist, sizeof(hist));
        std::memcpy(work.data() + 6u, in, static_cast<size_t>(frames) * 4u);
        const int16_t* const w = work.data();

        if (pos < 1.0) pos = 1.0;
        const int limit = static_cast<int>(total) - 2;
        const size_t baseOut = out.size();
        const double span = static_cast<double>(limit) - pos;
        const size_t maxAdd = span > 0.0 ? (static_cast<size_t>(std::floor(span / step)) + 4u) : 0u;
        out.resize(baseOut + maxAdd * 2u);
        int16_t* dst = out.data() + baseOut;
        int16_t* const dstEnd = out.data() + out.size();

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        const float32x4_t cHalf = vdupq_n_f32(0.5f);
        const float32x4_t cTwo = vdupq_n_f32(2.0f);
        const float32x4_t cThree = vdupq_n_f32(3.0f);
        const float32x4_t cFour = vdupq_n_f32(4.0f);
        const float32x4_t cFive = vdupq_n_f32(5.0f);
        const float32x4_t cMin = vdupq_n_f32(-32768.0f);
        const float32x4_t cMax = vdupq_n_f32(32767.0f);
        auto loadPair = [w](int idx0, int idx1) -> float32x4_t {
            uint32_t a, b;
            std::memcpy(&a, w + idx0 * 2, 4);
            std::memcpy(&b, w + idx1 * 2, 4);
            uint32x2_t u = vdup_n_u32(a);
            u = vset_lane_u32(b, u, 1);
            return vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_u32(u)));
        };
        while (dst + 4 <= dstEnd) {
            const int i0 = static_cast<int>(pos);
            const double pos1 = pos + step;
            const int i1 = static_cast<int>(pos1);
            if (i1 >= limit) break;
            const float t0 = static_cast<float>(pos - i0);
            const float t1 = static_cast<float>(pos1 - i1);
            const float32x4_t t = vcombine_f32(vdup_n_f32(t0), vdup_n_f32(t1));

            const float32x4_t p0 = loadPair(i0 - 1, i1 - 1);
            const float32x4_t p1 = loadPair(i0, i1);
            const float32x4_t p2 = loadPair(i0 + 1, i1 + 1);
            const float32x4_t p3 = loadPair(i0 + 2, i1 + 2);

            // v = p1 + 0.5*t * (p2 - p0 + t * (2*p0 - 5*p1 + 4*p2 - p3 + t * (3*(p1 - p2) + p3 - p0)))
            float32x4_t c3 = vmlaq_f32(vsubq_f32(p3, p0), cThree, vsubq_f32(p1, p2));
            float32x4_t c2 = vsubq_f32(vmlaq_f32(vmulq_f32(cTwo, p0), cFour, p2), vmlaq_f32(p3, cFive, p1));
            float32x4_t acc = vmlaq_f32(c2, t, c3);
            acc = vmlaq_f32(vsubq_f32(p2, p0), t, acc);
            float32x4_t v = vmlaq_f32(p1, vmulq_f32(cHalf, t), acc);

            v = vmaxq_f32(vminq_f32(v, cMax), cMin);
            const int16x4_t s = vqmovn_s32(vcvtq_s32_f32(v));
            vst1_s16(dst, s);
            dst += 4;
            pos = pos1 + step;
        }
#endif
        while (dst + 2 <= dstEnd) {
            const int i = static_cast<int>(pos);
            if (i >= limit) break;
            const float t = static_cast<float>(pos - i);
            const int16_t* const f0 = w + (i - 1) * 2;
            const int16_t* const f1 = w + i * 2;
            const int16_t* const f2 = w + (i + 1) * 2;
            const int16_t* const f3 = w + (i + 2) * 2;
            for (int c = 0; c < 2; ++c) {
                const float p0 = f0[c], p1 = f1[c], p2 = f2[c], p3 = f3[c];
                const float v = p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + t * (3.0f * (p1 - p2) + p3 - p0)));
                dst[c] = ClampS16(v);
            }
            dst += 2;
            pos += step;
        }
        out.resize(static_cast<size_t>(dst - out.data()));

        std::memcpy(hist, w + (total - 3u) * 2u, sizeof(hist));
        pos -= static_cast<double>(frames);
    }
};

}  // namespace port::audio
