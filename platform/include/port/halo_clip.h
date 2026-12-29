// GXV_HALO_CLIP (rosa325, #56 "glow / light on the wall at the first meeting"). Rosalina's light at the Gateway tower (DomeHalo, RosettaDemoHeavensDoor.cpp) is a PartsModel: it has no
// clipping of its own, it is drawn while its host is. The host is clipped by a sphere of 1500 units, the halo is larger and stands at a place of its own, so when the camera turns (the
// right stick, a feature of this port) until those 1500 units leave the picture, the light still in it goes out at once, and comes back the same way.
// The host's sphere, about its own position, that holds both. Host test: tests/halo_clip_test.cpp.
#pragma once
#include <math.h>

namespace port {
// base: the game's own radius. host / halo: positions; haloRadius: the halo model's extent from its position; fixed: how far from the host the halo sits once it follows her.
inline float HaloClipRadius(float base, const float host[3], const float halo[3], float haloRadius, float fixed) {
    const float x = halo[0] - host[0], y = halo[1] - host[1], z = halo[2] - host[2];
    float d = sqrtf(x * x + y * y + z * z);
    if (!(d > fixed)) d = fixed;
    const float r = d + haloRadius;
    if (!(haloRadius > 0.0f) || !(r > base)) return base;  // (also a halo that could not be measured)
    return r < 100000.0f ? r : 100000.0f;
}
}  // namespace port
