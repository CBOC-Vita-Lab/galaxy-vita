#ifndef MTX_H
#define MTX_H

#include "revolution/types.h"
#if defined(TARGET_PC) && !defined(PORT_MTX_DEFINE) && !defined(PORT_MTX_IMPL)
#include <math.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    f32 x, y, z;
} Vec, *VecPtr, Point3d;

typedef struct {
    s16 x;
    s16 y;
    s16 z;
} S16Vec, *S16VecPtr;

typedef struct {
    f32 x, y, z, w;
} Quaternion, *QuaternionPtr;

typedef f32 Mtx23[2][3];
typedef f32 (*Mtx23P)[3];

typedef f32 Mtx[3][4];
typedef f32 (*MtxPtr)[4];

typedef f32 Mtx44[4][4];
typedef f32 (*Mtx44Ptr)[4];

typedef f32 Mtx33[3][3];
typedef f32 (*Mtx3P)[3];

#define MTXDegToRad(a) ((a)*0.01745329252f)
#define MTXRadToDeg(a) ((a)*57.29577951f)

#define MTXRowCol(m, r, c) ((m)[(r)][(c)])

/* C Matrix */
void C_MTXIdentity(Mtx);
void C_MTXOrtho(Mtx44, f32, f32, f32, f32, f32, f32);
void C_MTXPerspective(Mtx44, f32, f32, f32, f32);

/* Paired Single Matrix */
void PSMTXIdentity(Mtx);
#if defined(TARGET_PC) && !defined(PORT_MTX_DEFINE) && !defined(PORT_MTX_IMPL)
static inline void C_MTXCopy(const Mtx src, Mtx dst) {
#ifdef __ARM_NEON
    const float32x4_t r0 = vld1q_f32(src[0]);
    const float32x4_t r1 = vld1q_f32(src[1]);
    const float32x4_t r2 = vld1q_f32(src[2]);
    vst1q_f32(dst[0], r0);
    vst1q_f32(dst[1], r1);
    vst1q_f32(dst[2], r2);
#else
    const f32 m00 = src[0][0], m01 = src[0][1], m02 = src[0][2], m03 = src[0][3];
    const f32 m10 = src[1][0], m11 = src[1][1], m12 = src[1][2], m13 = src[1][3];
    const f32 m20 = src[2][0], m21 = src[2][1], m22 = src[2][2], m23 = src[2][3];
    dst[0][0] = m00; dst[0][1] = m01; dst[0][2] = m02; dst[0][3] = m03;
    dst[1][0] = m10; dst[1][1] = m11; dst[1][2] = m12; dst[1][3] = m13;
    dst[2][0] = m20; dst[2][1] = m21; dst[2][2] = m22; dst[2][3] = m23;
#endif
}
static inline void PSMTXCopy(const Mtx src, Mtx dst) { C_MTXCopy(src, dst); }

static inline void C_MTXConcat(const Mtx a, const Mtx b, Mtx ab) {
#ifdef __ARM_NEON
    const float32x4_t b0 = vld1q_f32(b[0]), b1 = vld1q_f32(b[1]), b2 = vld1q_f32(b[2]);
    const float32x4_t a0 = vld1q_f32(a[0]), a1 = vld1q_f32(a[1]), a2 = vld1q_f32(a[2]);
    float32x4_t r0 = vmulq_lane_f32(b0, vget_low_f32(a0), 0);
    float32x4_t r1 = vmulq_lane_f32(b0, vget_low_f32(a1), 0);
    float32x4_t r2 = vmulq_lane_f32(b0, vget_low_f32(a2), 0);
    r0 = vmlaq_lane_f32(r0, b1, vget_low_f32(a0), 1);
    r1 = vmlaq_lane_f32(r1, b1, vget_low_f32(a1), 1);
    r2 = vmlaq_lane_f32(r2, b1, vget_low_f32(a2), 1);
    r0 = vmlaq_lane_f32(r0, b2, vget_high_f32(a0), 0);
    r1 = vmlaq_lane_f32(r1, b2, vget_high_f32(a1), 0);
    r2 = vmlaq_lane_f32(r2, b2, vget_high_f32(a2), 0);
    const uint32x4_t mask = {0u, 0u, 0u, ~0u};
    const float32x4_t negZero = vdupq_n_f32(-0.0f);
    r0 = vaddq_f32(r0, vbslq_f32(mask, a0, negZero));
    r1 = vaddq_f32(r1, vbslq_f32(mask, a1, negZero));
    r2 = vaddq_f32(r2, vbslq_f32(mask, a2, negZero));
    vst1q_f32(ab[0], r0);
    vst1q_f32(ab[1], r1);
    vst1q_f32(ab[2], r2);
#else
    Mtx t;
    for (int r = 0; r < 3; r++) {
        t[r][0] = a[r][0] * b[0][0] + a[r][1] * b[1][0] + a[r][2] * b[2][0];
        t[r][1] = a[r][0] * b[0][1] + a[r][1] * b[1][1] + a[r][2] * b[2][1];
        t[r][2] = a[r][0] * b[0][2] + a[r][1] * b[1][2] + a[r][2] * b[2][2];
        t[r][3] = a[r][0] * b[0][3] + a[r][1] * b[1][3] + a[r][2] * b[2][3] + a[r][3];
    }
    for (int r = 0; r < 3; r++) {
        ab[r][0] = t[r][0]; ab[r][1] = t[r][1]; ab[r][2] = t[r][2]; ab[r][3] = t[r][3];
    }
#endif
}
static inline void PSMTXConcat(const Mtx a, const Mtx b, Mtx ab) { C_MTXConcat(a, b, ab); }

