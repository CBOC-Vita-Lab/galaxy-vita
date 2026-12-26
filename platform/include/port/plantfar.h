// GXV_DECOR_KEEP=2: the cheap far flower / bush bed. Pure logic (no game types), host test tests/plantfar_test.cpp; glue in decomp/src/Game/MapObj/PlantGroup.cpp
// (scales, held pose) and LiveActor.cpp port_anim_flush_stale (not posed / not drawn). A bed beyond the old GXV_PB_DECOR distance is no longer clipped: it keeps a
// fixed subset of its members, a little larger, holding one pose, until the game's own far clip. Dropped members shrink away and come back over kTicks turns (never in
// one picture). A bed is never hidden for its size: at the game's 10000-unit far plane a bed of radius 300 is still some 40 pixels wide. But a far bed is not free
// (about 0.12-0.32 ms of front end each, by the port's own per-shape figures), 3.2.3 drew none, and a flower field has many: GXV_DECOR_KEEP_BEDS (8) is the most that are
// drawn at once, the nearest ones; the others shrink away the same way (tier 3), and come back when they are among the nearest (FarBeds).
#pragma once

#include <math.h>

namespace port {
namespace plantfar {

constexpr int kTicks = 24;          // game turns of a full shrink / grow (0.4 s)
constexpr float kHyst = 0.08f;      // a tier is left this share of its distance nearer than it was entered
constexpr float kTier2 = 1.75f;     // the second tier starts at this times the first tier's distance
constexpr float kMaxGrow = 1.5f;    // a kept member is never larger than this
constexpr float kMinScale = 0.03f;  // never a zero scale in the matrices (a member at 0 is not drawn at all)
constexpr int kOver = 3;            // the tier of a far bed over the limit: every member dropped

enum : unsigned char { kDrop = 1, kHold = 2, kPosed = 4 };   // the member's flags for the pose flush

// 0 full, 1 and 2 far. d: camera distance of the bed's near edge; limit: the old horizon (<= 0: off).
inline int Tier(int was, float d, float limit) {
    if (!(limit > 0.0f)) return 0;
    const float in1 = limit, in2 = limit * kTier2;
    if (d > (was >= 2 ? in2 * (1.0f - kHyst) : in2)) return 2;
    if (d > (was >= 1 ? in1 * (1.0f - kHyst) : in1)) return 1;
    return 0;
}
// Which members a tier keeps (by index: stable; tier 2's set lies inside tier 1's). Member 0 is the centre, 1.. the ring; odd ones are every other ring place.
inline bool Kept(int tier, int idx, int count) {
    if (tier >= kOver) return false;
    if (tier <= 0 || count <= 3) return true;
    if (tier == 1) return idx == 0 || (idx & 1) != 0;
    return (idx & 1) != 0;
}
inline int KeptCount(int tier, int count) {
    int n = 0;
    for (int i = 0; i < count; ++i) n += Kept(tier, i, count) ? 1 : 0;
    return n;
}
// The member's size factor the tier asks for: 0 = dropped; a kept one makes up some of the bed's lost cover.
inline float Target(int tier, int idx, int count) {
    if (!Kept(tier, idx, count)) return 0.0f;
    const int n = KeptCount(tier, count);
    if (n <= 0 || n >= count) return 1.0f;
    const float g = sqrtf(static_cast<float>(count) / static_cast<float>(n));
    return g > kMaxGrow ? kMaxGrow : g;
}
// one turn of the way from cur to the target
inline float Step(float cur, float target) {
    const float s = 1.0f / kTicks;
    if (cur < target) return cur + s >= target ? target : cur + s;
    return cur - s <= target ? target : cur - s;
}
inline float Shown(float cur) { return cur < kMinScale ? kMinScale : cur; }

// The limit. Every far bed in view asks once a turn; the turn's distances give the next turn's cut: the distance of the first bed over the limit. A bed over the cut is
// left out; it comes back when it is kHyst nearer than the cut, so two beds at about the same distance do not trade places every turn.
class FarBeds {
public:
    static constexpr int kMax = 128;  // (more far beds in view than this: the rest are over the limit anyway)
    // once a turn, before the beds ask. limit <= 0: no limit.
    void Begin(int limit) {
        cut_ = 0.0f;
        if (limit > 0 && n_ > limit) {
            for (int k = 0; k <= limit; ++k) {  // (the limit + 1 nearest to the front: at most 128 x 9 compares a turn at the default)
                int m = k;
                for (int i = k + 1; i < n_; ++i) if (d_[i] < d_[m]) m = i;
                const float t = d_[k]; d_[k] = d_[m]; d_[m] = t;
            }
            cut_ = d_[limit];
        }
        n_ = 0;
    }
    bool Over(float d, bool was) {
        if (n_ < kMax) d_[n_++] = d;
        return cut_ > 0.0f && d >= cut_ * (was ? 1.0f - kHyst : 1.0f);
    }
    float Cut() const { return cut_; }
    int Asked() const { return n_; }  // far beds in view since Begin
private:
    float d_[kMax] = {};
    int n_ = 0;
    float cut_ = 0.0f;  // 0: every far bed is drawn
};

}  // namespace plantfar
}  // namespace port
