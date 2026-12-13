// flight30: host test of the flight rule in port/hrw_mp.h (GXV_FLIGHT30). g++ -std=c++17 -Iplatform/include tests/flight30_test.cpp
// Honey Hive on the console (ab8 N7, Performance): the stage's opening flight and the first seconds of control cost the game thread 19.9-20.7 ms, the front end 20.1-23.3, the GPU 14.1-14.3 ms
// (35-48 fps, uneven); play afterwards 12-15 ms a picture at 60.
#include "port/hrw_mp.h"
#include <cstdio>
#include <vector>
using namespace port::hrwmp;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

struct Costs { double g, f, u; };
static const Costs kHeavy{20.5, 22.0, 14.2}, kLight{13.0, 12.0, 14.0}, kBetween{17.0, 16.5, 15.0};

static Params P(bool deadline, int level) {
    Params p;
    p.assist = false;
    p.deadline = deadline;
    p.flight30 = level;
    return p;
}
// a second of the game: flight (play false, flight true) or control (play true); native rate from the mode and the costs
static Sec Second(bool flight, Costs c, int mode, bool quiet = true) {
    Sec s;
    s.play = !flight;
    s.flight = flight;
    s.quiet = quiet;
    s.gameMs = c.g; s.feMs = c.f; s.gpuMs = c.u; s.maxTurnMs = c.g; s.drawnN = 40;
    s.nativeFps = mode == kEven30 ? 30.0 : (c.g > 20.0 || c.f > 20.0 ? 41.0 : (c.g > 15.5 || c.f > 15.5 ? 55.0 : 60.0));
    if (mode == kEven30) {
        s.holdsVerdict = PlainCostsHold60(c.g, c.f, c.u);
        s.hopeless = PlainCostsHopeless(c.g, c.f, c.u);
    }
    return s;
}
struct Result {
    std::vector<int> modes;                 // after each second
    std::vector<FlightNote> notes;
    std::vector<int> noteAt;
    int firstTrial = -1;
};
// seconds 1..flightSecs are the flight (costs flightCosts), then control with heavyCtrl seconds of kHeavy and kLight after that, up to `total`
static Result Run(bool deadline, int level, int flightSecs, Costs flightCosts, int heavyCtrl, int total, Costs light = kLight) {
    Policy pol;
    pol.Configure(P(deadline, level));
    pol.SetFlight30(level);
    pol.Begin(0.0, kPlain60);
    Result r;
    for (int t = 1; t <= total; ++t) {
        const bool fl = t <= flightSecs;
        const Costs c = fl ? flightCosts : (t <= flightSecs + heavyCtrl ? kHeavy : light);
        const Sec s = Second(fl, c, pol.Mode());
        const Out o = pol.Tick(static_cast<double>(t), s);
        if (o.trial == 1 && r.firstTrial < 0) r.firstTrial = t;
        const FlightNote n = pol.TakeFlightNote();
        if (n.kind) { r.notes.push_back(n); r.noteAt.push_back(t); }
        r.modes.push_back(pol.Mode());
    }
    return r;
}
static int FirstAt(const Result& r, int mode, int from = 0) {
    for (size_t i = static_cast<size_t>(from); i < r.modes.size(); ++i) if (r.modes[i] == mode) return static_cast<int>(i) + 1;
    return -1;
}

