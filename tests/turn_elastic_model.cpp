// Host model of the plain-60 pacing loop with the REAL rules: LegacySkip, SimClock, SpeedGuard, TurnClock, PresentSync, Spike Absorb, Drain33.
// It covers GXV_TURN_ELASTIC (a turn one refresh late still draws and takes no retrace) and GXV_PENDING_PAY (a late picture costs one turn without a picture, not 32 pictures at the old limit).
// Lanes: the game thread (a retrace queue of ONE message, as JUTVideo), the front end (serial, one picture ahead of the back end's queue of 3), the render thread (three display
// buffers, a display queue of two), the GPU (one picture at a time) and the display callback (in order, held to the slot). Costs come from a slow random walk plus noise, set so that the rules
// as shipped give the counts the 3.2.3 console logs show. A MODEL: it shows what the rules do with given costs; the console says what the costs are.
//   g++ -std=c++17 -O2 -Wall -Wextra -Iplatform/include tests/turn_elastic_model.cpp -o /tmp/turn_elastic && /tmp/turn_elastic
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
struct Res { double fps, missed, lat, padMs, speed, worst; unsigned late, busy, noWait, misses, lEnd, ahead, h3, turns, pics, capped, lost, denied, owedMax, dropped; double idleMs; };
struct Rng { uint32_t s; double U() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; } double N() { double a = 0; for (int i = 0; i < 12; ++i) a += U(); return a - 6; } };
struct Cost { double slow = 0; double Next(const Lane& l, Rng& r) {
    const double k = std::exp(-1.0 / l.slowTau); slow = slow * k + l.slowSd * std::sqrt(1 - k * k) * r.N();
    return std::max(3.0, l.ms + slow + l.fastSd * r.N() + (r.U() < l.spikeP ? l.spikeMs * (0.5 + r.U()) : 0)) * 1000; } };

