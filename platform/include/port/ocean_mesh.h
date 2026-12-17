// GXV_OCEAN_MESH / GXV_OCEAN_VIS: OceanBowl's surface sent as one grid instead of 24 strips (decomp Game/Map/OceanBowl.cpp and
// OceanBowlBloomDrawer.cpp call Mesh<>::Submit after their material; the vgx front end's side: vgx_state.cpp OceanMeshT, the packet's
// form: vgx_ocean_grid.h MeshSide).
//
// The 24 strips of a pass name 1,200 vertices for 625 wave points: every inner column of points is sent twice, as the even vertices of
// one strip and the odd ones of the next, with equal positions, colours and UV array entries (the arrays hold each seam's numbers twice).
// The grid sends each point once, column after column, in one ordinary GX_TRIANGLESTRIP packet whose UV indices name the same array
// entries the strips name (so the arrays and the vertex descriptor stay as the material set them): 15,003 bytes in place of 28,872, one
// GXBegin in place of 24. The front end knows the packet by its index pattern, decodes each point once and draws the strips' triangles
// in the strips' order: the vertices' bytes and the triangle list are those of the 24 strips, the material is the one just loaded.
//   GXV_OCEAN_MESH=0  the strips, as before
//   GXV_OCEAN_MESH=1  the grid
//   GXV_OCEAN_MESH=2  the strips, and every pass checks what the grid relies on (the seams' UV entries) and counts differences
// The original strips are sent whenever anything else may read the stream or the picture is made another way: a GX capture, a display
// list being recorded, the particle gathering (__PortGXReplayOk), a lockstep session, GXV_OVERSCAN / GXV_J3DNATIVE / GXV_PIPE25 /
// GXV_DRAWPIPE / GXV_FE_PARALLEL / GXV_FE_TWOCORE, the zero-alpha trim (GXV_OCEAN_ZERO), GXV_OCEAN_PACK=2, GXV_FIFO_BATCH=0, no room in
// the FIFO for the whole packet even after a publish (the staging buffer's end), or seams whose UV entries are not equal.
//
// GXV_OCEAN_VIS (with the grid only): columns and rows of the grid that no pixel can come from are not sent.
//   A strip between two neighbouring lines of points is left out only when all of its points are beyond one and the same plane of the
//   clip volume by more than the float error bound: the front end's own test of a rigid draw (ptcl_cull.h HpRigidOutside, the kernel of
//   GXV_DYNCULL and of the particle and marine-snow culls; its GXV_DYN_EARLY order: the ends and the middle first, so a strip on the
//   screen is kept after a point or three), on the positions that are sent (the wave displacement is in them), through the
//   view matrix the material loaded and the projection, viewport and scissor of the pass being drawn (the capture, bloom and underwater
//   passes each ask for themselves). Every triangle of such a strip is outside that plane: it has no pixel. Only whole lines are cut
//   from the grid's four edges (first to last strip with something possibly visible, in both directions), so what is sent is a grid.
//   GXV_OCEAN_VIS=0  off; 1 on; 2 the test runs and is counted, everything is sent.
//   Nothing possibly visible at all: the strips are sent as before (the front end drops them itself).
//   A grid's strips must stay longer than the front end's CPU-transform limit where the full strips are (GXV_SOFTXFORM below 50): the
//   cut keeps at least limit / 2 + 1 points a column then.
// Memory: one static snapshot of the points (625 x 16 bytes = 10,000 bytes) shared by the surface, underwater and bloom passes of a
// picture; nothing allocated.
#pragma once

#include "port/diagnostics.h"
#include "port/gx_fifo.h"
#include "port/hot_knob.h"
#include "port/lockstep.h"
#include "port/ptcl_cull.h"
#include "port/soft_limit.h"

extern "C" int __PortGXReplayOk(void) __attribute__((weak));

