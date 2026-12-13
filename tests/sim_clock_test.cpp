// sim312: host test of port/sim_clock.h with the real skip rule (frame_pace.h LegacySkip) on a model of the game loop and the game's retrace queue.
// g++ -std=c++17 -Iplatform/include tests/sim_clock_test.cpp
//
// The model: the display raises a retrace every 16.683 ms and posts its count into a queue of ONE (a retrace that finds the queue full is dropped: JUTVideo::postRetraceProc,
// OS_MESSAGE_NOBLOCK). A turn that draws, or is left out with code 1, ends by taking a message (waiting for one if the queue is empty); a turn left out with code 2 does not.
// A drawn turn costs `drawn` ms and an undrawn one `undrawn` ms, plus the spikes of the trace.
#include "port/frame_pace.h"
#include "port/sim_clock.h"
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>
using port::pace::LegacySkip;
using port::pace::SimClock;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static constexpr int64_t kP = LegacySkip::kPeriodNs;

struct Result {
    uint32_t turns = 0, pictures = 0, lateSkips = 0, gained = 0, dropped = 0, lateDenied = 0, owedMax = 0;
    double seconds = 0, speedPct = 0, worst1s = 100, slowGapMs = 0;
    uint32_t slowTurns = 0, slowLong = 0;
    std::vector<uint8_t> codes;
};
// cost(turn index, drawn) -> ns of work. exact: GXV_SIM_EXACT=1. maxStep: GXV_SKIP_MAXSTEP (2 in Performance mode). forgiveMs: GXV_STALL_FORGIVE (80 there).
static Result Run(bool exact, int nTurns, const std::function<int64_t(int, bool)>& cost, int maxStep = 2, long forgiveMs = 80, bool owns = false) {
    LegacySkip rule(3, 2, 6, nullptr, maxStep, port::pace::StallForgiveNs(forgiveMs));
    SimClock clock;
    clock.Configure(4);
    Result r;
    int64_t now = 100;            // the first turn starts just after retrace 0
    uint32_t retrace = 0;         // retraces raised so far (the next one is at (retrace + 1) * kP)
    bool queued = false;          // the queue of one
    auto advance = [&](int64_t to) {   // raise the retraces up to `to`
        while (static_cast<int64_t>(retrace + 1) * kP <= to) { ++retrace; queued = true; }   // (a full queue: the message is dropped, the count still advances)
        now = to;
    };
    std::vector<int64_t> starts;
    const int64_t t0 = now;
    for (int i = 0; i < nTurns; ++i) {
        starts.push_back(now);
        clock.Begin(retrace, false, starts.size() > 1 ? static_cast<uint32_t>((now - starts[starts.size() - 2]) / 1000) : 0u);
        if (owns) rule.SetOwns(true);
        if (exact) rule.SetExact(clock.Owed()); else rule.ClearExact();
        const LegacySkip::Verdict v = rule.Turn(now, true, 0);
        if (rule.DebtZeroed()) clock.Forgive(v.forgiven ? SimClock::kStall : SimClock::kOwned);
        clock.Decision(rule.LegacyBehind(), v.code == 2);
        r.codes.push_back(static_cast<uint8_t>(v.code));
        ++r.turns;
        if (v.code == 0) ++r.pictures;
        if (v.code == 2) ++r.lateSkips;
        advance(now + cost(i, v.code == 0));
        if (v.code != 2) {   // the retrace wait
            if (!queued) advance(static_cast<int64_t>(retrace + 1) * kP);
            queued = false;
            now += 20000;    // (the wake-up)
        }
    }
    const SimClock::Window w = clock.Take();
    r.gained = w.gained; r.dropped = w.Dropped(); r.lateDenied = w.lateDenied; r.owedMax = w.owedMax;
    r.slowTurns = w.slowTurns; r.slowGapMs = w.slowGapUs / 1000.0; r.slowLong = w.slowLong;
    r.seconds = (now - t0) / 1e9;
    r.speedPct = 100.0 * r.turns * kP / static_cast<double>(now - t0);
    for (size_t a = 0, b = 0; b < starts.size(); ++b) {   // the slowest whole second (turn starts)
        while (starts[b] - starts[a] > 1000000000ll) ++a;
        if (a > 0 && starts[b] - starts[a - 1] >= 1000000000ll) {
            const double sp = 100.0 * (b - (a - 1)) * kP / static_cast<double>(starts[b] - starts[a - 1]);
            if (sp < r.worst1s) r.worst1s = sp;
        }
    }
    return r;
}
static int64_t Ms(double ms) { return static_cast<int64_t>(ms * 1e6); }

