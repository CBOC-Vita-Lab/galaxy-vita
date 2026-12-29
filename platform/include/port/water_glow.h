// GXV_WATER_GLOW (decomp Game/Screen/ImageEffectLocalUtil.cpp portBloomReuse, BloomEffect.cpp): the glow under water (Beach Bowl, Sea Slide: WaterAreaHolder::mUseBloom) and the
// half rate PETARI_BLOOM_HALFRATE. Its source is the surface seen from below, over a large part of the picture and bright: added again one picture late it trails the camera (#60).
//   0  as 3.2.4: the previous picture's glow, where it was, on every 2nd picture unless the camera turns more than 1 degree a game turn (its travel is not looked at)
//   1  the glow is made in every picture
//   2  (default) at 60 pictures a second in Beach Bowl every 2nd picture adds the previous glow, moved with the camera: every point of it lies on the water's surface or, below the
//      horizon, far away, so where the last camera saw it is known from the two view matrices and the surface (WaterInfo) alone. Drawn as a grid of points whose texture coordinates
//      carry that move: the program of the glow's quad, no new shader. Everywhere else as 1: at an even 30 (the waves and what stands before the surface have moved on for two turns,
//      and the picture has the time), at Sea Slide (its waves run along the ring three times as fast), after a cut or too large a move.
// Pure parts (tests/water_glow_test.cpp). View matrices as the game's: world to view, the camera looks along -z, y up.
#pragma once

#include <cmath>

namespace port::waterglow {
constexpr int kCols = 12, kRows = 8;      // cells (a strip of a row has 26 points: under the renderer's limit for transforming on the CPU, as the quad is)
constexpr float kMaxMove = 0.2f;          // of the picture, at any point of the grid
constexpr float kMinDepth = 60.0f;        // units: nearer to the surface than this counts as this

struct Grid {
    float uv[kRows + 1][kCols + 1][2];    // where the point (column / kCols, row / kRows) of this picture was in the last one (0..1, v down)
    float most = 0.0f;                    // the largest move
};
// now / made: this picture's view and the one the glow was made with; surface, normal: a point of the water's surface near the camera and its upward normal.
inline bool Make(const float now[3][4], const float made[3][4], const float surface[3], const float normal[3], float fovyDeg, float aspect, Grid& g) {
    if (!(fovyDeg > 5.0f && fovyDeg < 120.0f && aspect > 0.1f)) return false;
    const float ty = std::tan(fovyDeg * 0.5f * 3.14159265f / 180.0f), tx = ty * aspect;
    float eye[3], back[3];  // this camera's place in the world, and in the last camera's space
    for (int i = 0; i < 3; ++i) eye[i] = -(now[0][i] * now[0][3] + now[1][i] * now[1][3] + now[2][i] * now[2][3]);
    for (int i = 0; i < 3; ++i) back[i] = made[i][0] * eye[0] + made[i][1] * eye[1] + made[i][2] * eye[2] + made[i][3];
    float depth = (surface[0] - eye[0]) * normal[0] + (surface[1] - eye[1]) * normal[1] + (surface[2] - eye[2]) * normal[2];
    if (!(depth > kMinDepth)) depth = kMinDepth;
    g.most = 0.0f;
    for (int r = 0; r <= kRows; ++r)
        for (int c = 0; c <= kCols; ++c) {
            const float u = static_cast<float>(c) / kCols, v = static_cast<float>(r) / kRows;
            const float ray[3] = {(2.0f * u - 1.0f) * tx, (1.0f - 2.0f * v) * ty, -1.0f};
            float dir[3], q[3];
            for (int i = 0; i < 3; ++i) dir[i] = now[0][i] * ray[0] + now[1][i] * ray[1] + now[2][i] * ray[2];
            // the point is at eye + dir / k; k = 0: at infinity (the ray does not meet the surface)
            float k = (dir[0] * normal[0] + dir[1] * normal[1] + dir[2] * normal[2]) / depth;
            if (!(k > 0.0f)) k = 0.0f;
            for (int i = 0; i < 3; ++i) q[i] = made[i][0] * dir[0] + made[i][1] * dir[1] + made[i][2] * dir[2] + back[i] * k;
            if (!(q[2] < -0.05f)) return false;
            g.uv[r][c][0] = 0.5f + 0.5f * (q[0] / -q[2]) / tx;
            g.uv[r][c][1] = 0.5f - 0.5f * (q[1] / -q[2]) / ty;
            const float du = std::fabs(g.uv[r][c][0] - u), dv = std::fabs(g.uv[r][c][1] - v);
            if (!(du <= kMaxMove && dv <= kMaxMove)) return false;  // (also when a number is not finite)
            g.most = std::fmax(g.most, std::fmax(du, dv));
        }
    return true;
}
}  // namespace port::waterglow
