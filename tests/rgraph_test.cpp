// rgraph (3.1.2): the pure planner of platform/vgx/src/vgx_rgraph.h against a brute-force model of the console's depth / stencil memory.
//   - Plan::Scene (the depth plan's rule, with whole overwrites anywhere in the picture: GXV_RG_ZCLEAR) on random event streams: a picture executed with the
//     plan's loads and stores reads, at every depth read and in what it leaves for the next picture, exactly what a console that always loads and always
//     stores holds (4 pixels, partial writes of random subsets);
//   - mutants of the rule are caught by the same streams (a model that could not see them would prove nothing);
//   - StSpan / Plan::SceneSt: with stencil work in the picture the stencil plane, which shares the surface, is exact too; the rule WITHOUT the span is caught;
//   - Count / SinkCount on scene sequences shaped like the logged pictures (scenes23 / gpucut23 lines of the 3.1.2 tours): what the rules in force need and
//     what the new rule leaves out.
#include "../platform/vgx/src/vgx_rgraph.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>

using namespace vgx::rgraph;

static int g_fail = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fail;
}

constexpr int kPx = 4;
struct Stream {
    std::vector<uint8_t> ev;      // positions + 1
    std::vector<uint8_t> wmask;   // the pixels a partial write touches
    std::vector<uint8_t> st;      // 0 none, 1 window begin (clears all), 2 op (reads all, writes some), 3 test (reads all, closes)
    std::vector<uint8_t> smask;
    bool tailLive = true;
    size_t n() const { return ev.size() - 1; }
};
using Decide = std::function<Need(const Plan&, size_t b)>;

// Executes the picture with the decisions; returns the number of wrong reads (depth and stencil), counting what is left for the next picture.
static unsigned Run(const Stream& s, const Decide& decide, const StSpan* span, bool checkStencil) {
    Plan p;
    p.Build(s.ev.data(), s.n(), s.tailLive);
    uint32_t next = 1000;
    uint32_t truthD[kPx], memD[kPx], scD[kPx], truthS[kPx], memS[kPx], scS[kPx];
    for (int i = 0; i < kPx; ++i) { truthD[i] = memD[i] = 1 + i; truthS[i] = memS[i] = 100 + i; }
    unsigned bad = 0;
    size_t b = 0;
    const size_t n = s.n();
    while (b < n) {
        if (s.ev[b] & kLeave) { ++b; continue; }
        const uint32_t e = p.nextLeave[b];
        const Need need = decide(p, b);
        for (int i = 0; i < kPx; ++i) { scD[i] = need.load ? memD[i] : next++; scS[i] = need.load ? memS[i] : next++; }
        for (size_t q = b; q < e; ++q) {
            const uint8_t v = s.ev[q];
            // (a position's read comes before its own write: a depth-tested, depth-writing draw)
            if (v & kRead) for (int i = 0; i < kPx; ++i) if (scD[i] != truthD[i]) { ++bad; break; }
            if (v & kFull) for (int i = 0; i < kPx; ++i) scD[i] = truthD[i] = next++;
            else if (v & kWrite) for (int i = 0; i < kPx; ++i) if (s.wmask[q] & (1u << i)) scD[i] = truthD[i] = next++;
            if (s.st[q] == 1) for (int i = 0; i < kPx; ++i) scS[i] = truthS[i] = 0;
            else if (s.st[q] == 2 || s.st[q] == 3) {
                if (checkStencil) for (int i = 0; i < kPx; ++i) if (scS[i] != truthS[i]) { ++bad; break; }
                if (s.st[q] == 2) for (int i = 0; i < kPx; ++i) if (s.smask[q] & (1u << i)) scS[i] = truthS[i] = next++;
            }
        }
        if (need.store) for (int i = 0; i < kPx; ++i) { memD[i] = scD[i]; memS[i] = scS[i]; }
        b = e;
    }
    if (s.tailLive) for (int i = 0; i < kPx; ++i) if (memD[i] != truthD[i]) { ++bad; break; }
    if (checkStencil && span && span->any && span->toAfter) for (int i = 0; i < kPx; ++i) if (memS[i] != truthS[i]) { ++bad; break; }
    return bad;
}

