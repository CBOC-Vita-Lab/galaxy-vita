// GXV_HALO_CLIP (port/halo_clip.h, #56): a light of a wide radius that is drawn only while its host's clipping sphere touches the view. A camera turns once round at several places;
// with the game's 1500 units the light vanishes while it is still in the picture, with the sphere that holds both it never does. The view volume is ClippingJudge's (near 500, 45 degrees, 16:9).
#include "port/halo_clip.h"

#include <cstdio>
#include <initializer_list>

struct V { float x, y, z; };
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static bool touches(V eye, float yaw, V c, float r) {
    const V f = {std::sin(yaw), 0, std::cos(yaw)}, s = {std::cos(yaw), 0, -std::sin(yaw)}, d = {c.x - eye.x, c.y - eye.y, c.z - eye.z};
    const float th = std::tan(0.3926991f), tw = th * 16.0f / 9.0f, z = dot(d, f), x = dot(d, s), y = d.y;
    if (z < -r + 500.0f) return false;
    const float nh = 1.0f / std::sqrt(1 + th * th), nw = 1.0f / std::sqrt(1 + tw * tw);
    return std::fabs(x) * nw - z * tw * nw < r && std::fabs(y) * nh - z * th * nh < r;
}

int main() {
    const V host = {15000, -6300, 7500}, halo = {15064.593f, -7917.67f, 7541.112f};  // (the halo's place is the game's own; Rosalina's is made up)
    const float h[3] = {host.x, host.y, host.z}, l[3] = {halo.x, halo.y, halo.z};
    int bad = 0;
    for (float haloRadius : {2500.0f, 4000.0f}) {
        const float wide = port::HaloClipRadius(1500.0f, h, l, haloRadius, 200.0f);
        int seen = 0, lostOld = 0, lostNew = 0, popsOld = 0;
        for (float dist : {3000.0f, 4500.0f, 6000.0f, 9000.0f}) {
            bool was = true;
            for (int i = 0; i < 720; ++i) {
                const float yaw = i * 0.0087266f;
                const V eye = {host.x, host.y - 800.0f, host.z - dist};
                if (!touches(eye, yaw, halo, haloRadius)) { was = false; continue; }
                ++seen;
                const bool drawnOld = touches(eye, yaw, host, 1500.0f);
                lostOld += !drawnOld;
                popsOld += drawnOld != was;
                was = drawnOld;
                lostNew += !touches(eye, yaw, host, wide);
            }
        }
        std::printf("light of %.0f units: in the picture at %d camera angles; not drawn at %d of them with the game's sphere (%d times on or off in view), %d with a sphere of %.0f\n", haloRadius, seen,
                    lostOld, popsOld, lostNew, wide);
        bad += lostOld == 0 || lostNew != 0;
    }
    bad += port::HaloClipRadius(1500.0f, h, l, 0.0f, 200.0f) != 1500.0f || port::HaloClipRadius(1500.0f, h, h, 300.0f, 200.0f) != 1500.0f;  // (not measured; a small light: as the game)
    std::printf(bad ? "FAIL\n" : "PASS\n");
    return bad != 0;
}