namespace port::ocean {

inline int MeshEnvInt(const char* name, int fallback) {
    const char* v = std::getenv(name);
    return v && *v ? std::atoi(v) : fallback;
}
inline int MeshMode() {
    return PORT_HOT_KNOB(int, [] {
        const int mode = MeshEnvInt("GXV_OCEAN_MESH", 0);
        if (mode != 1 && mode != 2) return 0;
        for (const char* name : {"GXV_OVERSCAN", "GXV_J3DNATIVE", "GXV_PIPE25", "GXV_DRAWPIPE", "GXV_FE_PARALLEL", "GXV_FE_TWOCORE", "GXV_OCEAN_ZERO"})
            if (MeshEnvInt(name, 0) != 0) return 0;
        if (MeshEnvInt("GXV_OCEAN_PACK", 0) == 2) return 0;
        return mode;
    }());
}
inline int VisMode() {
    return PORT_HOT_KNOB(int, [] {
        const int mode = MeshEnvInt("GXV_OCEAN_VIS", 0);
        return mode == 1 || mode == 2 ? mode : 0;
    }());
}
// The fewest points a column of a cut grid may have (see above).
inline unsigned MeshMinSide() {
    return PORT_HOT_KNOB(unsigned, [] {
        const unsigned limit = FrontSoftLimit();
        return limit < 50 ? limit / 2u + 1u : 2u;
    }());
}

constexpr unsigned kMeshSide = 25, kMeshPoints = kMeshSide * kMeshSide;

// The points of the bowl whose passes are being drawn: column c (the bowl's getPoint(c, y)) at [c * 25 + y].
struct MeshPoint {
    float x, y, z;
    uint32_t color; // 0xffffff00 | alpha: the bytes GXColor4u8(255, 255, 255, alpha) sends
};
struct MeshSnapshot {
    MeshPoint p[kMeshPoints];
    const void* owner = nullptr;   // the bowl the points are of; nullptr: none
    const void* seamsOf = nullptr; // the bowl whose seams were compared (once: the arrays are made once, at init)
    bool seamsEqual = false;
};
inline MeshSnapshot gMeshSnapshot{}; // (constant-initialised: no guard)
inline MeshSnapshot& Snapshot() { return gMeshSnapshot; }
// The bowl's points changed (movement, a deferred update) or the bowl is new: the next pass copies them again.
inline void MeshInvalidate(const void* bowl, bool isNew = false) {
    MeshSnapshot& s = Snapshot();
    if (s.owner == bowl) s.owner = nullptr;
    if (isNew && s.seamsOf == bowl) s.seamsOf = nullptr;
}

struct MeshRange {
    unsigned c0 = 0, c1 = kMeshSide - 1; // first and last column of points sent
    unsigned y0 = 0, y1 = kMeshSide - 1; // first and last point of each column
    unsigned cols() const { return c1 - c0 + 1; }
    unsigned side() const { return y1 - y0 + 1; }
};

struct MeshStats {
    unsigned passes = 0, grids = 0, strips = 0, noRoom = 0, published = 0, elementWise = 0, points = 0, cut = 0, hidden = 0, seamChecks = 0, seamDiffer = 0;
};
template <bool Bloom> inline MeshStats gMeshStats{};

// Whether the UV arrays hold the same numbers for both vertices of every seam point: strip c - 1's even vertex 2y and strip c's odd
// vertex 2y + 1 (c = 1..23). `maps` arrays of two floats a vertex, 50 vertices a strip.
inline bool MeshSeamsEqual(const float* const* arrays, unsigned maps) {
    for (unsigned m = 0; m < maps; ++m) {
        const float* a = arrays[m];
        if (!a) return false;
        for (unsigned c = 1; c < kMeshSide - 1; ++c)
            for (unsigned y = 0; y < kMeshSide; ++y)
                if (std::memcmp(a + ((c - 1) * 50 + 2 * y) * 2, a + (c * 50 + 2 * y + 1) * 2, 8) != 0) return false;
    }
    return true;
}

// The part of the grid that may be seen (false: nothing may). `view`: the position matrix the material loaded.
inline bool MeshVisible(const MeshSnapshot& s, const ptclcull::ClipNow& clip, const float (*view)[4], unsigned minSide, MeshRange& r, unsigned* tested) {
    const float* const rows[3] = {view[0], view[1], view[2]};
    // Strip c: the columns c and c + 1 of points (50 points, 16 bytes apart in the snapshot).
    const auto stripOut = [&](unsigned c) {
        ++*tested;
        return ptclcull::HpRigidOutside<true>(clip, rows, reinterpret_cast<const uint8_t*>(&s.p[c * kMeshSide]), 2 * kMeshSide, sizeof(MeshPoint));
    };
    unsigned a = 0, b = kMeshSide - 2;
    while (a <= b && stripOut(a)) ++a;
    if (a > b) return false;
    while (b > a && stripOut(b)) --b;
    // Band y: the points y and y + 1 of every column.
    const auto bandOut = [&](unsigned y) {
        float pts[2 * kMeshSide][3];
        for (unsigned c = 0; c < kMeshSide; ++c) {
            std::memcpy(pts[2 * c], &s.p[c * kMeshSide + y], 12);
            std::memcpy(pts[2 * c + 1], &s.p[c * kMeshSide + y + 1], 12);
        }
        ++*tested;
        return ptclcull::HpRigidOutside<true>(clip, rows, reinterpret_cast<const uint8_t*>(pts), 2 * kMeshSide, 12);
    };
    unsigned lo = 0, hi = kMeshSide - 2;
    while (lo <= hi && bandOut(lo)) ++lo;
    if (lo > hi) return false;
    while (hi > lo && bandOut(hi)) --hi;
    r.c0 = a;
    r.c1 = b + 1;
    r.y0 = lo;
    r.y1 = hi + 1;
    // (keep the columns long enough: grow the cut back towards the edges)
    while (r.side() < minSide) {
        if (r.y0 > 0) --r.y0;
        if (r.side() < minSide && r.y1 < kMeshSide - 1) ++r.y1;
    }
    return true;
}

template <bool Bloom>
struct Mesh {
    static constexpr unsigned kStep = Bloom ? 20 : 24;