static Stream Random(std::mt19937& rng, bool stencil) {
    Stream s;
    const size_t n = 2 + rng() % 30;
    s.ev.assign(n + 1, 0); s.wmask.assign(n + 1, 0); s.st.assign(n + 1, 0); s.smask.assign(n + 1, 0);
    for (size_t p = 0; p < n; ++p) {
        const unsigned r = rng() % 100;
        uint8_t v = 0;
        if (r < 18) v = kLeave | ((rng() % 5 == 0) ? kRead : 0); // (a capture; sometimes a depth copy: it reads the EFB's depth as it leaves)
        else if (r < 40) v = kRead | kWrite;                     // (a depth-tested, depth-writing draw)
        else if (r < 50) v = kRead;
        else if (r < 60) v = kWrite;                             // (ALWAYS + write over a part)
        else if (r < 72) v = kFull | kWrite;                     // (a whole clear)
        s.ev[p] = v;
        s.wmask[p] = static_cast<uint8_t>(1 + rng() % ((1u << kPx) - 2)); // (a proper, non-empty subset)
        if (stencil && !(v & kLeave)) {
            const unsigned q = rng() % 100;
            s.st[p] = q < 6 ? 1 : q < 16 ? 2 : q < 22 ? 3 : 0;
            s.smask[p] = static_cast<uint8_t>(1 + rng() % ((1u << kPx) - 1));
        }
    }
    s.tailLive = rng() % 3 != 0;
    return s;
}
static StSpan SpanOf(const Stream& s) {
    StSpan sp;
    for (size_t p = 0; p < s.n(); ++p) if (s.st[p]) sp.Note(static_cast<uint32_t>(p), s.st[p] == 1, s.st[p] == 3);
    return sp;
}
// (a leaving position that reads depth: the read belongs to the scene that ends there; the model above reads only inside scenes, so the plan must
//  keep the depth live for it: checked apart)
static unsigned LeaveReads(const Stream& s, const Decide& decide) {
    Plan p;
    p.Build(s.ev.data(), s.n(), s.tailLive);
    // memory right / wrong, tracked as one flag: enough to see a leaving read of depth that was not stored
    bool memOk = true;
    unsigned bad = 0;
    size_t b = 0;
    const size_t n = s.n();
    while (b < n) {
        if (s.ev[b] & kLeave) { if ((s.ev[b] & kRead) && !memOk) ++bad; ++b; continue; }
        const uint32_t e = p.nextLeave[b];
        const Need need = decide(p, b);
        bool ok = need.load && memOk, wrote = false, full = false;
        for (size_t q = b; q < e; ++q) {
            if (s.ev[q] & kFull) { ok = true; full = true; wrote = true; }
            else if (s.ev[q] & kWrite) wrote = true;
        }
        (void)full;
        if (need.store) memOk = ok;
        else if (wrote) memOk = false;
        b = e;
    }
    return bad;
}