static Res Run(const Scn& s) {
    PresentSync sync; sync.Configure(true, 1, 5, s.initL, 4);
    { PresentSync::Latency24 l; l.on = true; l.window = 45; l.minKnown = 22; l.catchUp = true; l.regretPics = 1200; l.probeMax = 14400; l.calmBase = 450; sync.ConfigureLatency24(l); sync.SetExternalDrop(true); }
    
    port::drain33::Drain dr; { port::drain33::Config c; c.on = true; dr.Configure(c); }
    port::spike::Absorb sp; { port::spike::Config c; c.on = true; c.level = 1; sp.Configure(c); }
    LegacySkip rule(3, 2, 6, nullptr, 2, 80000000);
    SimClock sim; TurnClock clock;
    SpeedGuard guard; { SpeedGuard::Config c = MakeSpeedGuardConfigPm(true, 20, 100, 1, 0, 5); guard.Configure(c); }
    Rng rg{s.seed * 7919u + 1}, rf{s.seed * 104729u + 3}, rp{s.seed * 1299709u + 5};
    Cost cg, cf, cp;
    struct Job { double queued, addAt, gpuDone, E = 1e18, cbIn = 1e18, cbRet = 1e18, turnAt; uint32_t stamp, shown = 0; };
    std::vector<Job> j; size_t cbN = 0;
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
            sync.AllowDrop(dr.Allow(us, sync.Behind(earliest, true, static_cast<uint16_t>(a.stamp)), 0, false));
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
            allow = s.pay ? std::max(sync.PayAllowance(), sp.Allowance(us)) : sync.HoldAllowance() + sp.Allowance(us); payN = sync.PayCount(); room = sync.TurnRoom();
            if (!seen.empty() && seen.back().first == target) seen.back().second = a.stamp; else seen.push_back({target, a.stamp});
            latSum += target - a.stamp; padSum += (target - base) * P - a.turnAt;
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
        const bool due = s.pay && payN != paid;
        if (due && !(pend >= 2)) paid = payN;   // (the back end is not behind: nothing to pay)
        if (!due) pend = pend > allow ? pend - allow : 0;
        rule.SetOwns(guard.Owns()); rule.SetExact(owed); rule.SetElastic(s.elastic && room ? 1 : 0); guard.SetSlack(s.elastic ? SpeedGuard::kPeriodNs : 0);
        const LegacySkip::Verdict v = rule.Turn(ns, true, pend);
        if (rule.DebtZeroed()) sim.Forgive(SimClock::kOwned);
        if (due && v.code) paid = payN;
        int code = guard.Filter(v.code, true); if (code && !v.code) rule.ExtraTaken();
        const bool noWait = code == 0 && rule.DrawNoWait();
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
    for (size_t k = 1; k < seen.size(); ++k) { const unsigned h = seen[k].first - seen[k - 1].first; if (h > 1) o.misses += h - 1; if (h >= 3) ++o.h3; }
    o.fps = seen.size() / (tEnd / 1e6); o.missed = o.misses / (tEnd / 1e6) * 5; o.lat = latSum / j.size(); o.padMs = padSum / j.size() / 1000; o.lEnd = sync.Latency();
    o.speed = 100.0 * turns * P / tEnd; { const SimClock::Window w = sim.Take(); o.ahead = w.gained; o.lost = w.lateTaken; o.denied = w.lateDenied; o.owedMax = w.owedMax; o.dropped = w.Dropped(); } o.turns = turns; o.pics = static_cast<unsigned>(j.size()); o.worst = 100;
    for (size_t k = 60; k < starts.size(); ++k) o.worst = std::min(o.worst, 100.0 * 60 * P / (starts[k] - starts[k - 60]));
    return o;
}
static Res Mean(Scn s, bool e, bool r) {
    s.elastic = e; s.pay = r; Res t{}; const int n = 8;
    for (int k = 1; k <= n; ++k) { s.seed = k; const Res a = Run(s); t.fps += a.fps / n; t.missed += a.missed / n; t.lat += a.lat / n; t.padMs += a.padMs / n; t.speed += a.speed / n; t.worst = k == 1 ? a.worst : std::min(t.worst, a.worst); t.late += a.late; t.busy += a.busy; t.noWait += a.noWait; t.ahead += a.ahead; t.h3 += a.h3; }
    return t;
}
static void Four(const char* name, const Scn& s, Res out[4]) {
    std::printf("%s\n", name);
    for (int k = 0; k < 4; ++k) {
        const Res r = out[k] = Mean(s, k & 1, k & 2); const double w = 8 * s.seconds / 5;
        std::printf("  elastic %d pay %d: %5.2f fps, missed %5.2f per 5 s (late skips %5.2f, busy skips %5.2f), 3+ holds %4.2f, no-wait turns %5.2f, turn->flip %.2f vb, pad->flip %5.1f ms, speed %.2f %% (worst s %.1f)\n",
                    k & 1, k >> 1, r.fps, r.missed, r.late / w, r.busy / w, r.h3 / w, r.noWait / w, r.lat, r.padMs, r.speed, r.worst);
    }
}
// Honeyhive, the 5 s after a restart (console, 22 Dec, 500 MHz), sim-exact window: about 4.4 s of heavy view, then light. Two sets of COSTS and two sets of RULES (elastic + pay), so that each can be
// told from the other. The costs are fitted to the logs' counts (they are not logged): a drawn turn 17.3 ms and an undrawn one 10.65 ms, up to 2 ms more at the start; the 3.2.4 set 1.77 ms more on
// EVERY turn. Many cost triples fit as well (extra 1.6-2.9 ms on both kinds; 3.7 on the undrawn turns alone; 3.9 on the drawn ones alone); none fits with equal costs.
// Not reproduced: the "not taken" count of the all-off runs (150 against about 55 here); it is the half-refresh census, no rule reads it.
struct Win { double pics = 0, left = 0, late = 0, capped = 0, lost = 0, noWait = 0, owed = 0, turns = 0, idle = 0; };
static Win Restart(double extraDrawn, double extraUndrawn, bool elastic, bool pay) {
    Win w; const int n = 64;
    for (int k = 1; k <= n; ++k) {
        Scn s; s.game = {17.3 + extraDrawn, 0.3, 40, 1.2, 0, 0}; s.fe = {20.4, 0.8, 40, 0.8, 0, 0}; s.gpu = {14.8, 0.3, 60, 0.3, 0, 0}; s.cpuMs = 11;
        s.undrawnMs = 10.65 + extraUndrawn; s.undrawnSd = 0.8; s.undrawnCalcMs = 3; s.anyPhase = true; s.heavyS = 4.36; s.rampMs = 2.0; s.quietS = 3.9; s.seconds = 5.0;
        s.lightGame = 11.4; s.lightUndrawn = 6; s.lightFe = 8.5; s.elastic = elastic; s.pay = pay; s.seed = k;
        const Res r = Run(s);
        w.pics += r.pics / s.seconds / n; w.left += 1.0 * (r.late + r.busy) / n; w.late += 1.0 * r.late / n; w.capped += 1.0 * r.capped / n; w.lost += 1.0 * r.lost / n; w.noWait += 1.0 * r.noWait / n;
        w.owed += 1.0 * r.owedMax / n; w.turns += 1.0 * r.turns / n; w.idle += r.idleMs / n;
    }
    return w;
}
static void Row(const char* name, const Win& w) {
    std::printf("  %-48s %4.1f pictures/s, turns %5.1f, left out %5.1f, step cap %5.1f, late with a lost refresh %5.1f, no-wait %5.1f, owed at most %3.1f, idle %3.0f ms\n", name, w.pics, w.turns, w.left, w.capped,
                w.lost, w.noWait, w.owed, w.idle);
}
static void RestartWindow() {
    std::printf("Honeyhive restart window. Console, all off (2 runs): 44.5-43.7 shown, turns 301-302, late 78-79, cap 12-26, lost 80-88, idle 279 ms.\n"
                "                          Console, 3.2.4 set (4 runs): 36.9-39.8 shown, turns 298-303, late 117-128, cap 92-116, lost 225-273, no-wait 20-29, owed 4, idle 96-152 ms.\n");
    const double x = 1.77;
    const Win a = Restart(0, 0, false, false), b = Restart(0, 0, true, true), c = Restart(x, x, false, false), d = Restart(x, x, true, true), e = Restart(x, x, true, false), f = Restart(x, x, false, true);
    Row("costs all off, rules off (the all-off runs)", a); Row("costs all off, both rules on", b); Row("costs of the 3.2.4 set, rules off", c);
    Row("costs of the 3.2.4 set, GXV_TURN_ELASTIC alone", e); Row("costs of the 3.2.4 set, GXV_PENDING_PAY alone", f); Row("costs of the 3.2.4 set, both on (the 3.2.4 runs)", d);
    for (double ms : {0.25, 0.5, 1.0, 1.5}) { char n[64]; std::snprintf(n, sizeof n, "both rules on, every turn %.2f ms dearer", ms); Row(n, Restart(ms, ms, true, true)); }
    CHECK(a.left > 70 && a.left < 88 && a.capped > 8 && a.capped < 30 && a.noWait == 0 && a.turns > 298);
    CHECK(d.left > 113 && d.left < 132 && d.capped > 88 && d.capped < 120 && d.lost > 220 && d.lost < 278 && d.noWait > 15 && d.noWait < 40 && d.owed > 3.5 && d.turns > 297);
    CHECK(b.pics > a.pics - 0.5 && d.pics > c.pics - 0.5);    // the rules cost no pictures at either cost ...
    CHECK(b.noWait > 100);                                    // ... and with equal costs the elastic rule would keep far more turns than the console's 20-29
    CHECK(a.pics - c.pics > 7);                               // the costs alone make the loss
}
int main() {
    RestartWindow();
    Res r[4];
    { Scn s; s.game = {15.0, 1.5, 30, 0.6, 0.01, 4}; s.fe = {13.5, 0.8, 30, 0.4, 0, 0}; Four("Observatory-like: game 15.0 ms with a slow swing of 1.5 ms", s, r); CHECK(r[1].late * 10 < r[0].late * 7 && r[1].padMs <= r[0].padMs); }
    { Scn s; Four("steady, everything fits", s, r); CHECK(r[1].missed == r[0].missed && r[1].noWait == 0 && r[1].padMs == r[0].padMs); }
    { Scn s; s.hitchEveryS = 5; s.hitchMs = 20; Four("a game turn of 34 ms every 5 s, L 5", s, r); CHECK(r[0].late > 100 && r[1].late == 0 && r[3].missed < 0.2); }
    { Scn s; s.initL = 3; s.gpu.ms = 10; s.hitchEveryS = 5; s.hitchMs = 20; Four("the same at L 3 (no room: the old rule)", s, r); CHECK(r[1].missed == r[0].missed && r[1].noWait == 0); }
    for (double g : {14.5, 15.5, 16.0}) for (double sd : {1.0, 2.0}) for (double tau : {10.0, 90.0}) {
        Scn s; s.game = {g, sd, tau, 0.5, 0, 0}; char n[96]; std::snprintf(n, sizeof n, "game %.1f ms, swing %.1f ms over %.0f turns", g, sd, tau); Four(n, s, r);
        CHECK(r[1].late <= r[0].late && r[3].fps >= r[0].fps && r[1].padMs <= r[0].padMs + 0.1);
    }
    for (double g : {17.2, 18.0, 20.0, 22.0, 28.0}) { Scn s; s.game.ms = g; char n[64]; std::snprintf(n, sizeof n, "game thread really over: %.1f ms", g); Four(n, s, r); CHECK(r[1].fps >= r[0].fps - 0.1 && r[1].speed > r[0].speed - 0.1 && r[3].padMs <= r[0].padMs + 1); }
    { Scn s; s.game = {20, 1, 60, 1, 0, 0}; s.fe = {22, 1, 60, 1, 0, 0}; s.gpu = {17, 1, 60, 0.5, 0, 0}; Four("Honeyhive-like (20 / 22 / 17 ms)", s, r); CHECK(r[3].fps >= r[0].fps - 0.1); }
    { Scn s; s.game = {20, 1, 60, 1, 0, 0}; s.fe = {17, 1, 60, 1, 0, 0}; s.gpu = {20, 1, 60, 0.5, 0, 0}; Four("Beach-like (20 / 17 / 20 ms)", s, r); CHECK(r[3].fps >= r[0].fps - 0.1); }
    for (unsigned L : {3u, 5u}) for (double g : {15.8, 17.5, 20.0}) { Scn s; s.initL = L; s.game = {13, 1, 30, 0.5, 0, 0}; s.gpu = {g, 0.7, 60, 0.5, 0.005, 8}; char n[80]; std::snprintf(n, sizeof n, "GPU %.1f ms, L from %u", g, L); Four(n, s, r); CHECK(r[3].fps >= r[2].fps - 0.1); }
    std::printf("%s\n", g_fail ? "FAILED" : "ok");
    return g_fail != 0;
}
