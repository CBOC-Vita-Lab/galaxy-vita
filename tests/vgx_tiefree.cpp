// GXV_DLVCACHE_EXACT: vgx_tiefree.h's proof that a run's triangles cannot overlap on screen under a culling draw.
//   * accepted: boxes (also with a face fanned round a centre vertex, with seams that duplicate positions, wound inwards),
//     octahedron, tessellated spheres;
//   * refused with the right reason: a concave prism, a dented sphere, a hole, mixed winding, a flat pillow, two layers that share
//     corners (not a manifold), a non-whole coordinate, vertices on different matrices, too few triangles;
//   * brute force: for many random cameras the kept (culled) triangles of every accepted mesh cover each sample at most once, and a
//     refused concave mesh does show samples covered twice (so the count can see an overlap).
// Build: g++ -std=c++20 -O2 -Iplatform/vgx/src tests/vgx_tiefree.cpp -o vgx_tiefree
#include "vgx_tiefree.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

using namespace vgx::tiefree;
namespace {
unsigned g_fail = 0;
void Check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL: %s\n", what); ++g_fail; }
}
struct Mesh {
    std::vector<float> v; // x y z w per vertex
    std::vector<uint16_t> i;
    uint32_t Add(float x, float y, float z, float w = 3.0f) {
        v.push_back(x); v.push_back(y); v.push_back(z); v.push_back(w);
        return static_cast<uint32_t>(v.size() / 4 - 1);
    }
    void Tri(uint32_t a, uint32_t b, uint32_t c) { i.push_back(static_cast<uint16_t>(a)); i.push_back(static_cast<uint16_t>(b)); i.push_back(static_cast<uint16_t>(c)); }
    void Quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { Tri(a, b, c); Tri(a, c, d); }
    uint32_t N() const { return static_cast<uint32_t>(v.size() / 4); }
};
Verdict Run(const Mesh& m, uint32_t work = 1u << 22) {
    static Scratch s;
    return Prove(reinterpret_cast<const uint8_t*>(m.v.data()), 16, m.N(), m.i.data(), static_cast<uint32_t>(m.i.size()), work, s);
}
// Counter-clockwise seen from outside.
Mesh Box(float a, float b, float c, bool seams = false, bool inward = false, bool fanFace = false) {
    Mesh m;
    const float xs[2] = {-a, a}, ys[2] = {-b, b}, zs[2] = {-c, c};
    uint32_t p[8];
    for (int k = 0; k < 8; ++k) p[k] = m.Add(xs[k & 1], ys[(k >> 1) & 1], zs[(k >> 2) & 1]);
    // faces (outward ccw): -x, +x, -y, +y, -z, +z
    const int f[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    for (int q = 0; q < 6; ++q) {
        uint32_t id[4];
        for (int k = 0; k < 4; ++k) id[k] = seams && q % 2 ? m.Add(m.v[p[f[q][k]] * 4], m.v[p[f[q][k]] * 4 + 1], m.v[p[f[q][k]] * 4 + 2]) : p[f[q][k]];
        if (fanFace && q == 5) {
            const uint32_t c0 = m.Add(0, 0, c);
            m.Tri(id[0], id[1], c0); m.Tri(id[1], id[2], c0); m.Tri(id[2], id[3], c0); m.Tri(id[3], id[0], c0);
        } else {
            m.Quad(id[0], id[1], id[2], id[3]);
        }
    }
    if (inward)
        for (size_t t = 0; t < m.i.size(); t += 3) std::swap(m.i[t + 1], m.i[t + 2]);
    return m;
}
Mesh Octa(float r) {
    Mesh m;
    const uint32_t px = m.Add(r, 0, 0), nx = m.Add(-r, 0, 0), py = m.Add(0, r, 0), ny = m.Add(0, -r, 0), pz = m.Add(0, 0, r), nz = m.Add(0, 0, -r);
    m.Tri(px, py, pz); m.Tri(py, nx, pz); m.Tri(nx, ny, pz); m.Tri(ny, px, pz);
    m.Tri(py, px, nz); m.Tri(nx, py, nz); m.Tri(ny, nx, nz); m.Tri(px, ny, nz);
    return m;
}
// octahedron subdivided `levels` times, vertices pushed to the sphere and rounded to whole numbers
Mesh Sphere(int levels, float r) {
    Mesh o = Octa(1.0f);
    std::vector<std::array<double, 3>> p;
    for (uint32_t i = 0; i < o.N(); ++i) p.push_back({o.v[i * 4], o.v[i * 4 + 1], o.v[i * 4 + 2]});
    std::vector<uint32_t> t(o.i.begin(), o.i.end());
    for (int l = 0; l < levels; ++l) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> mid;
        const auto Mid = [&](uint32_t a, uint32_t b) {
            const auto key = std::minmax(a, b);
            auto it = mid.find(key);
            if (it != mid.end()) return it->second;
            p.push_back({(p[a][0] + p[b][0]) / 2, (p[a][1] + p[b][1]) / 2, (p[a][2] + p[b][2]) / 2});
            auto& q = p.back();
            const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
            q = {q[0] / n, q[1] / n, q[2] / n};
            return mid[key] = static_cast<uint32_t>(p.size() - 1);
        };
        std::vector<uint32_t> nt;
        for (size_t k = 0; k < t.size(); k += 3) {
            const uint32_t a = t[k], b = t[k + 1], c = t[k + 2], ab = Mid(a, b), bc = Mid(b, c), ca = Mid(c, a);
            for (uint32_t x : {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca}) nt.push_back(x);
        }
        t = nt;
    }
    Mesh m;
    for (auto& q : p) m.Add(static_cast<float>(std::round(q[0] * r)), static_cast<float>(std::round(q[1] * r)), static_cast<float>(std::round(q[2] * r)));
    for (size_t k = 0; k < t.size(); k += 3) m.Tri(t[k], t[k + 1], t[k + 2]);
    return m;
}
// ---- brute force: the kept triangles' coverage of random samples under random perspective cameras
uint32_t g_r = 7;
double Rnd() { g_r = g_r * 1664525u + 1013904223u; return (g_r >> 8) / 16777216.0; }
// returns the most triangles covering one sample, over `cams` cameras and both cull modes
unsigned MaxCover(const Mesh& m, int cams) {
    unsigned worst = 0;
    for (int c = 0; c < cams; ++c) {
        // a random rotation (two Euler angles) and an eye distance outside the body
        double maxr = 0;
        for (uint32_t i = 0; i < m.N(); ++i) maxr = std::max(maxr, std::sqrt(double(m.v[i*4])*m.v[i*4] + double(m.v[i*4+1])*m.v[i*4+1] + double(m.v[i*4+2])*m.v[i*4+2]));
        const double a = Rnd() * 6.2831853, b = Rnd() * 3.1415926, dist = maxr * (1.2 + Rnd() * 6.0);
        const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        std::vector<std::array<double, 3>> pr(m.N());
        for (uint32_t i = 0; i < m.N(); ++i) {
            const double x = m.v[i * 4], y = m.v[i * 4 + 1], z = m.v[i * 4 + 2];
            const double x1 = ca * x - sa * y, y1 = sa * x + ca * y, z1 = z;
            const double y2 = cb * y1 - sb * z1, z2 = sb * y1 + cb * z1;
            const double w = dist + z2; // eye at the origin looking down +z
            pr[i] = {x1 / w, y2 / w, w};
        }
        for (int mode = 0; mode < 2; ++mode) {
            std::vector<int> keep;
            for (size_t t = 0; t + 2 < m.i.size(); t += 3) {
                const auto &A = pr[m.i[t]], &B = pr[m.i[t + 1]], &C = pr[m.i[t + 2]];
                const double ar = (B[0] - A[0]) * (C[1] - A[1]) - (B[1] - A[1]) * (C[0] - A[0]);
                if ((mode == 0 && ar > 0) || (mode == 1 && ar < 0)) keep.push_back(static_cast<int>(t));
            }
            for (int s = 0; s < 400; ++s) {
                const double px = (Rnd() * 2 - 1) * 1.2 * maxr / (dist - maxr), py = (Rnd() * 2 - 1) * 1.2 * maxr / (dist - maxr);
                unsigned cover = 0;
                for (int t : keep) {
                    const auto &A = pr[m.i[t]], &B = pr[m.i[t + 1]], &C = pr[m.i[t + 2]];
                    const double d = (B[1] - C[1]) * (A[0] - C[0]) + (C[0] - B[0]) * (A[1] - C[1]);
                    if (d == 0) continue;
                    const double l1 = ((B[1] - C[1]) * (px - C[0]) + (C[0] - B[0]) * (py - C[1])) / d;
                    const double l2 = ((C[1] - A[1]) * (px - C[0]) + (A[0] - C[0]) * (py - C[1])) / d;
                    const double l3 = 1 - l1 - l2;
                    if (l1 > 1e-9 && l2 > 1e-9 && l3 > 1e-9) ++cover;
                }
                worst = std::max(worst, cover);
            }
        }
    }
    return worst;
}
} // namespace

