// pace312b: host test of the deadline model in port/hrw_mp.h (GXV_EVEN60_DEADLINE). g++ -std=c++17 -Iplatform/include tests/even60_deadline_test.cpp
// The console figures are from the 12 Dec tours (Beach Bowl, Performance, 60 Assist off): 38.8 fps at plain 60 with game 20.3 / front end 21.0 / GPU 22.5 ms a picture;
// at the even 30 afterwards game 13.1 / front end 10.7 / GPU 16.9 ms, and the trial that followed was kept at 60.2 fps.
#include "port/hrw_mp.h"
#include <algorithm>
#include <cstdio>
#include <functional>
#include <vector>
using namespace port::hrwmp;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static Params P(bool deadline) {
    Params p;
    p.assist = false;   // (the game's default: plain 60 <-> an even 30)
    p.deadline = deadline;
    return p;
}
static Sec S(double fps, double game, double fe, double gpu, bool quiet = true, double maxTurn = 0, int drawnN = 0) {
    Sec s;
    s.play = true; s.nativeFps = fps; s.quiet = quiet;
    s.gameMs = game; s.feMs = fe; s.gpuMs = gpu; s.maxTurnMs = maxTurn > 0 ? maxTurn : game; s.drawnN = drawnN ? drawnN : static_cast<int>(fps);
    // what the callers compute for the rules that exist (vgx_galaxy.cpp): at the even 30 only
    return s;
}
struct Trace { int secPlain = 0, secEven = 0, changes = 0, trials = 0, kept = 0, failed = 0; std::vector<int> modes; };
// world(t, mode) -> the second the game would measure in that mode
static Trace Run(bool deadline, int seconds, const std::function<Sec(int, int)>& world) {
    Policy pol;
    pol.Configure(P(deadline));
    pol.Begin(0.0, kPlain60);
    Trace tr;
    for (int t = 1; t <= seconds; ++t) {
        Sec s = world(t, pol.Mode());
        if (pol.Mode() == kEven30) {
            s.holdsVerdict = PlainCostsHold60(s.gameMs, s.feMs, s.gpuMs);
            s.hopeless = PlainCostsHopeless(s.gameMs, s.feMs, s.gpuMs);
        }
        const Out o = pol.Tick(static_cast<double>(t), s);
        if (o.changed) ++tr.changes;
        if (o.trial == 1) ++tr.trials;
        if (o.trial == 2) ++tr.kept;
        if (o.trial == 3) ++tr.failed;
        tr.modes.push_back(pol.Mode());
        (pol.Mode() == kEven30 ? tr.secEven : tr.secPlain) += 1;
    }
    return tr;
}
static int FirstAt(const Trace& t, int mode, int from = 0) {
    for (size_t i = static_cast<size_t>(from); i < t.modes.size(); ++i) if (t.modes[i] == mode) return static_cast<int>(i) + 1;
    return -1;
}