int main() {
    {   // the pure parts
        CHECK(FlightActive(true, false, 0, 1) && FlightActive(true, false, 2, 0) && FlightActive(true, false, 4, 0) && FlightActive(true, false, 0, 4));
        CHECK(!FlightActive(true, false, 0, 0) && !FlightActive(true, false, 1, 0) && !FlightActive(true, false, 5, 0) && !FlightActive(true, false, 0, 5));   // (movie, talk, the far fast camera: not)
        CHECK(!FlightActive(false, false, 2, 1) && !FlightActive(true, true, 2, 1));   // (a menu / a load is not a flight)
        CHECK(!PlayActive(true, false, 0, 1, -2) && !PlayActive(true, false, 2, 0, -2));   // (the same seconds are not play)
        CHECK(Flight30Level(0, false, false) == 0 && Flight30Level(1, false, false) == 1 && Flight30Level(2, false, false) == 2 && Flight30Level(7, false, false) == 2);
        CHECK(Flight30Level(1, true, false) == 0 && Flight30Level(2, true, false) == 0 && Flight30Level(1, false, true) == 0 && Flight30Level(2, false, true) == 0);   // (lockstep, Quality: never)
    }
    for (int dl = 0; dl < 2; ++dl) {   // flight with hopeless costs: the even 30 for the rest of the flight, back to 60 after control when the costs fit
        const Result r = Run(dl != 0, 1, 14, kHeavy, 5, 70);
        const int drop = FirstAt(r, kEven30);
        std::printf("deadline %d: a 14 s flight at 20.5 / 22.0 ms, 5 s of control as heavy, then 13 / 12 / 14 ms: even 30 at t=%d, trial of 60 at t=%d, notes", dl, drop, r.firstTrial);
        for (size_t i = 0; i < r.notes.size(); ++i) std::printf(" [%d@%d]", r.notes[i].kind, r.noteAt[i]);
        std::printf("\n");
        CHECK(drop == 2);                                   // (two flight seconds in a row whose costs cannot hold 60)
        for (int t = 2; t <= 14; ++t) CHECK(r.modes[static_cast<size_t>(t - 1)] == kEven30);   // (the rest of the flight, whatever the costs do)
        CHECK(r.firstTrial > 14 + 5);                       // (not while the control seconds are still heavy)
        CHECK(r.modes.back() == kPlain60);
        CHECK(r.notes.size() == 3 && r.notes[0].kind == 1 && r.notes[1].kind == 2 && r.notes[2].kind == 3);
        if (r.notes.size() == 3) {
            CHECK(r.notes[0].gameMs == 20.5 && r.notes[0].feMs == 22.0);
            CHECK(r.noteAt[1] == 15 && r.notes[1].flightSecs == 14 && r.notes[1].heldSecs == 13);
            CHECK(r.notes[2].flightSecs == 13 && r.notes[2].ctrlSecs == r.firstTrial - 14 && r.notes[2].ctrlSecs >= 5);
            CHECK(r.noteAt[2] == r.firstTrial);
            CHECK(r.notes[2].gameMs > 20.0 && r.notes[2].feMs > 21.0);   // (the costs the log line gives are the flight's)
        }
    }
    {   // the return is the existing trial path: a kept trial ends it, a failed one backs off as always
        const Result r = Run(true, 1, 14, kHeavy, 0, 80);   // control with light costs at once
        CHECK(r.firstTrial > 14 && r.firstTrial <= 14 + 6);  // (the credit: 3 s of control, then 3 fitting seconds; far under the 8 s settle plus the 10 s timed trial)
        Result off = Run(true, 0, 14, kHeavy, 0, 80);
        CHECK(FirstAt(off, kEven30) < 0 && off.notes.empty());
    }
    for (int dl = 0; dl < 2; ++dl) {   // costs that fit: plain 60 all through the flight, no note
        const Result r = Run(dl != 0, 1, 14, kLight, 0, 40);
        CHECK(FirstAt(r, kEven30) < 0 && r.notes.empty());
        const Result b = Run(dl != 0, 1, 14, kBetween, 0, 40);   // (17 ms: slow but not hopeless; the rule is the controller's PlainCostsHopeless)
        CHECK(FirstAt(b, kEven30) < 0 && b.notes.empty());
    }
    {   // one heavy second, a heavy second with first-use work, a stall-forgiven second: none is two in a row
        Policy pol;
        pol.Configure(P(true, 1)); pol.Begin(0, kPlain60);
        const Costs seq[] = {kHeavy, kLight, kHeavy, kLight, kHeavy, kHeavy};
        bool quiet[] = {true, true, true, true, false, true};   // (second 5 holds first-use work)
        int dropAt = -1;
        for (int t = 1; t <= 6; ++t) {
            pol.Tick(t, Second(true, seq[t - 1], pol.Mode(), quiet[t - 1]));
            if (pol.Mode() == kEven30 && dropAt < 0) dropAt = t;
        }
        CHECK(dropAt == -1);   // (heavy seconds 1, 3 and 6 are never two in a row; the first-use second 5 is no vote)
        pol.Tick(7, Second(true, kHeavy, pol.Mode()));
        CHECK(pol.Mode() == kEven30);   // (6 and 7 in a row)
        Policy q;
        q.Configure(P(true, 1)); q.Begin(0, kPlain60);
        Sec a = Second(true, kHeavy, kPlain60), b = a;
        a.firstUse = true; q.Tick(1, a); q.Tick(2, b); q.Tick(3, a);
        CHECK(q.Mode() == kPlain60);   // (a first-use second is never a vote)
        q.Tick(4, b);
        CHECK(q.Mode() == kEven30);    // (two real heavy seconds, a first-use second between them neither counts nor breaks)
    }
    {   // already at the even 30 (a stage that fell earlier): nothing to do, no note, nothing taken over
        Policy pol;
        pol.Configure(P(true, 1)); pol.Begin(0, kEven30);
        for (int t = 1; t <= 10; ++t) pol.Tick(t, Second(true, kHeavy, kEven30));
        CHECK(pol.Mode() == kEven30 && pol.TakeFlightNote().kind == 0 && !pol.FlightHeld());
    }
    {   // a flight inside a plain 60 trial is left alone
        Policy pol;
        pol.Configure(P(true, 1)); pol.Begin(0, kEven30);
        int t = 1;
        for (; t <= 40 && !pol.Trialing(); ++t) pol.Tick(t, Second(false, kLight, pol.Mode()));
        CHECK(pol.Trialing());
        for (int k = 0; k < 4; ++k, ++t) pol.Tick(t, Second(true, kHeavy, kPlain60));
        CHECK(pol.Mode() == kPlain60 && !pol.FlightHeld() && pol.TakeFlightNote().kind == 0);
    }
    {   // a new scene begun while the flight's even 30 is held: noted once, state cleared
        Policy pol;
        pol.Configure(P(true, 1)); pol.Begin(0, kPlain60);
        pol.Tick(1, Second(true, kHeavy, kPlain60)); pol.Tick(2, Second(true, kHeavy, kPlain60));
        CHECK(pol.FlightHeld() && pol.TakeFlightNote().kind == 1);
        pol.Begin(10, kPlain60);
        const FlightNote n = pol.TakeFlightNote();
        CHECK(n.kind == 6 && !pol.FlightHeld() && pol.Mode() == kPlain60);
    }
    {   // census (=2): the same notes' first and last, and not one decision changes
        const Result r = Run(true, 2, 14, kHeavy, 5, 70);
        const Result z = Run(true, 0, 14, kHeavy, 5, 70);
        CHECK(r.modes == z.modes && r.firstTrial == z.firstTrial);
        CHECK(FirstAt(r, kEven30) == FirstAt(z, kEven30));
        CHECK(r.notes.size() == 2 && r.notes[0].kind == 4 && r.notes[1].kind == 5 && r.noteAt[0] == 2 && r.noteAt[1] == 15);
        if (r.notes.size() == 2) CHECK(r.notes[1].heldSecs == 13 && r.notes[1].flightSecs == 14);
    }
    {   // OFF is the policy as it was, tick for tick, whatever the flight field holds (random seconds, both shapes of caller); and the census is off the decisions too
        for (int dl = 0; dl < 2; ++dl) for (int lvl = 0; lvl <= 2; lvl += 2) {
            Policy a, b;
            Params pa = P(dl != 0, 0), pb = P(dl != 0, lvl);
            a.Configure(pa); b.Configure(pb);
            a.Begin(0, kPlain60); b.Begin(0, kPlain60);
            unsigned seed = 777u + static_cast<unsigned>(dl);
            bool same = true;
            unsigned notes = 0;
            for (int t = 1; t <= 60000; ++t) {
                seed = seed * 1664525u + 1013904223u;
                Sec s;
                s.play = (seed >> 27) > 4;
                s.nativeFps = 25 + (seed >> 8) % 38;
                s.quiet = (seed >> 5) % 7 != 0;
                const double g = 9 + (seed >> 12) % 16, f = 8 + (seed >> 16) % 16, u = 10 + (seed >> 20) % 18;
                s.gameMs = g; s.feMs = f; s.gpuMs = u; s.maxTurnMs = 30 + (seed >> 9) % 60; s.drawnN = 40;
                if (a.Mode() == kEven30) { s.holdsVerdict = PlainCostsHold60(g, f, u); s.hopeless = PlainCostsHopeless(g, f, u); }
                Sec s1 = s, s2 = s;
                s2.flight = !s.play && ((seed >> 4) & 1);   // (flight seconds: the second policy is told, the first never)
                s1.flight = false;
                const Out x = a.Tick(t, s1), y = b.Tick(t, s2);
                same = same && x.changed == y.changed && x.mode == y.mode && x.trial == y.trial && x.nextTrialSec == y.nextTrialSec && a.Mode() == b.Mode() && a.Trialing() == b.Trialing();
                if (b.TakeFlightNote().kind) ++notes;
                if ((seed >> 3) % 997 == 0) { a.Begin(t, kPlain60); b.Begin(t, kPlain60); }
            }
            CHECK(same);
            if (lvl == 0) CHECK(notes == 0 && !b.FlightHeld());
            else CHECK(notes > 0);   // (the census saw flights)
        }
    }
    std::printf(fails ? "flight30_test: %d FAILED\n" : "flight30_test: ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
