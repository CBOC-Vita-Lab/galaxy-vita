// pace312 host test of GXV_SPIKE_ABSORB (port/spike_absorb.h) on a model of plain 60 at the Comet Observatory: the game thread (the real LegacySkip rule of frame_pace.h, with the skip rule's pending count and
// GXV_PENDING_HOLD25's allowance), the front end, the back end, and the display callback of GXV_PRESENT_SYNC=2 with the REAL PresentSync (GXV_LATENCY24 as the Performance mode runs it: window 45, catch-up and the
// drain of port/drain33.h). The lanes are the console's published figures: a turn 14.6 ms, the front end 15.2 ms a picture, the back end 13.7 ms wall, a spike now and then of the front end.
// It is a MODEL: it shows the logic of the guard and what it can and cannot do; only the console says what happens in a scene.
// The code between the markers "Glue" is what the display callback does around PresentSync (vgx_host_galaxy_vita.cpp SyncDisplay), in the same order.
//   g++ -std=c++17 -O1 -Wall -Wextra -Iplatform/include tests/spike_absorb_test.cpp -o /tmp/spike_absorb_test && /tmp/spike_absorb_test
#include "port/frame_pace.h"
#include "port/drain33.h"
#include "port/spike_absorb.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
using port::pace::PresentSync;
static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)
static const double P = 16683.35;   // us

struct Scn {
    double gameMs = 14.6, feMs = 15.2, beMs = 13.7, gpuMs = 0.0, undrawnMs = 6.0;
    double feStartMs = 0.0;                     // the front end follows the game thread's draw: it starts its picture this long into the turn (the flushes before the draw)
    double deferWaitMs = 2.0;                   // GXV_DRAWDONE_DEFER=2: the game thread waits for the front end's finish of the last picture at calcAnim, this long before the turn's end
    double feJitterMs = 0.4, beJitterMs = 0.3;
    double spikeP = 0.05;                       // the share of pictures whose front end has a spike
    double spikeMinMs = 2.0, spikeMaxMs = 8.0;
    double spikesFromS = 0, spikesToS = 1e9;
    double seconds = 60;
    int level = 0;                              // GXV_SPIKE_ABSORB
    bool hold25 = true;                         // GXV_PENDING_HOLD25 (Performance's default 1): the allowance is read at all
    bool drain = true;
    unsigned evenStep = 1;                      // 1 plain 60, 2 an even 30 (the pattern offers every second turn)
    double oneSpikeAtS = -1, oneSpikeMs = 0;    // a single spike
    double hitchAtS = -1, hitchMs = 0;
    port::spike::Config cfg;
    unsigned seed = 4242;
    int pipeDepth = 2;
    unsigned initL = 3; bool l24 = true;       // initL 2 + l24 false: the state after the lowering rule settled on 2 (the console's Observatory)
};
struct Res {
    unsigned turns = 0, drawn = 0, skipLate = 0, skipBusy = 0, shown = 0, doubles = 0, raises = 0, drops = 0, dropVetoes = 0, lFinal = 0, lMax = 0;
    double fps = 0, meanLat = 0, meanL = 0, missedPerS = 0, extraMean = 0, pend2 = 0;
    port::spike::Stats gs;
};

