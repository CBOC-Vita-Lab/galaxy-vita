// assist324: host test of GXV_PAIR_CONFIRM (port/pose_phase.h PairConfirm): the pair cuts act only where the next turn is an undrawn one. The turn rhythm is made by the real skip
// rule (frame_pace.h LegacySkip, GXV_SIM_EXACT=1 as in Performance) on sim_clock_test.cpp's model of the game loop and its retrace queue; the costs are those of the "even60" lines
// of the 3.2.3 console tours (game thread drawn / undrawn ms). A STALE picture: one drawn right after a cut turn (it shows that turn's poses, clipping and HUD layout, which were left out).
//   tools/test_pair_confirm.sh
#include "port/frame_pace.h"
#include "port/pose_phase.h"
#include "port/sim_clock.h"
#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>
using port::pace::LegacySkip;
using port::pace::SimClock;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static constexpr int64_t kP = LegacySkip::kPeriodNs;

struct Out { int pictures = 0, afterUndrawn = 0, cut = 0, stale = 0; double fps = 0; };
struct Cutter {
    bool confirm;
    port::posephase::PairConfirm rule{};
    bool prevDrawn = true, lastCut = false;
    bool Turn(bool drawn, Out& o) {   // perf.cpp PairConfirmTurnBegin + PairTurnBegin
        const bool held = rule.Begin(drawn), first = drawn && !prevDrawn;
        prevDrawn = drawn;
        if (drawn) ++o.pictures;
        if (drawn && lastCut) ++o.stale;
        if (first) ++o.afterUndrawn;
        lastCut = first && (!confirm || held);
        if (lastCut) ++o.cut;
        return lastCut;
    }
};
static Out Pattern(const std::vector<int>& drawn, bool confirm) {
    Out o; Cutter c{confirm};
    for (int d : drawn) c.Turn(d != 0, o);
    return o;
}
// saved: ms a cut turn does not spend
static Out Play(double drawnMs, double undrawnMs, double sd, double saved, bool confirm, int turns = 18000) {
    LegacySkip rule(3, 2, 6, nullptr, 2, port::pace::StallForgiveNs(80));
    SimClock clock; clock.Configure(4);
    Out o; Cutter c{confirm};
    std::mt19937 rng(7);
    std::normal_distribution<double> noise(0, sd);
    int64_t now = 100; uint32_t retrace = 0; bool queued = false;
    auto advance = [&](int64_t to) { while (static_cast<int64_t>(retrace + 1) * kP <= to) { ++retrace; queued = true; } now = to; };
    for (int i = 0; i < turns; ++i) {
        clock.Begin(retrace, false, 0u);
        rule.SetExact(clock.Owed());
        const LegacySkip::Verdict v = rule.Turn(now, true, 0);
        if (rule.DebtZeroed()) clock.Forgive(v.forgiven ? SimClock::kStall : SimClock::kOwned);
        const bool drawn = v.code == 0;
        double ms = (drawn ? drawnMs : undrawnMs) + noise(rng);
        if (c.Turn(drawn, o)) ms -= saved;
        advance(now + static_cast<int64_t>(std::max(ms, 1.0) * 1e6));
        if (v.code != 2) { if (!queued) advance(static_cast<int64_t>(retrace + 1) * kP); queued = false; now += 20000; }
    }
    o.fps = o.pictures * 1e9 / now;
    return o;
}
int main() {
    // an even 30: cut on every pair but the first; nothing stale
    std::vector<int> even30; for (int i = 0; i < 600; ++i) even30.push_back(i & 1);
    const Out e0 = Pattern(even30, false), e1 = Pattern(even30, true);
    CHECK(e0.stale == 0 && e1.stale == 0 && e0.cut - e1.cut == 1);
    // the even 30 with a catch-up (two undrawn in a row): the rhythm is still confirmed
    std::vector<int> slip = even30; slip.insert(slip.begin() + 301, 0);
    CHECK(Pattern(slip, true).stale == 0 && Pattern(slip, true).cut == e1.cut);
    // a plain 60 with single skips (one in 4, one in 60): every cut was stale; none is made now
    for (int n : {3, 4, 60}) {
        std::vector<int> p; for (int i = 0; i < 1200; ++i) p.push_back(i % n != 0);
        const Out a = Pattern(p, false), b = Pattern(p, true);
        CHECK(a.stale >= a.cut - 1 && a.cut > 0 && b.cut == 0 && b.stale == 0);
    }
    // an even 30 that ends in a plain 60: one stale picture, no more
    std::vector<int> end = even30; end.insert(end.end(), 600, 1);
    CHECK(Pattern(end, true).stale == 1);
    std::printf("               %-34s | %6s %6s | %12s %11s | %12s %11s\n", "costs (drawn / undrawn ms)", "fps 0", "fps 1", "cut 0", "stale 0", "cut 1", "stale 1");
    struct { const char* name; double d, u, sd; } rows[] = {{"Observatory  15.6 /  7.5", 15.6, 7.5, 1.5}, {"Observatory  17.9 /  8.0", 17.9, 8.0, 1.5}, {"Honeyhive    20.3 /  9.0", 20.3, 9.0, 1.5},
        {"Beach Bowl   20.8 /  9.2", 20.8, 9.2, 1.5}, {"Beach Bowl   22.1 / 10.0", 22.1, 10.0, 1.5}};
    for (double saved : {0.5, 1.0, 1.5}) for (const auto& r : rows) {   // (saved: assumed, not measured)
        const Out a = Play(r.d, r.u, r.sd, saved, false), b = Play(r.d, r.u, r.sd, saved, true);
        std::printf("saved %.1f ms  ", saved);
        std::printf("%-34s | %6.1f %6.1f | %12d %11d | %12d %11d\n", r.name, a.fps, b.fps, a.cut, a.stale, b.cut, b.stale);
        CHECK(b.stale <= a.stale);
    }
    std::printf(fails ? "pair_confirm: %d FAILED\n" : "pair_confirm: PASS\n", fails);
    return fails != 0;
}
