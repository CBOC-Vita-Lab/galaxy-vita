#pragma once

#include "vgx_state.h"
#include <algorithm>

namespace vgx {

// A guarded list rejects the entire decode if any element is unreadable.
// With unsigned strides that makes the largest index sufficient for each
// array. The lowest index is still needed for generation and hash coverage.
struct DlRanges4 {
    static bool Eligible(const Plan& plan) {
        if (!plan.valid || plan.n != 4 || plan.streamSize != 8) return false;
        for (int i = 0; i < 4; ++i) {
            const AttrPlan& a = plan.a[i];
            if (a.attr < 9 || a.attr > 20 || a.mode != 3 || a.srcOff != i * 2 || a.srcSize != 2 ||
                !a.elemSize || (a.attr == 10 && a.cnt == 2) || (i && plan.a[i - 1].attr >= a.attr)) return false;
        }
        return true;
    }

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(VGX_NO_NEON)
    uint16x4_t lo = vdup_n_u16(65535), hi = vdup_n_u16(0);
    void Add(const uint8_t* src, uint32_t count) {
        for (uint32_t i = 0; i < count; ++i, src += 8) {
            const uint16x4_t v = vreinterpret_u16_u8(vrev16_u8(vld1_u8(src)));
            lo = vmin_u16(lo, v);
            hi = vmax_u16(hi, v);
        }
    }
#else
    uint16_t lo[4] = {65535, 65535, 65535, 65535}, hi[4] = {};
    void Add(const uint8_t* src, uint32_t count) {
        for (uint32_t i = 0; i < count; ++i, src += 8)
            for (int j = 0; j < 4; ++j) {
                const uint16_t v = be16(src + 2 * j);
                lo[j] = std::min(lo[j], v);
                hi[j] = std::max(hi[j], v);
            }
    }
#endif

    bool Finish(const Plan& plan, const ArrayRef* arrays, ArraySpans& spans) const {
        for (int j = 0; j < 4; ++j) {
            const AttrPlan& a = plan.a[j];
            const ArrayRef& ar = arrays[a.attr];
            const uint64_t end = static_cast<uint64_t>(hi[j]) * ar.stride + a.elemSize;
            if (!ar.data || end > ar.size) return false;
            spans.mask |= 1u << a.attr;
            spans.lo[a.attr - 9] = lo[j] * ar.stride;
            spans.hi[a.attr - 9] = static_cast<uint32_t>(end);
        }
        return true;
    }
};

} // namespace vgx