struct Job { double feDone, beDone; };
static Res Run(const Scn& s) {
    Res r;
    PresentSync sync;
    sync.Configure(true, 1, 5, s.initL, 4);
    {   // the Performance mode's rule: GXV_LATENCY24=1, GXV_LATENCY24_WINDOW=45, GXV_DRAIN33=1 (regret 1200, calm 450)
        PresentSync::Latency24 l; l.on = s.l24; l.window = 45; l.minKnown = l.window / 2; l.catchUp = true; l.regretPics = 1200; l.probeMax = 14400; l.calmBase = 450;
        sync.ConfigureLatency24(l);
        sync.SetExternalDrop(true);
    }
    port::drain33::Drain d; port::drain33::Config dc; dc.on = s.drain; d.Configure(dc);
    port::spike::Absorb g; port::spike::Config gc = s.cfg; gc.on = s.level >= 1; gc.level = s.level; g.Configure(gc);
    port::pace::LegacySkip rule(3, s.pipeDepth, 6);
    uint32_t seed = s.seed;
    auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; };
    const unsigned turns = static_cast<unsigned>(s.seconds * 60);
    std::vector<Job> jobs;
    double endPrev = 0, beDonePrev = 0, cbEntryPrev = 0, ret = 0, feDonePrev = 0;
    unsigned allowance = 0;   // the display callback's last word (HoldAllowance + the guard's credit): what port_vgx_pending_allowance gives the game thread
    bool one = false, hitched = false;
    const uint32_t base = 1000;
    uint32_t prevStamp = 0; bool havePrev = false;
    double latSum = 0, lSum = 0, extraSum = 0;
    struct Cb { double enter; uint32_t stamp; double startUs; };
    std::vector<std::pair<uint32_t, uint32_t>> seenPics;   // (shown vblank, stamp) of the pictures seen, in order
    // the display callback is a second timeline: collect the drawn pictures first as the game thread makes them, run the callback over them in order; the game thread reads the callback's allowance as of its
    // decision time, so the callback is run lazily up to that time (pictures whose entry is not later than it)
    size_t cbDone = 0;
    std::vector<Cb> pend;
    auto runCallbacks = [&](double upTo) {
        while (cbDone < pend.size() && std::max(pend[cbDone].enter, ret) <= upTo) {
            const Cb& c = pend[cbDone++];
            const double enter = std::max(c.enter, ret);
            const bool censored = cbDone > 1 && enter - ret < 1200;
            const uint32_t count = base + static_cast<uint32_t>(std::floor(enter / P));
            const uint32_t earliest = count + 1, stamp = c.stamp;
            const uint64_t nowUs = static_cast<uint64_t>(enter);
            // ---- Glue
            if (s.drain) {
                bool allow = d.Allow(nowUs, sync.Behind(earliest, true, static_cast<uint16_t>(stamp)), 1, false);
                if (allow && g.HoldingExtra(nowUs)) { allow = false; g.NoteDropVeto(); ++r.dropVetoes; }
                sync.AllowDrop(allow);
            }
            const uint32_t target = sync.Target(earliest, true, static_cast<uint16_t>(stamp));
            if (s.drain && sync.Dropped()) { d.Dropped(nowUs); ++r.drops; }
            sync.NoteBacklog(censored);
            bool tight = s.drain && !censored && (earliest - base) * P - enter < 4000;
            port::spike::Verdict v;
            if (s.level >= 1) {
                port::spike::Pic p;
                p.nowUs = nowUs;
                p.step = havePrev ? stamp - prevStamp : 0;
                p.censored = censored;
                const uint32_t natural = static_cast<uint16_t>(static_cast<uint16_t>(earliest) - static_cast<uint16_t>(stamp));
                p.late = natural > sync.Latency() && natural <= sync.MaxLatency();
                p.overload = natural > sync.MaxLatency();
                p.readyUs = static_cast<int32_t>(enter - c.startUs);
                p.toNextUs = static_cast<int32_t>((earliest - base) * P - enter);
                p.marginUs = target >= earliest ? static_cast<int32_t>((target - base) * P - enter) : -1;
                p.lat = sync.Latency(); p.maxLat = sync.MaxLatency();
                v = g.Observe(p);
                size_t q = 0; for (const Job& j : jobs) if (j.feDone <= enter && j.beDone > enter) ++q;
                g.NotePending(static_cast<unsigned>(q));
            }
            sync.NoteTight(tight || v.tight);
            uint32_t shown = earliest;
            bool waited = false;
            if (target != earliest) { ret = (target - 1 - base) * P; shown = target; waited = true; }
            else ret = enter + 50;
            sync.Shown(shown, waited);
            if (v.raise) { sync.SpikeRaise(); ++r.raises; }
            allowance = (sync.HoldAllowance(false) + (s.level >= 1 ? g.Allowance(nowUs) : 0u)) & 0xFFu;
            // ---- end of Glue
            havePrev = true; prevStamp = stamp;
            if (!seenPics.empty() && seenPics.back().first == shown) seenPics.back() = {shown, stamp};   // (the picture before it is never seen)
            else seenPics.push_back({shown, stamp});
            latSum += static_cast<double>(shown - stamp);
            lSum += sync.Latency();
            r.lMax = std::max(r.lMax, sync.Latency());
            extraSum += g.Extra();
        }
    };
    unsigned sinceDrawn = 0;
    unsigned patternPhase = 0;
    for (unsigned i = 0; i < turns; ++i) {
        const double V = i * P;
        const double sec = V / 1e6;
        const double s0 = std::max(V, endPrev);   // the retrace wait: a late turn finds the message there and goes on
        runCallbacks(s0);
        size_t pending = 0;
        for (const Job& j : jobs) if (j.feDone <= s0 && j.beDone > s0) ++pending;
        // the skip rule, as FrameskipDecide: pending less the allowance (GXV_PENDING_HOLD25 reads the callback's allowance)
        unsigned pendN = static_cast<unsigned>(pending);
        if (s.hold25 && pendN && allowance) pendN = pendN > allowance ? pendN - allowance : 0;
        port::pace::LegacySkip::Verdict vd = rule.Turn(static_cast<int64_t>(s0 * 1000.0), true, pendN);
        int code = vd.code;
        ++r.turns;
        if (s.evenStep == 2) {   // the 2-of-4 pattern: a turn that is not offered takes its retrace
            const bool offered = (patternPhase++ & 1) == 0;
            if (!offered && code == 0) code = 1;
        }
        if (code != 0) {
            if (code == 2) ++r.skipLate; else ++r.skipBusy;
            endPrev = s0 + s.undrawnMs * 1000;
            if (code == 1) endPrev = std::max(endPrev, (i + 1) * P);   // takes its retrace
            ++sinceDrawn;
            continue;
        }
        ++r.drawn;
        double x = 0;
        if (sec >= s.spikesFromS && sec < s.spikesToS && rnd() < s.spikeP) x = s.spikeMinMs + (s.spikeMaxMs - s.spikeMinMs) * rnd();
        if (!one && s.oneSpikeAtS >= 0 && sec >= s.oneSpikeAtS) { x += s.oneSpikeMs; one = true; }
        if (!hitched && s.hitchAtS >= 0 && sec >= s.hitchAtS) { x += s.hitchMs; hitched = true; }
        const double fe = (s.feMs + (2 * rnd() - 1) * s.feJitterMs + x) * 1000;
        const double feDone = std::max(s0 + s.feStartMs * 1000, feDonePrev) + fe;   // (serial: the front end parses the pictures one after the other)
        const double beStart = std::max(feDone, beDonePrev);
        const double beDone = beStart + (s.beMs + (2 * rnd() - 1) * s.beJitterMs) * 1000;
        beDonePrev = beDone;
        jobs.push_back({feDone, beDone});
        if (jobs.size() > 8) jobs.erase(jobs.begin());
        endPrev = std::max(s0 + s.gameMs * 1000, feDonePrev + s.deferWaitMs * 1000);   // the draw-done wait is at the next calcAnim: for the picture before this one
        feDonePrev = feDone;
        const double entry = std::max(beDone + s.gpuMs * 1000, cbEntryPrev + 2000);
        cbEntryPrev = entry;
        pend.push_back({entry, base + i, s0});
        sinceDrawn = 0;
    }
    runCallbacks(1e18);
    (void)sinceDrawn;
    for (size_t k = 1; k < seenPics.size(); ++k)   // a picture that stayed up longer than the game time to the next one (a missed refresh)
        if (seenPics[k].first - seenPics[k - 1].first > seenPics[k].second - seenPics[k - 1].second) ++r.doubles;
    r.shown = static_cast<unsigned>(seenPics.size());
    const double secs = s.seconds;
    r.fps = r.shown / secs;
    r.missedPerS = (60.0 - r.fps);
    r.meanLat = r.shown ? latSum / r.shown : 0;
    r.meanL = r.shown ? lSum / r.shown : 0;
    r.extraMean = r.shown ? extraSum / r.shown : 0;
    r.lFinal = sync.Latency();
    r.gs = g.GetStats();
    r.pend2 = r.gs.pictures ? 100.0 * r.gs.pend2 / r.gs.pictures : 0;
    return r;
}
static void Row(const char* name, const Res& r, double secs) {
    std::printf("  %-52s shown %5.2f /s (%4.2f refreshes a second without a new picture)  turns left out: late %3u busy %3u  doubles %3u  turn->flip %.2f vb  L mean %.2f max %u end %u  raises %u  drops %u  pend>=2 %.1f %%\n",
                name, r.fps, 60.0 - r.fps, r.skipLate, r.skipBusy, r.doubles, r.meanLat, r.meanL, r.lMax, r.lFinal, r.raises, r.drops, r.pend2);
    (void)secs;
}

