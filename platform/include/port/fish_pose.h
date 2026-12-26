// GXV_FISH_POSE (decomp Game/Map/FishGroup.cpp): how often a small far fish (FishGroupA..F, Beach Bowl and the other water stages) is posed.
// The fish always moves every turn: on a turn its joints are not made, the ones it has are carried along by the distance it moved, so only the bending of its
// body and its turning are made less often. Judged by the size of the fish on the screen, so a zoomed camera changes nothing.
//   GXV_FISH_POSE=0  every turn, as before
//   GXV_FISH_POSE=1  nearer than about 10 m (at the usual 45 degree view): every turn; from there every 2nd turn; from about 25 m every 3rd.
// The fish's animation clock, movement and random numbers are not touched. Pure parts (tests/fish_pose.cpp, tools/test_fish_pose.sh).
#pragma once

#include <math.h>
#include <stdint.h>

namespace port::fishpose {

constexpr float kHalfLines = 272.0f;            // half of the 544-line picture
constexpr float kNearPx = 0.66f, kFarPx = 0.26f;  // pixels a game unit (1 cm) covers

// The most turns a pose may be old. `dist2`: squared distance to the camera; `tanHalf`: tangent of half the vertical view angle.
inline int MaxAge(float dist2, float tanHalf) {
    if (!(tanHalf > 0.01f) || !(dist2 > 0.0f)) return 0;
    const float px2 = kHalfLines * kHalfLines / (tanHalf * tanHalf * dist2);  // (squared pixels a unit)
    return px2 >= kNearPx * kNearPx ? 0 : px2 >= kFarPx * kFarPx ? 1 : 2;     // (a NaN: 0 above, through the tests' form)
}

// The translation of `n` 3x4 matrices moved by d.
inline void Carry(float (*m)[3][4], int n, const float d[3]) {
    for (int i = 0; i < n; ++i) {
        m[i][0][3] += d[0];
        m[i][1][3] += d[1];
        m[i][2][3] += d[2];
    }
}

}  // namespace port::fishpose
