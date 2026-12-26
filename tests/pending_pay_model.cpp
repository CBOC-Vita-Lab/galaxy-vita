// Host model of the plain-60 pacing loop with the REAL rules: LegacySkip, SimClock, SpeedGuard, TurnClock, PresentSync, Spike Absorb, Drain33.
// It covers GXV_PENDING_PAY (a late picture costs one turn without a picture, not 32 pictures at the old limit).
// Lanes: the game thread (a retrace queue of ONE message, as JUTVideo), the front end (serial, one picture ahead of the back end's queue of 3), the render thread (three display
// buffers, a display queue of two), the GPU (one picture at a time) and the display callback (in order, held to the slot). Costs come from a slow random walk plus noise, set so that the rules
// as shipped give the counts the 3.2.3 console logs show. A MODEL: it shows what the rules do with given costs; the console says what the costs are.
//   g++ -std=c++17 -O2 -Wall -Wextra -Iplatform/include tests/pending_pay_model.cpp -o /tmp/pending_pay && /tmp/pending_pay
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
    bool pay = false;
    bool drain = true; unsigned rest = 0; int still = 0;   // (tests/drain_rest_test.cpp: GXV_DRAIN33, GXV_DRAIN33_REST, the camera)
};
struct Res { double fps, missed, lat, padMs, speed, worst; unsigned late, busy, misses, lEnd, ahead, h3; double drops; };
struct Rng { uint32_t s; double U() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; } double N() { double a = 0; for (int i = 0; i < 12; ++i) a += U(); return a - 6; } };
struct Cost { double slow = 0; double Next(const Lane& l, Rng& r) {
    const double k = std::exp(-1.0 / l.slowTau); slow = slow * k + l.slowSd * std::sqrt(1 - k * k) * r.N();
    return std::max(3.0, l.ms + slow + l.fastSd * r.N() + (r.U() < l.spikeP ? l.spikeMs * (0.5 + r.U()) : 0)) * 1000; } };

