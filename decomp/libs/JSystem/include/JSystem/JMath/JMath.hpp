#pragma once

#include <revolution/mtx.h>
#include <revolution/types.h>
#if defined(TARGET_PC) && !defined(PORT_JMATH_IMPL) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#if defined(TARGET_PC) && !defined(PORT_JMATH_IMPL)
static inline void JMAMTXApplyScale(const Mtx src, Mtx dst, f32 x, f32 y, f32 z) {
#ifdef __ARM_NEON
    const f32 svArr[4] = {x, y, z, 1.0f};
    const float32x4_t sv = vld1q_f32(svArr);
    const float32x4_t r0 = vmulq_f32(vld1q_f32(src[0]), sv);
    const float32x4_t r1 = vmulq_f32(vld1q_f32(src[1]), sv);
    const float32x4_t r2 = vmulq_f32(vld1q_f32(src[2]), sv);
    vst1q_f32(dst[0], r0);
    vst1q_f32(dst[1], r1);
    vst1q_f32(dst[2], r2);
#else
    const f32 m00 = src[0][0] * x, m01 = src[0][1] * y, m02 = src[0][2] * z, m03 = src[0][3];
    const f32 m10 = src[1][0] * x, m11 = src[1][1] * y, m12 = src[1][2] * z, m13 = src[1][3];
    const f32 m20 = src[2][0] * x, m21 = src[2][1] * y, m22 = src[2][2] * z, m23 = src[2][3];
    dst[0][0] = m00; dst[0][1] = m01; dst[0][2] = m02; dst[0][3] = m03;
    dst[1][0] = m10; dst[1][1] = m11; dst[1][2] = m12; dst[1][3] = m13;
    dst[2][0] = m20; dst[2][1] = m21; dst[2][2] = m22; dst[2][3] = m23;
#endif
}
#else
void JMAMTXApplyScale(const Mtx, Mtx, f32, f32, f32);
#endif
void JMAVECLerp(const Vec*, const Vec*, Vec*, f32);
void JMAVECScaleAdd(const Vec*, const Vec*, Vec*, f32);
void JMAQuatLerp(const Quaternion*, const Quaternion*, f32, Quaternion*);
void JMAEulerToQuat(s16, s16, s16, Quaternion*);

inline f32 JMAFastSqrt(__REGISTER const f32 input) {
#ifdef __MWERKS__
    if (input > 0.0f) {
        __REGISTER f32 out;
        asm {
            frsqrte out, input
        }
        return out * input;
    } else {
        return input;
    }
#else
    if (input > 0.0f) {
        return __builtin_sqrtf(input);
    }
    return input;
#endif
}

inline f32 JMAHermiteInterpolation(__REGISTER f32 p1, __REGISTER f32 p2, __REGISTER f32 p3, __REGISTER f32 p4, __REGISTER f32 p5, __REGISTER f32 p6,
                                   __REGISTER f32 p7) {
#ifdef __MWERKS__
    __REGISTER f32 ff25;
    __REGISTER f32 ff31;
    __REGISTER f32 ff30;
    __REGISTER f32 ff29;
    __REGISTER f32 ff28;
    __REGISTER f32 ff27;
    __REGISTER f32 ff26;
    // clang-format off
    asm {
        fsubs   ff31, p1, p2
        fsubs   ff30, p5, p2
        fdivs   ff29, ff31, ff30
        fmuls   ff28,ff29,ff29
        fadds   ff25,ff29,ff29
        fsubs   ff27,ff28,ff29
        fsubs   ff30, p3, p6
        fmsubs  ff26,ff25,ff27,ff28
        fmadds  ff25,p4,ff27,p4
        fmadds  ff26,ff26,ff30,p3
        fmadds  ff25,p7,ff27,ff25
        fmsubs  ff25,ff29,p4,ff25
        fnmsubs ff25,ff31,ff25,ff26

    }
    // clang-format on
    return ff25;
#else
    f32 ff31 = p1 - p2;
    f32 ff30 = p5 - p2;
    f32 ff29 = ff31 / ff30;
    f32 ff28 = ff29 * ff29;
    f32 ff25 = ff29 + ff29;
    f32 ff27 = ff28 - ff29;
    ff30 = p3 - p6;
    f32 ff26 = ff25 * ff27 - ff28;
    ff25 = p4 * ff27 + p4;
    ff26 = ff26 * ff30 + p3;
    ff25 = p7 * ff27 + ff25;
    ff25 = ff29 * p4 - ff25;
    ff25 = ff26 - ff31 * ff25;
    return ff25;
#endif
}

namespace JMath {
    inline f32 fastReciprocal(__REGISTER f32 value) {
#ifdef __MWERKS__
        asm {
            fres value, value
        }
        return value;
#else
        return 1.0f / value;
#endif
    }

    template < typename T >
    inline T fastSqrt(T value) {
        return JMAFastSqrt(value);
    }

