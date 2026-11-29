#pragma once

#include <cmath>

namespace port::bright {

constexpr float kDefaultStartOffset = 10.0f;
constexpr float kDefaultEndMargin = 10.0f;
// 20,000 units covers every planet/map collider between camera and sun while cutting KCL octree walk volume >60% vs 50,000.
constexpr float kDefaultMaxLength = 20000.0f;

struct RaySegment {
    float sx, sy, sz;
    float dx, dy, dz;
    bool valid;
};

// Build a finite ray segment from camera toward target, pulled back from both endpoints
// (startOffset from camera so camera-adjacent geometry doesn't self-hit; endMargin from target
// so a local BrightObj inside a fixture doesn't self-occlude) and clamped to maxLength.
inline RaySegment MakeOcclusionRay(float camX, float camY, float camZ,
                                   float tgtX, float tgtY, float tgtZ,
                                   float startOffset = kDefaultStartOffset,
                                   float endMargin = kDefaultEndMargin,
                                   float maxLength = kDefaultMaxLength) {
    RaySegment out{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false};
    if (!std::isfinite(camX) || !std::isfinite(camY) || !std::isfinite(camZ) ||
        !std::isfinite(tgtX) || !std::isfinite(tgtY) || !std::isfinite(tgtZ) ||
        !std::isfinite(startOffset) || !std::isfinite(endMargin) || !std::isfinite(maxLength)) {
        return out;
    }
    if (startOffset < 0.0f || endMargin < 0.0f || maxLength <= 0.0f) {
        return out;
    }
    const float vx = tgtX - camX;
    const float vy = tgtY - camY;
    const float vz = tgtZ - camZ;
    const float distSq = vx * vx + vy * vy + vz * vz;
    if (!std::isfinite(distSq) || distSq <= 1e-6f) {
        return out;
    }
    const float dist = std::sqrt(distSq);
    if (dist <= startOffset + endMargin + 1e-3f) {
        return out;
    }
    const float invDist = 1.0f / dist;
    const float ux = vx * invDist;
    const float uy = vy * invDist;
    const float uz = vz * invDist;
    float len = dist - startOffset - endMargin;
    if (len > maxLength) {
        len = maxLength;
    }
    out.sx = camX + ux * startOffset;
    out.sy = camY + uy * startOffset;
    out.sz = camZ + uz * startOffset;
    out.dx = ux * len;
    out.dy = uy * len;
    out.dz = uz * len;
    out.valid = true;
    return out;
}

// Exact opposite segment (end -> start) so one-sided KCL surfaces (KCHitArrow backface culling)
// still occlude sunlight when viewed from underneath overhangs, roofs, or single-sided terrain.
inline RaySegment MakeReverseOcclusionRay(const RaySegment& fwd) {
    RaySegment rev{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false};
    if (!fwd.valid) {
        return rev;
    }
    rev.sx = fwd.sx + fwd.dx;
    rev.sy = fwd.sy + fwd.dy;
    rev.sz = fwd.sz + fwd.dz;
    rev.dx = -fwd.dx;
    rev.dy = -fwd.dy;
    rev.dz = -fwd.dz;
    rev.valid = true;
    return rev;
}

// Coarse-to-fine 5-point fast-path decision (center + 4 cardinal outer ring points).
// When all 5 coarse samples project on screen and agree unanimously (all occluded or all visible),
// the remaining 12 interior/diagonal samples can be skipped safely (>70% ray reduction outdoors).
enum class CoarseVerdict : int {
    Refine = 0,
    AllOccluded = 1,
    AllVisible = 2,
};

inline CoarseVerdict DecideCoarseSamples(unsigned onScreenCount, unsigned visibleCount, unsigned coarseTotal = 5u) {
    if (onScreenCount == coarseTotal) {
        if (visibleCount == 0u) return CoarseVerdict::AllOccluded;
        if (visibleCount == coarseTotal) return CoarseVerdict::AllVisible;
    }
    return CoarseVerdict::Refine;
}

}  // namespace port::bright