    static inline uint8_t* Vertex(uint8_t* dst, const MeshPoint& p, uint32_t index) {
        dst = __PortGXPut_f32(dst, p.x);
        dst = __PortGXPut_f32(dst, p.y);
        dst = __PortGXPut_f32(dst, p.z);
        dst = __PortGXPut_u32(dst, p.color);
        const uint32_t pair = index * 0x10001u;
        dst = __PortGXPut_u32(dst, pair);
        if constexpr (!Bloom) dst = __PortGXPut_u32(dst, pair);
        return dst;
    }
    // The UV index of the grid's point (column k of the range, point j): see vgx_ocean_grid.h MeshSide.
    // (`first`: the index of the arrays' first entry; the game's arrays start at 0)
    static inline uint32_t Index(const MeshRange& r, unsigned k, unsigned j, uint32_t first = 0) {
        const uint32_t base = first + r.c0 * 50u + 2u * r.y0;
        return k ? base + (k - 1) * 50u + 2u * j : base + 2u * j + 1u;
    }
    static uint8_t* Write(uint8_t* dst, const MeshSnapshot& s, const MeshRange& r, uint32_t first = 0) {
        const unsigned cols = r.cols(), side = r.side();
        for (unsigned k = 0; k < cols; ++k) {
            const MeshPoint* p = &s.p[(r.c0 + k) * kMeshSide + r.y0];
            for (unsigned j = 0; j < side; ++j) dst = Vertex(dst, p[j], Index(r, k, j, first));
        }
        return dst;
    }

    template <class Bowl>
    static void Copy(MeshSnapshot& s, const Bowl& bowl) {
        MeshPoint* o = s.p;
        for (unsigned c = 0; c < kMeshSide; ++c) {
            for (unsigned y = 0; y < kMeshSide; ++y, ++o) {
                const auto& pt = *bowl.getPoint(c, y);
                o->x = pt.mVertexPosition.x;
                o->y = pt.mVertexPosition.y;
                o->z = pt.mVertexPosition.z;
                o->color = 0xffffff00u | pt.mAlpha;
            }
        }
        s.owner = &bowl;
    }

    static MeshStats& Stats() { return gMeshStats<Bloom>; }
    static __attribute__((noinline, cold)) void Report(int mode) {
#if PORT_LOGGING
        const MeshStats& st = Stats();
        port_log_summary("ocean-mesh: GXV_OCEAN_MESH=%d GXV_OCEAN_VIS=%d %s: %u passes, %u grids, %u as strips (%u no room), %u early publishes, %u element-wise, "
                         "%u points sent of %u, %u passes cut, %u wholly hidden, seams %u checked %u differ",
                         mode, VisMode(), Bloom ? "bloom" : "surface", st.passes, st.grids, st.strips, st.noRoom, st.published, st.elementWise, st.points,
                         st.grids * kMeshPoints, st.cut, st.hidden, st.seamChecks, st.seamDiffer);
#else
        (void)mode;
#endif
    }