    inline void gekko_ps_copy3(__REGISTER void* dest, __REGISTER const void* src) {
#ifdef __MWERKS__
        __REGISTER f32 x, y;
        asm {
            psq_l x, 0(src), 0, 0
            lfs y, 8(src)
            psq_st x, 0(dest), 0, 0
            stfs y, 8(dest)
        }
#else
        __builtin_memcpy(dest, src, 3 * sizeof(f32));
#endif
    }

    inline void gekko_ps_copy6(__REGISTER void* dest, __REGISTER const void* src) {
#ifdef __MWERKS__
        __REGISTER f32 x, y, z;
        asm {
            psq_l x, 0(src), 0, 0
            psq_l y, 8(src), 0, 0
            psq_l z, 16(src), 0, 0
            psq_st x, 0(dest), 0, 0
            psq_st y, 8(dest), 0, 0
            psq_st z, 16(dest), 0, 0
        }
#else
        __builtin_memcpy(dest, src, 6 * sizeof(f32));
#endif
    }

    inline void gekko_ps_copy12(__REGISTER void* pDest, __REGISTER const void* pSrc) {
#ifdef __MWERKS__
        register f32 f_0, f_1, f_2, f_3, f_4, f_5;

        __asm {
                psq_l     f_0, 0(pSrc), 0, 0
                psq_l     f_1, 8(pSrc), 0, 0
                psq_l     f_2, 0x10(pSrc), 0, 0
                psq_l     f_3, 0x18(pSrc), 0, 0
                psq_l     f_4, 0x20(pSrc), 0, 0
                psq_l     f_5, 0x28(pSrc), 0, 0
                psq_st    f_0, 0(pDest), 0, 0
                psq_st    f_1, 8(pDest), 0, 0
                psq_st    f_2, 0x10(pDest), 0, 0
                psq_st    f_3, 0x18(pDest), 0, 0
                psq_st    f_4, 0x20(pDest), 0, 0
                psq_st    f_5, 0x28(pDest), 0, 0
        }
        ;
#else
        __builtin_memcpy(pDest, pSrc, 12 * sizeof(f32));
#endif
    }

    inline void gekko_ps_copy16(__REGISTER void* pDest, __REGISTER const void* pSrc) {
#ifdef __MWERKS__
        register f32 f_0, f_1, f_2, f_3, f_4, f_5, f_6, f_7;

        __asm {
                psq_l     f_0, 0(pSrc), 0, 0
                psq_l     f_1, 8(pSrc), 0, 0
                psq_l     f_2, 0x10(pSrc), 0, 0
                psq_l     f_3, 0x18(pSrc), 0, 0
                psq_l     f_4, 0x20(pSrc), 0, 0
                psq_l     f_5, 0x28(pSrc), 0, 0
                psq_l     f_6, 0x30(pSrc), 0, 0
                psq_l     f_7, 0x38(pSrc), 0, 0
                psq_st    f_0, 0(pDest), 0, 0
                psq_st    f_1, 8(pDest), 0, 0
                psq_st    f_2, 0x10(pDest), 0, 0
                psq_st    f_3, 0x18(pDest), 0, 0
                psq_st    f_4, 0x20(pDest), 0, 0
                psq_st    f_5, 0x28(pDest), 0, 0
                psq_st    f_6, 0x30(pDest), 0, 0
                psq_st    f_7, 0x38(pDest), 0, 0
        }
        ;
#else
        __builtin_memcpy(pDest, pSrc, 16 * sizeof(f32));
#endif
    }
};  // namespace JMath

namespace JMathInlineVEC {
#ifdef __MWERKS__

    inline f32 PSVECDotProduct(const register Vec* pA, const register Vec* pB) {
        register f32 aXY, bXY, bYZ, aYZ, product;
        asm {
            psq_l aYZ, 4(pA), 0, 0
            psq_l bYZ, 4(pB), 0, 0
            ps_mul aYZ, aYZ, bYZ
            psq_l aXY, 0(pA), 0, 0
            psq_l bXY, 0(pB), 0, 0
            ps_madd bYZ, aXY, bXY, aYZ
            ps_sum0 product, bYZ, aYZ, aYZ
        }

        return product;
    }

    ALWAYS_INLINE inline void PSVECCopy(register const Vec* src, register Vec* dest) {
        register f32 xy, z;
        __asm {
            lfs z, 8(src)
            psq_l xy, 0(src), 0, 0
            stfs z, 8(dest)
            psq_st xy, 0(dest), 0, 0
        }
    }

    ALWAYS_INLINE inline void PSVECAdd(register const Vec* vec1, register const Vec* vec2, register Vec* dst) {
        register f32 v1xy, v2xy, d1xy, d1z, v1z, v2z;

        __asm {            
            psq_l     v1xy, 0(vec1), 0, 0
            psq_l     v2xy, 0(vec2), 0, 0
            ps_add    d1xy, v1xy, v2xy
            psq_st    d1xy, 0(dst), 0, 0
            
            psq_l     v1z,   8(vec1), 1, 0
            psq_l     v2z,   8(vec2), 1, 0
            ps_add    d1z, v1z, v2z
            psq_st    d1z,  8(dst), 1, 0
        }
    }