int main() {
    std::mt19937 rng(312);
    const Decide rule = [](const Plan& p, size_t b) { return p.Scene(b); };
    // mutants
    const Decide noLoadForStore = [](const Plan& p, size_t b) {
        Need n = p.Scene(b);
        const uint32_t e = p.nextLeave[b];
        const bool rd = p.nextRead[b] < e, fl = p.nextFull[b] < e;
        n.load = rd && (!fl || p.nextRead[b] < p.nextFull[b]); // (forgets: a scene that stores a partly written depth must load the rest)
        return n;
    };
    const Decide writeIsFull = [](const Plan& p, size_t b) {
        Need n = p.Scene(b);
        const uint32_t e = p.nextLeave[b];
        if (p.nextWrite[b] < e && p.nextWrite[b] < p.nextRead[b]) n.load = false; // (takes a partial write for a whole overwrite)
        return n;
    };
    const Decide neverStore = [](const Plan& p, size_t b) { Need n = p.Scene(b); n.store = false; return n; };
    const Decide always = [](const Plan&, size_t) { return Need{true, true}; };
    unsigned badRule = 0, badAlways = 0, badM1 = 0, badM2 = 0, badM3 = 0, badLeave = 0;
    uint64_t loads = 0, loadsAlways = 0, stores = 0, scenes = 0;
    const int trials = 200000;
    for (int t = 0; t < trials; ++t) {
        const Stream s = Random(rng, false);
        badRule += Run(s, rule, nullptr, false);
        badLeave += LeaveReads(s, rule);
        badAlways += Run(s, always, nullptr, false);
        badM1 += Run(s, noLoadForStore, nullptr, false) ? 1u : 0u;
        badM2 += Run(s, writeIsFull, nullptr, false) ? 1u : 0u;
        badM3 += Run(s, neverStore, nullptr, false) + LeaveReads(s, neverStore) ? 1u : 0u;
        const Tally a = Count(s.ev.data(), s.n(), s.tailLive);
        loads += a.loads; stores += a.stores; scenes += a.scenes;
        (void)loadsAlways;
    }
    std::printf("depth: %d random pictures: wrong reads with the plan %u (leaving reads %u), with always load/store %u; mutants caught in %u / %u / %u pictures; "
                "scenes with depth work %.2f, loads %.2f, stores %.2f a picture\n", trials, badRule, badLeave, badAlways, badM1, badM2, badM3, scenes / double(trials),
                loads / double(trials), stores / double(trials));
    Check(badRule == 0 && badLeave == 0, "the plan's loads and stores: every depth read, and the depth left for the next picture, is exact");
    Check(badAlways == 0, "the model itself: always load / always store is exact");
    Check(badM1 > 0 && badM2 > 0 && badM3 > 0, "three wrong rules are caught by the same pictures");

    // stencil
    unsigned badSt = 0, badNoSpan = 0, badDepthSt = 0;
    uint64_t keptL = 0, keptS = 0;
    for (int t = 0; t < trials; ++t) {
        const Stream s = Random(rng, true);
        const StSpan sp = SpanOf(s);
        const Decide withSpan = [&sp](const Plan& p, size_t b) { return p.SceneSt(b, sp); };
        badSt += Run(s, withSpan, &sp, true);
        badDepthSt += Run(s, withSpan, &sp, false);
        badNoSpan += Run(s, rule, &sp, true) ? 1u : 0u;
        Plan p;
        p.Build(s.ev.data(), s.n(), s.tailLive);
        for (size_t b = 0; b < s.n();) {
            if (s.ev[b] & kLeave) { ++b; continue; }
            const Need a = p.Scene(b), c = p.SceneSt(b, sp);
            keptL += (!a.load && c.load) ? 1u : 0u; keptS += (!a.store && c.store) ? 1u : 0u;
            b = p.nextLeave[b];
        }
    }
    std::printf("stencil: %d random pictures with stencil work: wrong depth or stencil reads with the span %u (depth alone %u); the rule without the span is wrong in %u "
                "pictures; the span kept %.3f loads and %.3f stores a picture\n", trials, badSt, badDepthSt, badNoSpan, keptL / double(trials), keptS / double(trials));
    Check(badSt == 0 && badDepthSt == 0, "with the stencil's span the stencil plane is exact too (it shares the depth surface)");
    Check(badNoSpan > 0, "control: the depth rule alone loses stencil in some pictures (the span is needed)");
    {   // the span's own table
        StSpan sp;
        Check(!sp.Crosses(0) && !sp.Crosses(7), "no stencil work: nothing crosses");
        sp.Note(4, true, false); sp.Note(9, false, false); sp.Note(12, false, true);
        Check(!sp.Crosses(4) && sp.Crosses(5) && sp.Crosses(12) && !sp.Crosses(13) && !sp.Crosses(0), "a window opened by a whole clear at 4 and closed at 12: boundaries 5..12 are inside");
        StSpan u;
        u.Note(6, false, false);
        Check(u.Crosses(0) && u.Crosses(6) && u.Crosses(30), "stencil work with an unknown beginning and no closing test: every boundary keeps the stencil");
    }

    // ---- the logged pictures' shapes -------------------------------------------------------------------------------------------------------------
    // events: F whole overwrite, R read+write (3D), r read, W partial write, L leave (a capture or a pass), . nothing; z = MR::clearZBuffer (W under the rules in
    // force - it is drawn inside a scene, so only GXV_RG_ZCLEAR sees a whole overwrite; F with it)
    auto build = [](const char* text, bool zfull) {
        std::vector<uint8_t> ev;
        for (const char* c = text; *c; ++c) {
            switch (*c) {
            case 'F': ev.push_back(kFull | kWrite); break;
            case 'R': ev.push_back(kRead | kWrite); break;
            case 'r': ev.push_back(kRead); break;
            case 'W': ev.push_back(kWrite); break;
            case 'L': ev.push_back(kLeave); break;
            case 'z': ev.push_back(zfull ? (kFull | kWrite) : kWrite); break;
            default: ev.push_back(0); break;
            }
        }
        ev.push_back(0);
        return ev;
    };
    struct Fix { const char* name; const char* text; uint32_t l0, s0, l1, s1; uint32_t sinks, l2, s2; bool tail = true; };
    // tail live (GXV_TAILDEPTH counted apart: it drops the last store in both columns)
    const Fix fixes[] = {
        // Honey Hive / Good Egg, Performance (scenes23: EFB 2.00, one hand-over; gpucut23: 1.00 EFB depth load): the capture is inside the 3D
        {"hive-perf: clearEfb, 3D, hand-over capture, 3D, clearZ, HUD", "FRRRRLRRRRz.R..", 1, 2, 1, 2, 0, 1, 2},
        // Beach Bowl, Quality (EFB 3.2 scenes, 2.2 loads): a second capture after the 3D (bloom / blur), its pass, the composite, then clearZ
        {"beach-quality: + bloom capture after the 3D, pass, composite, clearZ, HUD", "FRRRRLRRRRLLL..z.R..", 2, 3, 1, 2, 0, 1, 2},
        // Beach Bowl, Performance (EFB 2.2 scenes, 1.2 loads): the bloom capture without the hand-over
        {"beach-perf: clearEfb, 3D, bloom capture, composite, clearZ, HUD", "FRRRRRRLL..z.R..", 1, 2, 0, 1, 0, 0, 1},
        // RECORDED (20261212r17a-price18-base, Beach Bowl, Quality 2x MSAA, the gpu-scenes top lines' EFB slots of one game frame, GXV_TAILDEPTH on): slot 0 world
        // (clear, depth load 0-8% store 100%), slot 1 water (blended only, load 96-100% store 0-13%), slot 2 world again (load 91-100% store 95-100%), slot 3 water
        // (load 100% store 0-18%), slot 7/9 bloom composite + 1 clear + the 2D (load 100% store 4-13%): 4 loads, 2 stores a game frame = the 2.2 loads a picture logged
        {"beach-quality RECORDED: world, water, world, water, bloom composite + clearZ + 2D (tail dropped)", "FRRRRLrrLRRRRLrrLL..z.R..", 4, 2, 3, 2, 0, 3, 2, false},
        // a capture AFTER clearZ (a screen capture between the 3D and the 2D: the pause menu, a wipe): only the sink would help
        {"capture after clearZ: clearEfb, 3D, clearZ, capture, 2D, HUD", "FRRRRz.L..R..", 1, 2, 1, 2, 1, 0, 1},
        // no capture at all: nothing to save
        {"observatory (no split)", "FRRRRRz.R..", 0, 1, 0, 1, 0, 0, 1},
    };
    for (const Fix& f : fixes) {
        const std::vector<uint8_t> a = build(f.text, false), b = build(f.text, true);
        const size_t n = a.size() - 1;
        const Tally t0 = Count(a.data(), n, f.tail), t1 = Count(b.data(), n, f.tail);
        std::vector<uint8_t> moved;
        const uint32_t sinks = SinkCount(b.data(), n, &moved);
        const Tally t2 = Count(moved.data(), n, f.tail);
        std::printf("%s: EFB depth loads / stores: rules in force %u / %u, GXV_RG_ZCLEAR %u / %u, with the sink %u / %u (places %u)\n", f.name, t0.loads, t0.stores, t1.loads,
                    t1.stores, t2.loads, t2.stores, sinks);
        Check(t0.loads == f.l0 && t0.stores == f.s0 && t1.loads == f.l1 && t1.stores == f.s1 && sinks == f.sinks && t2.loads == f.l2 && t2.stores == f.s2, f.name);
        // and the fixtures run through the model: exact under every rule
        Stream s;
        s.ev = b; s.wmask.assign(b.size(), 5); s.st.assign(b.size(), 0); s.smask.assign(b.size(), 0); s.tailLive = f.tail;
        Check(Run(s, rule, nullptr, false) == 0, "  ... and exact in the model with the clear as a whole overwrite");
        s.ev = moved;
        Check(Run(s, rule, nullptr, false) == 0, "  ... and with the clear made after the capture");
    }
    return g_fail ? 1 : 0;
}
