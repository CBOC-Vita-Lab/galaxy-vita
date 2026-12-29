// Guppy on its rail (Syati.cpp updatePoseByRail, the shipped text): the smoothed direction that gives the roll starts from the rail, not from
// whatever the heap held at that place. Before, the roll of the first seconds depended on it.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#define TARGET_PC 1
using f32 = float;
struct TVec3f {
    f32 x, y, z;
    TVec3f() {}  // (leaves the members as they are, like the game's)
    TVec3f(f32 a, f32 b, f32 c) : x(a), y(b), z(c) {}
    void sub(const TVec3f& o) { x -= o.x; y -= o.y; z -= o.z; }
    void set(const TVec3f& o) { *this = o; }
    void zero() { x = y = z = 0; }
    f32 dot(const TVec3f& o) const { return x * o.x + y * o.y + z * o.z; }
    TVec3f cross(const TVec3f& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    TVec3f operator-() const { return {-x, -y, -z}; }
};
static f32 sRoll;
struct TQuat4f {
    void set(f32, f32, f32, f32) {}
    void setEulerZ(f32 r) { sRoll = r; }
    void mult(const TQuat4f&, const TQuat4f&) {}
    void slerp(const TQuat4f&, double) {}
};
struct Syati {
    TVec3f mGravity{0, -1, 0};
    TQuat4f _8C;
    TVec3f _9C;
    f32 coord = 0;
    Syati();
    void updatePoseByRail();
};
namespace MR {
static f32 getRailCoord(const Syati* s) { return s->coord; }
static void calcRailPosAtCoord(TVec3f* out, const Syati*, f32 c) { *out = {0, 0, c}; }  // a straight rail
static TVec3f getRailDirection(const Syati*) { return {0, 0, 1}; }
static void vecKillElement(const TVec3f& v, const TVec3f& n, TVec3f* out) { const f32 d = v.dot(n); *out = {v.x - n.x * d, v.y - n.y * d, v.z - n.z * d}; }
static bool isNearZero(const TVec3f& v) { return std::fabs(v.x) < 0.001f && std::fabs(v.y) < 0.001f && std::fabs(v.z) < 0.001f; }
static void normalize(TVec3f* v) { const f32 l = std::sqrt(v->dot(*v)); *v = {v->x / l, v->y / l, v->z / l}; }
static void normalizeOrZero(TVec3f* v) { if (isNearZero(*v)) v->zero(); else normalize(v); }
static void vecBlend(const TVec3f& a, const TVec3f& b, TVec3f* out, f32 t) { *out = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
static f32 acos(f32 v) { return v >= 1 ? 0 : v <= -1 ? 3.14159265f : std::acos(v); }
static bool isSameDirection(const TVec3f&, const TVec3f&) { return false; }
static void makeQuatFromVec(TQuat4f*, const TVec3f&, const TVec3f&) {}
}
Syati::Syati() {
#include "ctor.inc"
}
#include "pose.inc"

int main() {
    int failed = 0;
    const f32 junk[][3] = {{0, 0, 0}, {3, 0, -7}, {-1e20f, 5, 1e20f}, {0.5f, 0, 0}};
    for (const auto& j : junk) {
        alignas(Syati) unsigned char room[sizeof(Syati)];
        Syati* before = reinterpret_cast<Syati*>(room);
        std::memset(room, 0, sizeof room);
        std::memcpy(&before->_9C, j, sizeof j);
        Syati* s = new (room) Syati;
        f32 most = 0;
        for (int i = 0; i < 300; ++i) { sRoll = 0; s->coord += 20; s->updatePoseByRail(); most = std::fmax(most, std::fabs(sRoll)); }
        const bool ok = most < 0.02f;
        failed += !ok;
        std::printf("%s: heap held (%g %g %g): the largest roll on a straight rail is %.1f degrees\n", ok ? "ok" : "FAIL", j[0], j[1], j[2], most * 57.2958f);
    }
    return failed != 0;
}