    ALWAYS_INLINE inline void PSVECSubtract(register const Vec* vec1, register const Vec* vec2, register Vec* dst) {
        register f32 v1xy, v2xy, dxy, v1z, v2z, dz;
        __asm {
            psq_l     v1xy, 0(vec1), 0, 0
            psq_l     v2xy, 0(vec2), 0, 0
            ps_sub    dxy, v1xy, v2xy
            psq_st    dxy, 0(dst), 0, 0
            
            psq_l     v1z,   8(vec1), 1, 0
            psq_l     v2z,   8(vec2), 1, 0
            ps_sub    dz, v1z, v2z
            psq_st    dz,  8(dst), 1, 0
        }
    }

    ALWAYS_INLINE inline void PSVECMultiply(register const Vec* vec1, register const Vec* vec2, register Vec* dst) {
        register f32 v1xy, v2xy, dxy, v1z, v2z, dz;
        __asm {
            psq_l     v1xy, 0(vec1), 0, 0
            psq_l     v2xy, 0(vec2), 0, 0
            ps_mul    dxy, v1xy, v2xy
            psq_st    dxy, 0(dst), 0, 0
            lfs v1z, 8(vec1)
            lfs v2z, 8(vec2)
            fmuls v2z, v1z, v2z
            stfs v2z, 8(dst)
        }
    }

    ALWAYS_INLINE inline f32 PSVECSquareMag(register const Vec* src) {
        register f32 xy, z, ret;
        __asm {
            psq_l xy, 0(src), 0, 0
            ps_mul xy, xy, xy
            lfs z, 8(src)            
            ps_madd ret, z, z, xy
            ps_sum0 ret, ret, xy, xy
        }
        return ret;
    }

    ALWAYS_INLINE inline void PSVECNegate(register const Vec* src, register Vec* dst) {
        register f32 xy;
        __asm {
            psq_l xy, 0(src), 0, 0
            ps_neg xy, xy
            psq_st xy, 0(dst), 0, 0
        }
        dst->z = -src->z;
    }

    ALWAYS_INLINE inline f32 PSVECSquareDistance(const register Vec* a, const register Vec* b) {
        register f32 sqdist, dxy, dyz;
        register f32 v1xy, v0xy, v0yz, v1yz;

        asm
        {
            psq_l    v0yz, 4(a), 0, 0 
            psq_l    v1yz, 4(b), 0, 0
            ps_sub   dyz, v0yz, v1yz
        
            psq_l    v0xy, 0(a), 0, 0
            psq_l    v1xy, 0(b), 0, 0
            ps_mul   dyz, dyz, dyz
            ps_sub   dxy, v0xy, v1xy
        
            ps_madd  sqdist, dxy, dxy, dyz
            ps_sum0  sqdist, sqdist, dyz, dyz
        }

        return sqdist;
    }
#else
    inline f32 PSVECDotProduct(const Vec* pA, const Vec* pB) {
        return (pA->x * pB->x + pA->y * pB->y) + pA->z * pB->z;
    }
    inline void PSVECCopy(const Vec* src, Vec* dest) {
        f32 x = src->x, y = src->y, z = src->z;
        dest->x = x;
        dest->y = y;
        dest->z = z;
    }
    inline void PSVECAdd(const Vec* a, const Vec* b, Vec* dst) {
        f32 x = a->x + b->x, y = a->y + b->y, z = a->z + b->z;
        dst->x = x;
        dst->y = y;
        dst->z = z;
    }
    inline void PSVECSubtract(const Vec* a, const Vec* b, Vec* dst) {
        f32 x = a->x - b->x, y = a->y - b->y, z = a->z - b->z;
        dst->x = x;
        dst->y = y;
        dst->z = z;
    }
    inline void PSVECMultiply(const Vec* a, const Vec* b, Vec* dst) {
        f32 x = a->x * b->x, y = a->y * b->y, z = a->z * b->z;
        dst->x = x;
        dst->y = y;
        dst->z = z;
    }
    inline f32 PSVECSquareMag(const Vec* src) {
        return (src->x * src->x + src->y * src->y) + src->z * src->z;
    }
    inline void PSVECNegate(const Vec* src, Vec* dst) {
        f32 x = -src->x, y = -src->y, z = -src->z;
        dst->x = x;
        dst->y = y;
        dst->z = z;
    }
    inline f32 PSVECSquareDistance(const Vec* a, const Vec* b) {
        f32 dx = a->x - b->x, dy = a->y - b->y, dz = a->z - b->z;
        return (dx * dx + dy * dy) + dz * dz;
    }
#endif
};  // namespace JMathInlineVEC

template < typename T >
inline T JMAMax(T param_0, T param_1) {
    T ret;
    if (param_0 > param_1) {
        ret = param_0;
    } else {
        ret = param_1;
    }
    return ret;
}
