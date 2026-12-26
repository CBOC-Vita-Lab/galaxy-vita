// GXV_WATERPLANT_BATCH (decomp Game/Map/WaterPlant.cpp): a bed of sea grass sent as one GX_QUADS primitive instead of one 8-vertex strip a plant,
// without the plants that are certainly outside the picture. 91 plants a picture on average in Beach Bowl (tools/pgo/smg.profdata.gz), each a
// primitive of its own for the front end (state check, layout, CPU transform, a job for the finishing thread).
//   GXV_WATERPLANT_BATCH=0  the strips, as before;  =1 (default) the batches
// Same picture: a plant is four parallel, equally wide rungs, so each of its three strip pieces is a flat parallelogram; it is sent as the quad whose two
// triangles are the strip's own two (the same diagonal), with the same positions and texture-coordinate indices, plants and pieces in the same order. Culling is
// off and two triangles of one flat piece share no pixel, so their order inside a piece shows nothing. A plant left out is one whose bounding sphere is
// outside the pyramid of the projection that is loaded, widened by 15 % (port/view_cone.h).
// Pure parts here (tests/plant_batch.cpp, tools/test_plant_batch.sh).
#pragma once

#include "port/gx_fifo.h"
#include "port/view_cone.h"

#include <math.h>
#include <stdint.h>

namespace port::plantbatch {

constexpr unsigned kPieces = 3, kVerts = kPieces * 4, kBytes = kVerts * 13;  // (three floats and an 8-bit index a vertex)
constexpr unsigned kMaxPlants = 32;                                          // a primitive: 384 vertices, 4,992 bytes

// The strip's vertices, from the tip (0, 1) down to the ground (6, 7): rung r's left end is 2r, its right end 2r + 1.
// Piece p, the strip's triangles (2p, 2p+1, 2p+2) and (2p+1, 2p+3, 2p+2). A quad (a, b, c, d) is drawn as (a, b, c) and (a, c, d).
constexpr uint8_t kOrder[kVerts] = {1, 3, 2, 0, 3, 5, 4, 2, 5, 7, 6, 4};

struct Rungs {
    float c[4][3];  // centres, tip first
    float dx, dz;   // half the width along the camera's right (the strip's drawOffsetX / Z)
};

inline void Corner(const Rungs& r, unsigned v, float out[3]) {
    const float* c = r.c[v >> 1];
    out[0] = (v & 1u) ? c[0] + r.dx : c[0] - r.dx;
    out[1] = c[1];
    out[2] = (v & 1u) ? c[2] + r.dz : c[2] - r.dz;
}
inline uint8_t* Write(uint8_t* dst, const Rungs& r) {
    for (unsigned i = 0; i < kVerts; ++i) {
        float p[3];
        Corner(r, kOrder[i], p);
        dst = __PortGXPut_f32(dst, p[0]);
        dst = __PortGXPut_f32(dst, p[1]);
        dst = __PortGXPut_f32(dst, p[2]);
        dst = __PortGXPut_u8(dst, kOrder[i]);
    }
    return dst;
}

// The view pyramid from the loaded projection (GXGetProjectionv: type, x scale, x offset, y scale, y offset). Not a plain perspective one: no cone (nothing is cut).
inline void ConeFromProjection(viewcone::Cone* c, const float view[3][4], const float proj[7]) {
    c->ok = false;
    if (proj[0] != 0.0f || !(proj[1] > 0.05f) || !(proj[3] > 0.05f) || !(fabsf(proj[2]) < 0.02f) || !(fabsf(proj[4]) < 0.02f)) {
        return;
    }
    viewcone::Make(c, view, atanf(1.0f / proj[3]) * (360.0f / 3.14159265f), proj[3] / proj[1]);
}
// All of the plant is within this sphere around its middle.
inline bool Outside(const viewcone::Cone& cone, const Rungs& r, float halfWidth) {
    float m[3], rad = 0.0f;
    for (int k = 0; k < 3; ++k) m[k] = 0.5f * (r.c[0][k] + r.c[3][k]);
    for (int i = 0; i < 4; ++i) {
        const float x = r.c[i][0] - m[0], y = r.c[i][1] - m[1], z = r.c[i][2] - m[2];
        const float d = x * x + y * y + z * z;
        if (!(d <= rad)) rad = d;
    }
    return viewcone::Outside(cone, m[0], m[1], m[2], sqrtf(rad) + fabsf(halfWidth) + 1.0f);
}

}  // namespace port::plantbatch