int main() {
    {   // the pure tests
        CHECK(DeadlineFits60(13.1, 10.7, 16.9) && !PlainCostsHold60(13.1, 10.7, 16.9));     // (the console's kept trial: the GPU at 16.9 ms is no reason to wait)
        CHECK(DeadlineFits60(12.8, 10.5, 18.2) && !DeadlineFits60(12.8, 10.5, 19.0));
        CHECK(!DeadlineFits60(16.0, 10.0, 12.0) && !DeadlineFits60(12.0, 16.0, 12.0) && !DeadlineFits60(0, 10, 10) && !DeadlineFits60(10, 0, 10) && !DeadlineFits60(10, 10, 0));
        Sec s = S(50, 14.0, 12, 12);
        CHECK(!IsolatedEvent(s));
        s.quiet = false; CHECK(IsolatedEvent(s)); s.quiet = true;
        s.firstUse = true; CHECK(IsolatedEvent(s)); s.firstUse = false;
        s.forgiven = 1; CHECK(IsolatedEvent(s)); s.forgiven = 0;
        s = S(50, 15.0, 12, 12, true, 120.0, 50);   // one 120 ms turn among 50: the others average 12.9 ms
        CHECK(IsolatedEvent(s));
        s = S(40, 24.0, 12, 12, true, 45.0, 40);    // every turn is long: sustained, not an event
        CHECK(!IsolatedEvent(s));
        s = S(50, 14.0, 12, 12, true, 39.0, 50);    // under the spike threshold
        CHECK(!IsolatedEvent(s));
    }
    {   // OFF is the policy as it was, tick for tick, whatever the new fields hold (random seconds, both callers' shapes)
        Policy a, b;
        Params p = P(false);
        a.Configure(p); b.Configure(p);
        a.Begin(0, kPlain60); b.Begin(0, kPlain60);
        unsigned seed = 4242;
        bool same = true;
        for (int t = 1; t <= 40000; ++t) {
            seed = seed * 1664525u + 1013904223u;
            Sec s;
            s.play = (seed >> 27) != 0;
            s.nativeFps = 25 + (seed >> 8) % 38;
            s.quiet = (seed >> 5) % 7 != 0;
            const double g = 9 + (seed >> 12) % 16, f = 8 + (seed >> 16) % 16, u = 10 + (seed >> 20) % 18;
            if (a.Mode() == kEven30) { s.holdsVerdict = PlainCostsHold60(g, f, u); s.hopeless = PlainCostsHopeless(g, f, u); }
            Sec s2 = s;
            s2.gameMs = g; s2.feMs = f; s2.gpuMs = u; s2.maxTurnMs = 200; s2.drawnN = 40; s2.firstUse = true;   // (the deadline model's inputs: must not be read)
            const Out x = a.Tick(t, s), y = b.Tick(t, s2);
            same = same && x.changed == y.changed && x.mode == y.mode && x.trial == y.trial && x.nextTrialSec == y.nextTrialSec && a.Mode() == b.Mode() && a.Trialing() == b.Trialing();
            if ((seed >> 3) % 997 == 0) { a.Begin(t, kPlain60); b.Begin(t, kPlain60); }
        }
        CHECK(same);
        CHECK(b.Events() == 0 && b.DeadlineDrops() == 0 && b.DeadlineReturns() == 0);
    }
    {   // Beach Bowl's costs as logged, arriving in the middle of a stage that held 60 (t = 20), and gone again at t = 60.
        auto world = [](int t, int mode) {
            if (t < 20 || t >= 60) return mode == kPlain60 ? S(60.2, 13.1, 10.7, 16.9) : S(30.0, 13.1, 10.7, 16.9);
            return mode == kPlain60 ? S(38.8, 20.3, 21.0, 22.5) : S(30.0, 20.3, 21.0, 22.5);
        };
        const Trace a = Run(false, 100, world), b = Run(true, 100, world);
        const int dropA = FirstAt(a, kEven30), dropB = FirstAt(b, kEven30);
        const int retA = FirstAt(a, kPlain60, 59), retB = FirstAt(b, kPlain60, 59);
        std::printf("overload from t=20 to 60: rules as before: uneven plain 60 until t=%d, back at 60 at t=%d, %d trials (%d failed) | deadline: until t=%d, back at t=%d, %d trials (%d failed)\n",
                    dropA, retA, a.trials, a.failed, dropB, retB, b.trials, b.failed);
        CHECK(dropA == 28 && dropB == 23);            // (two windows of skipping seconds against 4 seconds of costs that cannot hold 60)
        CHECK(a.failed == 0 && b.failed == 0);        // (no trial against costs that cannot hold: as before)
        CHECK(retA > 59 && retB > 59 && retB <= retA + 2);
        CHECK(a.modes.back() == kPlain60 && b.modes.back() == kPlain60);
    }
    {   // a timed trial fails (the costs did not fit yet), and three seconds later they do. Before: the next trial is 20 s away. Deadline: the costs' own verdict is still armed.
        auto world = [](int t, int mode) {
            if (t < 14) return mode == kPlain60 ? S(45.0, 17.0, 17.0, 21.0) : S(30.0, 17.0, 17.0, 21.0);
            return mode == kPlain60 ? S(60.0, 13.1, 10.7, 16.9) : S(30.0, 13.1, 10.7, 16.9);
        };
        auto run = [&](bool deadline, int* failedAt, int* keptAt) {
            Policy pol;
            pol.Configure(P(deadline));
            pol.Begin(0, kEven30);
            *failedAt = *keptAt = -1;
            for (int t = 1; t <= 60; ++t) {
                Sec s = world(t, pol.Mode());
                if (pol.Mode() == kEven30) { s.holdsVerdict = PlainCostsHold60(s.gameMs, s.feMs, s.gpuMs); s.hopeless = PlainCostsHopeless(s.gameMs, s.feMs, s.gpuMs); }
                const Out o = pol.Tick(t, s);
                if (o.trial == 3 && *failedAt < 0) *failedAt = t;
                if (o.trial == 2 && *keptAt < 0) *keptAt = t;
            }
        };
        int fa, ka, fb, kb;
        run(false, &fa, &ka); run(true, &fb, &kb);
        std::printf("a failed timed trial, then the costs fit: before: failed t=%d, 60 kept at t=%d (%d s at 30 after the failure) | deadline: failed t=%d, kept at t=%d (%d s)\n", fa, ka, ka - fa, fb, kb, kb - fb);
        CHECK(fa == fb && fa > 0 && ka - fa >= 20 && kb > 0 && kb - fb <= 10);
    }
    {   // the return alone: at the even 30 with the console's costs. Before: the timed trial (10 s). Deadline: 3 fitting seconds after the 6 s gap.
        Policy a, b;
        a.Configure(P(false)); b.Configure(P(true));
        a.Begin(0, kEven30); b.Begin(0, kEven30);
        int ta = -1, tb = -1;
        for (int t = 1; t <= 40; ++t) {
            Sec s = S(30.0, 13.1, 10.7, 16.9);
            s.holdsVerdict = PlainCostsHold60(13.1, 10.7, 16.9); s.hopeless = false;
            if (a.Tick(t, s).trial == 1 && ta < 0) ta = t;
            if (b.Tick(t, s).trial == 1 && tb < 0) tb = t;
        }
        std::printf("return from the even 30 (game 13.1, front end 10.7, GPU 16.9 ms): trial at t=%d before, t=%d with the deadline model\n", ta, tb);
        CHECK(ta == 10 && tb == 8);   // (settle 8 s; the fit run is already 3 by then)
    }
    {   // isolated spikes at plain 60: every second has ONE 120 ms turn (a streaming load) and reads 50 fps; the stage holds 60 otherwise.
        auto world = [](int, int mode) { return mode == kPlain60 ? S(50.0, 15.0, 12.0, 13.0, true, 120.0, 50) : S(30.0, 12.9, 12.0, 13.0); };
        const Trace a = Run(false, 60, world), b = Run(true, 60, world);
        std::printf("a 120 ms turn every second: before: %d s at the even 30, %d changes | deadline: %d s at 30, %d changes\n", a.secEven, a.changes, b.secEven, b.changes);
        CHECK(a.secEven > 0 && b.secEven == 0 && b.changes == 0);
    }
    {   // sustained overload is never excused: every turn is long
        auto world = [](int, int mode) { return mode == kPlain60 ? S(40.0, 24.0, 22.0, 20.0, true, 45.0, 40) : S(30.0, 24.0, 22.0, 20.0); };
        const Trace b = Run(true, 40, world);
        CHECK(FirstAt(b, kEven30) == 8 && b.trials == 0);   // (hopeless costs: no timed trial either, as before)
    }
    {   // a skipping 60 whose costs are NOT hopeless (between the limits) still falls by the ten-second rule, no sooner
        auto world = [](int, int mode) { return mode == kPlain60 ? S(48.0, 18.0, 18.5, 20.0) : S(30.0, 18.0, 18.5, 20.0); };
        const Trace a = Run(false, 40, world), b = Run(true, 40, world);
        CHECK(FirstAt(a, kEven30) == FirstAt(b, kEven30) && FirstAt(a, kEven30) >= 10);
    }
    {   // a trial with first-use work in two of its seconds. Before: two failed votes, back to 30, the next trial in 20 s. Deadline: those seconds are not judged.
        auto mk = [](bool deadline, int* keptAt, int* failedAt) {
            Policy pol;
            pol.Configure(P(deadline));
            pol.Begin(0, kEven30);
            *keptAt = *failedAt = -1;
            int trialT = -1;
            for (int t = 1; t <= 60; ++t) {
                Sec s;
                if (pol.Mode() == kEven30) { s = S(30.0, 13.0, 11.0, 14.0); s.holdsVerdict = true; }
                else if (trialT > 0 && (t == trialT + 2 || t == trialT + 3)) s = S(41.0, 13.0, 11.0, 14.0, false);   // (a shader compiled: 41 fps that second)
                else s = S(59.8, 13.0, 11.0, 14.0);
                const Out o = pol.Tick(t, s);
                if (o.trial == 1 && trialT < 0) trialT = t;
                if (o.trial == 2 && *keptAt < 0) *keptAt = t;
                if (o.trial == 3 && *failedAt < 0) *failedAt = t;
            }
            return pol.Mode();
        };
        int keptA, failedA, keptB, failedB;
        mk(false, &keptA, &failedA);
        const int modeB = mk(true, &keptB, &failedB);
        std::printf("trial with two first-use seconds: before: failed at t=%d (kept t=%d) | deadline: kept at t=%d (failed t=%d)\n", failedA, keptA, keptB, failedB);
        CHECK(failedA > 0 && (keptA < 0 || keptA > failedA));
        CHECK(failedB < 0 && keptB > 0 && modeB == kPlain60);
    }
    {   // the extension is bounded: a trial whose every second is an event still ends (judged after dlTrialExtra seconds), and a failed deadline trial backs off as before
        Policy pol;
        pol.Configure(P(true));
        pol.Begin(0, kEven30);
        int trialT = -1, endT = -1, second = -1;
        for (int t = 1; t <= 80; ++t) {
            Sec s;
            if (pol.Mode() == kEven30) s = S(30.0, 13.0, 11.0, 14.0);
            else s = S(40.0, 13.0, 11.0, 14.0, false);
            const Out o = pol.Tick(t, s);
            if (o.trial == 1) { if (trialT < 0) trialT = t; else if (second < 0) second = t; }
            if (o.trial == 3 && endT < 0) endT = t;
        }
        std::printf("a trial of nothing but events: begun t=%d, ended t=%d, the next at t=%d\n", trialT, endT, second);
        CHECK(trialT > 0 && endT > 0 && endT - trialT <= 5 + 2);
        CHECK(second - endT >= 20);   // (the deadline's fast return is disarmed by the failure: the timed trial, backed off, as before)
    }
    {   // GXV_EVEN60_TRIAL_MEAN: 55 / 60 / 55 / 59 fps fails the 3-of-4 vote; its mean, 57, keeps the trial. A trial at 50 to 53, or one whose last second skips badly, still fails; off = as before.
        auto end = [](double mean, std::vector<double> f, bool deadline = true) {
            Params p = P(deadline); p.trialMeanFps = mean;
            Policy pol; pol.Configure(p); pol.Begin(0, kEven30);
            int trialT = -1;
            for (int t = 1; t <= 60; ++t) {
                Sec s = pol.Mode() == kEven30 ? S(30.0, 13.0, 11.0, 14.0) : S(f[std::min<size_t>(f.size() - 1, static_cast<size_t>(t - trialT - 1))], 13.0, 11.0, 16.0);
                if (pol.Mode() == kEven30) s.holdsVerdict = true;
                const Out o = pol.Tick(t, s);
                if (o.trial == 1 && trialT < 0) trialT = t;
                if (o.trial == 2 || o.trial == 3) return o.trial;
            }
            return 0;
        };
        const std::vector<double> close = {40, 55, 60, 55, 59};
        CHECK(end(0, close) == 3 && end(54, close) == 2 && end(54, close, false) == 3);
        CHECK(end(54, {40, 50, 53, 50, 53}) == 3 && end(54, {40, 60, 55, 55, 47}) == 3 && end(54, {40, 60, 60, 60, 60}) == 2);
    }
    {   // GXV_EVEN60_TRIAL_RECOVER: a trial that starts in the last seconds of a heavy stretch (console 22 Dec, Beach Bowl). The latest three seconds decide, at most three more are given.
        auto end = [](int recover, std::vector<double> f, int* secs, bool deadline = true) {
            Params p = P(deadline); p.trialMeanFps = 54; p.trialRecover = recover;
            Policy pol; pol.Configure(p); pol.Begin(0, kEven30);
            int trialT = -1;
            for (int t = 1; t <= 60; ++t) {
                Sec s = pol.Mode() == kEven30 ? S(30.0, 13.0, 11.0, 14.0) : S(f[std::min<size_t>(f.size() - 1, static_cast<size_t>(t - trialT - 1))], 13.0, 11.0, 16.0);
                if (pol.Mode() == kEven30) s.holdsVerdict = true;
                const Out o = pol.Tick(t, s);
                if (o.trial == 1 && trialT < 0) trialT = t;
                if (o.trial == 2 || o.trial == 3) { *secs = t - trialT; return o.trial; }
            }
            return 0;
        };
        int n = 0;
        const std::vector<double> tail = {35, 40, 42, 47, 61, 60, 60, 60};          // (the log's shape: 46.8 in the fourth second, 61.4 in the last)
        CHECK(end(0, tail, &n) == 3 && n == 5);
        CHECK(end(3, tail, &n) == 2 && n == 6);                                     // (47, 61, 60: kept one second later)
        CHECK(end(3, tail, &n, false) == 3 && n == 5);                              // (only with the deadline model)
        CHECK(end(3, {35, 40, 42, 44, 55.5, 55, 55, 55}, &n) == 2 && n == 7);
        CHECK(end(3, {35, 38, 40, 42, 44, 45, 45, 45}, &n) == 3 && n == 5);         // (not recovering: no extra second)
        CHECK(end(3, {35, 40, 42, 44, 53, 45, 60, 60}, &n) == 3 && n == 6);         // (falls back: over at once)
        CHECK(end(3, {35, 40, 42, 44, 53, 53, 53, 53, 53}, &n) == 3 && n == 8);     // (52-54 for ever: bounded)
        CHECK(end(3, {40, 60, 60, 60, 60}, &n) == 2 && n == 4);                     // (a good trial ends as before)
    }
    std::printf(fails ? "even60_deadline_test: %d FAILED\n" : "even60_deadline_test: ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
