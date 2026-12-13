// GXV_SHAPECULL_COHERE fixture: a fly-around of 170 static shapes (the number a picture tests in the tour logs) while the camera turns, with and without
// the plane that rejected the shape last picture tried first. Asserts the same decision for every shape in every picture and prints the plane tests saved.
#include <cstdio>
#include <cmath>
#include <random>
#include "port/shapecull_math.h"
using namespace shapecull_math;
int main() {
    std::mt19937_64 rng(7);
    auto U = [&](float lo, float hi) { return lo + (hi - lo) * (float)((rng() >> 11) * (1.0 / 9007199254740992.0)); };
    const int N = 170, F = 3600;
    float c[N][3], h[N][3], ch[N][3];
    for (int i = 0; i < N; ++i) for (int j = 0; j < 3; ++j) { c[i][j] = U(-2800, 2800); h[i][j] = U(20, 500); ch[i][j] = std::fabs(c[i][j]) + h[i][j]; }
    const float fov = 0.9f, asp = 16.0f / 9.0f, cot = 1.0f / std::tan(fov * 0.5f);
    const float pj[7] = {0, cot / asp, 0, cot, 0, -1, -1};
    const float g = 1.04f;
    long evalsPlain = 0, evalsHint = 0, outs = 0, tests = 0, bad = 0;
    unsigned char hint[N] = {};
    for (int f = 0; f < F; ++f) {
        const float yaw = f * 0.004f, cy = std::cos(yaw), sy = std::sin(yaw);
        const float m[3][4] = {{cy, 0, sy, 0.0f}, {0, 1, 0, -200.0f}, {-sy, 0, cy, -(3500.0f + 500.0f * std::sin(f * 0.01f))}};
        float mm[3][4]; for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) mm[r][k] = m[r][k];
        
        for (int i = 0; i < N; ++i) {
            float v[3];
            for (int r = 0; r < 3; ++r) v[r] = mm[r][0] * c[i][0] + mm[r][1] * c[i][1] + mm[r][2] * c[i][2] + mm[r][3];
            const int a = FastPlane(mm, c[i], h[i], ch[i], v, pj, g);
            int tried = 0;
            const int b = FastPlaneHint(mm, c[i], h[i], ch[i], v, pj, g, (int)hint[i] - 1, &tried);
            if (b >= 0) hint[i] = (unsigned char)(b + 1);
            // plain: planes evaluated up to and including the first that fires, else 5
            evalsPlain += a >= 0 ? a + 1 : 5;
            evalsHint += tried;
            ++tests; outs += a >= 0; bad += (a >= 0) != (b >= 0);
        }
    }
    printf("%ld tests, %ld outside (%.1f%%), plane tests: plain %.3f, hinted %.3f per shape (%.1f%% fewer), decision mismatches %ld\n", tests, outs,
           100.0 * outs / tests, (double)evalsPlain / tests, (double)evalsHint / tests, 100.0 * (1.0 - (double)evalsHint / evalsPlain), bad);
    return bad != 0;
}
