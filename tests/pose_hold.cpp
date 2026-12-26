// GXV_POSE_HOLD (port/pose_hold.h): a crowd of swaying three-joint models at 10-120 m, posed or held by the rule for 3000 turns. At every picture the vertices of the shown
// pose are projected and compared with the pose of that turn. "neg" (a rule that ignores the measured speed) must fail.
#include "port/pose_hold.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace ph = port::posehold;
static float R01() { return rand() / (float)RAND_MAX; }
struct Model {
    alignas(16) char id[16];
    float pos[3], rot[3], scale[3], radius, amp, period, pop;
    bool plant, still;
    int frames, start;
    float pose[36], shownBase[12];
    void Make(float frame, float* m) const {  // a chain of three joints along y, each bent by the sway
        float s = amp * sinf(6.2831853f * frame / period);
        if (pop > 0.0f && frame > pop) s += amp * 0.5f * (1.0f - cosf(0.25f * (frame - pop)));  // (starts from rest inside the animation)
        float x = pos[0], y = pos[1], a = 0.0f;
        for (int j = 0; j < 3; ++j) {
            a += s;
            const float c = cosf(a), n = sinf(a);
            const float t[12] = {c, -n, 0, x, n, c, 0, y, 0, 0, 1, pos[2]};
            memcpy(m + 12 * j, t, sizeof t);
            x += -n * radius * 0.3f, y += c * radius * 0.3f;
        }
    }
};
static void Px(const float* m, float vx, float vy, float focal, float* o) {
    const float x = m[0] * vx + m[1] * vy + m[3], y = m[4] * vx + m[5] * vy + m[7], z = -(m[8] * vx + m[9] * vy + m[11]);
    o[0] = focal * x / z, o[1] = focal * y / z;
}
int main(int argc, char** argv) {
    const bool neg = argc > 1 && !strcmp(argv[1], "neg");
    srand(5);
    const float limit = 0.5f, focal = 272.0f / tanf(45.0f * 3.14159265f / 360.0f);
    const float view[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    std::vector<Model> ms(400);
    for (auto& m : ms) {
        const float z = 1000.0f + 11000.0f * R01();
        m.pos[2] = -z, m.pos[0] = (R01() * 2 - 1) * 0.7f * z, m.pos[1] = (R01() * 2 - 1) * 0.4f * z;
        for (int k = 0; k < 3; ++k) m.rot[k] = 0, m.scale[k] = 1;
        m.radius = 60.0f + 300.0f * R01();
        m.amp = 0.03f * R01(), m.period = 60.0f + 120.0f * R01();
        m.plant = R01() < 0.6f, m.still = R01() < 0.15f;
        m.pop = 0.0f, m.frames = 240, m.start = rand() % 240;
        m.Make(0, m.pose);
    }
    std::vector<ph::Entry> table(ph::kEntries);
    long held = 0, asked = 0, bad = 0, changedHeld = 0, lo = 1 << 30, hi = 0;
    float worst = 0.0f;
    double sum = 0.0;
    long n = 0;
    std::vector<int> age(ms.size(), 0);
    int maxAge[2] = {0, 0};
    long whys[ph::kWhys] = {}, newWhy[2] = {};
    for (uint32_t turn = 1; turn < 3000; ++turn) {
        long posed = 0;
        for (size_t i = 0; i < ms.size(); ++i) {
            Model& m = ms[i];
            const bool moved = turn % 500 == (i % 500);
            if (moved) m.pos[0] += 40.0f;  // (a jump: must be posed at once)
            const float frame = m.still ? 7.0f : (float)((turn + m.start) % m.frames);
            ph::Inputs in;
            memset(&in, 0, sizeof in);
            memcpy(in.word, m.pos, 12), memcpy(in.word + 3, m.rot, 12), memcpy(in.word + 6, m.scale, 12);
            in.word[9] = 1;
            in.ratio = frame / m.frames;
            const float px = ph::PxPerUnit(view, m.pos[0], m.pos[1], m.pos[2], m.radius, focal);
            ph::Entry* const slot = ph::Find(table.data(), &m, turn);
            ph::Entry none;
            memset(&none, 0, sizeof none);
            ph::Entry& e = slot ? *slot : none;
            if (neg && e.speed > 0) e.speed = 0;
            const ph::Why why = ph::Decide(e, &m, &m, in, turn, m.plant, px, limit);
            ++asked, ++whys[why];
            if (why == ph::kNew) ++newWhy[e.actor != &m ? 0 : 1];
            float now[36];
            m.Make(frame, now);
            if (why == ph::kHold) {
                ++held, ++age[i];
                if (moved) ++changedHeld;
                const bool same = memcmp(now, m.pose, sizeof now) == 0;
                if (!same && age[i] > maxAge[m.plant]) maxAge[m.plant] = age[i];
                for (int j = 0; j < 3; ++j)
                    for (int v = 0; v < 8; ++v) {  // points on the circle of the model's radius round the joint
                        float a[2], b[2];
                        const float vx = m.radius * cosf(v * 0.785f), vy = m.radius * sinf(v * 0.785f);
                        Px(now + 12 * j, vx, vy, focal, a), Px(m.pose + 12 * j, vx, vy, focal, b);
                        const float d = hypotf(a[0] - b[0], a[1] - b[1]);
                        if (d > worst) worst = d;
                        if (d > limit * 1.2f) ++bad;  // (the speed may grow by more than the margin where a sway turns)
                        sum += d, ++n;
                    }
                continue;
            }
            age[i] = 0, ++posed;
            if (slot) ph::Made(e, &m, &m, in, turn, ph::MaxMove(now, m.pose, 3, m.radius), true);
            memcpy(m.pose, now, sizeof now);
        }
        if (turn > 60) lo = posed < lo ? posed : lo, hi = posed > hi ? posed : hi;
    }
    // inputs that must never be held
    ph::Entry e;
    memset(&e, 0, sizeof e);
    ph::Inputs a;
    memset(&a, 0, sizeof a);
    int x, y;
    bool rules = ph::Decide(e, &x, &x, a, 5, true, 0.1f, limit) == ph::kNew;
    ph::Made(e, &x, &x, a, 5, -1.0f, true);
    rules &= ph::Decide(e, &x, &x, a, 6, true, 0.1f, limit) == ph::kNew;  // (one pose measures nothing)
    ph::Made(e, &x, &x, a, 6, 0.1f, true);
    {
        ph::Entry f = e;
        ph::Forget(f, &x);
        rules &= ph::Decide(f, &x, &x, a, 7, false, 0.1f, limit) == ph::kNew;
        ph::Made(f, &x, &x, a, 7, 0.1f, true);
        rules &= !(f.speed >= 0.0f);  // (posed by somebody else in between: this measurement has no known age)
    }
    rules &= ph::Decide(e, &x, &y, a, 7, false, 0.1f, limit) == ph::kNew;
    rules &= ph::Decide(e, &x, &x, a, 8, false, 0.1f, limit) == ph::kAge;
    rules &= ph::Decide(e, &x, &x, a, 6 + ph::kSameAge, true, 0.0f, limit) == ph::kHold && ph::Decide(e, &x, &x, a, 7 + ph::kSameAge, true, 0.0f, limit) == ph::kAge;
    rules &= ph::Decide(e, &x, &x, a, 7, false, 0.0f, limit) == ph::kNear && ph::Decide(e, &x, &x, a, 7, false, 10.0f, limit) == ph::kFast;
    ph::Inputs b = a;
    b.ratio = 0.5f;
    rules &= ph::Decide(e, &x, &x, b, 7, true, 0.1f, limit) == ph::kFrame;
    b = a, b.word[9] = 3;
    rules &= ph::Decide(e, &x, &x, b, 7, true, 0.1f, limit) == ph::kChanged;
    e.baseStill = 0;
    rules &= ph::Decide(e, &x, &x, a, 7, true, 0.1f, limit) == ph::kBase;
    float nan3[12] = {};
    float zero[12] = {};
    nan3[2] = NAN;
    rules &= ph::MaxMove(nan3, zero, 1, 10.0f) == -1.0f;
    const bool ok = bad == 0 && changedHeld == 0 && rules && maxAge[0] <= 1 && maxAge[1] <= 2 && held > 0;
    printf("%s: %ld asked, %ld held (%.0f %%), worst error %.3f px, mean %.3f (limit %.2f, %ld points over 1.2 of it), a jump held %ld times, oldest moving pose %d / plant %d turns, "
           "poses made in one picture %ld..%ld of %zu, rules %s\n",
           ok ? "PASS" : "FAIL", asked, held, 100.0 * held / asked, worst, sum / n, limit, bad, changedHeld, maxAge[0], maxAge[1], lo, hi, ms.size(), rules ? "ok" : "BROKEN");
    printf("  hold %ld, new %ld, changed %ld, age %ld, base %ld, frame %ld, near %ld, fast %ld, due %ld (new: no entry %ld, unmeasured %ld)\n", whys[0], whys[1], whys[2], whys[3], whys[4], whys[5], whys[6], whys[7], whys[8], newWhy[0], newWhy[1]);
    return ok ? 0 : 1;
}