static Res Run(const Scn& s) {
    PresentSync sync; sync.Configure(true, 1, 5, s.initL, 4);
    { PresentSync::Latency24 l; l.on = true; l.window = 45; l.minKnown = 22; l.catchUp = true; l.regretPics = 1200; l.probeMax = 14400; l.calmBase = 450; sync.ConfigureLatency24(l); sync.SetExternalDrop(true); }
    
    port::drain33::Drain dr; { port::drain33::Config c; c.on = s.drain; c.restPics = s.rest; dr.Configure(c); }
    port::spike::Absorb sp; { port::spike::Config c; c.on = true; c.level = 1; sp.Configure(c); }
    LegacySkip rule(3, 2, 6, nullptr, 2, 80000000);
    SimClock sim; TurnClock clock;
    SpeedGuard guard; { SpeedGuard::Config c = MakeSpeedGuardConfigPm(true, 20, 100, 1, 0, 5); guard.Configure(c); }
    Rng rg{s.seed * 7919u + 1}, rf{s.seed * 104729u + 3}, rp{s.seed * 1299709u + 5};
    Cost cg, cf, cp;
    struct Job { double queued, addAt, gpuDone, E = 1e18, cbIn = 1e18, cbRet = 1e18, turnAt; uint32_t stamp, shown = 0; };
    std::vector<Job> j; size_t cbN = 0;
    const uint32_t base = 1000;
    double lastRet = 0; uint32_t prevStamp = 0; bool havePrev = false; unsigned allow = 0; uint32_t payN = 0, paid = 0;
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
            const unsigned by = sync.BehindBy(earliest, true, static_cast<uint16_t>(a.stamp));
            sync.AllowDrop(dr.Allow(us, by != 0, s.still, false, by));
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
            allow = s.pay ? std::max(sync.PayAllowance(), sp.Allowance(us)) : sync.HoldAllowance() + sp.Allowance(us); payN = sync.PayCount();
            if (!seen.empty() && seen.back().first == target) seen.back().second = a.stamp; else seen.push_back({target, a.stamp});
            latSum += target - a.stamp; padSum += (target - base) * P - a.turnAt;
            havePrev = true; prevStamp = a.stamp; ++cbN;
        }
    };
    double T = 0, renderFree = 0, gpuFree = 0, feFree = 0; bool msg = false; int64_t taken = 0;   // the retrace queue: one message, dropped when full
    int64_t seenR = 0; auto retr = [&](double t) { const int64_t r = static_cast<int64_t>(t / P); if (r > seenR) { msg = true; seenR = r; } };
    Res o{}; uint32_t turns = 0; double nextHitch = s.hitchEveryS, nextLate = s.lateEveryS; std::vector<double> starts;
    while (T < s.seconds * 1e6) {
        retr(T); cb(T); starts.push_back(T);
        const int64_t ns = static_cast<int64_t>(T * 1000);
        guard.BeginTurn(ns, true, false);
        const int owed = sim.Begin(static_cast<uint32_t>(base + seenR), turns == 0);
        unsigned pend = 0; for (size_t k = j.size() > 8 ? j.size() - 8 : 0; k < j.size(); ++k) if (j[k].queued <= T && j[k].E > T) ++pend;
        const bool due = s.pay && payN != paid;
        if (due && !(pend >= 2)) paid = payN;   // (the back end is not behind: nothing to pay)
        if (!due) pend = pend > allow ? pend - allow : 0;
        rule.SetOwns(guard.Owns()); rule.SetExact(owed);
        const LegacySkip::Verdict v = rule.Turn(ns, true, pend);
        if (rule.DebtZeroed()) sim.Forgive(SimClock::kOwned);
        if (due && v.code) paid = payN;
        int code = guard.Filter(v.code, true); if (code && !v.code) rule.ExtraTaken();
        guard.EndDecision(code); ++turns;
        const uint32_t stamp = clock.Turn(base + static_cast<uint32_t>(seenR));
        double g = cg.Next(s.game, rg); const double f = cf.Next(s.fe, rf); double p = cp.Next(s.gpu, rp);
        if (code) {
            if (v.behind) ++o.late; else if (v.gpuBusy) ++o.busy;
            T += s.undrawnMs * 1000;
        } else {
            if (nextHitch > 0 && T > nextHitch * 1e6) { g += s.hitchMs * 1000; nextHitch += s.hitchEveryS; }
            if (nextLate > 0 && T > nextLate * 1e6) { p += s.lateMs * 1000; nextLate += s.lateEveryS; }
            Job a{}; a.turnAt = T; a.stamp = stamp;
            // The calc-anim step of this turn waits for the front end to be done with the picture before.
            const double end = std::max(T + g, feFree + 2000);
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
        if (code != 2) { if (!msg) { ++seenR; T = seenR * P + 0.01; } msg = false; ++taken; }
        (void)taken;
    }
    const double tEnd = T; cb(1e17);
    for (size_t k = 1; k < seen.size(); ++k) { const unsigned h = seen[k].first - seen[k - 1].first; if (h > 1) o.misses += h - 1; if (h >= 3) ++o.h3; }
    o.fps = seen.size() / (tEnd / 1e6); o.missed = o.misses / (tEnd / 1e6) * 5; o.lat = latSum / j.size(); o.padMs = padSum / j.size() / 1000; o.lEnd = sync.Latency(); o.drops = dr.Total() / (tEnd / 6e7);
    o.speed = 100.0 * turns * P / tEnd; o.ahead = sim.Take().gained; o.worst = 100;
    for (size_t k = 60; k < starts.size(); ++k) o.worst = std::min(o.worst, 100.0 * 60 * P / (starts[k] - starts[k - 60]));
    return o;
}
static Res Mean(Scn s, bool r) {
    s.pay = r; Res t{}; const int n = 8;
    for (int k = 1; k <= n; ++k) { s.seed = k; const Res a = Run(s); t.fps += a.fps / n; t.missed += a.missed / n; t.lat += a.lat / n; t.padMs += a.padMs / n; t.speed += a.speed / n; t.worst = k == 1 ? a.worst : std::min(t.worst, a.worst); t.late += a.late; t.busy += a.busy; t.ahead += a.ahead; t.h3 += a.h3; }
    return t;
}
static void Two(const char* name, const Scn& s, Res out[2]) {
    std::printf("%s\n", name);
    for (int k = 0; k < 2; ++k) {
        const Res r = out[k] = Mean(s, k != 0); const double w = 8 * s.seconds / 5;
        std::printf("  pay %d: %5.2f fps, missed %5.2f per 5 s (late skips %5.2f, busy skips %5.2f), 3+ holds %4.2f, turn->flip %.2f vb, pad->flip %5.1f ms, speed %.2f %% (worst s %.1f)\n",
                    k, r.fps, r.missed, r.late / w, r.busy / w, r.h3 / w, r.lat, r.padMs, r.speed, r.worst);
    }
}
static_assert(PendingPayOn(1, 0, true) && PendingPayOn(1, 1, false) && !PendingPayOn(1, 0, false) && !PendingPayOn(0, 1, true) && !PendingPayOn(0, 1, false), "GXV_PENDING_PAY_3CORES");
int main() {
    Res r[2];
    { Scn s; Two("steady, everything fits", s, r); CHECK(r[1].missed <= r[0].missed && r[1].padMs <= r[0].padMs + 0.1); }
    { Scn s; s.game.ms = 10; s.fe.ms = 8; s.gpu = {15.8, 0, 60, 0.2, 0, 0}; s.lateEveryS = 10; s.lateMs = 25; Two("one GPU picture 25 ms longer every 10 s, L 5 (console, Ice Volcano: 9-10 misses in a burst)", s, r);
      CHECK(r[0].missed > 5 && r[1].missed < 1.0 && r[1].padMs <= r[0].padMs + 0.5); }
    for (unsigned L : {3u, 4u, 5u}) for (double g : {12.0, 15.8, 16.6, 17.5, 18.5, 20.0, 24.0, 30.0}) {
        Scn s; s.initL = L; s.game.ms = 12; s.gpu = {g, 0.7, 60, 0.5, 0.005, 8}; char n[80]; std::snprintf(n, sizeof n, "GPU %.1f ms with noise, L from %u", g, L); Two(n, s, r);
        CHECK(r[1].fps >= r[0].fps - 0.05 && r[1].padMs <= r[0].padMs + 16.7 && r[1].speed > 99.9);
        if (g >= 16.6 && g <= 18.5) CHECK(r[1].fps > r[0].fps + 3.0);
    }
    for (double f : {15.5, 17.6, 22.0}) { Scn s; s.game.ms = 13; s.gpu.ms = 12; s.fe = {f, 0.7, 60, 0.5, 0.01, 5}; char n[80]; std::snprintf(n, sizeof n, "front end %.1f ms", f); Two(n, s, r); CHECK(r[1].fps >= r[0].fps - 0.05); }
    for (double g : {15.5, 18.0, 22.0}) { Scn s; s.game = {g, 1, 30, 0.6, 0, 0}; char n[80]; std::snprintf(n, sizeof n, "game thread %.1f ms", g); Two(n, s, r); CHECK(r[1].fps >= r[0].fps - 0.05); }
    std::printf("%s\n", g_fail ? "FAILED" : "ok");
    return g_fail != 0;
}
