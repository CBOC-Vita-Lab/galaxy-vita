// GXV_SEAM_FILL (port/seam_fill.h, #56): the line down Rosalina's dress. A skirt (a cone of quads, in strips as the game's lists are) whose front seam is a hair open is drawn by a
// small ray caster with GX's culling, two samples a pixel: with the material as it is the seam shows what is behind the model, half and half, as in the player's still; with the
// patched GEN_MODE word it shows the skirt, and no other sample changes. Then the list parser, the twin rule and the edge counts.
#include "port/seam_fill.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace port::seamfill;
template <class T> using Vec = std::vector<T>;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what); fails += ok ? 0 : 1; }

struct Mesh { std::vector<float> pos; std::vector<uint8_t> dl; std::vector<uint16_t> row; };  // dl: u8 matrix * 3, u16 position
static void vtx(Mesh& m, float x, float y, float z, uint16_t row) {
    m.pos.insert(m.pos.end(), {x, y, z});
    const size_t i = m.pos.size() / 3 - 1;
    m.dl.insert(m.dl.end(), {static_cast<uint8_t>(row * 3), static_cast<uint8_t>(i >> 8), static_cast<uint8_t>(i)});
}
// a skirt of n sides, height 0..100, radius 50 at the floor and 15 at the waist; gap: the front seam (angle 0, towards +z) is that wide; inside: drawn from the inside (a lining)
static void skirt(Mesh& m, int n, float gap, uint16_t left, uint16_t right, bool inside) {
    m.dl.insert(m.dl.end(), {0x98, static_cast<uint8_t>((2 * (n + 1)) >> 8), static_cast<uint8_t>(2 * (n + 1))});
    for (int i = 0; i <= n; ++i) {
        const float a = 6.2831853f * i / n;
        const float s = i == 0 || i == n ? 0.0f : std::sin(a), c = i == 0 || i == n ? 1.0f : std::cos(a);
        const float dx = i == 0 ? gap * 0.5f : i == n ? -gap * 0.5f : 0.0f;
        const uint16_t row = i * 2 < n ? right : left;
        for (int k = 0; k < 2; ++k) {
            const bool top = (k == 1) != inside;
            vtx(m, (top ? 15.0f : 50.0f) * s + dx, top ? 100.0f : 0.0f, (top ? 15.0f : 50.0f) * c, row);
        }
    }
}
static std::vector<Tri> tris(const Mesh& m, bool* ok = nullptr) {
    std::vector<Tri> out;
    const auto corner = [&](const uint8_t* v) { Corner c; const int i = v[1] << 8 | v[2]; for (int k = 0; k < 3; ++k) c.p[k] = m.pos[i * 3 + k]; c.mtx = v[0] / 3; return c; };
    const bool whole = Triangles(m.dl.data(), static_cast<uint32_t>(m.dl.size()), 3, [&](const uint8_t* a, const uint8_t* b, const uint8_t* c) { out.push_back(Tri{{corner(a), corner(b), corner(c)}, 0}); });
    if (ok) *ok = whole;
    return out;
}
// what a ray from +z at (x, y) hits: 0 the background, 1 the skirt. cull 1: faces seen from behind are not there (GX_CULL_BACK)
static int hit(const std::vector<Tri>& t, float x, float y, int cull) {
    float best = -1e9f;
    for (const Tri& tr : t) {
        const float *a = tr.c[0].p, *b = tr.c[1].p, *c = tr.c[2].p;
        const float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        if (area == 0.0f || (cull && area > 0.0f)) continue;  // (GX: the front is clockwise)
        const float u = ((b[0] - x) * (c[1] - y) - (b[1] - y) * (c[0] - x)) / area, v = ((c[0] - x) * (a[1] - y) - (c[1] - y) * (a[0] - x)) / area, w = 1.0f - u - v;
        if (u < 0.0f || v < 0.0f || w < 0.0f) continue;
        const float z = u * a[2] + v * b[2] + w * c[2];
        if (z > best) best = z;
    }
    return best > -1e8f ? 1 : 0;
}
static void bp(std::vector<uint8_t>& l, uint32_t v) { l.insert(l.end(), {0x61, uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}); }
// a material's list as J3DMaterial::makeDisplayList_private writes it: TEV, PE, the GEN_MODE pair, texgens (XF), colours
static std::vector<uint8_t> material(uint32_t cullHw, bool withCull = true) {
    std::vector<uint8_t> l;
    bp(l, 0xC0123456); bp(l, 0xFE00FFE3); bp(l, 0x410004A1);
    bp(l, withCull ? 0xFE07FC3F : 0xFE073C0F);
    bp(l, 2u | 1u << 4 | 1u << 10 | cullHw << 14);
    l.insert(l.end(), {0x10, 0, 1, 0x10, 0x40, 0x61, 0, 0, 0, 0x61, 0, 0, 0});  // (two XF words that look like BP commands)
    bp(l, 0x800000D5);
    l.insert(l.end(), 7, 0);
    return l;
}

