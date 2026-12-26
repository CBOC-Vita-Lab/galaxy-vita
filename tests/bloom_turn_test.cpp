// port/bloom_turn.h: the move of the kept glow. A point is projected by both cameras; the glow moved half the turn must be at most half the turn off for a point at the
// horizon and for the point the camera goes round, and the limits must refuse what the header says. tools/test_bloom_turn_gl.sh runs this first.
#include "port/bloom_turn.h"
#include <cstdio>
#include <cstring>

using namespace port::bloomturn;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAILED: " __VA_ARGS__); std::printf("\n"); } } while (0)
struct M { float m[3][4]; };
static M View(float yaw, float pitch, float roll, float dist) { // the camera looks at the origin from `dist`, turned about it
    const float y = yaw * kDeg, p = pitch * kDeg, q = roll * kDeg;
    const float cy = std::cos(y), sy = std::sin(y), cp = std::cos(p), sp = std::sin(p), cr = std::cos(q), sr = std::sin(q);
    const float v[3][3] = {{cy, 0, sy}, {sp * sy, cp, -sp * cy}, {-cp * sy, sp, cp * cy}};
    M r;
    for (int j = 0; j < 3; j++) {
        r.m[0][j] = cr * v[0][j] - sr * v[1][j];
        r.m[1][j] = sr * v[0][j] + cr * v[1][j];
        r.m[2][j] = v[2][j];
    }
    r.m[0][3] = r.m[1][3] = 0;
    r.m[2][3] = -dist;
    return r;
}
static void Uv(const M& m, float x, float y, float z, float w, float fovy, float aspect, float* u, float* v) {
    float c[3];
    for (int i = 0; i < 3; i++) c[i] = m.m[i][0] * x + m.m[i][1] * y + m.m[i][2] * z + m.m[i][3] * w;
    const float t = std::tan(fovy * 0.5f * kDeg);
    *u = 0.5f + 0.5f * c[0] / -c[2] / (t * aspect);
    *v = 0.5f - 0.5f * c[1] / -c[2] / t;
}
int main() {
    float worst = 0;
    for (int turns = 1; turns <= 2; turns++)
        for (float base = -170; base < 180; base += 35)
            for (float dy = -1.9f; dy <= 1.91f; dy += 0.38f)
                for (float dp = -0.6f; dp <= 0.61f; dp += 0.3f) {
                    const float fovy = 45, aspect = 16.0f / 9.0f;
                    const M made = View(base, 20, 0, 1200), now = View(base + dy * turns, 20 + dp * turns, 0, 1200);
                    const Shift s = Make(now.m, made.m, turns, fovy, aspect);
                    if (s.angle > kMaxTurn * turns) { CHECK(!s.ok, "over the limit"); continue; }
                    CHECK(s.ok, "refused inside the limit: %.2f %.2f x%d", dy, dp, turns);
                    // the old glow of a point sits at uvMade; drawn moved by (du, dv) it appears at uvMade - (du, dv); it belongs at uvNow
                    const float f = 272.0f / std::tan(fovy * 0.5f * kDeg);
                    for (int far = 0; far < 2; far++) {
                        float dir[3] = {0, 0, 0};
                        if (far) for (int j = 0; j < 3; j++) dir[j] = -made.m[2][j];  // (the horizon in the middle of the made picture)
                        float um, vm, un, vn;
                        Uv(made, dir[0], dir[1], dir[2], far ? 0 : 1, fovy, aspect, &um, &vm);
                        Uv(now, dir[0], dir[1], dir[2], far ? 0 : 1, fovy, aspect, &un, &vn);
                        const float ex = (un - (um - s.du)) * 960, ey = (vn - (vm - s.dv)) * 544;
                        const float err = std::sqrt(ex * ex + ey * ey), allowed = 0.5f * f * std::tan(s.angle) * 1.02f + 0.05f;
                        CHECK(err <= allowed, "%s point %.2f px off, allowed %.2f (yaw %.2f pitch %.2f x%d)", far ? "far" : "near", err, allowed, dy, dp, turns);
                        if (turns == 1 && err > worst) worst = err;
                    }
                }
    const M a = View(10, 5, 0, 500);
    CHECK(!Make(View(12.1f, 5, 0, 500).m, a.m, 1, 45, 1.78f).ok, "2.1 degrees in one turn");
    CHECK(Make(View(13.8f, 5, 0, 500).m, a.m, 2, 45, 1.78f).ok, "3.8 degrees in two turns");
    CHECK(!Make(View(13.8f, 5, 0, 500).m, a.m, 0, 45, 1.78f).ok, "turns 0 counts as 1");
    CHECK(!Make(View(18, 5, 0, 500).m, a.m, 9, 45, 1.78f).ok, "more than two turns count as two");
    CHECK(!Make(View(10, 5, 1.5f, 500).m, a.m, 1, 45, 1.78f).ok, "a roll");
    CHECK(!Make(View(190, 5, 0, 500).m, a.m, 1, 45, 1.78f).ok, "a cut");
    CHECK(!Make(a.m, a.m, 1, 0, 1.78f).ok, "no field of view");
    M bad = a; bad.m[1][1] = NAN;
    CHECK(!Make(bad.m, a.m, 1, 45, 1.78f).ok, "not a number");
    const Shift z = Make(a.m, a.m, 1, 45, 1.78f);
    CHECK(z.ok && std::fabs(z.du) < 1e-5f && std::fabs(z.dv) < 1e-5f, "a still camera");
    std::printf("%s: worst error at 60, 960x544: %.1f px; the limit without the move (1 degree): %.1f px\n", fails ? "FAILED" : "ok   bloom_turn", worst, 272.0f / std::tan(22.5f * kDeg) * std::tan(kDeg));
    return fails ? 1 : 0;
}
