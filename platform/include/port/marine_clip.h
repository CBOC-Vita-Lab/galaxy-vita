#pragma once

#include "port/ptcl_cull.h"

namespace port::marine {

// The same sixteen billboards repeat throughout the underwater grid.
// Translating the cell adds one constant to each clip-plane distance.
// Keep minima over all four corners, not just the particle centre.
class Grid {
    using F = fpb::Active;
    struct Planes {
        float z, left, right, bottom, top;
        void include(const Planes& p) {
            z = F::Min(z, p.z);
            left = F::Min(left, p.left);
            right = F::Min(right, p.right);
            bottom = F::Min(bottom, p.bottom);
            top = F::Min(top, p.top);
        }
        bool outside(const Planes& t, bool sides, float margin) const {
            return F::Gt(z + t.z, margin) || (sides &&
                (F::Gt(left + t.left, margin) || F::Gt(right + t.right, margin) ||
                 F::Gt(bottom + t.bottom, margin) || F::Gt(top + t.top, margin)));
        }
    };
    ptclcull::ClipNow clip;
    Planes quads[16], whole;
    float basis[3][3], radius;

    Planes project(float x, float y, float z) const {
        const float cx = clip.p[0]*x + clip.p[1]*z;
        const float cy = clip.p[2]*y + clip.p[3]*z;
        const float u = clip.kx*z, v = clip.ky*z;
        return {z, u-cx, u+cx, v-cy, v+cy};
    }

public:
    using Corners = float[16][4][3];
    bool prepare(const ptclcull::ClipNow& c, const float (*m)[4], const Corners& v) {
        if (c.ortho || !(c.pSum < 1e6f) || !(c.kx <= 2) || !(c.ky <= 2)) return false;
        clip = c;
        radius = 0;
        for (int r = 0; r < 3; ++r) {
            for (int k = 0; k < 3; ++k) {
                if (!(std::fabs(m[r][k]) < 1e6f)) return false;
                basis[r][k] = m[r][k];
            }
        }
        for (unsigned i = 0; i < 16; ++i) {
            for (unsigned j = 0; j < 4; ++j) {
                const auto& p = v[i][j];
                for (float x : p) if (!(std::fabs(x) < 1e8f)) return false;
                float eye[3];
                for (int r = 0; r < 3; ++r) {
                    const float x = basis[r][0]*p[0], y = basis[r][1]*p[1], z = basis[r][2]*p[2];
                    eye[r] = x + y + z;
                    radius = F::Max(radius, std::fabs(x) + std::fabs(y) + std::fabs(z));
                }
                const Planes d = project(eye[0], eye[1], eye[2]);
                if (j) quads[i].include(d);
                else quads[i] = d;
            }
            if (i) whole.include(quads[i]);
            else whole = quads[i];
        }
        return true;
    }

    // Return only proven rejects. A changed basis or a borderline quad
    // goes through the original per-vertex front-end test.
    uint32_t hidden(const float (*m)[4], uint32_t active) const {
        active &= 0xffffu;
        for (int r = 0; r < 3; ++r)
            if (std::memcmp(m[r], basis[r], sizeof basis[r]) || !(std::fabs(m[r][3]) < 1e8f)) return 0;
        const float x = m[0][3], y = m[1][3], z = m[2][3];
        const Planes t = project(x, y, z);
        // h bounds the sum of absolute products + translation on every
        // row. HpRigidOutside's erow <= h, a <= h*pSum. Its exact margin
        // is therefore <= (4e-4*h+2e-6)*pSum + 1e-6 before rounding.
        // Leave >4x headroom for splitting off the translation, rounding
        // (<32 float operations, kx/ky <= 2) and small inputs.
        const float h = radius + F::Max(std::fabs(x), F::Max(std::fabs(y), std::fabs(z)));
        const float margin = 0.002f * (h + 1.0f) * clip.pSum;
        if (whole.outside(t, clip.sides, margin)) return active;
        uint32_t rejected = 0;
        for (unsigned bits = active; bits; bits &= bits - 1) {
            const unsigned i = __builtin_ctz(bits);
            if (quads[i].outside(t, clip.sides, margin)) rejected |= 1u << i;
        }
        return rejected;
    }
};

} // namespace port::marine
