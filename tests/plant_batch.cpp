// tools/test_plant_batch.sh: port/plant_batch.h (GXV_WATERPLANT_BATCH): the batch's triangles are the strips' own, and a plant left out has no vertex in the picture.
#include "port/plant_batch.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
namespace pb = port::plantbatch;

extern "C" {
uint8_t* __PortGXFifoPtr;
uint8_t* __PortGXFifoLimit;
void __PortGXFifoOverflow(void) { std::abort(); }
}
static float Rnd(float a, float b) { return a + (b - a) * static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); }
using Tri = std::array<std::array<uint32_t, 4>, 3>;
static std::array<uint32_t, 4> V(const float* p, unsigned idx) {
    std::array<uint32_t, 4> v;
    std::memcpy(v.data(), p, 12);
    v[3] = idx;
    return v;
}
static Tri Sorted(Tri t) { std::sort(t.begin(), t.end()); return t; }
static uint32_t Be(const uint8_t* s) { return uint32_t(s[0]) << 24 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 8 | s[3]; }
static pb::Rungs Plant(float spread) {
    pb::Rungs r;
    const float h = Rnd(150, 600), x = Rnd(-spread, spread), y = Rnd(-500, 100), z = Rnd(-spread, spread), a = Rnd(0, 6.28f);
    const float up[4] = {h, 0.8f * h, 0.5f * h, 0}, spin = std::rand() % 4 ? 0.0f : Rnd(-400, 400);
    const float part[4] = {1.0f, 0.6f, 0.3f, 0.0f};
    for (int k = 0; k < 4; ++k) {
        const float s = k < 3 ? Rnd(-20, 20) + spin * part[k] : 0.0f;
        r.c[k][0] = x + std::sin(a) * s;
        r.c[k][1] = y + up[k];
        r.c[k][2] = z + std::cos(a) * s;
    }
    const float b = Rnd(0, 6.28f);
    r.dx = 20.0f * std::cos(b);
    r.dz = 20.0f * std::sin(b);
    return r;
}
int main() {
    unsigned cut = 0, seen = 0;
    for (int run = 0; run < 20000; ++run) {
        const pb::Rungs r = Plant(3000);
        uint8_t buf[pb::kBytes + 1];
        buf[pb::kBytes] = 0xA5;
        if (pb::Write(buf, r) != buf + pb::kBytes || buf[pb::kBytes] != 0xA5) return std::puts("FAIL: size"), 1;
        float s[8][3];
        for (unsigned v = 0; v < 8; ++v) pb::Corner(r, v, s[v]);
        std::array<uint32_t, 4> q[pb::kVerts];
        for (unsigned i = 0; i < pb::kVerts; ++i) q[i] = {Be(buf + 13 * i), Be(buf + 13 * i + 4), Be(buf + 13 * i + 8), buf[13 * i + 12]};
        // piece by piece in order: the quad's two triangles (a b c, a c d) are the strip's two
        for (unsigned p = 0; p < 3; ++p) {
            const auto* a = q + 4 * p;
            Tri x[2] = {Sorted(Tri{a[0], a[1], a[2]}), Sorted(Tri{a[0], a[2], a[3]})};
            Tri y[2];
            for (unsigned t = 0; t < 2; ++t) y[t] = Sorted(Tri{V(s[2 * p + t], 2 * p + t), V(s[2 * p + t + 1], 2 * p + t + 1), V(s[2 * p + t + 2], 2 * p + t + 2)});
            if (!((x[0] == y[0] && x[1] == y[1]) || (x[0] == y[1] && x[1] == y[0]))) return std::puts("FAIL: triangles"), 1;
        }
        // the cut: a random camera; every vertex of a plant left out is beyond one same side of the unwidened pyramid
        const float yaw = Rnd(0, 6.28f), pitch = Rnd(-1, 1), cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        float m[3][4] = {{cy, 0, -sy, 0}, {sy * sp, cp, cy * sp, 0}, {sy * cp, -sp, cy * cp, 0}};
        const float eye[3] = {Rnd(-2000, 2000), Rnd(-300, 800), Rnd(-2000, 2000)};
        for (auto& row : m) row[3] = -(row[0] * eye[0] + row[1] * eye[1] + row[2] * eye[2]);
        const float ty = std::tan(Rnd(0.15f, 0.6f)), tx = ty * 16.0f / 9.0f;
        const float proj[7] = {0, 1 / tx, 0, 1 / ty, 0, -1, -10};
        port::viewcone::Cone cone;
        pb::ConeFromProjection(&cone, m, proj);
        if (!cone.ok || std::fabs(cone.ty / (ty * port::viewcone::kWiden) - 1) > 1e-4f || std::fabs(cone.tx / (tx * port::viewcone::kWiden) - 1) > 1e-4f) return std::puts("FAIL: cone"), 1;
        if (!pb::Outside(cone, r, 20.0f)) { ++seen; continue; }
        ++cut;
        unsigned out = 0x1F;
        for (auto& v : s) {
            float e[3];
            for (int k = 0; k < 3; ++k) e[k] = m[k][0] * v[0] + m[k][1] * v[1] + m[k][2] * v[2] + m[k][3];
            const float d = -e[2];
            out &= (e[0] > d * tx) | (-e[0] > d * tx) << 1 | (e[1] > d * ty) << 2 | (-e[1] > d * ty) << 3 | (d < 0) << 4;
        }
        if (!out) return std::puts("FAIL: a plant with a visible vertex was left out"), 1;
    }
    const float ortho[7] = {1, 1, 0, 1, 0, -1, -10}, shifted[7] = {0, 1, 0.3f, 1, 0, -1, -10}, view[3][4] = {{1}, {0, 1}, {0, 0, 1}};
    port::viewcone::Cone c;
    pb::ConeFromProjection(&c, view, ortho);
    if (c.ok) return std::puts("FAIL: ortho"), 1;
    pb::ConeFromProjection(&c, view, shifted);
    if (c.ok) return std::puts("FAIL: shifted"), 1;
    if (cut < 5000 || seen < 1000) return std::puts("FAIL: the test's cameras"), 1;
    std::printf("PASS plant batch: 20000 plants, same triangles; %u left out, none with a vertex in the picture\n", cut);
}
