// tools/test_water_glow.sh: port/water_glow.h (GXV_WATER_GLOW=2): where the last picture had what this one sees. Random cameras under a flat surface, random moves between two pictures
// (one or two game turns): a point of the surface, and a point far away, must be found where the last camera projected it; no move: the identity; a jump: refused.
#include "port/water_glow.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr float kPi = 3.14159265f;
struct Cam { float yaw, pitch, eye[3]; };
void View(const Cam& c, float m[3][4]) {
    const float cy = std::cos(c.yaw), sy = std::sin(c.yaw), cp = std::cos(c.pitch), sp = std::sin(c.pitch);
    const float r[3][3] = {{cy, 0, -sy}, {sy * sp, cp, cy * sp}, {sy * cp, -sp, cy * cp}};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) m[i][j] = r[i][j];
        m[i][3] = -(r[i][0] * c.eye[0] + r[i][1] * c.eye[1] + r[i][2] * c.eye[2]);
    }
}
bool Project(const float m[3][4], const float p[3], float w, float uv[2]) { // (w 0: a direction)
    float q[3];
    for (int i = 0; i < 3; ++i) q[i] = m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + m[i][3] * w;
    if (q[2] >= -1e-3f) return false;
    const float ty = std::tan(22.5f * kPi / 180), tx = ty * 16 / 9;
    uv[0] = 0.5f + 0.5f * q[0] / -q[2] / tx;
    uv[1] = 0.5f - 0.5f * q[1] / -q[2] / ty;
    return true;
}
float Rnd(float a, float b) { return a + (b - a) * (std::rand() / static_cast<float>(RAND_MAX)); }
// the grid read at (u, v), as the strips' triangles interpolate it
void Read(const port::waterglow::Grid& g, float u, float v, float out[2]) {
    using namespace port::waterglow;
    const float x = u * kCols, y = v * kRows;
    const int c = std::min(static_cast<int>(x), kCols - 1), r = std::min(static_cast<int>(y), kRows - 1);
    const float fx = x - c, fy = y - r;
    for (int i = 0; i < 2; ++i) {
        const float a = g.uv[r][c][i], b = g.uv[r][c + 1][i], d = g.uv[r + 1][c][i], e = g.uv[r + 1][c + 1][i];
        out[i] = fx + fy <= 1 ? a + (b - a) * fx + (d - a) * fy : e + (d - e) * (1 - fx) + (b - e) * (1 - fy);
    }
}
} // namespace
int main() {
    using namespace port::waterglow;
    const float n[3] = {0, 1, 0};
    double worstAt = 0, worstFar = 0, worstOld = 0, mean = 0;
    long points = 0;
    int refused = 0;
    for (int t = 0; t < 4000; ++t) {
        Cam a{Rnd(-3, 3), Rnd(-0.5f, 0.6f), {Rnd(-900, 900), Rnd(-900, -90), Rnd(-900, 900)}}, b = a;
        const float turns = t & 1 ? 2 : 1; // (a picture a turn, or an even 30)
        b.yaw += turns * Rnd(-1.5f, 1.5f) * kPi / 180;
        b.pitch += turns * Rnd(-0.8f, 0.8f) * kPi / 180;
        for (int i = 0; i < 3; ++i) b.eye[i] += turns * Rnd(-14, 14);
        b.eye[1] = std::min(b.eye[1], -80.0f);
        float made[3][4], now[3][4];
        View(a, made);
        View(b, now);
        const float surface[3] = {b.eye[0], 0, b.eye[2]};
        Grid g;
        if (!Make(now, made, surface, n, 45, 16.0f / 9, g)) { ++refused; continue; }
        for (int k = 0; k < 60; ++k) {
            const float d = std::pow(10.0f, Rnd(2, 4.5f)), an = Rnd(0, 2 * kPi);
            const float p[3] = {b.eye[0] + d * std::cos(an), 0, b.eye[2] + d * std::sin(an)};
            const float f[3] = {std::cos(an), Rnd(-0.6f, -0.01f), std::sin(an)};
            for (int far = 0; far < 2; ++far) {
                float uvN[2], uvM[2], r[2];
                if (!Project(now, far ? f : p, far ? 0 : 1, uvN) || !Project(made, far ? f : p, far ? 0 : 1, uvM)) continue;
                if (uvN[0] < 0 || uvN[0] > 1 || uvN[1] < 0 || uvN[1] > 1) continue;
                Read(g, uvN[0], uvN[1], r);
                const double e = std::hypot((r[0] - uvM[0]) * 960, (r[1] - uvM[1]) * 544);
                (far ? worstFar : worstAt) = std::max(far ? worstFar : worstAt, e);
                worstOld = std::max<double>(worstOld, std::hypot((uvN[0] - uvM[0]) * 960, (uvN[1] - uvM[1]) * 544));
                mean += e;
                ++points;
            }
        }
    }
    std::printf("water glow: %ld points of 4000 camera moves (%d refused): off by %.2f pixels at most on the surface, %.2f far away, %.3f on average; not moved (3.2.4) up to %.0f\n", points, refused, worstAt,
                worstFar, mean / points, worstOld);
    bool ok = points > 40000 && worstAt < 8 && worstFar < 8 && mean / points < 0.3 && worstOld > 30 && refused < 40;
    Cam c{0.3f, 0.1f, {5, -200, 9}};
    float m[3][4], m2[3][4];
    View(c, m);
    const float s[3] = {5, 0, 9};
    Grid g;
    ok &= Make(m, m, s, n, 45, 16.0f / 9, g) && g.most < 1e-4f;                    // (no move)
    Cam j = c;
    j.yaw += 0.5f;
    View(j, m2);
    ok &= !Make(m2, m, s, n, 45, 16.0f / 9, g);                                    // (a jump)
    m2[0][0] = NAN;
    ok &= !Make(m2, m, s, n, 45, 16.0f / 9, g) && !Make(m, m, s, n, 0, 1.7f, g);
    std::puts(ok ? "PASS: water glow" : "FAIL: water glow");
    return ok ? 0 : 1;
}
