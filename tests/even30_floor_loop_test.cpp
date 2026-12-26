// GXV_EVEN30_FLOOR (frame_pace.h PresentSync::SetFloor) in a CLOSED loop: tests/turn_elastic_model.cpp's model (game thread, front end, render thread, GPU, three display buffers, a display queue of two, the
// callback) with the real LegacySkip, SkipPattern, SimClock, SpeedGuard, TurnClock, PresentSync, Spike Absorb and Drain33, plus the policy's step 60 -> 30 -> 60. What tests/even30_floor_test.cpp does not have:
// the pictures of the 60 still on their way when the 30 begins, a single long picture, a scene change's turns (all of them draw), and the measure that a player sees: a picture is up for as many
// refreshes as the game moved ("off"), and how long the pad waits for the picture. A MODEL, not a measurement.
//   g++ -std=c++17 -O2 -Iplatform/include tests/even30_floor_loop_test.cpp -o /tmp/even30_loop && /tmp/even30_loop
#include "port/drain33.h"
#include "port/frame_pace.h"
#include "port/sim_clock.h"
#include "port/speed_guard.h"
#include "port/spike_absorb.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace port::pace;
static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)
static const double P = 16683.35;   // us
struct Lane { double ms, slowSd, slowTau, fastSd, spikeP, spikeMs; };
struct Scn {
    double evenFrom = -1, evenTo = 1e9; int floorV = 0;   // the policy's even 30 between these seconds; GXV_EVEN30_FLOOR: 0 no floor, 1 bounded, 2 always
    double changeFrom = 1e9, changeTo = 1e9;       // a scene change: every turn draws at the normal pace (GameSystem.cpp: allowed = 0), the policy still at its even 30
    Lane game{14.0, 0, 60, 0.3, 0, 0}, fe{12.0, 0, 60, 0.3, 0, 0}, gpu{15.0, 0, 60, 0.3, 0, 0};
    double undrawnMs = 6.0, cpuMs = 5.0, seconds = 120;
    unsigned initL = 5, seed = 1;
    double hitchEveryS = 0, hitchMs = 0;        // a long game turn now and then
    double lateEveryS = 0, lateMs = 0;          // a long GPU picture now and then
    bool elastic = false, pay = false;
    // A stretch as the console's restart window (all off: the model above). An undrawn turn is no fixed 6 ms there: it runs the whole logic, and its calc-anim waits for the front end.
    double undrawnSd = 0, undrawnCalcMs = -1;   // >= 0: the part of an undrawn turn after the front end's finish of the picture before (GXV_DRAWDONE_DEFER=2)
    bool anyPhase = false;                      // the first turn begins anywhere in a refresh (by the seed)
    double stallMs = 0;                         // the first turn: a stall, forgiven over 80 ms (GXV_STALL_FORGIVE)
    double heavyS = 0;                          // the costs above hold until then; after it the light ones
    double rampMs = 0;                          // heavier by this at its start, evenly down to 0 at heavyS (every turn)
    double lightGame = 0, lightUndrawn = 0, lightFe = 0;
    double quietS = 0;                          // the speed guard does not count until then (the grace after a load)
};
struct Res { unsigned chTurns = 0; unsigned err[4] = {}; unsigned h[6] = {}, st[6] = {}; double backMs = 0, latPeak = 0; unsigned drops = 0; std::vector<double> latT; double fps, missed, lat, padMs, speed, worst; unsigned late, busy, noWait, misses, lEnd, ahead, h3, turns, pics, capped, lost, denied, owedMax, dropped; double idleMs; };
struct Rng { uint32_t s; double U() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; } double N() { double a = 0; for (int i = 0; i < 12; ++i) a += U(); return a - 6; } };
struct Cost { double slow = 0; double Next(const Lane& l, Rng& r) {
    const double k = std::exp(-1.0 / l.slowTau); slow = slow * k + l.slowSd * std::sqrt(1 - k * k) * r.N();
    return std::max(3.0, l.ms + slow + l.fastSd * r.N() + (r.U() < l.spikeP ? l.spikeMs * (0.5 + r.U()) : 0)) * 1000; } };

