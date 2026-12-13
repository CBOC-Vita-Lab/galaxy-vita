#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vgx_vtxpack {

inline bool FracBits(uint32_t u, int& f) {
    if (u == 0) { f = 0; return true; }
    const uint32_t e = (u >> 23) & 0xFFu;
    if (e == 0 || e == 0xFFu) return false;
    const uint32_t m = (u & 0x7FFFFFu) | 0x800000u;
    f = 150 - static_cast<int>(e) - __builtin_ctz(m);
    if (f < 0) f = 0;
    return true;
}

// Finite normal magnitudes are ordered by their unsigned bits. Check the
// two extremes against the asymmetric signed range at the final exact shift.
// Positions, normals and UVs all use at most signed 16-bit bounds.
inline int ShiftOf(const uint8_t* v, uint32_t n, uint32_t stride, uint32_t off, int comps, int lo, int hi) {
    int minK = 0;
    uint32_t maximum[2] = {};
    const float limits[2] = {static_cast<float>(hi), static_cast<float>(-lo)};
    uint32_t bound[2];
    std::memcpy(bound, limits, sizeof bound);
    for (uint32_t i = 0; i < n; ++i) {
        for (int c = 0; c < comps; ++c) {
            uint32_t u;
            std::memcpy(&u, v + static_cast<std::size_t>(i) * stride + off + 4u * c, 4);
            int f;
            if (!FracBits(u, f) || f > 30) return -1;
            if (f > minK) minK = f;
            const unsigned sign = u >> 31;
            const uint32_t mag = u & 0x7fffffffu;
            if (mag > maximum[sign]) maximum[sign] = mag;
        }
    }
    const uint32_t shift = static_cast<uint32_t>(minK) << 23;
    return (maximum[0] && maximum[0] + shift > bound[0]) ||
           (maximum[1] && maximum[1] + shift > bound[1]) ? -1 : minK;
}

} // namespace vgx_vtxpack
