// GXV_DECOR_KEEP=2 switch rule (platform/include/port/plantfar.h): monotonic in distance, hysteresis, nested subsets, no one-picture change.
//   c++ -std=c++17 -Iplatform/include tests/plantfar_test.cpp -o /tmp/plantfar_test && /tmp/plantfar_test
#include "port/plantfar.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using namespace port::plantfar;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (0)

int main() {
    const float lim = 4000.0f;
    CHECK(Tier(0, 9999.0f, 0.0f) == 0);   // off
    // monotonic going out and coming back, one switch per boundary
    int t = 0, changes = 0;
    for (float d = 0; d <= 12000; d += 10) { const int n = Tier(t, d, lim); CHECK(n >= t); changes += n != t; t = n; }
    CHECK(t == 2 && changes == 2);
    changes = 0;
    for (float d = 12000; d >= 0; d -= 10) { const int n = Tier(t, d, lim); CHECK(n <= t); changes += n != t; t = n; }
    CHECK(t == 0 && changes == 2);
    // hysteresis: a camera wobbling by less than the band around a boundary changes the tier once at most
    for (float edge : {lim, lim * kTier2}) {
        t = Tier(0, edge - 50.0f, lim);
        changes = 0;
        for (int i = 0; i < 1000; ++i) { const int n = Tier(t, edge + ((i & 1) ? 100.0f : -100.0f), lim); changes += n != t; t = n; }
        CHECK(changes <= 1);
    }
    // idempotent: judging the same distance twice changes nothing
    for (float d = 0; d < 12000; d += 37)
        for (int was = 0; was < 3; ++was) { const int a = Tier(was, d, lim); CHECK(Tier(a, d, lim) == a); }
    for (int count = 1; count <= 20; ++count) {
        for (int i = 0; i < count; ++i) {
            CHECK(Target(0, i, count) == 1.0f);
            CHECK(!Kept(2, i, count) || Kept(1, i, count));   // nested: a member dropped at tier 1 never comes back at tier 2
            for (int tier = 0; tier < 3; ++tier) CHECK(Target(tier, i, count) <= kMaxGrow);
        }
        CHECK(KeptCount(2, count) >= 1 && KeptCount(2, count) <= KeptCount(1, count));
    }
    CHECK(KeptCount(1, 7) == 4 && KeptCount(2, 7) == 3);
    // no picture changes a member's size by more than 1/kTicks, and every change finishes
    for (float from : {0.0f, 1.0f, 1.32f, 1.5f})
        for (float to : {0.0f, 1.0f, 1.32f, 1.5f}) {
            float cur = from;
            int n = 0;
            while (cur != to) { const float nx = Step(cur, to); CHECK(std::fabs(nx - cur) <= 1.0f / kTicks + 1e-5f); CHECK((to - nx) * (to - from) >= 0); cur = nx; CHECK(++n <= 2 * kTicks); }
        }
    CHECK(Shown(0.0f) == kMinScale && Shown(1.2f) == 1.2f);
    // GXV_DECOR_KEEP_BEDS: never more than the limit after the first turn, the nearest ones, no limit = all, and a camera walking through a field trades few beds
    for (int i = 0; i < 7; ++i) CHECK(Target(kOver, i, 7) == 0.0f);
    {
        const int kBeds = 60;
        for (int limit : {0, 1, 8, 40, 200}) {
            FarBeds f;
            bool over[kBeds] = {};
            int trades = 0;
            for (int turn = 0; turn < 3600; ++turn) {
                f.Begin(limit);
                int drawn = 0;
                float farthest = 0, nearestLeft = 1e9f;
                for (int b = 0; b < kBeds; ++b) {
                    const float x = (float)((b * 7919) % 200) * 100.0f - 10000.0f, y = (float)((b * 104729) % 200) * 100.0f - 10000.0f;
                    const float d = std::sqrt((x - turn * 3.0f) * (x - turn * 3.0f) + y * y);
                    const bool o = f.Over(d, over[b]);
                    if (turn > 1 && o != over[b]) ++trades;
                    over[b] = o;
                    if (!o) { ++drawn; if (d > farthest) farthest = d; } else if (d < nearestLeft) nearestLeft = d;
                }
                if (turn == 0) continue;
                CHECK(limit == 0 || limit >= kBeds ? drawn == kBeds : drawn <= limit + 1);
                CHECK(nearestLeft >= farthest * (1.0f - kHyst) - 10.0f);
            }
            std::printf("limit %d: %d beds of %d traded in a minute\n", limit, trades, kBeds);
            CHECK(trades < 200);
        }
    }
    std::puts("plantfar: ok");
    return 0;
}