// a closed dress: the skirt with its floor and its waist capped, on the skirt's own corners (tris: also the caps')
static std::vector<Tri> dress(int n) {
    Mesh m;
    skirt(m, n, 0.0f, 1, 1, false);
    std::vector<Tri> t = tris(m);
    const auto at = [&](int i, int k) { Corner c; const size_t v = static_cast<size_t>(i * 2 + k) * 3; for (int j = 0; j < 3; ++j) c.p[j] = m.pos[v + j]; c.mtx = 1; return c; };
    const Corner floor{{0.0f, 20.0f, 0.0f}, 1}, waist{{0.0f, 100.0f, 0.0f}, 1};  // (the floor's middle is pulled up, as the inside of a skirt)
    for (int i = 0; i < n; ++i) {
        t.push_back(Tri{{at(i, 0), at(i + 1, 0), floor}, 0});
        t.push_back(Tri{{at(i + 1, 1), at(i, 1), waist}, 0});
    }
    return t;
}
static std::vector<Tri> turned(std::vector<Tri> t, float yaw, float pitch) {
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    for (Tri& x : t)
        for (Corner& c : x.c) {
            const float a = cy * c.p[0] + sy * c.p[2], d = cy * c.p[2] - sy * c.p[0], h = c.p[1];
            c.p[0] = a; c.p[1] = cp * h - sp * d; c.p[2] = sp * h + cp * d;
        }
    return t;
}
// samples of 60 views where the dress is but its culled drawing shows the background
static int holes(const std::vector<Tri>& t, int* seen) {
    int n = 0;
    for (int v = 0; v < 60; ++v) {
        const std::vector<Tri> r = turned(t, v * 0.61f, -0.9f + 0.03f * v);
        for (float y = -60.0f; y < 110.0f; y += 3.137f)
            for (float x = -55.0f; x < 55.0f; x += 2.713f)
                if (hit(r, x, y, 0)) { ++*seen; n += !hit(r, x, y, 1); }
    }
    return n;
}

