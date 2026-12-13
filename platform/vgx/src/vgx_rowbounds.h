#pragma once

#include "vgx_state.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace vgx {
// Build model-space boxes while each segment is still hot from decode.
// No one can read a list until Build finishes, so calculate the spheres
// once for the entire list rather than after every strip.
class RowBounds {
    static RowBox Empty(uint32_t row) {
        return {{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}, row, {}, 0};
    }
    static void Include(RowBox& b, const float* q) {
        for (int a = 0; a < 3; ++a) {
            b.mn[a] = std::min(b.mn[a], q[a]);
            b.mx[a] = std::max(b.mx[a], q[a]);
        }
    }
    static void Complete(RowBox& b) {
        float d2 = 0;
        for (int a = 0; a < 3; ++a) {
            b.c[a] = (b.mn[a] + b.mx[a]) * 0.5f;
            d2 += (b.mx[a] - b.mn[a]) * (b.mx[a] - b.mn[a]);
        }
        b.r = 0.5f * std::sqrt(d2);
    }
    std::vector<RowBox>& out;
    bool rigid;
    bool any = false;
    RowBox whole = Empty(0);
    size_t last = 0;

public:
    RowBounds(std::vector<RowBox>& boxes, bool noMatrixIndex) : out(boxes), rigid(noMatrixIndex) {
        out.clear();
    }
    void Add(const uint8_t* verts, uint32_t count, uint32_t stride) {
        if (!count) return;
        any = true;
        if (rigid) {
            // No PNMTXIDX attribute: the decoder always emits row zero.
            // The aggregate and sole row have identical extrema.
            for (uint32_t i = 0; i < count; ++i, verts += stride) {
                float q[3];
                std::memcpy(q, verts, sizeof q);
                Include(whole, q);
            }
            return;
        }
        if (out.empty()) out.push_back(whole);
        for (uint32_t i = 0; i < count; ++i, verts += stride) {
            float q[4];
            std::memcpy(q, verts, sizeof q);
            const uint32_t row = q[3] > 0.0f ? static_cast<uint32_t>(q[3] + 0.5f) : 0u;
            if (!last || out[last].row != row) {
                last = 1;
                while (last < out.size() && out[last].row != row) ++last;
                if (last == out.size()) out.push_back(Empty(row));
            }
            Include(whole, q);
            Include(out[last], q);
        }
    }
    void Finish() {
        if (!any) return;
        Complete(whole);
        if (rigid) out.assign(2, whole);
        else if (!out.empty()) {
            out[0] = whole;
            for (size_t i = 1; i < out.size(); ++i) Complete(out[i]);
        }
    }
};
} // namespace vgx
