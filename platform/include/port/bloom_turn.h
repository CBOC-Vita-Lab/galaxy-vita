// GXV_BLOOM_TURN (beachgpu; decomp Game/Screen/ImageEffectLocalUtil.cpp portBloomReuse, BloomEffectSimple.cpp): 0 as before (the code's default), 1 on.
// PETARI_BLOOM_HALFRATE adds the previous picture's glow on every second picture, but not while the camera turns more than 1 degree a game turn: then the glow is made in
// every picture (one break of the render scene and two texture scenes). Console tours of 3.2.3 at Beach Bowl: the simple bloom's chain ran in 60-83 % of the pictures, not in 50 %.
// With the switch the previous glow is also used up to 2 degrees a turn, moved by HALF of what the camera's turn moves a far point:
//   a far point (sky, horizon) moved by the whole turn T, Mario (the camera goes round him) by about 0; moved by T/2 the glow is at most T/2 off for everything
//   between the two. T is at most 2 degrees a turn, so that is at most the 1 degree a turn which the rule before already accepts without moving the glow.
// Pure parts (tests/bloom_turn_test.cpp). View matrices as the game's: world to view, the camera looks along -z, y up.
#pragma once

#include <cmath>

namespace port::bloomturn {
constexpr float kDeg = 3.14159265f / 180.0f;
constexpr float kMaxTurn = 2.0f * kDeg;  // a game turn
constexpr float kMaxRoll = 1.0f * kDeg;  // a game turn: a move cannot follow a roll

struct Shift {
    bool ok = false;
    float du = 0.0f, dv = 0.0f;  // added to the texture coordinates the old glow is read at (0..1 over the picture, v down)
    float angle = 0.0f;          // radians between the two pictures
};

// now / made: the view matrices of this picture and of the picture the glow was made in; turns: game turns between them (1 at 60, 2 at an even 30).
inline Shift Make(const float now[3][4], const float made[3][4], int turns, float fovyDeg, float aspect) {
    Shift s;
    if (turns < 1) turns = 1;
    if (turns > 2) turns = 2;
    float r[3][3];  // now * made^-1 (both rotations)
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[i][j] = now[i][0] * made[j][0] + now[i][1] * made[j][1] + now[i][2] * made[j][2];
    float c = (r[0][0] + r[1][1] + r[2][2] - 1.0f) * 0.5f;
    const float sx = r[2][1] - r[1][2], sy = r[0][2] - r[2][0], sz = r[1][0] - r[0][1];
    s.angle = std::atan2(0.5f * std::sqrt(sx * sx + sy * sy + sz * sz), c);
    if (!(s.angle <= kMaxTurn * turns)) return s;  // (also when a matrix is not finite)
    if (!(std::fabs(std::atan2(r[1][0] - r[0][1], r[0][0] + r[1][1])) <= kMaxRoll * turns)) return s;
    if (!(fovyDeg > 5.0f && fovyDeg < 120.0f && aspect > 0.1f)) return s;
    // this picture's centre (0, 0, -1) as the camera of the made picture saw it
    const float dx = -r[2][0], dy = -r[2][1], dz = -r[2][2];
    const float t = std::tan(fovyDeg * 0.5f * kDeg);
    const float full_u = 0.5f * (dx / -dz) / (t * aspect), full_v = -0.5f * (dy / -dz) / t;
    s.du = 0.5f * full_u;
    s.dv = 0.5f * full_v;
    s.ok = true;
    return s;
}
}  // namespace port::bloomturn
