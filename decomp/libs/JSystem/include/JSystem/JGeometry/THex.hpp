#pragma once

#include "JSystem/JGeometry/TPartition3.hpp"

#if defined(TARGET_PC) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace JGeometry {
    template < typename T >
    class THexahedron3 {
    public:
        THexahedron3() {
        }

        bool mayIntersectBall3(const TVec3f& rVec, f32 a2) const;

        TPartition3< f32 > mPlanes[0x6];  // 0x0
    };

    template < typename T >
    bool THexahedron3< T >::mayIntersectBall3(const TVec3f& rVec, f32 a2) const {
        f32 neg = -a2;
#if defined(TARGET_PC) && defined(__ARM_NEON)
        static_assert(sizeof(TPartition3< f32 >) == 16, "TPartition3<f32> must be 4 contiguous floats");
        const float32x4x4_t p = vld4q_f32(&mPlanes[0].mNormal.x);
        float32x4_t dist = vmulq_n_f32(p.val[0], rVec.x);
        dist = vmlaq_n_f32(dist, p.val[1], rVec.y);
        dist = vmlaq_n_f32(dist, p.val[2], rVec.z);
        dist = vsubq_f32(dist, p.val[3]);
        const uint64x2_t lt = vreinterpretq_u64_u32(vcltq_f32(dist, vdupq_n_f32(neg)));
        if ((vgetq_lane_u64(lt, 0) | vgetq_lane_u64(lt, 1)) != 0) {
            return false;
        }
        if (mPlanes[4].mNormal.dot(rVec) - mPlanes[4].mDot < neg) {
            return false;
        }
        if (mPlanes[5].mNormal.dot(rVec) - mPlanes[5].mDot < neg) {
            return false;
        }
        return true;
#else
        const TPartition3< f32 >* end = mPlanes + 6;
        const TPartition3< f32 >* cur = mPlanes;

        while (cur < end) {
            if (cur->mNormal.dot(rVec) - cur->mDot < neg) {
                return false;
            }

            cur++;
        }

        return true;
#endif
    }
};  // namespace JGeometry

typedef JGeometry::THexahedron3< f32 > THex3f;