static Res Run(const Scn& s) {
    PresentSync sync; sync.Configure(true, 1, 5, s.initL, 4);
    { PresentSync::Latency24 l; l.on = true; l.window = 45; l.minKnown = 22; l.catchUp = true; l.regretPics = 1200; l.probeMax = 14400; l.calmBase = 450; sync.ConfigureLatency24(l); sync.SetExternalDrop(true); }

    port::drain33::Drain dr; { port::drain33::Config c; c.on = true; c.restPics = 600; dr.Configure(c); }
    port::spike::Absorb sp; { port::spike::Config c; c.on = true; c.level = 1; sp.Configure(c); }
    LegacySkip rule(3, 2, 6, nullptr, 2, 80000000);
    SimClock sim; TurnClock clock;
    SpeedGuard guard; { SpeedGuard::Config c = MakeSpeedGuardConfigPm(true, 20, 100, 1, 0, 5); guard.Configure(c); }
    Rng rg{s.seed * 7919u + 1}, rf{s.seed * 104729u + 3}, rp{s.seed * 1299709u + 5};
    Cost cg, cf, cp;
    struct Job { double queued, addAt, gpuDone, E = 1e18, cbIn = 1e18, cbRet = 1e18, turnAt; uint32_t stamp, shown = 0; };
    std::vector<Job> j; size_t cbN = 0; SkipPattern pattern(2); std::vector<std::pair<double,int>> flags{{-1.0,0}};
    std::vector<std::pair<double,double>> lats;
    const uint32_t base = 1000;
    double lastRet = 0; uint32_t prevStamp = 0; bool havePrev = false; unsigned allow = 0; uint32_t payN = 0, paid = 0; bool room = false;
    std::vector<std::pair<uint32_t, uint32_t>> seen; double latSum = 0, padSum = 0;
    // The callbacks in order, those that begin by T.
    auto cb = [&](double T) {
        while (cbN < j.size()) {
            Job& a = j[cbN];
            const double in = std::max(std::max(a.gpuDone, a.addAt), lastRet + 5);
            if (in > T) return;
            const bool cens = cbN && in - lastRet < 1200;
            const uint32_t earliest = base + static_cast<uint32_t>(in / P) + 1;
            const uint64_t us = static_cast<uint64_t>(in);
            sync.AllowDrop(dr.Allow(us, sync.Behind(earliest, true, static_cast<uint16_t>(a.stamp)), 0, false, sync.BehindBy(earliest, true, static_cast<uint16_t>(a.stamp))));
            int fl = 0; for (size_t q = flags.size(); q-- > 0;) if (flags[q].first <= in) { fl = flags[q].second; break; }
            sync.SetFloor(fl && s.floorV ? 2u : 1u, s.floorV == 1);
            const uint32_t target = sync.Target(earliest, true, static_cast<uint16_t>(a.stamp));
            if (sync.Dropped()) dr.Dropped(us);
            sync.NoteBacklog(cens);
            const double next = (earliest - base) * P - in;
            port::spike::Pic p; p.nowUs = us; p.step = havePrev ? a.stamp - prevStamp : 0; p.censored = cens;
            const uint32_t nat = earliest - a.stamp;
            p.late = nat > sync.Latency() && nat <= 5; p.overload = nat > 5; p.readyUs = static_cast<int32_t>(in - a.turnAt); p.toNextUs = static_cast<int32_t>(next);
            p.marginUs = static_cast<int32_t>((target - base) * P - in); p.lat = sync.Latency(); p.maxLat = 5;
            sp.Observe(p);
            unsigned q = 0; for (size_t k = cbN; k < j.size(); ++k) if (j[k].queued <= in && j[k].E > in) ++q;
            sp.NotePending(q);
            sync.NoteTight(next < 4000);
            const bool wait = target != earliest;
            const double ret = wait ? (target - 1 - base) * P : in + 50;
            sync.Shown(target, wait);
            a.cbIn = in; a.cbRet = lastRet = ret; a.shown = target;
            // The entry two pictures later returns from the display queue when this callback has.
            if (cbN + 2 < j.size()) j[cbN + 2].E = std::max(j[cbN + 2].addAt, ret);
            allow = s.pay && !fl ? std::max(sync.PayAllowance(), sp.Allowance(us)) : sync.HoldAllowance() + sp.Allowance(us); payN = sync.PayCount(); room = sync.TurnRoom();
            if (!seen.empty() && seen.back().first == target) seen.back().second = a.stamp; else seen.push_back({target, a.stamp});
            latSum += target - a.stamp; padSum += (target - base) * P - a.turnAt; lats.push_back({a.turnAt / 1e6, double(target - a.stamp)});
            havePrev = true; prevStamp = a.stamp; ++cbN;
        }
    };
    double T = s.anyPhase ? rg.U() * P : 0, renderFree = 0, gpuFree = 0, feFree = 0; bool msg = false; int64_t taken = 0;   // the retrace queue: one message, dropped when full
    int64_t seenR = 0; auto retr = [&](double t) { const int64_t r = static_cast<int64_t>(t / P); if (r > seenR) { msg = true; seenR = r; } };
    Res o{}; uint32_t turns = 0; double nextHitch = s.hitchEveryS, nextLate = s.lateEveryS; std::vector<double> starts;
    while (T < s.seconds * 1e6) {
        retr(T); cb(T); starts.push_back(T);
        const int64_t ns = static_cast<int64_t>(T * 1000);
        guard.BeginTurn(ns, true, T < s.quietS * 1e6);
        const int owed = sim.Begin(static_cast<uint32_t>(base + seenR), turns == 0);
        unsigned pend = 0; for (size_t k = j.size() > 8 ? j.size() - 8 : 0; k < j.size(); ++k) if (j[k].queued <= T && j[k].E > T) ++pend;
        const bool even = T >= s.evenFrom * 1e6 && T < s.evenTo * 1e6;
        const bool payOn = s.pay && !even; if (!payOn) paid = payN;
        const bool due = payOn && payN != paid;
        if (due && !(pend >= 2)) paid = payN;   // (the back end is not behind: nothing to pay)
        if (!due) pend = pend > allow ? pend - allow : 0;
        rule.SetOwns(guard.Owns()); rule.SetExact(owed); rule.SetElastic(s.elastic && !even && room ? 1 : 0); guard.SetSlack(s.elastic && !even ? SpeedGuard::kPeriodNs : 0);
        const bool change = T >= s.changeFrom * 1e6 && T < s.changeTo * 1e6; if (change) ++o.chTurns;
        const LegacySkip::Verdict v = rule.Turn(ns, !change, pend);
        if (rule.DebtZeroed()) sim.Forgive(SimClock::kOwned);
        if (due && v.code) paid = payN;
        int pc = v.code; bool offered = false;
        if (even) { offered = pattern.Offer(change); if (!change && !offered && pc == 0) pc = 1; offered = offered || change; pattern.Result(offered, pc == 0); } else pattern.Park();
        int code = guard.Filter(pc, !change); if (code && !pc) { rule.ExtraTaken(); if (offered) pattern.Result(true, false); }
        if (code == 0 && flags.back().second != (even ? 1 : 0)) flags.push_back({T, even ? 1 : 0});
        const bool noWait = code == 0 && !even && rule.DrawNoWait();
        guard.EndDecision(code); ++turns;
        if (v.forgiven) clock.Reset();   // (port_vgx_present_turn)
        const uint32_t stamp = clock.Turn(base + static_cast<uint32_t>(seenR));
        const bool light = s.heavyS > 0 && T >= s.heavyS * 1e6;
        const double ramp = s.heavyS > 0 && !light ? s.rampMs * (1 - T / (s.heavyS * 1e6)) * 1000 : 0;
        if (v.capped) ++o.capped;
        sim.Decision(rule.LegacyBehind(), code == 2);
        double g = cg.Next(s.game, rg), f = cf.Next(s.fe, rf);
        if (light) { g += (s.lightGame - s.game.ms) * 1000; f += (s.lightFe - s.fe.ms) * 1000; }
        g += ramp;
        if (turns == 1 && s.stallMs > 0) g = s.stallMs * 1000;
        double p = cp.Next(s.gpu, rp);
        if (code) {
            if (v.behind) ++o.late; else if (v.gpuBusy) ++o.busy;
            double u = (light ? s.lightUndrawn : s.undrawnMs) * 1000 + ramp + (s.undrawnSd > 0 ? s.undrawnSd * 1000 * rg.N() : 0);
            if (u < 2000) u = 2000;
            if (s.undrawnCalcMs < 0) T += u;
            else { const double calc = std::min(s.undrawnCalcMs * 1000, u), at = T + u - calc; o.idleMs += std::max(0.0, feFree - at) / 1000; T = std::max(at, feFree) + calc; }
        } else {
            if (nextHitch > 0 && T > nextHitch * 1e6) { g += s.hitchMs * 1000; nextHitch += s.hitchEveryS; }
            if (nextLate > 0 && T > nextLate * 1e6) { p += s.lateMs * 1000; nextLate += s.lateEveryS; }
            Job a{}; a.turnAt = T; a.stamp = stamp;
            // The calc-anim step of this turn waits for the front end to be done with the picture before.
            const double end = std::max(T + g, feFree + 2000);
            o.idleMs += (end - T - g) / 1000;
            double feDone = std::max(T + 1500, feFree) + f;
            const size_t n = j.size();
            if (n >= 3) { while (j[n - 3].E > feDone && j[n - 3].E > 1e17) cb(j[cbN].gpuDone > lastRet ? std::max(j[cbN].gpuDone, j[cbN].addAt) + 6 : lastRet + 6); feDone = std::max(feDone, j[n - 3].E); }
            feFree = a.queued = feDone;
            const double r0 = std::max(feDone, n ? (j[n - 1].E > 1e17 ? j[n - 1].addAt : j[n - 1].E) : 0.0);
            double buf = 0;
            if (n >= 2) { while (cbN <= n - 2) cb(std::max(std::max(j[cbN].gpuDone, j[cbN].addAt), lastRet + 5) + 1); buf = (j[n - 2].shown - base) * P; }   // three buffers: free when the picture two back is on the screen
            const double scene = std::max(std::max(r0, renderFree) + 1500, buf);
            a.addAt = scene + s.cpuMs * 1000; gpuFree = a.gpuDone = std::max(scene, gpuFree) + p;
            a.E = n >= 2 ? std::max(a.addAt, j[n - 2].cbRet) : a.addAt;
            renderFree = a.E; j.push_back(a); T = end;
        }
        retr(T);
        if (noWait) ++o.noWait;
        else if (code != 2) { if (!msg) { ++seenR; o.idleMs += (seenR * P - T) / 1000; T = seenR * P + 0.01; } msg = false; ++taken; }
        (void)taken;
    }
    const double tEnd = T; cb(1e17);
    for (size_t k = 1; k < seen.size(); ++k) { const double ts = (seen[k].second - base) * P / 1e6; if (ts > s.evenFrom && ts < s.evenTo) { const unsigned hh = seen[k].first - seen[k-1].first, q = seen[k].second - seen[k-1].second; ++o.h[hh < 5 ? hh : 5]; ++o.st[q < 5 ? q : 5]; const unsigned e = hh > q ? hh - q : q - hh; ++o.err[e < 3 ? e : 3]; } const unsigned h = seen[k].first - seen[k - 1].first; if (h > 1) o.misses += h - 1; if (h >= 3) ++o.h3; }
    o.fps = seen.size() / (tEnd / 1e6); o.missed = o.misses / (tEnd / 1e6) * 5; o.lat = latSum / j.size(); o.padMs = padSum / j.size() / 1000; o.lEnd = sync.Latency();
    o.speed = 100.0 * turns * P / tEnd; { const SimClock::Window w = sim.Take(); o.ahead = w.gained; o.lost = w.lateTaken; o.denied = w.lateDenied; o.owedMax = w.owedMax; o.dropped = w.Dropped(); } o.turns = turns; o.pics = static_cast<unsigned>(j.size()); o.worst = 100;
    for (size_t k = 60; k < starts.size(); ++k) o.worst = std::min(o.worst, 100.0 * 60 * P / (starts[k] - starts[k - 60]));
    o.drops = static_cast<unsigned>(j.size() - seen.size());
    for (auto& l : lats) if (l.first >= s.evenFrom && l.first < s.evenTo) { const size_t b = static_cast<size_t>((l.first - s.evenFrom) / 0.5); if (o.latT.size() <= b * 2 + 1) o.latT.resize(b * 2 + 2); o.latT[b*2] += l.second; o.latT[b*2+1] += 1; }
    return o;
}


