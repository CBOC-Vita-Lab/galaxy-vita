// GXV_PLANT_MERGE: a resting flower / bush bed (PlantGroup, up to 7 members of one small rigid model) far from the camera is drawn as one model: the first member's
// shapes with a geometry list that holds every member's copy. Pure part (no game types), host test tests/plantmerge_test.cpp; glue in Game/MapObj/PlantGroup.cpp.
// WHY: the Honeyhive logic profile has 187.7 blue flowers posed a turn (27 beds of 7) and ~400 static shapes a picture in the fly-over and after a (re)start; a draw costs the
// front end ~30 us and the game thread ~10 us whatever its size, and the 7 members differ in nothing but their matrix.
// HOW: for a run (one shape's matrix group, rigid to one joint) with the joint matrices L of the leading member and M of another, a vertex v of the other is written as
// v' = L^-1 M v (normals by the inverse transpose), so the leader's own draw (its matrix, material, light, fog, shader) puts it where M put it. The lists, vertex by
// vertex the members' own, follow each other in member order. Colours and texture coordinates are the model's own arrays with the model's own indices.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace port {
namespace plantmerge {

constexpr int kMaxMembers = 7;
constexpr int kMaxRuns = 16;
constexpr uint16_t kNone = 0xFFFF;
typedef float M34[3][4];

// ---- one run's list ------------------------------------------------------------------------------------------------------------------------------------------------
// Where the position / normal index sits in a vertex of the model's list (sizes 1 or 2 bytes; nrmSize 0: no normals), and the vertex's length.
struct Format { uint32_t stride = 0, posOff = 0, posSize = 0, nrmOff = 0, nrmSize = 0; };
inline uint32_t OutStride(const Format& f) { return f.stride + (2 - f.posSize) + (f.nrmSize ? 2 - f.nrmSize : 0); }

inline uint32_t Index(const uint8_t* p, uint32_t size) { return size == 1 ? p[0] : (static_cast<uint32_t>(p[0]) << 8) | p[1]; }

// Calls f(vertex pointer) for every vertex, c(op, count) for every primitive. false: the list holds something else than whole primitives.
template <class C, class F>
inline bool Walk(const uint8_t* dl, uint32_t size, const Format& fm, C c, F f) {
    const uint8_t* q = dl;
    const uint8_t* const end = dl + size;
    while (q < end) {
        const uint8_t op = *q;
        if (op == 0) { ++q; continue; }
        if (op < 0x80 || op > 0xBF || end - q < 3) return false;
        const uint32_t n = (static_cast<uint32_t>(q[1]) << 8) | q[2];
        q += 3;
        if (static_cast<uint32_t>(end - q) < n * fm.stride) return false;
        c(op, n);
        for (uint32_t i = 0; i < n; ++i, q += fm.stride) f(q);
    }
    return true;
}

struct Count { uint32_t pos = 0, nrm = 0, bytes = 0, verts = 0; };
// The distinct positions / normals a run uses, numbered in the order met. posMap / nrmMap: posNum / nrmNum entries, all kNone on entry; posSrc / nrmSrc (may be null)
// take the source index of each number.
inline bool Scan(const uint8_t* dl, uint32_t size, const Format& fm, uint32_t posNum, uint32_t nrmNum, uint16_t* posMap, uint16_t* nrmMap, uint16_t* posSrc,
                 uint16_t* nrmSrc, Count* out) {
    Count n;
    bool ok = true;
    const bool whole = Walk(dl, size, fm, [&](uint8_t, uint32_t c) { n.bytes += 3 + c * OutStride(fm); n.verts += c; },
        [&](const uint8_t* v) {
            const uint32_t p = Index(v + fm.posOff, fm.posSize);
            if (p >= posNum || p >= kNone) { ok = false; return; }
            if (posMap[p] == kNone) { if (posSrc) posSrc[n.pos] = static_cast<uint16_t>(p); posMap[p] = static_cast<uint16_t>(n.pos++); }
            if (fm.nrmSize) {
                const uint32_t r = Index(v + fm.nrmOff, fm.nrmSize);
                if (r >= nrmNum || r >= kNone) { ok = false; return; }
                if (nrmMap[r] == kNone) { if (nrmSrc) nrmSrc[n.nrm] = static_cast<uint16_t>(r); nrmMap[r] = static_cast<uint16_t>(n.nrm++); }
            }
        });
    *out = n;
    return whole && ok && n.verts != 0;
}
inline uint32_t ListBytes(const Count& c, int members) { return (c.bytes * static_cast<uint32_t>(members) + 31u) & ~31u; }

// The merged list: the run's primitives once per member. Member m's position number k is written as posBase + m * c.pos + k (16 bits, big-endian), normals alike.
// `out` holds ListBytes(c, members); the caller has checked that the last index is under kNone.
inline void Write(const uint8_t* dl, uint32_t size, const Format& fm, const Count& c, const uint16_t* posMap, const uint16_t* nrmMap, uint32_t posBase, uint32_t nrmBase,
                  int members, uint8_t* out) {
    uint8_t* o = out;
    for (int m = 0; m < members; ++m) {
        const uint32_t pb = posBase + static_cast<uint32_t>(m) * c.pos, nb = nrmBase + static_cast<uint32_t>(m) * c.nrm;
        Walk(dl, size, fm, [&](uint8_t op, uint32_t n) { *o++ = op; *o++ = static_cast<uint8_t>(n >> 8); *o++ = static_cast<uint8_t>(n); },
            [&](const uint8_t* v) {
                for (uint32_t i = 0; i < fm.stride;) {
                    uint32_t x;
                    if (i == fm.posOff) { x = pb + posMap[Index(v + i, fm.posSize)]; i += fm.posSize; }
                    else if (fm.nrmSize && i == fm.nrmOff) { x = nb + nrmMap[Index(v + i, fm.nrmSize)]; i += fm.nrmSize; }
                    else { *o++ = v[i++]; continue; }
                    *o++ = static_cast<uint8_t>(x >> 8);
                    *o++ = static_cast<uint8_t>(x);
                }
            });
    }
    const uint32_t used = static_cast<uint32_t>(o - out);
    memset(o, 0, ListBytes(c, members) - used);
}

// ---- matrices --------------------------------------------------------------------------------------------------------------------------------------------------------
// rel = L^-1 M and its normal matrix (the inverse transpose of rel's 3x3). false: L or M cannot be inverted, or a value is not finite.
inline bool Relative(const M34 L, const M34 M, float rel[3][4], float nrm[3][3]) {
    double inv[3][3];
    const double a = L[0][0], b = L[0][1], c = L[0][2], d = L[1][0], e = L[1][1], f = L[1][2], g = L[2][0], h = L[2][1], i = L[2][2];
    const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!(fabs(det) > 1e-9) || !(fabs(det) < 1e9)) return false;
    inv[0][0] = (e * i - f * h) / det; inv[0][1] = (c * h - b * i) / det; inv[0][2] = (b * f - c * e) / det;
    inv[1][0] = (f * g - d * i) / det; inv[1][1] = (a * i - c * g) / det; inv[1][2] = (c * d - a * f) / det;
    inv[2][0] = (d * h - e * g) / det; inv[2][1] = (b * g - a * h) / det; inv[2][2] = (a * e - b * d) / det;
    double r[3][4];
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 4; ++x) {
            double s = 0.0;
            for (int k = 0; k < 3; ++k) s += inv[y][k] * (static_cast<double>(M[k][x]) - (x == 3 ? static_cast<double>(L[k][3]) : 0.0));
            r[y][x] = s;
            rel[y][x] = static_cast<float>(s);
            if (!(fabs(s) < 1e6)) return false;
        }
    }
    const double dr = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
    if (!(fabs(dr) > 1e-6)) return false;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x) {  // (cofactor / determinant = the inverse transpose)
            const int y1 = (y + 1) % 3, y2 = (y + 2) % 3, x1 = (x + 1) % 3, x2 = (x + 2) % 3;
            nrm[y][x] = static_cast<float>((r[y1][x1] * r[y2][x2] - r[y1][x2] * r[y2][x1]) / dr);
        }
    return true;
}
inline void Point(const float m[3][4], const float* v, float* o) {
    for (int y = 0; y < 3; ++y) o[y] = m[y][0] * v[0] + m[y][1] * v[1] + m[y][2] * v[2] + m[y][3];
}
inline void Dir(const float m[3][3], const float* v, float* o) {
    for (int y = 0; y < 3; ++y) o[y] = m[y][0] * v[0] + m[y][1] * v[1] + m[y][2] * v[2];
}