int main() {
    // ---- the still: one column, 2 samples a pixel (0.5 px = 1 unit a pixel here)
    Mesh open;
    skirt(open, 24, 0.06f, 1, 2, false);
    const std::vector<Tri> t = tris(open);
    std::vector<uint8_t> mat = material(1);
    const uint32_t at = GenModeAt(mat.data(), static_cast<uint32_t>(mat.size()));
    check(at != 0 && mat[at + 1] >> 6 == 1, "GEN_MODE found, back faces culled");
    int before = 0, after = 0, changed = 0, total = 0;
    const auto run = [&](int cull, std::vector<int>* out) {
        int holes = 0;
        for (int y = 5; y < 95; y += 2)
            for (int s = -24; s <= 24; ++s) {  // samples of a row across the skirt's front, one of them on the seam
                const int h = hit(t, s * 0.5f, static_cast<float>(y) + 0.31f, cull);
                out->push_back(h);
                if (s > -20 && s < 20 && !h) ++holes;
            }
        return holes;
    };
    std::vector<int> a, b;
    before = run(mat[at + 1] >> 6 & 1, &a);
    check(DrawBothSides(mat.data() + at) && !DrawBothSides(mat.data() + at), "GEN_MODE patched once");
    after = run(mat[at + 1] >> 6 & 1, &b);
    for (size_t i = 0; i < a.size(); ++i, ++total) changed += a[i] != b[i];
    std::printf("      seam 0.06 px wide: samples showing the background %d (as 3.2.4), %d (GXV_SEAM_FILL=1); other samples changed %d of %d\n", before, after, changed - before, total);
    check(before == 45, "without the fill every row's seam sample shows the background");
    check(after == 0 && changed == before, "with it none does, and nothing else changes");

    // ---- what the report says about it
    const float up[3] = {0, 1, 0};
    Report r;
    Analyse<Vec>(t, up, 1, 0.05f, &r);
    check(Take(r) && r.twins == 0 && r.lo == 0.0f && r.hi == 1.0f && r.open == 24 * 2 + 2, "a gap over the tolerance: both sides of the seam are open edges");
    Mesh closed;
    skirt(closed, 24, 0.001f, 1, 2, false);
    Analyse<Vec>(tris(closed), up, 1, 0.05f, &r);
    check(Take(r) && r.split == 1 && r.open == 48 && r.gap > 0.0009f && r.gap < 0.0011f, "a rounding gap: the seam counted as an edge between two matrices");

    // ---- the dress as the emulator's log has it: closed. Then no side shows a hole; one triangle wound the wrong way round makes one and is named; the fill closes it
    std::vector<Tri> whole3 = dress(24);
    int seen = 0, flipped = 0;
    Analyse<Vec>(whole3, up, 1, 0.05f, &r);
    check(r.open == 0 && r.flip == 0 && r.near == 0 && r.layered == 0 && Take(r), "a closed dress: no open edge, none wound the wrong way");
    const int none3 = holes(whole3, &seen);
    std::vector<Tri> wrong = whole3;
    const Corner keep = wrong[0].c[1]; wrong[0].c[1] = wrong[0].c[2]; wrong[0].c[2] = keep;
    Analyse<Vec>(wrong, up, 1, 0.05f, &r);
    const int some3 = holes(wrong, &flipped);
    std::printf("      closed dress, 60 views, %d samples on it: holes %d; one triangle wound the wrong way: %d (all closed by the fill: a face seen from behind is drawn)\n", seen, none3, some3);
    check(seen > 10000 && none3 == 0, "a closed dress has no hole from any side");
    check(some3 > 0 && r.flip == 3 && r.open == 0, "a wrongly wound triangle is a hole in it, and is counted by its three edges");
    std::vector<Tri> torn(whole3.begin() + 1, whole3.end());
    Analyse<Vec>(torn, up, 1, 0.05f, &r);
    check(r.open == 3 && r.flip == 0 && r.near == 0, "a missing triangle: three open edges");
    torn = whole3;
    torn.push_back(Tri{{Corner{{70.0f, 30.0f, 0.0f}, 1}, Corner{{74.0f, 30.0f, 0.0f}, 1}, Corner{{72.0f, 36.0f, 0.0f}, 1}}, 0});
    Analyse<Vec>(torn, up, 1, 0.05f, &r);
    check(r.open == 3 && r.near == 3, "open edges a third of the way up are counted as near the still's line");

    // ---- a lining on the same corners: both would be drawn at one depth, so the part is left alone
    Mesh lined = closed;
    skirt(lined, 24, 0.001f, 1, 2, true);
    bool whole = false;
    Analyse<Vec>(tris(lined, &whole), up, 1, 0.05f, &r);
    check(whole && r.twins == 0 && r.layered == 24 && !Take(r), "a lining on the same corners, cut along the other diagonals, is found and the part left");
    std::vector<Tri> same = tris(closed), twin = same;
    for (Tri x : same) { const Corner c = x.c[1]; x.c[1] = x.c[2]; x.c[2] = c; x.shape = 1; twin.push_back(x); }
    Report rt[2];
    Analyse<Vec>(twin, up, 2, 0.05f, rt);
    check(rt[0].twins == 48 && rt[1].twins == 48 && !Take(rt[0]) && !Take(rt[1]), "a lining of the same triangles in another part: both parts left");

    // ---- lists that are not understood
    std::vector<uint8_t> m3 = material(1, false);
    check(GenModeAt(m3.data(), static_cast<uint32_t>(m3.size())) == 0, "a GEN_MODE whose mask keeps the cull bits is not used");
    std::vector<uint8_t> none = material(0), front = material(2);
    check(!DrawBothSides(none.data() + GenModeAt(none.data(), static_cast<uint32_t>(none.size()))), "no culling: nothing written");
    check(!DrawBothSides(front.data() + GenModeAt(front.data(), static_cast<uint32_t>(front.size()))), "front faces culled: nothing written");
    int bad = 0;
    const std::vector<uint8_t> good = material(1);
    for (size_t n = 0; n + 8 < good.size(); ++n) {
        const std::vector<uint8_t> cut(good.begin(), good.begin() + n);
        const uint32_t g = GenModeAt(cut.data(), static_cast<uint32_t>(n));
        if (g != 0 && g + 3 > n) ++bad;
    }
    check(bad == 0, "cut lists: never an address outside");
    std::vector<uint8_t> odd = open.dl;
    odd[0] = 0xB0;
    Mesh om = open;
    om.dl = odd;
    tris(om, &whole);
    check(!whole, "a list of lines is refused");
    std::printf(fails ? "FAIL (%d)\n" : "PASS\n", fails);
    return fails != 0;
}