    // After the pass's material. true: the whole pass was sent as a grid (the caller sends nothing more); false: the caller sends
    // its strips. `view`: the position matrix the material loaded (the camera's view matrix).
    template <class Bowl, class Begin, class Send, class End, class Clip>
    static bool SubmitWith(const Bowl& bowl, const float (*view)[4], Begin&& begin, Send&& send, End&& end, Clip&& clipNow) {
        const int mode = MeshMode();
        if (!mode) return false;
        MeshStats& st = Stats();
        MeshSnapshot& s = Snapshot();
        const bool report = (st.passes++ % 512) == 0;
        const float* const arrays[4] = {bowl.mVtxTex0Array, bowl.mVtxTex1Array, bowl.mVtxTex2Array, bowl.mVtxTex3Array};
        if (mode == 2 || s.seamsOf != &bowl) {
            s.seamsEqual = MeshSeamsEqual(arrays, 4);
            s.seamsOf = &bowl;
            ++st.seamChecks;
            if (!s.seamsEqual) ++st.seamDiffer;
        }
        bool sent = false;
        if (mode == 1 && s.seamsEqual && !__PortGXFx && !lockstep::On() && __PortGXReplayOk && __PortGXReplayOk()) {
            if (s.owner != &bowl) Copy(s, bowl);
            MeshRange r;
            bool visible = true;
            const int vis = VisMode();
            if (vis) {
                ptclcull::ClipNow clip;
                if (clipNow(clip)) {
                    unsigned tested = 0;
                    MeshRange cut;
                    visible = MeshVisible(s, clip, view, MeshMinSide(), cut, &tested);
                    if (!visible) {
                        ++st.hidden;
                        visible = vis == 2;
                    } else if (cut.cols() != kMeshSide || cut.side() != kMeshSide) {
                        ++st.cut;
                        if (vis == 1) r = cut;
                    }
                }
            }
            if (visible) {
                const unsigned n = r.cols() * r.side(), bytes = n * kStep;
                uint8_t* dst;
                // (room for the packet and for what GXBegin sends in front of it: the pending state, a flush strip)
                // The stream is published to the front end every 32 KiB; a packet that would cross the next step asks for the
                // step now, between two commands (what a writer does when it reaches the step: the bytes and their order are
                // the same, the front end is told of them a little earlier).
                if (__PortGXFifoBatch && !__PortGXFifoRoom(&dst, bytes + 2048)) {
                    if (__PortGXFifoReserve) __PortGXFifoReserve(bytes + 2048);
                    else __PortGXFifoOverflow();
                    ++st.published;
                }
                if (__PortGXFifoRoom(&dst, bytes + 2048)) {
                    begin(n);
                    if (__PortGXFifoRoom(&dst, bytes)) {
                        __PortGXFifoCommit(Write(dst, s, r));
                    } else { // (the state took the room: the same bytes through the GX library's writers)
                        ++st.elementWise;
                        for (unsigned k = 0; k < r.cols(); ++k)
                            for (unsigned j = 0; j < r.side(); ++j) send(s.p[(r.c0 + k) * kMeshSide + r.y0 + j], Index(r, k, j));
                    }
                    end();
                    ++st.grids;
                    st.points += n;
                    sent = true;
                } else {
                    ++st.noRoom;
                }
            }
        }
        if (!sent) ++st.strips;
        if (report || (mode == 2 && !s.seamsEqual)) Report(mode);
        return sent;
    }
};
} // namespace port::ocean

// The game's side (needs the GX library's headers: included by OceanBowl.cpp and OceanBowlBloomDrawer.cpp after them).
#if defined(PORT_OCEAN_MESH_GX)
namespace port::ocean {
template <bool Bloom, class Bowl>
inline bool MeshSubmit(const Bowl& bowl, const float (*view)[4]) {
    return Mesh<Bloom>::SubmitWith(
        bowl, view, [](unsigned n) { GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, static_cast<u16>(n)); },
        [](const MeshPoint& p, uint32_t index) {
            GXPosition3f32(p.x, p.y, p.z);
            GXColor4u8(255, 255, 255, static_cast<u8>(p.color));
            GXTexCoord2s16(static_cast<s16>(index), static_cast<s16>(index));
            if (!Bloom) GXTexCoord2s16(static_cast<s16>(index), static_cast<s16>(index));
        },
        [] { GXEnd(); },
        [](ptclcull::ClipNow& clip) {
            f32 proj[7], vp[6];
            u32 sc[4];
            GXGetProjectionv(proj);
            GXGetViewportv(vp);
            GXGetScissor(&sc[0], &sc[1], &sc[2], &sc[3]);
            const uint32_t scis[4] = {sc[0], sc[1], sc[2], sc[3]};
            return ptclcull::ClipFromGx(clip, proj, vp, scis);
        });
}
} // namespace port::ocean
#endif
