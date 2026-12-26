// GXV_POSE_HOLD (hold324): a far model of the drawn turn's pose flush keeps the pose of its last computation for a picture or two while the difference is
// smaller than half a pixel. Pure logic (no game types); host test tests/pose_hold.cpp (tools/test_pose_hold.sh); glue in LiveActor.cpp port_anim_flush_stale.
//
// WHY. In a plain 60 every deferred model (GXV_ANIM_LOD: decoration, map objects and characters beyond 30 m; the flower beds' plants at any distance) is
// posed for every picture. The older every-n-th-turn cuts judge by distance alone, looked bad, and leave nothing out there since GXV_POSE_PHASE=1.
//
// THE RULE measures. Each made pose is compared with the one before: the farthest any point of the model can have moved is, over its joints,
//     |dt| + |dM| * R      dt, dM: the change of the joint's translation and 3x3 part (a norm never less than the true one), R: the model's bounding radius.
// Per turn, that is its speed. A pose is held only while  speed * age * 1.15  (position, rotation and scale must be the very same bits), seen from the nearest
// point of the model and with the picture's stretch away from its centre, stays under the limit in pixels of the 544-line picture.
// The view pass still runs every picture, so a moving camera never sees a held model lag: only its own animation does.
//   Always posed: another animation, a blend, a weight or a frame that is not where the measured rate puts it (a loop's jump, a new speed); a moved, turned
//   or scaled actor; a base matrix that moved at the last measurement; a model whose nearest point is within kNearZ; a pose not measured yet.
//   Age limit: 1 turn; 2 for a plant (its base matrix is its position and rotation alone); a plant whose inputs are the same bits kSameAge turns.
// Worst case: 0.6 of a pixel (a sway that turns gains more speed than the margin in one step; tests/pose_hold.cpp); a motion that starts from rest inside one animation is seen 1 turn (a plant: 2 turns, 33 ms) late. Models take turns (Due) so that the flush costs
// the same in every picture.
#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace port {
namespace posehold {

constexpr float kMargin = 1.15f;    // the speed may grow by this between two poses
constexpr float kNearZ = 1000.0f;   // units from the camera's plane to the model's nearest point
constexpr float kDecay = 0.75f;     // a speed is forgotten this slowly
constexpr int kSameAge = 8;
constexpr unsigned kEntries = 1024;  // a power of two (72 KiB on the console)

struct Inputs {
    uint32_t word[11];  // position, rotation, scale; the first track's animation; a hash of every track and weight (bits)
    float ratio;        // the animation's frame ratio (0 without one)
};
inline uint32_t Mix(uint32_t h, uint32_t v) { h = (h ^ v) * 0x85EBCA6Bu; return h ^ (h >> 15); }
inline bool SameWords(const Inputs& a, const Inputs& b) { return memcmp(a.word, b.word, sizeof a.word) == 0; }

struct Entry {
    const void* actor;
    const void* model;
    uint32_t turn;      // of the last made pose
    float speed;        // units a turn, < 0: not measured
    float dRatio;       // the frame ratio's step a turn at the measurement
    uint8_t baseStill;  // the base matrix kept its bits between the last two poses
    uint8_t pad[3];
    Inputs in;
};

inline unsigned Slot(const void* actor) {
    uint32_t h = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(actor) >> 4) * 0x9E3779B1u;
    h = (h ^ (h >> 15)) * 0x85EBCA6Bu;  // (actors of one class lie a fixed step apart: one multiplication folds some steps onto a few slots)
    return h >> 22;
}
static_assert(kEntries == 1024, "Slot shifts by 32 - 10");
// The actor's entry, or one it may take over; null: both its places are in use (it is posed as before).
inline Entry* Find(Entry* table, const void* actor, uint32_t turn) {
    Entry* const a = table + Slot(actor);
    Entry* const b = table + (Slot(actor) ^ 1u);
    if (a->actor == actor) return a;
    if (b->actor == actor) return b;
    Entry* const old = turn - a->turn >= turn - b->turn ? a : b;
    return old->actor == nullptr || turn - old->turn > static_cast<uint32_t>(kSameAge) + 1u ? old : nullptr;
}