static inline void C_MTXMultVec(const Mtx m, const Vec* src, Vec* dst) {
#ifdef __ARM_NEON
    const float32x4_t m0 = vld1q_f32(m[0]);
    const float32x4_t m1 = vld1q_f32(m[1]);
    const float32x4_t m2 = vld1q_f32(m[2]);
    const float32x4x2_t t01 = vtrnq_f32(m0, m1);
    const float32x2_t m2_lo = vget_low_f32(m2);
    const float32x2_t m2_hi = vget_high_f32(m2);
    const float32x4_t c0 = vcombine_f32(vget_low_f32(t01.val[0]), m2_lo);
    const float32x4_t c1 = vcombine_f32(vget_low_f32(t01.val[1]), vdup_lane_f32(m2_lo, 1));
    const float32x4_t c2 = vcombine_f32(vget_high_f32(t01.val[0]), m2_hi);
    const float32x4_t c3 = vcombine_f32(vget_high_f32(t01.val[1]), vdup_lane_f32(m2_hi, 1));
    const f32 vx = src->x, vy = src->y, vz = src->z;
    float32x4_t res = vmulq_n_f32(c0, vx);
    res = vmlaq_n_f32(res, c1, vy);
    res = vmlaq_n_f32(res, c2, vz);
    res = vaddq_f32(res, c3);
    vst1_f32(&dst->x, vget_low_f32(res));
    vst1q_lane_f32(&dst->z, res, 2);
#else
    const f32 vx = src->x, vy = src->y, vz = src->z;
    const f32 x = m[0][0] * vx + m[0][1] * vy + m[0][2] * vz + m[0][3];
    const f32 y = m[1][0] * vx + m[1][1] * vy + m[1][2] * vz + m[1][3];
    const f32 z = m[2][0] * vx + m[2][1] * vy + m[2][2] * vz + m[2][3];
    dst->x = x; dst->y = y; dst->z = z;
#endif
}
static inline void PSMTXMultVec(const Mtx m, const Vec* src, Vec* dst) { C_MTXMultVec(m, src, dst); }

static inline void C_MTXMultVecSR(const Mtx m, const Vec* src, Vec* dst) {
#ifdef __ARM_NEON
    const float32x4_t m0 = vld1q_f32(m[0]);
    const float32x4_t m1 = vld1q_f32(m[1]);
    const float32x4_t m2 = vld1q_f32(m[2]);
    const float32x4x2_t t01 = vtrnq_f32(m0, m1);
    const float32x2_t m2_lo = vget_low_f32(m2);
    const float32x2_t m2_hi = vget_high_f32(m2);
    const float32x4_t c0 = vcombine_f32(vget_low_f32(t01.val[0]), m2_lo);
    const float32x4_t c1 = vcombine_f32(vget_low_f32(t01.val[1]), vdup_lane_f32(m2_lo, 1));
    const float32x4_t c2 = vcombine_f32(vget_high_f32(t01.val[0]), m2_hi);
    const f32 vx = src->x, vy = src->y, vz = src->z;
    float32x4_t res = vmulq_n_f32(c0, vx);
    res = vmlaq_n_f32(res, c1, vy);
    res = vmlaq_n_f32(res, c2, vz);
    vst1_f32(&dst->x, vget_low_f32(res));
    vst1q_lane_f32(&dst->z, res, 2);
#else
    const f32 vx = src->x, vy = src->y, vz = src->z;
    const f32 x = m[0][0] * vx + m[0][1] * vy + m[0][2] * vz;
    const f32 y = m[1][0] * vx + m[1][1] * vy + m[1][2] * vz;
    const f32 z = m[2][0] * vx + m[2][1] * vy + m[2][2] * vz;
    dst->x = x; dst->y = y; dst->z = z;
#endif
}
static inline void PSMTXMultVecSR(const Mtx m, const Vec* src, Vec* dst) { C_MTXMultVecSR(m, src, dst); }
#else
void C_MTXCopy(const Mtx, Mtx);
void PSMTXCopy(const Mtx, Mtx);
void C_MTXConcat(const Mtx, const Mtx, Mtx);
void PSMTXConcat(const Mtx, const Mtx, Mtx);
void C_MTXMultVec(const Mtx, const Vec*, Vec*);
void PSMTXMultVec(const Mtx, const Vec*, Vec*);
void C_MTXMultVecSR(const Mtx, const Vec*, Vec*);
void PSMTXMultVecSR(const Mtx, const Vec*, Vec*);
#endif
void PSMTXMultVecArraySR(const Mtx, const Vec*, Vec*, u32);