int main() {
    {   // a game that fits: 60.00 either way, identical decisions, nothing gained, owed or dropped
        auto cost = [](int, bool d) { return d ? Ms(12) : Ms(6); };
        const Result a = Run(false, 3000, cost), b = Run(true, 3000, cost);
        CHECK(a.codes == b.codes && a.pictures == 3000 && a.gained == 0 && b.gained == 0 && a.dropped == 0);
        CHECK(a.speedPct > 99.95 && a.speedPct < 100.05 && b.speedPct > 99.95 && b.speedPct < 100.05);
    }
    {   // the Observatory's shape: a 14 ms turn with a 26 ms one every 15th (9 ms late, no refresh lost). Legacy: a late skip for each, and the game runs AHEAD
        // (over 100 %); exact: no skip, every picture drawn, exactly 100 %.
        auto cost = [](int i, bool d) { return d ? (i % 15 == 7 ? Ms(26) : Ms(14)) : Ms(6); };
        const Result a = Run(false, 6000, cost), b = Run(true, 6000, cost);
        std::printf("spiky 60:   legacy %.2f %% of real time, %u pictures, %u late skips, %u turns gained | exact %.2f %%, %u pictures, %u late skips, %u gained, %u half-late turns drawn\n",
                    a.speedPct, a.pictures, a.lateSkips, a.gained, b.speedPct, b.pictures, b.lateSkips, b.gained, b.lateDenied);
        CHECK(a.speedPct > 100.5 && a.gained >= 100 && a.lateSkips >= 100);
        CHECK(b.speedPct > 99.95 && b.speedPct < 100.05 && b.gained == 0 && b.lateSkips == 0 && b.pictures == 6000 && b.lateDenied >= 100);
        CHECK(b.worst1s > 99.0);
    }
    {   // a turn that really loses a refresh (40 ms): both rules take one no-wait turn for it; exact is at 100 %, never above
        auto cost = [](int i, bool d) { return d ? (i % 60 == 30 ? Ms(40) : Ms(13)) : Ms(6); };
        const Result a = Run(false, 6000, cost), b = Run(true, 6000, cost);
        std::printf("lost refresh: legacy %.2f %%, %u late skips, %u gained | exact %.2f %%, %u late skips, %u gained, owed at most %u\n", a.speedPct, a.lateSkips, a.gained, b.speedPct,
                    b.lateSkips, b.gained, b.owedMax);
        CHECK(b.lateSkips >= 95 && b.lateSkips <= 105 && b.gained == 0 && b.speedPct > 99.9 && b.speedPct < 100.05 && b.owedMax <= 2);
        CHECK(a.speedPct >= b.speedPct - 0.05);
    }
    {   // sustained overload (a drawn turn of 19 ms): both rules keep 60 turns a second with a picture left out now and then; exact never runs ahead and loses no more pictures
        auto cost = [](int, bool d) { return d ? Ms(19) : Ms(6); };
        const Result a = Run(false, 6000, cost), b = Run(true, 6000, cost);
        std::printf("overload 19 ms: legacy %.2f %%, %u pictures | exact %.2f %%, %u pictures, gained %u, dropped %u\n", a.speedPct, a.pictures, b.speedPct, b.pictures, b.gained, b.dropped);
        CHECK(b.speedPct > 99.8 && b.speedPct < 100.05 && b.gained == 0 && b.dropped == 0);
        CHECK(b.pictures + 5 >= a.pictures);
    }
    {   // heavy overload with the step cap (a drawn turn of 30 ms, a picture at least every 2 turns): the pair is 36 ms, the game cannot keep 60 with either rule;
        // the backlog stays bounded (the cap drops the rest and counts it) and the two rules run at the same speed
        auto cost = [](int, bool d) { return d ? Ms(30) : Ms(6); };
        const Result a = Run(false, 3000, cost), b = Run(true, 3000, cost);
        std::printf("overload 30 ms: legacy %.2f %% | exact %.2f %%, owed at most %u, dropped %u turns\n", a.speedPct, b.speedPct, b.owedMax, b.dropped);
        CHECK(b.slowTurns >= 53 && b.slowTurns <= 57 && b.slowLong >= 25 && b.slowGapMs < 40);   // (sustained: half of the second's turns are over 20 ms, none is a hitch)
        CHECK(b.owedMax <= 4 && b.dropped > 0 && b.speedPct < 95 && b.speedPct > a.speedPct - 0.5 && b.speedPct < a.speedPct + 0.5);
    }
    {   // a 61 ms hitch (under the 80 ms stall threshold) in a game that fits: the backlog (3 refreshes) is caught up, bounded, and then the game is at 100 %, not above
        auto cost = [](int i, bool d) { return (i == 300 ? Ms(50) : 0) + (d ? Ms(11) : Ms(5)); };
        const Result a = Run(false, 1200, cost), b = Run(true, 1200, cost);
        std::printf("61 ms hitch: legacy %.2f %% (worst second %.1f %%), %u late skips, gained %u | exact %.2f %% (worst second %.1f %%), %u late skips, gained %u\n", a.speedPct, a.worst1s,
                    a.lateSkips, a.gained, b.speedPct, b.worst1s, b.lateSkips, b.gained);
        CHECK(b.gained == 0 && b.speedPct > 99.9 && b.speedPct < 100.05 && b.lateSkips == 2 && b.dropped == 0);   // (the hitch turn spans three retraces and takes one message itself: two were dropped)
        CHECK(b.slowTurns == 60 && b.slowGapMs > 60 && b.slowGapMs < 63 && b.slowLong == 1);   // (caught up inside its own second; the census still names the hitch: one long turn)
        CHECK(a.gained >= 1 && a.lateSkips == 3);   // (the legacy rule takes a third and runs a turn ahead)
    }
    {   // a 200 ms stall is forgiven by both (GXV_STALL_FORGIVE=80): no catch-up burst; the exact clock drops what it owed and says why
        auto cost = [](int i, bool d) { return (i == 300 ? Ms(200) : 0) + (d ? Ms(11) : Ms(5)); };
        const Result b = Run(true, 1200, cost);
        CHECK(b.lateSkips == 0 && b.dropped >= 4 && b.gained == 0);
    }
    {   // the speed guard owns the repayment: the rule leaves no turn out as late in either mode, and the exact clock keeps no backlog for later
        auto cost = [](int, bool d) { return d ? Ms(22) : Ms(6); };
        const Result a = Run(false, 600, cost, 2, 80, true), b = Run(true, 600, cost, 2, 80, true);
        CHECK(a.lateSkips == 0 && b.lateSkips == 0 && a.codes == b.codes && b.owedMax <= 4);
    }
    {   // off (ClearExact) is the legacy rule, decision for decision, whatever the census counted: a rule that never heard of the clock gives the same codes
        LegacySkip plain(3, 2, 6, nullptr, 2, port::pace::StallForgiveNs(80)), withCensus(3, 2, 6, nullptr, 2, port::pace::StallForgiveNs(80));
        int64_t now = 0;
        unsigned seed = 12345;
        bool same = true;
        for (int i = 0; i < 20000; ++i) {
            seed = seed * 1664525u + 1013904223u;
            now += Ms(4 + (seed >> 8) % 30) + ((seed >> 20) % 97 == 0 ? Ms(150) : 0);
            const unsigned pending = (seed >> 3) % 4;
            withCensus.ClearExact();
            const LegacySkip::Verdict x = plain.Turn(now, (seed >> 28) != 0, pending), y = withCensus.Turn(now, (seed >> 28) != 0, pending);
            same = same && x.code == y.code && x.behind == y.behind && x.gpuBusy == y.gpuBusy && x.capped == y.capped && x.forgiven == y.forgiven;
        }
        CHECK(same);
    }
    {   // the clock alone: the cap, a reset, the line
        SimClock c;
        c.Configure(4);
        CHECK(c.Begin(100, false) == 0);
        CHECK(c.Begin(101, false) == 0);
        CHECK(c.Begin(103, false) == 1);    // one refresh lost
        CHECK(c.Begin(103, false) == 0);    // the no-wait turn paid it
        CHECK(c.Begin(103, false) == 0);    // a second one: gained
        CHECK(c.Begin(104, false) == 0);    // in phase again, one turn ahead: an event, not a state
        CHECK(c.Begin(115, false) == 4);    // 10 lost: 6 dropped, 4 kept
        CHECK(c.Begin(400, true) == 0);     // a load
        SimClock::Window w = c.Take();
        CHECK(w.gained == 1 && w.dropped[SimClock::kCap] == 6 && w.owedMax == 4 && w.resyncs == 1 && w.turns == 8);
        char line[640];
        const int n = SimClock::Format(line, sizeof line, w, 0, 5.0);
        CHECK(n > 0 && n < 640 && std::strstr(line, "sim-exact: GXV_SIM_EXACT=0, 5.0 s: turns 8") && std::strstr(line, "ahead 1 turns") && std::strstr(line, "owed at most 4") &&
              std::strstr(line, "dropped 6 turns") && std::strstr(line, "not taken 0"));
        std::printf("%s\n", line);
    }
    std::printf(fails ? "sim_clock_test: %d FAILED\n" : "sim_clock_test: ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