int main() {
    std::vector<std::pair<const char*, Mesh>> good;
    good.emplace_back("box", Box(1000, 700, 400));
    good.emplace_back("box with seams", Box(1000, 700, 400, true));
    good.emplace_back("box wound inwards", Box(1000, 700, 400, false, true));
    good.emplace_back("box, a face fanned round its centre", Box(1000, 700, 400, false, false, true));
    good.emplace_back("octahedron", Octa(900));
    good.emplace_back("sphere level 2", Sphere(2, 16000));
    good.emplace_back("sphere level 3", Sphere(3, 16000));
    for (auto& [name, m] : good) {
        const Verdict v = Run(m);
        std::printf("%-40s %s\n", name, Name(v));
        Check(v == PROVEN, name);
        const unsigned mc = MaxCover(m, 60);
        Check(mc <= 1, "an accepted mesh covers a sample at most once");
        if (mc > 1) std::printf("   covered %u\n", mc);
    }
    // refusals
    {
        Mesh m = Sphere(2, 16000);
        m.v[4 * 5] *= 0.5f; m.v[4 * 5 + 1] *= 0.5f; m.v[4 * 5 + 2] *= 0.5f; // dent: vertex 5 pushed in (still whole numbers)
        m.v[4 * 5] = std::round(m.v[4 * 5]); m.v[4 * 5 + 1] = std::round(m.v[4 * 5 + 1]); m.v[4 * 5 + 2] = std::round(m.v[4 * 5 + 2]);
        Check(Run(m) == NOT_CONVEX, "dented sphere refused as not convex");
    }
    {   // L-shaped prism (concave): two boxes' union made by hand is long; use a prism over an L polygon
        Mesh m;
        const float Lx[6] = {0, 2000, 2000, 1000, 1000, 0}, Ly[6] = {0, 0, 1000, 1000, 2000, 2000};
        uint32_t lo[6], hi[6];
        for (int k = 0; k < 6; ++k) { lo[k] = m.Add(Lx[k], Ly[k], 0); hi[k] = m.Add(Lx[k], Ly[k], 500); }
        for (int k = 0; k < 6; ++k) m.Quad(lo[k], lo[(k + 1) % 6], hi[(k + 1) % 6], hi[k]);
        // caps: triangulate the L as three triangles each
        m.Tri(lo[0], lo[2], lo[1]); m.Tri(lo[0], lo[3], lo[2]); m.Tri(lo[0], lo[5], lo[3]); m.Tri(lo[5], lo[4], lo[3]);
        m.Tri(hi[0], hi[1], hi[2]); m.Tri(hi[0], hi[2], hi[3]); m.Tri(hi[0], hi[3], hi[5]); m.Tri(hi[5], hi[3], hi[4]);
        const Verdict v = Run(m);
        std::printf("%-40s %s\n", "L prism", Name(v));
        Check(v == NOT_CONVEX, "L prism refused as not convex");
        Check(MaxCover(m, 200) >= 2, "the coverage count sees the L prism overlap");
    }
    {
        Mesh m = Box(1000, 700, 400);
        m.i.resize(m.i.size() - 3);
        Check(Run(m) == NOT_CLOSED, "a hole refused");
    }
    {
        Mesh m = Box(1000, 700, 400);
        std::swap(m.i[1], m.i[2]);
        Check(Run(m) == NOT_CLOSED, "mixed winding refused");
    }
    {
        Mesh m; // flat pillow: a square, both sides
        const uint32_t a = m.Add(0, 0, 0), b = m.Add(1000, 0, 0), c = m.Add(1000, 1000, 0), d = m.Add(0, 1000, 0);
        m.Quad(a, b, c, d); m.Quad(a, d, c, b);
        Check(Run(m) != PROVEN, "flat pillow refused");
        Mesh q; // a proper pillow (bottom cut along the other diagonal): closed and manifold, but flat
        const uint32_t a2 = q.Add(0, 0, 0), b2 = q.Add(1000, 0, 0), c2 = q.Add(1000, 1000, 0), d2 = q.Add(0, 1000, 0);
        q.Tri(a2, b2, c2); q.Tri(a2, c2, d2); q.Tri(a2, d2, b2); q.Tri(b2, d2, c2);
        Check(Run(q) != PROVEN, "flat closed pillow refused");
    }
    {
        Mesh m = Box(1000, 700, 400); // two layers: the box again, its +z face cut at a midpoint of one edge, sharing the corners
        const Mesh a = m;
        Mesh both = a;
        const uint32_t base = both.N();
        for (uint32_t i = 0; i < a.N(); ++i) both.Add(a.v[i * 4], a.v[i * 4 + 1], a.v[i * 4 + 2]);
        for (size_t t = 0; t < a.i.size(); t += 3) both.Tri(a.i[t] + base, a.i[t + 1] + base, a.i[t + 2] + base);
        Check(Run(both) != PROVEN, "two layers of the same box refused");
    }
    {
        Mesh m = Box(1000, 700, 400);
        m.v[0] = 0.3f;
        Check(Run(m) == NOT_FIXED, "a coordinate that is not a whole multiple refused");
    }
    {
        Mesh m = Box(1000, 700, 400);
        m.v[4 * 3 + 3] = 5.0f;
        Check(Run(m) == NOT_RIGID, "two matrices refused");
    }
    {
        Mesh m = Box(1000, 700, 400);
        Check(Run(m, 10) == TOO_BIG, "the work budget is kept");
        Mesh t; const uint32_t a = t.Add(0, 0, 0), b = t.Add(1, 0, 0), c = t.Add(0, 1, 0); t.Tri(a, b, c);
        Check(Run(t) == TOO_BIG, "one triangle is not a body");
    }
    std::printf("%s\n", g_fail ? "FAIL" : "tiefree: PASS");
    return g_fail ? 1 : 0;
}