// The values go to a grid of 2^-k (k as fine as 16 bits allow, at most 1/1024), so that the front end's GXV_VTXPACK keeps 16-bit vertices as it does for the model's own.
inline int GridBits(float maxAbs, int most) {
    int k = most;
    while (k > 0 && maxAbs * static_cast<float>(1 << k) > 32700.0f) --k;
    return k;
}
inline float Snap(float v, int k) {
    const float s = static_cast<float>(1 << k);
    return floorf(v * s + 0.5f) / s + 0.0f;  // (+ 0: never -0)
}

// ---- when ------------------------------------------------------------------------------------------------------------------------------------------------------------
constexpr float kHyst = 0.08f;       // a merged bed is taken apart this share of the distance nearer than it is put together
constexpr float kPlayerGap = 1000.0f;  // units between the player and the bed's edge under which a bed is never merged (it is about to be touched)
// d: the camera's distance to the bed's near edge; p: the player's (negative: no player known)
inline bool Want(bool merged, float d, float p, float dist) {
    if (!(dist > 0.0f)) return false;
    const float k = merged ? 1.0f - kHyst : 1.0f;
    return d > dist * k && (p < 0.0f || p > kPlayerGap * k);
}
// A member of a bed whose merged geometry is already made stops swaying when its clock passes the frame it was made at, so nothing moves when it is used again.
inline bool AtFrame(float frame, float made, float rate) {
    const float r = rate < 0.0f ? -rate : rate;
    return fabsf(frame - made) <= r + 0.01f;  // (a whole step: at the even 30 the clock moves two steps every 2nd turn, and half of the beds would never come nearer)
}
constexpr int kRemakeTurns = 900;    // (15 s without meeting that frame, e.g. one member was shaken out of its loop: the geometry is made again)
constexpr unsigned kQuietPics = 8;   // pictures since the geometry was last drawn before it may be written again (the front end reads it later than the game thread)

}  // namespace plantmerge
}  // namespace port
