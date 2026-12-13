#pragma once

#include <cstdint>
#include <cstring>

namespace vgx::oceangrid {
// Internal DrawJob kind only. Not a FIFO opcode or a display-list format.
constexpr uint8_t kPrim = 1;
constexpr unsigned kSide = 25, kVerts = 50, kMaxRows = kSide - 1;
constexpr unsigned kStride = 52, kPacket = 3 + 24 * kVerts;
constexpr unsigned kIndices = 3 * (kVerts - 2);
constexpr unsigned kCapacity = (kMaxRows + 1) * kSide;

inline uint32_t Indices(uint32_t count, uint32_t base, uint16_t* out) {
    if (count % kSide || count < 3 * kSide || count > kCapacity) return 0;
    const unsigned rows = count / kSide - 1;
    if (out) {
        for (unsigned r = 0; r < rows; ++r) {
            for (unsigned y = 0; y < kSide - 1; ++y) {
                const unsigned lo = base + r * kSide + y, hi = lo + kSide;
                *out++ = hi; *out++ = lo; *out++ = hi + 1;
                *out++ = hi + 1; *out++ = lo; *out++ = lo + 1;
            }
        }
    }
    return rows * kIndices;
}

// GXV_OCEAN_MESH: the game's OceanBowl sends its surface as one grid (port/ocean_mesh.h): `cols` columns of `side` points, column
// after column, in an ordinary GX_TRIANGLESTRIP packet whose UV indices follow a fixed pattern (below). Internal DrawJob tags
// for a grid narrower than kSide or of two columns only: kMeshPrim + side (0x42..0x59). Not FIFO opcodes. The triangles and their order are those of
// the strips the grid stands for (Indices above, with `side` in place of kSide).
constexpr uint8_t kMeshPrim = 0x40;
constexpr bool IsMesh(uint8_t prim) { return prim >= kMeshPrim + 2 && prim <= kMeshPrim + kSide; }
inline uint32_t MeshIndices(unsigned side, uint32_t count, uint32_t base, uint16_t* out) {
    if (side < 2 || count % side || count < 2 * side || count > kCapacity) return 0;
    const unsigned rows = count / side - 1;
    if (out) {
        for (unsigned r = 0; r < rows; ++r) {
            for (unsigned y = 0; y < side - 1; ++y) {
                const unsigned lo = base + r * side + y, hi = lo + side;
                *out++ = hi; *out++ = lo; *out++ = hi + 1;
                *out++ = hi + 1; *out++ = lo; *out++ = lo + 1;
            }
        }
    }
    return rows * (side - 1) * 6;
}
// The pattern: with B the UV index of the first strip's first vertex, column 0 holds that strip's odd vertices (B + 2j + 1) and
// column k >= 1 the even vertices of strip k - 1 (B + (k - 1) * kVerts + 2j). The second vertex of an ordinary strip has the
// first one's index + 1, of a grid + 2: one compare tells them apart. Returns the grid's side (0: not a grid) after checking
// every vertex; `step` is the packet's bytes a vertex, the index pair(s) at byte 16.
inline unsigned MeshSide(const uint8_t* src, uint32_t count, unsigned step, unsigned maps, uint32_t* base) {
    const auto pair = [](const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; };
    const auto idx = [&](uint32_t i) { return pair(src + i * step + 16) >> 16; };
    if (count < 4 || count > kCapacity) return 0;
    const uint32_t first = idx(0);
    if (!(first & 1u) || idx(1) != first + 2) return 0;
    unsigned side = 2;
    while (side < kSide && side < count && idx(side) == first + 2 * side) ++side;
    if (count % side || count < 2 * side) return 0;
    const uint32_t b = first - 1;
    uint32_t bad = 0;
    for (uint32_t k = 0, i = 0; k < count / side; ++k) {
        for (uint32_t j = 0; j < side; ++j, ++i) {
            const uint32_t want = (k ? b + (k - 1) * kVerts + 2 * j : b + 2 * j + 1) * 0x10001u;
            const uint8_t* v = src + i * step + 16;
            bad |= pair(v) ^ want;
            if (maps == 4) bad |= pair(v + 4) ^ want;
        }
    }
    if (bad || b + (count / side - 2) * kVerts + 2 * (side - 1) > 0xFFFFu) return 0;
    *base = b;
    return side;
}

// The caller has already bounded the first GX command. Do not inspect a
// partial successor or step across a register write or segment boundary.
template<unsigned Maps = 4>
inline unsigned Scan(const uint8_t* first, size_t avail, unsigned limit = kMaxRows) {
    constexpr unsigned packet = 3 + (16 + Maps * 2) * kVerts;
    unsigned rows = 0;
    while (rows < kMaxRows && rows < limit && avail >= packet) {
        if (first[0] != 0x98 || first[1] != 0 || first[2] != kVerts) break;
        ++rows;
        first += packet;
        avail -= packet;
    }
    return rows;
}

// Both strips have passed LinearStripSources. Compare direct position and
// RGBA, then each referenced UV, not the numeric indices in the stream.
template<unsigned Maps = 4>
inline bool SameSeam(const uint8_t* prev, const uint8_t* next, const uint8_t* const* uv0, const uint8_t* const* uv1) {
    constexpr unsigned step = 16 + Maps * 2;
    for (unsigned i = 0; i < kVerts; i += 2) {
        if (std::memcmp(prev + i*step, next + (i+1)*step, 16)) return false;
        for (unsigned m = 0; m < Maps; ++m)
            if (std::memcmp(uv0[m] + i*8, uv1[m] + (i+1)*8, 8)) return false;
    }
    return true;
}
} // namespace vgx::oceangrid
