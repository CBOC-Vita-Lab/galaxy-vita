// cull312: port/frustum_batch.h Ball4Outside against the original six-plane loop (Ball1Outside = THexahedron3::mayIntersectBall3's scalar form) over random
// frustums and spheres: ordinary, borderline (radius made equal to -dist +- a few ulp), denormal, huge, infinite and NaN. Built twice by the runner:
// plain lanes, and with PORT_FRUSTUM_BATCH_FTZ_EMU (every operand and result flushed to zero if denormal, as Advanced SIMD does).
// Also counts the lanes handed to the scalar arbiter and times both forms.
#include <cstdio>
#include <cstring>
#include <cmath>
#include <random>
#include <chrono>
#include "port/frustum_batch.h"
using namespace port::fbatch;
static std::mt19937_64 rng(312);
static float U(float lo, float hi) { return lo + (hi - lo) * (float)((rng() >> 11) * (1.0 / 9007199254740992.0)); }
static float Odd() {
    switch (rng() % 12) {
    case 0: return 0.0f; case 1: return -0.0f; case 2: return 1e-40f; case 3: return -1e-39f; case 4: return 3e38f; case 5: return -3e38f;
    case 6: return __builtin_inff(); case 7: return -__builtin_inff(); case 8: return __builtin_nanf(""); case 9: return 1e-30f; case 10: return 1e-20f;
    default: return U(-1e4f, 1e4f);
    }
}
int main() {
    long lanes = 0, outs = 0, bad = 0, arbiter = 0;
    for (long it = 0; it < 3000000; ++it) {
        float pl[24];
        for (int k = 0; k < 6; ++k) {  // unit-ish normals and a distance
            float nx = U(-1, 1), ny = U(-1, 1), nz = U(-1, 1);
            const float l = std::sqrt(nx * nx + ny * ny + nz * nz) + 1e-9f;
            pl[4 * k] = nx / l; pl[4 * k + 1] = ny / l; pl[4 * k + 2] = nz / l; pl[4 * k + 3] = U(-5e4f, 5e4f);
            if (rng() % 40 == 0) pl[4 * k + rng() % 4] = Odd();
        }
        float cx[4], cy[4], cz[4], r[4];
        for (int i = 0; i < 4; ++i) {
            const int kind = rng() % 6;
            const float sc = kind == 0 ? 1e-12f : kind == 1 ? 1e-33f : 4e4f;
            cx[i] = U(-sc, sc); cy[i] = U(-sc, sc); cz[i] = U(-sc, sc);
            r[i] = U(0.0f, 2000.0f * (kind > 1 ? 1.0f : 1e-10f));
            if (rng() % 3 == 0) {  // borderline: radius equal to -dist of a plane, +- ulps
                const float* p = pl + 4 * (rng() % 6);
                float d = p[0] * cx[i];
                d = d + p[1] * cy[i];
                d = d + p[2] * cz[i];
                d = d - p[3];
                r[i] = -d;
                for (uint64_t j = rng() % 3; j > 0; --j) r[i] = std::nextafter(r[i], rng() % 2 ? 1e30f : -1e30f);
                if (rng() % 4 == 0) { cx[i] = cy[i] = cz[i] = 0.0f; r[i] = U(-1e-33f, 1e-33f); pl[(rng() % 6) * 4 + 3] = rng() % 2 ? 0.0f : U(-1e-37f, 1e-37f); }
            }
            if (rng() % 60 == 0) cx[i] = Odd();
            if (rng() % 60 == 0) cy[i] = Odd();
            if (rng() % 60 == 0) r[i] = Odd();
        }
        unsigned m;
        if (PlanesOk(pl)) {
            m = Ball4Outside(pl, cx, cy, cz, r);
        } else {
            m = 0;
            for (int i = 0; i < 4; ++i) m |= (unsigned)Ball1Outside(pl, cx[i], cy[i], cz[i], r[i]) << i;
        }
        for (int i = 0; i < 4; ++i) {
            const bool ref = Ball1Outside(pl, cx[i], cy[i], cz[i], r[i]);
            ++lanes; outs += ref;
            if (ref != (((m >> i) & 1) != 0)) { if (++bad < 8) printf("MISMATCH ref %d lane %d: c %g %g %g r %g\n", (int)ref, i, cx[i], cy[i], cz[i], r[i]); }
        }
    }
    printf("%ld lanes (%ld outside), %ld mismatches\n", lanes, outs, bad);
    // fixture timing: 600 spheres a turn against one frustum (scalar loop vs four at a time), the work each form does, host scalar code
    const int N = 600, T = 20000;
    static float cx[N], cy[N], cz[N], r[N];
    for (int i = 0; i < N; ++i) { cx[i] = U(-9000, 9000); cy[i] = U(-9000, 9000); cz[i] = U(-9000, 9000); r[i] = U(50, 800); }
    float pl[24] = {1,0,0.5f,-3000, -1,0,0.5f,-3000, 0,1,0.5f,-2500, 0,-1,0.5f,-2500, 0,0,1,-500, 0,0,-1,-60000};
    long a = 0, b = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (int t = 0; t < T; ++t) for (int i = 0; i < N; ++i) a += Ball1Outside(pl, cx[i] + t, cy[i], cz[i], r[i]);
    auto t1 = std::chrono::steady_clock::now();
    for (int t = 0; t < T; ++t) { float x4[4]; for (int i = 0; i < N; i += 4) { for (int j = 0; j < 4; ++j) x4[j] = cx[i + j] + t; b += __builtin_popcount(Ball4Outside(pl, x4, cy + i, cz + i, r + i)); } }
    auto t2 = std::chrono::steady_clock::now();
    printf("fixture: scalar %.1f ns/sphere (%ld out), batched %.1f ns/sphere (%ld out) [host, no NEON: not the console's ratio]\n",
           std::chrono::duration<double, std::nano>(t1 - t0).count() / (double)T / N, a, std::chrono::duration<double, std::nano>(t2 - t1).count() / (double)T / N, b);
    return bad != 0 || a != b;
}
