// cull312: four bounding spheres against the six planes of a THex3f at once (the game's ClippingJudge frustums), with the same decisions as
// THexahedron3::mayIntersectBall3 for every input.
//
// planes: the six TPartition3<f32> (nx, ny, nz, d) of a frustum, 16 bytes each. The original test per plane is
//     n.x * cx + n.y * cy + n.z * cz - d  <  -r        (rejects the sphere, whatever the other planes say)
// and the sphere is judged outside when ANY of the six rejects it (the order does not matter, each plane's answer is a function of the inputs alone).
//
// The four-lane form does the same float operations in the same order (mul, mla, mla, sub: unfused, as the game's NEON path and the Cortex-A9
// scalar code do; compile with -ffp-contract=off on the host). Advanced SIMD differs from the scalar VFP in ONE way: it flushes denormal operands
// and results to zero (see fpbits.h). A flush changes a product or sum by less than 1.2e-38 in absolute value, so it can change a
// rounded result only when that result is itself tiny, i.e. only when dist - (-r) is within a few 1e-38 of zero. Any lane where |dist + r| < kBorder
// (1e-30, ten million times that bound) on some plane that did not already reject it for sure is "borderline": its answer is taken from the scalar
// original (Ball1Outside). Everything else is decided by the lanes, and cannot differ.
// NaN: a compare with NaN is false in both forms (not rejected); a NaN lane is never borderline (the abs-difference compare is false) and is decided the same.
//
// A flush also turns a denormal OPERAND into zero, which times a large plane component is not tiny: so a lane with a denormal centre / radius is
// always "borderline" (scalar arbiter), and a frustum with a denormal plane component must not use the lanes at all: PlanesOk(pl) once per frustum
// (per turn); false: use Ball1Outside. (Real planes are unit normals and a distance: always ok.)
//
// Ball4Outside returns a 4-bit mask: bit i set = sphere i is outside (isJudgedToClipFrustum true).
#pragma once
#include <stdint.h>
#if defined(__ARM_NEON) && !defined(PORT_FRUSTUM_BATCH_SCALAR)
#include <arm_neon.h>
#endif
#ifdef PORT_FRUSTUM_BATCH_FTZ_EMU
#include <math.h>
#endif

namespace port {
namespace fbatch {
constexpr float kBorder = 1.0e-30f;

// The original: one sphere, the planes in order, as THexahedron3::mayIntersectBall3 (true: outside).
inline bool Ball1Outside(const float* pl, float x, float y, float z, float r) {
    const float neg = -r;
    for (int k = 0; k < 6; ++k) {
        const float* p = pl + 4 * k;
        if (p[0] * x + p[1] * y + p[2] * z - p[3] < neg) return true;
    }
    return false;
}

inline bool IsDenorm(float v) {
    uint32_t u;
    __builtin_memcpy(&u, &v, 4);
    u &= 0x7FFFFFFFu;
    return u - 1u < 0x007FFFFFu;
}
inline bool PlanesOk(const float* pl) {
    for (int i = 0; i < 24; ++i) {
        if (IsDenorm(pl[i])) return false;
    }
    return true;
}

#ifdef PORT_FRUSTUM_BATCH_FTZ_EMU
// Host emulation of Advanced SIMD's flush-to-zero (inputs and results of every operation), to test the borderline rule.
inline float Z(float v) { return fpclassify(v) == FP_SUBNORMAL ? copysignf(0.0f, v) : v; }
#else
inline float Z(float v) { return v; }
#endif

inline unsigned Ball4Outside(const float* pl, const float* cx, const float* cy, const float* cz, const float* r) {
#if defined(__ARM_NEON) && !defined(PORT_FRUSTUM_BATCH_SCALAR)
    const float32x4_t x = vld1q_f32(cx), y = vld1q_f32(cy), z = vld1q_f32(cz);
    const float32x4_t neg = vnegq_f32(vld1q_f32(r));
    const float32x4_t border = vdupq_n_f32(kBorder);
    uint32x4_t sure = vdupq_n_u32(0), unsure = vdupq_n_u32(0), forced = vdupq_n_u32(0);
    {
        const uint32x4_t mask = vdupq_n_u32(0x7FFFFFFFu), one = vdupq_n_u32(1), lim = vdupq_n_u32(0x007FFFFFu);
        const float32x4_t v[4] = {x, y, z, neg};
        for (int j = 0; j < 4; ++j) {
            const uint32x4_t a = vandq_u32(vreinterpretq_u32_f32(v[j]), mask);
            forced = vorrq_u32(forced, vcltq_u32(vsubq_u32(a, one), lim));  // (denormal operand: whatever the planes say, the original decides)
        }
    }
    for (int k = 0; k < 6; ++k) {
        float32x4_t d = vmulq_n_f32(x, pl[4 * k]);
        d = vmlaq_n_f32(d, y, pl[4 * k + 1]);
        d = vmlaq_n_f32(d, z, pl[4 * k + 2]);
        d = vsubq_f32(d, vdupq_n_f32(pl[4 * k + 3]));
        const uint32x4_t lt = vcltq_f32(d, neg);
        const uint32x4_t near = vcltq_f32(vabsq_f32(vsubq_f32(d, neg)), border);
        sure = vorrq_u32(sure, vbicq_u32(lt, near));
        unsure = vorrq_u32(unsure, near);
    }
    unsure = vbicq_u32(unsure, sure);
    uint32_t s[4], u[4], f[4];
    vst1q_u32(f, forced);
    vst1q_u32(s, sure);
    vst1q_u32(u, unsure);
    unsigned mask = 0;
    for (int i = 0; i < 4; ++i) {
        if (s[i] && !f[i]) {
            mask |= 1u << i;
        } else if ((u[i] || f[i]) && Ball1Outside(pl, cx[i], cy[i], cz[i], r[i])) {
            mask |= 1u << i;
        }
    }
    return mask;
#else
    unsigned mask = 0;
    for (int i = 0; i < 4; ++i) {
        const float x = Z(cx[i]), y = Z(cy[i]), z = Z(cz[i]), neg = Z(-r[i]);
        const bool forced = IsDenorm(cx[i]) || IsDenorm(cy[i]) || IsDenorm(cz[i]) || IsDenorm(r[i]);
        bool sure = false, unsure = false;
        for (int k = 0; k < 6; ++k) {
            const float* p = pl + 4 * k;
            float d = Z(Z(p[0]) * x);
            d = Z(d + Z(Z(p[1]) * y));
            d = Z(d + Z(Z(p[2]) * z));
            d = Z(d - Z(p[3]));
            const bool lt = d < neg;
            const float df = Z(d - neg);
            const bool near = (df < 0 ? -df : df) < kBorder;
            sure |= lt && !near;
            unsure |= near;
        }
        if ((sure && !forced) || ((unsure || forced) && Ball1Outside(pl, cx[i], cy[i], cz[i], r[i]))) mask |= 1u << i;
    }
    return mask;
#endif
}
}  // namespace fbatch
}  // namespace port
