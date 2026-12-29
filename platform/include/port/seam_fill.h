// GXV_SEAM_FILL (rosa325, #56): the thin dark line down Rosalina's dress. Pure part (no game types), host test tests/seam_fill_test.cpp; glue in Game/NPC/Rosetta.cpp.
// WHAT THE STILL SHOWS: four pixels in one column of the skirt's front, 32-35 % up, each half skirt and half the red ring BEHIND her (one of the two MSAA samples).
// WHAT THE DATA SAYS (emulator, 28 Dec): the High model's dress has no open edge and no corner between two matrices. A closed surface whose triangles are all wound the same way
// shows a front face along every line of sight that meets it, in any pose, so such a mesh cannot let the ring through. Left: a triangle wound the wrong way round (culled: `flip`),
// the Middle or Low model (not looked at then), a part the port does not draw, or a mark in the texture that only looks like the ring.
// WHAT THIS DOES: the opaque dress draws its back faces too. They lie behind the front, so the picture is the same but where the front has a hole: there the skirt's own inner side
// shows. That closes every kind of hole and does nothing to a texture. No shader, texture or vertex changes: two bits of the material's GEN_MODE word.
// Left alone: a part with a lining on its own corners (the same triangles facing the other way, or the same edges in four triangles), because both would be drawn at one depth.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace port {
namespace seamfill {

struct Corner { float p[3]; uint16_t mtx; };  // in the model's pose now (rigid and weighted vertices are stored in different spaces), and the matrix that put it there
struct Tri { Corner c[3]; uint16_t shape; };
struct Report {
    uint32_t tris = 0, edges = 0;
    uint32_t twins = 0;    // triangles that are there again, facing the other way
    uint32_t layered = 0;  // edges of four triangles or more: two surfaces on the same corners, cut into triangles differently
    uint32_t open = 0;    // edges only one triangle has: a rim, or a seam whose sides do not share their corners
    uint32_t flip = 0;    // edges whose triangles do not run it in opposite directions: one of them is wound the wrong way round, and is culled when seen from outside
    uint32_t near = 0;    // open and flip edges whose middle is 28 to 40 % up the model (the still's line: 32-35 %)
    uint32_t split = 0;   // edges whose two triangles are moved by different matrices: the ends agree up to rounding only
    float gap = 0.0f;     // the largest distance between two corners taken as one point
    float lo = 0.0f, hi = 0.0f;  // the part's extent along the model's up axis, 0 the model's lowest point, 1 its highest
};

// Triangles of a GX list (strips, fans, triangles), as three vertex pointers each. false: it holds something else.
template <class F>
inline bool Triangles(const uint8_t* dl, uint32_t size, uint32_t stride, F f) {
    const uint8_t* q = dl;
    const uint8_t* const end = dl + size;
    while (q < end) {
        const uint8_t op = static_cast<uint8_t>(*q & 0xF8);
        if (*q == 0) { ++q; continue; }
        if ((op != 0x90 && op != 0x98 && op != 0xA0) || end - q < 3) return false;
        const uint32_t n = (static_cast<uint32_t>(q[1]) << 8) | q[2];
        q += 3;
        if (static_cast<uint32_t>(end - q) < n * stride) return false;
        const auto v = [&](uint32_t i) { return q + i * stride; };
        if (op == 0x90) for (uint32_t i = 0; i + 2 < n; i += 3) f(v(i), v(i + 1), v(i + 2));
        else if (op == 0xA0) for (uint32_t i = 1; i + 1 < n; ++i) f(v(0), v(i), v(i + 1));
        else for (uint32_t i = 0; i + 2 < n; ++i) { if (i & 1) f(v(i + 1), v(i), v(i + 2)); else f(v(i), v(i + 1), v(i + 2)); }
        q += n * stride;
    }
    return true;
}

// Fills rep[0 .. shapes) from the model's triangles. V<T>: a std::vector-like container. eps: corners this close are one point.
template <template <class> class V>
inline void Analyse(const V<Tri>& tris, const float up[3], int shapes, float eps, Report* rep) {
    struct Point { float p[3]; int32_t next; };
    struct Edge { uint32_t a, b; uint16_t ma, mb, shape, last; uint8_t count, split, up; int32_t next; };
    struct Face { uint32_t v[3]; uint16_t shape; uint8_t odd; int32_t next; };
    uint32_t buckets = 64;
    while (buckets < tris.size() * 2) buckets *= 2;
    const auto hash = [&](uint32_t x, uint32_t y, uint32_t z) {
        uint32_t h = x * 0x9E3779B1u;
        h = (h ^ (h >> 15) ^ y) * 0x85EBCA77u;
        h = (h ^ (h >> 13) ^ z) * 0xC2B2AE3Du;
        return (h ^ (h >> 16)) & (buckets - 1);
    };
    V<int32_t> ph(buckets, -1), eh(buckets, -1), fh(buckets, -1);
    V<Point> points;
    V<Edge> edges;
    V<Face> faces;
    points.reserve(tris.size());
    edges.reserve(tris.size() * 2);
    faces.reserve(tris.size());
    const float cell = eps * 4.0f;
    const auto weld = [&](const float* p, float* gap) -> uint32_t {
        int32_t at[3][2];
        for (int i = 0; i < 3; ++i) {
            at[i][0] = static_cast<int32_t>(floorf((p[i] - eps) / cell));
            at[i][1] = static_cast<int32_t>(floorf((p[i] + eps) / cell));
        }
        for (int x = 0; x < 2; ++x)
            for (int y = 0; y < 2; ++y)
                for (int z = 0; z < 2; ++z) {
                    if ((x && at[0][0] == at[0][1]) || (y && at[1][0] == at[1][1]) || (z && at[2][0] == at[2][1])) continue;
                    for (int32_t k = ph[hash(at[0][x], at[1][y], at[2][z])]; k >= 0; k = points[k].next) {
                        const float dx = points[k].p[0] - p[0], dy = points[k].p[1] - p[1], dz = points[k].p[2] - p[2];
                        const float d2 = dx * dx + dy * dy + dz * dz;
                        if (d2 > eps * eps) continue;
                        const float d = sqrtf(d2);
                        if (d > *gap) *gap = d;
                        return static_cast<uint32_t>(k);
                    }
                }
        const uint32_t h = hash(static_cast<int32_t>(floorf(p[0] / cell)), static_cast<int32_t>(floorf(p[1] / cell)), static_cast<int32_t>(floorf(p[2] / cell)));
        points.push_back(Point{{p[0], p[1], p[2]}, ph[h]});
        ph[h] = static_cast<int32_t>(points.size() - 1);
        return static_cast<uint32_t>(points.size() - 1);
    };
    float lo = 1e30f, hi = -1e30f;
    for (int s = 0; s < shapes; ++s) { rep[s] = Report(); rep[s].lo = 1e30f; rep[s].hi = -1e30f; }
    for (size_t t = 0; t < tris.size(); ++t) {
        const Tri& tr = tris[t];
        if (tr.shape >= shapes) continue;
        Report& r = rep[tr.shape];
        uint32_t id[3];
        for (int i = 0; i < 3; ++i) {
            id[i] = weld(tr.c[i].p, &r.gap);
            const float h = tr.c[i].p[0] * up[0] + tr.c[i].p[1] * up[1] + tr.c[i].p[2] * up[2];
            if (h < r.lo) r.lo = h;
            if (h > r.hi) r.hi = h;
            if (h < lo) lo = h;
            if (h > hi) hi = h;
        }
        if (id[0] == id[1] || id[1] == id[2] || id[0] == id[2]) continue;  // (a strip's joint)
        ++r.tris;
        uint32_t v[3] = {id[0], id[1], id[2]};
        uint8_t odd = 0;
        if (v[0] > v[1]) { const uint32_t x = v[0]; v[0] = v[1]; v[1] = x; odd ^= 1; }
        if (v[1] > v[2]) { const uint32_t x = v[1]; v[1] = v[2]; v[2] = x; odd ^= 1; }
        if (v[0] > v[1]) { const uint32_t x = v[0]; v[0] = v[1]; v[1] = x; odd ^= 1; }
        const uint32_t fb = hash(v[0], v[1], v[2]);
        for (int32_t k = fh[fb]; k >= 0; k = faces[k].next)
            if (faces[k].v[0] == v[0] && faces[k].v[1] == v[1] && faces[k].v[2] == v[2] && faces[k].odd != odd) { ++r.twins; ++rep[faces[k].shape].twins; }
        faces.push_back(Face{{v[0], v[1], v[2]}, tr.shape, odd, fh[fb]});
        fh[fb] = static_cast<int32_t>(faces.size() - 1);
        for (int i = 0; i < 3; ++i) {
            uint32_t a = id[i], b = id[(i + 1) % 3];
            uint16_t ma = tr.c[i].mtx, mb = tr.c[(i + 1) % 3].mtx;
            const uint8_t dir = a < b ? 1 : 0;
            if (a > b) { const uint32_t x = a; a = b; b = x; const uint16_t m = ma; ma = mb; mb = m; }
            const uint32_t eb = hash(a, b, 0x5EA3u);
            int32_t k = eh[eb];
            while (k >= 0 && (edges[k].a != a || edges[k].b != b)) k = edges[k].next;
            if (k < 0) {
                edges.push_back(Edge{a, b, ma, mb, tr.shape, tr.shape, 1, 0, dir, eh[eb]});
                eh[eb] = static_cast<int32_t>(edges.size() - 1);
            } else {
                if (edges[k].count < 255) { ++edges[k].count; edges[k].up = static_cast<uint8_t>(edges[k].up + dir); }
                if (tr.shape != edges[k].shape) edges[k].last = tr.shape;
                if (edges[k].ma != ma || edges[k].mb != mb) edges[k].split = 1;
            }
        }
    }
    const float span = hi > lo ? hi - lo : 1.0f;
    for (size_t k = 0; k < edges.size(); ++k) {
        const Edge& ed = edges[k];
        ++rep[ed.shape].edges;
        if (ed.last != ed.shape) ++rep[ed.last].edges;
        const bool flip = ed.count > 1 && ed.up * 2 != ed.count;
        if (ed.count == 1) ++rep[ed.shape].open;
        if (flip) ++rep[ed.shape].flip;
        if (ed.count == 1 || flip) {
            float h = -lo;
            for (int i = 0; i < 3; ++i) h += 0.5f * (points[ed.a].p[i] + points[ed.b].p[i]) * up[i];
            if (h >= 0.28f * span && h <= 0.40f * span) ++rep[ed.shape].near;
        }
        if (ed.split) ++rep[ed.shape].split;
        if (ed.count >= 4) { ++rep[ed.shape].layered; if (ed.last != ed.shape) ++rep[ed.last].layered; }
    }
    for (int s = 0; s < shapes; ++s) {
        rep[s].lo = rep[s].tris ? (rep[s].lo - lo) / span : 1.0f;
        rep[s].hi = rep[s].tris ? (rep[s].hi - lo) / span : 0.0f;
    }
}

// Nothing on its own corners facing the other way (a trim sewn on makes a few edges of three or four triangles). The part itself is chosen by its material's name.
inline bool Take(const Report& r) { return r.tris != 0 && r.twins == 0 && r.layered * 10 <= r.edges; }

// The GEN_MODE word of a material's list (BP commands 0x61, XF 0x10, CP 0x08): where its three value bytes start, 0 when there is none or the list is not understood.
inline uint32_t GenModeAt(const uint8_t* dl, uint32_t size) {
    uint32_t found = 0;
    bool cullMasked = false;  // (the mask command before it lets the cull bits through)
    for (uint32_t i = 0; i < size;) {
        const uint8_t op = dl[i];
        if (op == 0) { ++i; continue; }
        if (op == 0x61) {
            if (size - i < 5) return 0;
            if (dl[i + 1] == 0xFE) cullMasked = (dl[i + 3] & 0xC0) == 0xC0;
            else {
                if (dl[i + 1] == 0x00 && cullMasked) found = i + 2;
                cullMasked = false;
            }
            i += 5;
        } else if (op == 0x10) {
            if (size - i < 5) return 0;
            const uint32_t n = 5 + 4 * (((static_cast<uint32_t>(dl[i + 1]) << 8) | dl[i + 2]) + 1);
            if (size - i < n) return 0;
            i += n;
        } else if (op == 0x08) {
            if (size - i < 6) return 0;
            i += 6;
        } else if ((op & 0xE0) == 0x20) {  // (an indexed XF load)
            if (size - i < 5) return 0;
            i += 5;
        } else return 0;
    }
    return found;
}
// Back faces culled (GX_CULL_BACK is 1 in the register) -> none culled. false: another cull mode, nothing written.
inline bool DrawBothSides(uint8_t* genMode) {
    if ((genMode[1] >> 6) != 1) return false;
    genMode[1] = static_cast<uint8_t>(genMode[1] & 0x3F);
    return true;
}

}  // namespace seamfill
}  // namespace port
