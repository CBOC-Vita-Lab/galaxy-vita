// GXV_DLVCACHE_EXACT: a proof, per static triangle run, that no two of the run's triangles can cover the same sample of the
// picture under a culling draw, so the order of the run's triangles cannot show anywhere (no depth tie, no blend order).
//
// What is proven (all in exact integer arithmetic; the run's vertices must be whole multiples of 2^-k inside s16, the same
// exactness vgx_vtxpack_shift.h finds for GXV_VTXPACK):
//   1. every vertex names the same position matrix (rigid: one affine map takes the whole run to the eye);
//   2. welded by position, the triangles are a closed, consistently wound surface (every directed edge once, its reverse once),
//      no triangle degenerate, one connected piece, and the triangles around each vertex are one cycle (a 2-manifold);
//   3. convex: all vertices lie on the same closed side of every triangle's plane, and at least one lies strictly off it (the
//      body has volume); the triangles in one plane tile its face exactly once (their area equals the area of the hull of the
//      vertices in that plane).
// Then the surface is the boundary of a convex body, each face covered once. A ray from any eye point crosses a convex body's
// boundary at most twice, once where it enters (the faces turned towards the eye) and once where it leaves. A draw with
// back- or front-face culling keeps one of those two sets, so no sample is covered by two kept triangles, whatever the camera,
// the projection or the clipping: neither the depth test nor the blend can see the order. Faces that share an edge never cover
// the same sample (the top-left fill rule), and a draw without culling is not covered by this (EmitStaticRun checks the mode).
// Anything that is not proven (a concave shape, a hole, a seam that is not welded by position, a non-fixed-point coordinate,
// more work than the budget) is simply not proven: the run keeps the list's order.
// Pure function; host-tested by tests/vgx_tiefree.cpp (also against a brute-force coverage count).
#pragma once
#include "vgx_vtxpack_shift.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace vgx {
namespace tiefree {

enum Verdict : uint8_t {
    PROVEN = 0, TOO_BIG, NOT_RIGID, NOT_FIXED, DEGENERATE, NOT_CLOSED, NOT_MANIFOLD, NOT_CONVEX, FACE_COVERAGE, VERDICTS
};

struct Scratch {
    std::vector<int64_t> q;                                  // welded vertices, 3 per id
    std::vector<uint32_t> id, order, tri;                   // vertex -> welded id; sorting; triangles as welded ids (3 per)
    std::vector<uint64_t> dir;                               // directed edges (a << 32 | b), sorted, with the owning triangle in `own`
    std::vector<uint32_t> own, count;
    std::vector<uint32_t> stack;
    std::vector<uint8_t> seen;
    std::vector<std::pair<int64_t, int64_t>> pts, hull;
};

namespace detail {
struct V3 { int64_t x, y, z; };
inline V3 Sub(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 Cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline int64_t Dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline int64_t Cross2(const std::pair<int64_t, int64_t>& o, const std::pair<int64_t, int64_t>& a, const std::pair<int64_t, int64_t>& b) {
    return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
}
// the triangle that owns directed edge (a, b), or ~0u
inline uint32_t Owner(const Scratch& s, uint32_t a, uint32_t b) {
    const uint64_t key = (static_cast<uint64_t>(a) << 32) | b;
    const auto it = std::lower_bound(s.dir.begin(), s.dir.end(), key);
    if (it == s.dir.end() || *it != key) return ~0u;
    return s.own[static_cast<size_t>(it - s.dir.begin())];
}
} // namespace detail

// verts: the run's vertices (stride bytes: x y z w as floats first); idx: its triangles as numbers within the block; nIdx a multiple of 3.
// maxWork: triangles x welded vertices allowed (the convexity test is that many dot products).
inline Verdict Prove(const uint8_t* verts, uint32_t stride, uint32_t nVerts, const uint16_t* idx, uint32_t nIdx, uint32_t maxWork, Scratch& s) {
    using namespace detail;
    const uint32_t nTri = nIdx / 3;
    if (nTri < 4 || nVerts < 4 || nVerts > 4096 || nTri > 8192) return TOO_BIG;
    // 1. rigid, and whole numbers 2^-k
    uint32_t w0;
    std::memcpy(&w0, verts + 12, 4);
    for (uint32_t i = 1; i < nVerts; ++i) {
        uint32_t w;
        std::memcpy(&w, verts + static_cast<size_t>(i) * stride + 12, 4);
        if (w != w0) return NOT_RIGID;
    }
    const int k = vgx_vtxpack::ShiftOf(verts, nVerts, stride, 0, 3, -32768, 32767);
    if (k < 0) return NOT_FIXED;
    s.id.assign(nVerts, 0);
    std::vector<int64_t>& raw = s.q;
    raw.resize(static_cast<size_t>(nVerts) * 3);
    for (uint32_t i = 0; i < nVerts; ++i)
        for (int c = 0; c < 3; ++c) {
            float f;
            std::memcpy(&f, verts + static_cast<size_t>(i) * stride + 4u * c, 4);
            raw[static_cast<size_t>(i) * 3 + c] = static_cast<int64_t>(std::ldexp(static_cast<double>(f), k));
        }
    // 2. weld by position
    s.order.resize(nVerts);
    for (uint32_t i = 0; i < nVerts; ++i) s.order[i] = i;
    const auto lessPos = [&](uint32_t a, uint32_t b) {
        for (int c = 0; c < 3; ++c) {
            const int64_t x = raw[static_cast<size_t>(a) * 3 + c], y = raw[static_cast<size_t>(b) * 3 + c];
            if (x != y) return x < y;
        }
        return false;
    };
    std::sort(s.order.begin(), s.order.end(), lessPos);
    uint32_t nId = 0;
    std::vector<int64_t> pos; // welded positions
    pos.reserve(nVerts * 3);
    for (uint32_t i = 0; i < nVerts; ++i) {
        if (i && !lessPos(s.order[i - 1], s.order[i])) { s.id[s.order[i]] = nId - 1; continue; }
        s.id[s.order[i]] = nId++;
        for (int c = 0; c < 3; ++c) pos.push_back(raw[static_cast<size_t>(s.order[i]) * 3 + c]);
    }
    if (static_cast<uint64_t>(nTri) * nId > maxWork) return TOO_BIG;
    const auto P = [&](uint32_t i) { return V3{pos[i * 3ull], pos[i * 3ull + 1], pos[i * 3ull + 2]}; };
    // triangles as welded ids; none degenerate (a repeated id, or no area)
    s.tri.resize(static_cast<size_t>(nTri) * 3);
    for (uint32_t t = 0; t < nTri; ++t) {
        for (int c = 0; c < 3; ++c) {
            if (idx[t * 3 + c] >= nVerts) return DEGENERATE;
            s.tri[t * 3ull + c] = s.id[idx[t * 3 + c]];
        }
        const uint32_t a = s.tri[t * 3ull], b = s.tri[t * 3ull + 1], c = s.tri[t * 3ull + 2];
        if (a == b || b == c || a == c) return DEGENERATE;
        const V3 n = Cross(Sub(P(b), P(a)), Sub(P(c), P(a)));
        if (!n.x && !n.y && !n.z) return DEGENERATE;
    }
    // directed edges: each once, with its reverse once
    std::vector<std::pair<uint64_t, uint32_t>> edges;
    edges.reserve(static_cast<size_t>(nTri) * 3);
    for (uint32_t t = 0; t < nTri; ++t)
        for (int c = 0; c < 3; ++c)
            edges.emplace_back((static_cast<uint64_t>(s.tri[t * 3ull + c]) << 32) | s.tri[t * 3ull + (c + 1) % 3], t);
    std::sort(edges.begin(), edges.end());
    s.dir.resize(edges.size());
    s.own.resize(edges.size());
    for (size_t i = 0; i < edges.size(); ++i) {
        s.dir[i] = edges[i].first;
        s.own[i] = edges[i].second;
        if (i && s.dir[i] == s.dir[i - 1]) return NOT_CLOSED;
    }
    for (size_t i = 0; i < s.dir.size(); ++i) {
        const uint32_t a = static_cast<uint32_t>(s.dir[i] >> 32), b = static_cast<uint32_t>(s.dir[i]);
        if (Owner(s, b, a) == ~0u) return NOT_CLOSED;
    }
    // one cycle of triangles round every vertex, and one connected piece
    s.count.assign(nId, 0);
    for (uint32_t t = 0; t < nTri; ++t)
        for (int c = 0; c < 3; ++c) ++s.count[s.tri[t * 3ull + c]];
    std::vector<uint8_t> vdone(nId, 0);
    for (uint32_t t = 0; t < nTri; ++t)
        for (int c = 0; c < 3; ++c) {
            const uint32_t v = s.tri[t * 3ull + c];
            if (vdone[v]) continue;
            vdone[v] = 1;
            // round v: triangle (v, a, b) -> across edge b -> v is the triangle owning v -> b
            uint32_t cur = t, steps = 0;
            do {
                uint32_t pa = 0, pb = 0;
                for (int d = 0; d < 3; ++d)
                    if (s.tri[cur * 3ull + d] == v) { pa = s.tri[cur * 3ull + (d + 1) % 3]; pb = s.tri[cur * 3ull + (d + 2) % 3]; }
                (void)pa;
                cur = Owner(s, v, pb);
                if (cur == ~0u) return NOT_MANIFOLD;
                ++steps;
            } while (cur != t && steps <= s.count[v]);
            if (cur != t || steps != s.count[v]) return NOT_MANIFOLD;
        }
    s.seen.assign(nTri, 0);
    s.stack.clear();
    s.stack.push_back(0);
    s.seen[0] = 1;
    uint32_t reached = 1;
    while (!s.stack.empty()) {
        const uint32_t t = s.stack.back();
        s.stack.pop_back();
        for (int c = 0; c < 3; ++c) {
            const uint32_t n = Owner(s, s.tri[t * 3ull + (c + 1) % 3], s.tri[t * 3ull + c]);
            if (n != ~0u && !s.seen[n]) { s.seen[n] = 1; ++reached; s.stack.push_back(n); }
        }
    }
    if (reached != nTri) return NOT_MANIFOLD;
    // 3. convex: one closed side of every face plane, a vertex strictly off it, and each plane's face tiled once
    int side = 0; // +1: every dot <= 0 (outward winding), -1: every dot >= 0
    for (uint32_t t = 0; t < nTri; ++t) {
        const V3 a = P(s.tri[t * 3ull]), b = P(s.tri[t * 3ull + 1]), c = P(s.tri[t * 3ull + 2]);
        const V3 n = Cross(Sub(b, a), Sub(c, a));
        bool neg = false, posv = false;
        for (uint32_t v = 0; v < nId; ++v) {
            const int64_t d = Dot(n, Sub(P(v), a));
            if (d < 0) neg = true;
            else if (d > 0) posv = true;
        }
        if (neg == posv) return NOT_CONVEX; // both sides (concave), or none (flat)
        const int sd = neg ? 1 : -1;
        if (side && sd != side) return NOT_CONVEX;
        side = sd;
    }
    for (uint32_t t = 0; t < nTri; ++t) {
        const V3 a = P(s.tri[t * 3ull]), b = P(s.tri[t * 3ull + 1]), c = P(s.tri[t * 3ull + 2]);
        const V3 n = Cross(Sub(b, a), Sub(c, a));
        const auto inPlane = [&](uint32_t v) { return Dot(n, Sub(P(v), a)) == 0; };
        // only the first triangle of a plane does the plane's work
        bool first = true;
        int64_t area2 = 0;
        const int axis = std::llabs(n.x) >= std::llabs(n.y) && std::llabs(n.x) >= std::llabs(n.z) ? 0 : (std::llabs(n.y) >= std::llabs(n.z) ? 1 : 2);
        const auto proj = [&](uint32_t v) {
            const V3 p = P(v);
            return axis == 0 ? std::make_pair(p.y, p.z) : axis == 1 ? std::make_pair(p.z, p.x) : std::make_pair(p.x, p.y);
        };
        for (uint32_t u = 0; u < nTri; ++u) {
            const uint32_t x = s.tri[u * 3ull], y = s.tri[u * 3ull + 1], z = s.tri[u * 3ull + 2];
            if (!inPlane(x) || !inPlane(y) || !inPlane(z)) continue;
            if (u < t) { first = false; break; }
            area2 += std::llabs(Cross2(proj(x), proj(y), proj(z)));
        }
        if (!first) continue;
        s.pts.clear();
        for (uint32_t v = 0; v < nId; ++v)
            if (inPlane(v)) s.pts.push_back(proj(v));
        std::sort(s.pts.begin(), s.pts.end());
        s.pts.erase(std::unique(s.pts.begin(), s.pts.end()), s.pts.end());
        // hull area (monotone chain)
        const size_t m = s.pts.size();
        s.hull.assign(2 * m + 2, {0, 0});
        size_t h = 0;
        for (size_t i = 0; i < m; ++i) {
            while (h >= 2 && Cross2(s.hull[h - 2], s.hull[h - 1], s.pts[i]) <= 0) --h;
            s.hull[h++] = s.pts[i];
        }
        for (size_t i = m - 1, lo = h + 1; i-- > 0;) {
            while (h >= lo && Cross2(s.hull[h - 2], s.hull[h - 1], s.pts[i]) <= 0) --h;
            s.hull[h++] = s.pts[i];
        }
        int64_t hull2 = 0;
        for (size_t i = 1; i + 1 < h; ++i) hull2 += std::llabs(Cross2(s.hull[0], s.hull[i], s.hull[i + 1]));
        if (area2 != hull2) return FACE_COVERAGE;
    }
    return PROVEN;
}

inline const char* Name(Verdict v) {
    static const char* const n[VERDICTS] = {"proven", "too big", "not rigid", "not fixed point", "degenerate", "not closed", "not manifold", "not convex", "face coverage"};
    return n[v];
}

} // namespace tiefree
} // namespace vgx