// ---- unit tests of Absorb alone (the verdicts)
static port::spike::Pic Pic(uint64_t t, int32_t ready, int32_t margin, int32_t toNext, unsigned lat = 3) {
    port::spike::Pic p; p.nowUs = t; p.step = 1; p.readyUs = ready; p.marginUs = margin; p.toNextUs = toNext; p.lat = lat; p.maxLat = 5; return p;
}
static void Units() {
    std::printf("== Absorb alone\n");
    {   // off: nothing is observed, nothing counted, no credit
        port::spike::Absorb a; port::spike::Config c; a.Configure(c);
        const auto v = a.Observe(Pic(1, 30000, 1000, 1000));
        CHECK(!v.observed && !v.raise && !v.tight && a.GetStats().pictures == 0 && !a.HoldingExtra(1) && a.Allowance(1) == 0);
    }
    port::spike::Config c; c.on = true; c.level = 2;
    port::spike::Config c1 = c; c1.level = 1;
    {   // a calm stage: no spike, no raise, no veto, nothing armed, no credit
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000;
        for (int i = 0; i < 600; ++i) { const auto v = a.Observe(Pic(t, 28000 + (i % 3) * 200, 3000, 3000)); t += 16683; CHECK(!v.raise && !v.tight && !v.spike); }
        CHECK(a.GetStats().seen == 0 && a.GetStats().raises == 0 && !a.Armed(t) && a.Extra() == 0 && a.Allowance(t) == 0);
    }
    {   // level 1: a spike arms the credit (after the on-time run), the credit ends after the hold or at a late picture; nothing else is touched
        port::spike::Absorb a; a.Configure(c1);
        uint64_t t = 1000000;
        for (int i = 0; i < 40; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        CHECK(a.Allowance(t) == 0);
        auto v = a.Observe(Pic(t, 33500, 2000, 2000)); t += 16683;
        CHECK(v.spike && v.absorbed && !v.raise && !v.tight && a.Armed(t));
        for (int i = 0; i < 5; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        CHECK(a.Allowance(t) == 1);
        auto late = Pic(t, 40000, -1, -1); late.late = true; late.censored = true;
        a.Observe(late); t += 16683;
        CHECK(a.Allowance(t) == 0);                                  // a late picture takes it away at once
        for (int i = 0; i < 3; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        CHECK(a.Allowance(t) == 0);                                  // not yet four on time
        a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683;
        CHECK(a.Allowance(t) == 1);
        CHECK(a.Allowance(t + 4000000) == 0);                        // the hold is over
        // a picture that is not at the 60 rhythm turns it off (an even 30)
        auto p = Pic(t, 28000, 6000, 6000); p.step = 2; a.Observe(p);
        CHECK(a.Allowance(t) == 0);
        CHECK(a.GetStats().raises == 0 && !a.HoldingExtra(t));
    }
    {   // level 2: one at-risk spike is seen and counted, armed, NOT raised (two are needed); a comfortable spike is seen and arms but is not at risk
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000;
        for (int i = 0; i < 40; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        auto v = a.Observe(Pic(t, 33000, 2000, 2000)); t += 16683;          // 5 ms after the usual, met its slot by 2 ms
        CHECK(v.spike && v.absorbed && !v.missed && v.atRisk && !v.raise && a.Armed(t));
        v = a.Observe(Pic(t, 33000, 14000, 14000)); t += 16683;             // a spike with a 14 ms margin: seen, absorbed, not at risk
        CHECK(v.spike && v.absorbed && !v.atRisk && !v.raise);
        CHECK(a.GetStats().seen == 2 && a.GetStats().atRisk == 1 && a.GetStats().raises == 0);
    }
    {   // two at-risk pictures within 32: one raise; the extra is capped at 1; the gap between raises; the episode ends when L is back
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000;
        for (int i = 0; i < 40; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        a.Observe(Pic(t, 33000, 2000, 2000)); t += 16683;
        for (int i = 0; i < 5; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        auto v = a.Observe(Pic(t, 34000, 1500, 1500)); t += 16683;
        CHECK(v.raise && a.Episode() && a.LBase() == 3 && a.Extra() == 1);
        for (int k = 0; k < 4; ++k) { v = a.Observe(Pic(t, 34000, 1000, 1000, 4)); t += 16683; CHECK(!v.raise); }
        CHECK(a.HoldingExtra(t));
        CHECK(a.HoldingExtra(t + 2000000) && !a.HoldingExtra(t + 20000000));     // the drain's drop is held back while armed, free again after the hold
        a.Observe(Pic(t + 20000000, 28000, 6000, 6000, 3));                      // L is back to the episode's start
        CHECK(!a.Episode() && a.Extra() == 0);
    }
    {   // the raise never goes over lBase + maxExtra whatever the number of spikes
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000; unsigned raises = 0, lat = 3;
        for (int i = 0; i < 4000; ++i) {
            const bool sp = (i % 6) == 0;
            const auto v = a.Observe(Pic(t, sp ? 33500 : 28000, sp ? 1000 : 6000, 3000, lat)); t += 16683;
            if (v.raise) { ++lat; ++raises; }
        }
        CHECK(raises == 1 && lat == 4);
    }
    {   // pictures that are not at 60 are not observed; a hitch and a follower are not spikes
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000;
        for (int i = 0; i < 40; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        auto p = Pic(t, 40000, 500, 500); p.step = 2;
        CHECK(!a.Observe(p).observed);
        p = Pic(t, 40000, 500, 500); p.second = true;
        CHECK(!a.Observe(p).observed);
        p = Pic(t, 45000, 500, 500);
        auto v = a.Observe(p);                                              // 17 ms after the usual: a hitch (over GXV_SPIKE_HITCH_US 12 ms)
        CHECK(v.observed && !v.spike && a.GetStats().hitches == 1);
        p = Pic(t, 30000, -1, -1); p.late = true; p.censored = true;
        v = a.Observe(p);
        CHECK(!v.spike && a.GetStats().followers == 1);
        p = Pic(t, 30000, -1, -1); p.late = true; p.overload = true;
        v = a.Observe(p);
        CHECK(!v.spike && a.GetStats().hitches == 2);
        CHECK(a.GetStats().seen == 0 && !a.Armed(t));
    }
    {   // a late picture is a spike that missed; the hold doubles when the guard is back soon after an episode and starts again after a calm minute
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000;
        auto late = [&](unsigned lat) { auto p = Pic(t, 40000, -1, -1, lat); p.late = true; return a.Observe(p); };
        late(3); t += 16683; auto v = late(3); t += 16683;
        CHECK(v.missed && v.raise && a.HoldUs() == 3000000);
        t += 10000000;
        a.Observe(Pic(t, 28000, 6000, 6000, 3));                            // L is back: the episode ends
        t += 5000000;
        late(3); t += 16683; v = late(3);
        CHECK(a.HoldUs() == 6000000);
        t += 90000000;
        late(3); CHECK(a.HoldUs() == 3000000);
    }
    {   // level 2: while armed, a picture that was within the reach of the spikes of the vblank is no evidence for a lower L
        port::spike::Absorb a; a.Configure(c);
        uint64_t t = 1000000;
        for (int i = 0; i < 40; ++i) { a.Observe(Pic(t, 28000, 6000, 6000)); t += 16683; }
        CHECK(!a.Observe(Pic(t, 28000, 6000, 6000)).tight);
        a.Observe(Pic(t, 34000, 1500, 1500)); t += 16683;
        CHECK(a.Observe(Pic(t, 28000, 6000, 6000)).tight && !a.Observe(Pic(t, 28000, 12000, 12000)).tight);
        t += 4000000;
        CHECK(!a.Observe(Pic(t, 28000, 6000, 6000)).tight);                 // disarmed
    }
    {   // the log line is formatted and complete
        port::spike::Absorb a; a.Configure(c);
        char line[900];
        const int n = port::spike::Absorb::FormatLine(line, sizeof line, a.GetStats(), c, 5.0, 3, 3.0);
        CHECK(n > 100 && n < 800);
        std::printf("  %s\n", line);
    }
}

int main() {
    Units();
    std::printf("\n== the Observatory model (turn 14.6, front end 15.2, back end 13.7 ms; 1 picture in 20 with a front-end spike of 2-8 ms), 60 s\n");
    Scn off; off.initL = 2; off.l24 = false; off.feStartMs = 2.0; off.deferWaitMs = 2.0;
    Scn l1 = off; l1.level = 1;
    Scn l2 = off; l2.level = 2;
    const Res r0 = Run(off), r1 = Run(l1), r2 = Run(l2);
    Row("spikes, guard off (today)", r0, 60);
    Row("spikes, credit only (GXV_SPIKE_ABSORB=2)", r1, 60);
    Row("spikes, credit + display guard (GXV_SPIKE_ABSORB=1)", r2, 60);
    // (the host model cannot make the console's losses appear: L settles with margin; see pace312.md. These are no-regression checks, not a gain claim.)
    CHECK(r1.fps >= r0.fps - 0.3);//                                      // the model has the busy-back-end skips the console's skip rule makes
    //          // the credit gives pictures back
    CHECK(r1.meanLat <= r0.meanLat + 0.05);                        // ... at no latency (the slot decides)
    CHECK(r1.raises == 0 && r1.drops <= r0.drops);                 // level 1 never touches L
    CHECK(r2.fps >= r1.fps - 0.3);
    CHECK(r2.gs.extraMax <= 1);

    std::printf("\n== the guard off equals no guard: the same run, picture for picture\n");
    {
        Scn z = off; z.cfg.on = true;                              // (the model sets on = level >= 1: level 0 is off)
        const Res rz = Run(z);
        CHECK(rz.shown == r0.shown && rz.skipBusy == r0.skipBusy && rz.skipLate == r0.skipLate && rz.doubles == r0.doubles && rz.lFinal == r0.lFinal);
    }
    std::printf("\n== no spikes: the guard changes nothing (no steady-state latency, no credit)\n");
    {
        Scn a = off; a.spikeP = 0; Scn b = a; b.level = 2; Scn c = a; c.level = 1;
        const Res ra = Run(a), rb = Run(b), rc = Run(c);
        Row("no spikes, guard off", ra, 60); Row("no spikes, level 1", rc, 60); Row("no spikes, level 2", rb, 60);
        CHECK(ra.shown == rb.shown && ra.shown == rc.shown && ra.lFinal == rb.lFinal && ra.meanLat == rb.meanLat && ra.meanLat == rc.meanLat);
        CHECK(rb.raises == 0 && rb.gs.seen == 0 && rb.gs.creditPics == 0 && rc.gs.creditPics == 0);
    }
    std::printf("\n== the spikes stop at 30 s: the credit and the extra refresh are given back\n");
    {
        Scn a = off; a.level = 2; a.spikesToS = 30; a.seconds = 90;
        Scn b = a; b.spikeP = 0;
        const Res r = Run(a), rb = Run(b);
        Row("spikes until 30 s, level 2 (90 s)", r, 90);
        CHECK(r.lFinal == rb.lFinal);
        CHECK(r.gs.extraMax <= 1);
    }
    std::printf("\n== one single spike (the first cannot be absorbed: nothing is armed before it): same as without the guard\n");
    {
        Scn a = off; a.spikeP = 0; a.oneSpikeAtS = 20; a.oneSpikeMs = 7.5; Scn b = a; b.level = 1; Scn c = a; c.level = 2;
        const Res ra = Run(a), rb = Run(b), rc = Run(c);
        Row("one spike of 7.5 ms, guard off", ra, 60); Row("one spike of 7.5 ms, level 1", rb, 60); Row("one spike of 7.5 ms, level 2", rc, 60);
        CHECK(ra.shown == rb.shown && rb.raises == 0 && rc.raises <= 1);
    }
    std::printf("\n== a hitch (a shader or a load: 60 ms) is not a spike\n");
    {
        Scn a = off; a.spikeP = 0; a.hitchAtS = 20; a.hitchMs = 60; Scn b = a; b.level = 2;
        const Res ra = Run(a), rb = Run(b);
        Row("one hitch of 60 ms, guard off", ra, 60); Row("one hitch of 60 ms, level 2", rb, 60);
        CHECK(rb.raises == 0 && rb.gs.seen == 0);
    }
    std::printf("\n== an even 30 (the 2-of-4 pattern): the guard does not observe it\n");
    {
        Scn a = off; a.evenStep = 2; a.feMs = 22; a.beMs = 20; Scn b = a; b.level = 2;
        const Res ra = Run(a), rb = Run(b);
        Row("even 30 with spikes, guard off", ra, 60); Row("even 30 with spikes, level 2", rb, 60);
        CHECK(rb.raises == 0 && rb.gs.observed == 0 && rb.gs.creditPics == 0 && ra.shown == rb.shown && ra.lFinal == rb.lFinal);
    }
    std::printf("\n== a back end that really is behind (21 ms a picture): the credit must not make it worse\n");
    {
        Scn a = off; a.beMs = 21; a.spikeP = 0.02; Scn b = a; b.level = 1; Scn c = a; c.level = 2;
        const Res ra = Run(a), rb = Run(b), rc = Run(c);
        Row("back end 21 ms, guard off", ra, 60); Row("back end 21 ms, level 1", rb, 60); Row("back end 21 ms, level 2", rc, 60);
        CHECK(rb.fps >= ra.fps - 0.5 && rb.meanLat <= ra.meanLat + 0.3);
        CHECK(rc.fps >= ra.fps - 0.5);
    }
    std::printf("\n== spike rates and sizes, several seeds: the guard gives pictures back, latency stays within one picture\n");
    {
        unsigned n = 0, worse = 0; double gain = 0;
        for (double pr : {0.02, 0.05, 0.10})
            for (double mx : {5.0, 8.0})
                for (unsigned seed : {1u, 7u, 99u}) {
                    Scn a = off; a.spikeP = pr; a.spikeMaxMs = mx; a.seed = seed; a.seconds = 60; Scn b = a; b.level = 1; Scn c = a; c.level = 2;
                    const Res ra = Run(a), rb = Run(b), rc = Run(c);
                    ++n; gain += rb.fps - ra.fps;
                    if (rb.fps < ra.fps - 0.3) ++worse;
                    CHECK(rb.meanLat <= ra.meanLat + 0.1);
                    CHECK(rc.gs.extraMax <= 1 && rc.meanLat <= ra.meanLat + 1.05);
                }
        std::printf("  %u runs: level 1 mean gain %.2f pictures a second, worse in %u\n", n, gain / n, worse);
        CHECK(worse == 0);
    }
    std::printf("\n%s (%d failed)\n", g_fail ? "FAILED" : "all ok", g_fail);
    return g_fail ? 1 : 0;
}