// The farthest a point within r of a joint's origin moved: a, b row-major 3x4 matrices, n of them.
inline float MaxMove(const float* a, const float* b, unsigned n, float r) {
    float worst = 0.0f;
    for (unsigned j = 0; j < n; ++j, a += 12, b += 12) {
        // (the 3x3 part's norm squared is the largest eigenvalue of its columns' products, at most the largest row sum of that symmetric matrix)
        float xx = 0.0f, yy = 0.0f, zz = 0.0f, xy = 0.0f, xz = 0.0f, yz = 0.0f, t2 = 0.0f;
        for (int row = 0; row < 3; ++row) {
            const float d0 = a[row * 4] - b[row * 4], d1 = a[row * 4 + 1] - b[row * 4 + 1], d2 = a[row * 4 + 2] - b[row * 4 + 2], d3 = a[row * 4 + 3] - b[row * 4 + 3];
            xx += d0 * d0, yy += d1 * d1, zz += d2 * d2;
            xy += d0 * d1, xz += d0 * d2, yz += d1 * d2;
            t2 += d3 * d3;
        }
        xy = fabsf(xy), xz = fabsf(xz), yz = fabsf(yz);
        const float r0 = xx + xy + xz, r1 = yy + xy + yz, r2 = zz + xz + yz;
        const float m2 = r0 > r1 ? (r0 > r2 ? r0 : r2) : (r1 > r2 ? r1 : r2);
        const float s = sqrtf(t2) + sqrtf(m2) * r;
        if (!(s == s)) return -1.0f;  // (not a number: not measured)
        if (s > worst) worst = s;
    }
    return worst;
}

// Pixels a unit covers at the model's nearest point, 0 = too near (or not a number). focal: 272 / tan(fovy / 2).
inline float PxPerUnit(const float view[3][4], float x, float y, float z, float radius, float focal) {
    const float depth = -(view[2][0] * x + view[2][1] * y + view[2][2] * z + view[2][3]) - radius;
    if (!(depth >= kNearZ)) return 0.0f;
    const float vx = fabsf(view[0][0] * x + view[0][1] * y + view[0][2] * z + view[0][3]) + radius;
    const float vy = fabsf(view[1][0] * x + view[1][1] * y + view[1][2] * z + view[1][3]) + radius;
    return focal / (depth * depth) * sqrtf(depth * depth + vx * vx + vy * vy);  // (a point at view (x, y, -d) moved by one unit in any direction)
}

enum Why : int { kHold = 0, kNew, kChanged, kAge, kBase, kFrame, kNear, kFast, kDue, kWhys };

// May the pose stand for this picture? limitPx: the error allowed.
inline Why Decide(const Entry& e, const void* actor, const void* model, const Inputs& in, uint32_t turn, bool plant, float pxPerUnit, float limitPx) {
    if (e.actor != actor || e.model != model || !(e.speed >= 0.0f)) return kNew;
    if (!SameWords(e.in, in)) return kChanged;
    if (!e.baseStill) return kBase;
    const uint32_t age = turn - e.turn;
    if (age == 0) return kHold;  // (posed on this very turn's state already)
    const bool same = memcmp(&e.in.ratio, &in.ratio, 4) == 0;
    if (plant && same) {
        return age <= static_cast<uint32_t>(kSameAge) ? kHold : kAge;  // (the same function of the same inputs)
    }
    const uint32_t maxAge = plant ? 2u : 1u;
    if (age > maxAge) return kAge;
    if (!(pxPerUnit > 0.0f)) return kNear;
    const float want = e.dRatio * static_cast<float>(age), got = in.ratio - e.in.ratio;
    const float slack = fabsf(e.dRatio) * 0.5f + 1e-5f;
    if (!(fabsf(got - want) <= slack)) return kFrame;
    if (!(e.speed * static_cast<float>(age) * kMargin * pxPerUnit <= limitPx)) return kFast;
    // Which of them poses in this picture: a model that may only be one turn old every 2nd turn, one that may be two turns old every 3rd, spread by address.
    const uint32_t every = plant && e.speed * 2.0f * kMargin * pxPerUnit <= limitPx ? 3u : 2u;
    if ((turn + Slot(actor)) % every == 0u) return kDue;
    return kHold;
}

// The model was posed by somebody else since (or without being measured): its entry says nothing about the matrices it has now.
inline void Forget(Entry& e, const void* actor) {
    if (e.actor == actor) e.actor = nullptr;
}

// A pose was made. move: MaxMove against the pose before it, < 0 = there was none to compare with.
inline void Made(Entry& e, const void* actor, const void* model, const Inputs& in, uint32_t turn, float move, bool baseStill) {
    const uint32_t age = turn - e.turn;
    const bool known = e.actor == actor && e.model == model && SameWords(e.in, in);
    float speed = -1.0f, dRatio = 0.0f;
    if (known && move >= 0.0f && age >= 1 && age <= static_cast<uint32_t>(kSameAge) + 1u) {
        speed = move / static_cast<float>(age);
        dRatio = (in.ratio - e.in.ratio) / static_cast<float>(age);
        if (e.speed * kDecay > speed) speed = e.speed * kDecay;
    }
    e.actor = actor;
    e.model = model;
    e.turn = turn;
    e.speed = speed;
    e.dRatio = dRatio;
    e.baseStill = baseStill ? 1 : 0;
    e.in = in;
}

}  // namespace posehold
}  // namespace port