u32 PSMTXInverse(const Mtx, Mtx);

void PSMTXTransApply(const Mtx src, Mtx dst, f32 xT, f32 yT, f32 zT);
void PSMTXScaleApply(const Mtx, Mtx, f32, f32, f32);
void PSMTXScale(Mtx, f32, f32, f32);
void PSMTXRotRad(Mtx m, char axis, f32 rad) ATTRIBUTE_WEAK;
void PSMTXRotAxisRad(Mtx dst, const Vec*, f32);
void PSMTXRotTrig(Mtx, char, f32, f32);

void PSMTXTrans(Mtx m, f32 xT, f32 yT, f32 zT);
void PSMTX44Identity(Mtx44 m);
void PSMTX44Copy(const Mtx44 m, Mtx44 dst);

/* Paired Single Quaternion */
void PSQUATMultiply(const Quaternion*, const Quaternion*, Quaternion*);
void PSMTXQuat(Mtx dst, const Quaternion* quat);
f32 PSQUATDotProduct(const Quaternion*, const Quaternion*);

/* C Quaternion */
void C_QUATMtx(Quaternion* r, const Mtx m);
void C_QUATSlerp(const Quaternion* p, const Quaternion* q, Quaternion* r, f32 t);

/* C Vector */

f32 C_VECMag(const Vec*);

/* Paired Single Vector */
#if defined(TARGET_PC) && !defined(PORT_MTX_DEFINE) && !defined(PORT_MTX_IMPL)
// (port) The smallest helpers inline: their definitions (platform/src/sdk/mtx.c, PORT_MTX_DEFINE) are outside the game's
// link-time optimisation, where a call costs more than the arithmetic. The same operations in the same order.
static inline void PSVECAdd(const Vec* a, const Vec* b, Vec* ab) {
    f32 x = a->x + b->x, y = a->y + b->y, z = a->z + b->z;
    ab->x = x; ab->y = y; ab->z = z;
}
static inline void PSVECSubtract(const Vec* a, const Vec* b, Vec* a_b) {
    f32 x = a->x - b->x, y = a->y - b->y, z = a->z - b->z;
    a_b->x = x; a_b->y = y; a_b->z = z;
}
static inline void PSVECScale(const Vec* src, Vec* dst, f32 scale) {
    f32 x = src->x * scale, y = src->y * scale, z = src->z * scale;
    dst->x = x; dst->y = y; dst->z = z;
}
static inline f32 PSVECDotProduct(const Vec* a, const Vec* b) { return a->x * b->x + a->y * b->y + a->z * b->z; }
static inline void PSVECCrossProduct(const Vec* a, const Vec* b, Vec* axb) {
    f32 x = a->y * b->z - a->z * b->y;
    f32 y = a->z * b->x - a->x * b->z;
    f32 z = a->x * b->y - a->y * b->x;
    axb->x = x; axb->y = y; axb->z = z;
}
static inline f32 PSVECSquareMag(const Vec* v) { return v->x * v->x + v->y * v->y + v->z * v->z; }
static inline f32 PSVECMag(const Vec* v) { return sqrtf(v->x * v->x + v->y * v->y + v->z * v->z); }
static inline f32 PSVECSquareDistance(const Vec* a, const Vec* b) {
    f32 dx = a->x - b->x, dy = a->y - b->y, dz = a->z - b->z;
    return dx * dx + dy * dy + dz * dz;
}
static inline f32 PSVECDistance(const Vec* a, const Vec* b) {
    f32 dx = a->x - b->x, dy = a->y - b->y, dz = a->z - b->z;
    return sqrtf(dx * dx + dy * dy + dz * dz);
}
static inline void PSVECNormalize(const Vec* src, Vec* unit) {
    f32 mag = src->x * src->x + src->y * src->y + src->z * src->z;
    f32 inv = 1.0f / sqrtf(mag);
    f32 x = src->x * inv, y = src->y * inv, z = src->z * inv;
    unit->x = x; unit->y = y; unit->z = z;
}
#else
void PSVECAdd(const Vec*, const Vec*, Vec*);
void PSVECSubtract(const Vec*, const Vec*, Vec*);
void PSVECScale(const Vec*, Vec*, f32);
f32 PSVECDotProduct(const Vec*, const Vec*);
void PSVECCrossProduct(const Vec*, const Vec*, Vec*);
void PSVECNormalize(const Vec*, Vec*);
f32 PSVECSquareMag(const Vec*);
f32 PSVECMag(const Vec*);
f32 PSVECSquareDistance(const Vec*, const Vec*);
f32 PSVECDistance(const Vec*, const Vec*);
#endif

void C_MTXLightPerspective(Mtx m, f32 fovY, f32 aspect, f32 scaleS, f32 scaleT, f32 transS, f32 transT);
void C_MTXLightOrtho(Mtx m, f32 t, f32 b, f32 l, f32 r, f32 scaleS, f32 scaleT, f32 transS, f32 transT);

/* SMG1 uses the paired single versions of matrix / vector operations */
#define VECNormalize PSVECNormalize
#define VECMag PSVECMag

#ifdef __cplusplus
}
#endif

#endif  // MTX_H