struct Sum { double off = 0, one = 0, lat = 0, latEnd = 0, peak = 0, chSpeed = 0; };
static Sum Case(const char* name, Scn s, int v) {
    Sum t; const int n = 8; unsigned h[6] = {}, st[6] = {}, er[4] = {}; std::vector<double> L;
    s.floorV = v; s.elastic = s.pay = true;
    for (int k = 1; k <= n; ++k) {
        s.seed = k; const Res r = Run(s);
        for (int i = 0; i < 6; ++i) { h[i] += r.h[i]; st[i] += r.st[i]; }
        for (int i = 0; i < 4; ++i) er[i] += r.err[i];
        if (L.size() < r.latT.size()) L.resize(r.latT.size());
        for (size_t i = 0; i < r.latT.size(); ++i) L[i] += r.latT[i];
        if (s.changeTo < 1e8) t.chSpeed += 100.0 * r.chTurns * P / ((s.changeTo - s.changeFrom) * 1e6) / n;
    }
    double a = 0, c = 0; for (size_t i = 0; i + 1 < L.size(); i += 2) { a += L[i]; c += L[i + 1]; if (L[i + 1] > 0) t.peak = std::max(t.peak, L[i] / L[i + 1]); }
    t.lat = a / c; t.off = 100.0 * (er[1] + er[2] + er[3]) / (er[0] + er[1] + er[2] + er[3]); t.one = h[1];
    std::printf("%-44s floor %d: held 1/2/3/4+ %5u/%5u/%4u/%3u, turns 1/2/3/4+ %5u/%5u/%4u/%3u, held-vs-step off %5.2f %%, turn to flip %5.2f refreshes (worst half second %5.2f)", name, v, h[1], h[2], h[3], h[4] + h[5],
                st[1], st[2], st[3], st[4] + st[5], t.off, t.lat, t.peak);
    if (t.chSpeed > 0) std::printf(", game speed in the scene change %.0f %%", t.chSpeed);
    std::printf("\n");
    return t;
}
int main() {
    struct C { const char* n; Scn s; };
    std::vector<C> cs;
    auto even = [](double from, double to, double end) { Scn s; s.seconds = end; s.evenFrom = from; s.evenTo = to; return s; };
    { Scn s = even(15, 25, 40); s.game.ms = 21.7; s.undrawnMs = 9.3; s.fe.ms = 18.8; s.gpu.ms = 20.3; cs.push_back({"60 -> 30, Beach Bowl's logged costs", s}); }
    { Scn s = even(15, 25, 40); s.game = {21.7, 1, 40, 1, 0, 0}; s.undrawnMs = 9.3; s.fe = {22, 1, 40, 1, 0, 0}; s.gpu = {27, 1, 40, 1, 0, 0}; cs.push_back({"60 -> 30, GPU 27 ms", s}); }
    { Scn s = even(10, 60, 60); s.game = {22, 1, 40, 2, 0, 0}; s.undrawnMs = 10; s.fe = {22, 1, 40, 2, 0, 0}; s.gpu = {30, 1, 40, 2, 0, 0}; cs.push_back({"30, GPU 30 ms +- 2", s}); }
    { Scn s = even(10, 60, 60); s.game = {22, 1, 40, 2, 0.02, 12}; s.undrawnMs = 10.5; s.fe = {27, 1, 40, 2, 0.02, 15}; s.gpu = {24, 1, 40, 1, 0, 0}; cs.push_back({"30, spikes in the game and the front end", s}); }
    { Scn s = even(10, 60, 60); s.game = {22, 1, 40, 1, 0, 0}; s.undrawnMs = 9; s.fe.ms = 18; s.gpu.ms = 20; s.lateEveryS = 5; s.lateMs = 60; cs.push_back({"30, one 80 ms GPU picture every 5 s", s}); }
    for (const C& c : cs) {
        const Sum a = Case(c.n, c.s, 0), b = Case(c.n, c.s, 1); Case(c.n, c.s, 2);
        CHECK(b.one <= a.one + 5);             // no more pictures up for one refresh (of 2400 to 12000; the first pictures after the step down differ by a few) ...
        CHECK(b.off <= a.off + 0.05);          // ... the motion no less even ...
        CHECK(b.lat <= a.lat + 1.05);          // ... and never more than one refresh of delay for it
    }
    {   // a scene change at an even 30: its turns all draw; two refreshes for each would be half speed
        Scn s = even(10, 20, 30); s.game.ms = 12; s.undrawnMs = 8; s.fe.ms = 8; s.gpu.ms = 10; s.changeFrom = 15; s.changeTo = 18;
        const Sum a = Case("30, a scene change of 3 s", s, 0), b = Case("30, a scene change of 3 s", s, 1), c = Case("30, a scene change of 3 s", s, 2);
        CHECK(a.chSpeed > 98 && b.chSpeed > 98 && c.chSpeed < 75);
    }
    std::printf("%s\n", g_fail ? "FAILED" : "even30 floor, closed loop: ok");
    return g_fail ? 1 : 0;
}
