// feel312: host test of port/feel_meter.h (the "feel:" line). g++ -std=c++17 -Iplatform/include tests/feel_meter_test.cpp
#include "port/feel_meter.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
using port::pace::FeelMeter;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
// the percentile by sorting: the reference for the histogram's
static unsigned RefPct(std::vector<unsigned> v, unsigned permille) {
    std::sort(v.begin(), v.end());
    const size_t need = (v.size() * permille + 999) / 1000;
    return v[need ? need - 1 : 0];
}
int main() {
    {   // a clean 60: every figure is the refresh, nothing missed
        FeelMeter m;
        for (int i = 0; i < 300; ++i) m.Picture(1, 1, true);
        const FeelMeter::Window w = m.Take();
        CHECK(w.pictures == 300 && w.vblanks == 300 && w.Pct(500) == 1 && w.Pct(990) == 1 && w.worst == 1);
        CHECK(w.missed == 0 && w.missedRun == 0 && w.slowVblanks == 0 && w.hitches == 0 && w.recovering == 0);
    }
    {   // a clean even 30 at a 2-vblank target is as clean
        FeelMeter m;
        for (int i = 0; i < 150; ++i) m.Picture(2, 2, true);
        const FeelMeter::Window w = m.Take();
        CHECK(w.Pct(500) == 2 && w.worst == 2 && w.missed == 0 && w.slowVblanks == 0 && w.hitches == 0);
    }
    {   // the same pictures at a 1-vblank target: every one missed a refresh, all of the time is under 55
        FeelMeter m;
        for (int i = 0; i < 150; ++i) m.Picture(2, 1, true);
        const FeelMeter::Window w = m.Take();
        CHECK(w.missed == 150 && w.missedRun == 1 && w.slowVblanks == 300 && w.hitches == 0);
    }
    {   // one skipped picture in twenty (57 fps): p95 is still one refresh, p99 two; 57 is over 55: no slow time
        FeelMeter m;
        std::vector<unsigned> ref;
        for (int i = 0; i < 400; ++i) { const unsigned h = i % 20 == 19 ? 2 : 1; m.Picture(h, 1, true); ref.push_back(h); }
        const FeelMeter::Window w = m.Take();
        CHECK(w.Pct(500) == RefPct(ref, 500) && w.Pct(950) == RefPct(ref, 950) && w.Pct(990) == RefPct(ref, 990));
        CHECK(w.Pct(950) == 1 && w.Pct(990) == 2 && w.missed == 20 && w.missedRun == 1 && w.slowVblanks == 0);
    }
    {   // one in six (51 fps): under 55 all of the time
        FeelMeter m;
        for (int i = 0; i < 300; ++i) m.Picture(i % 6 == 5 ? 2 : 1, 1, true);
        const FeelMeter::Window w = m.Take();
        CHECK(w.slowVblanks >= w.vblanks - FeelMeter::kSlice && w.slowVblanks <= w.vblanks);
    }
    {   // a hitch of 6 vblanks (100 ms), 10 uneven pictures after it, then clean: one episode, recovery = the uneven stretch
        FeelMeter m;
        for (int i = 0; i < 60; ++i) m.Picture(1, 1, true);
        m.Picture(6, 1, true);
        unsigned uneven = 0;
        for (int i = 0; i < 10; ++i) { const unsigned h = i % 2 ? 2 : 1; m.Picture(h, 1, true); uneven += h; }
        for (int i = 0; i < 100; ++i) m.Picture(1, 1, true);
        const FeelMeter::Window w = m.Take();
        CHECK(w.hitches == 1 && w.recovered == 1 && w.recoverWorst == uneven && w.recoverSum == uneven && w.recovering == 0);
        CHECK(w.worst == 6 && w.missedRun == 5 && w.missed == 5 + 5);
    }
    {   // a hitch followed at once by clean pictures recovers in 0; a second hitch inside the recovery is the same episode
        FeelMeter m;
        m.Picture(1, 1, true);
        m.Picture(5, 1, true);
        for (int i = 0; i < 40; ++i) m.Picture(1, 1, true);
        FeelMeter::Window w = m.Take();
        CHECK(w.hitches == 1 && w.recovered == 1 && w.recoverWorst == 0);
        m.Picture(5, 1, true);
        for (int i = 0; i < 10; ++i) m.Picture(1, 1, true);
        m.Picture(4, 1, true);
        for (int i = 0; i < 29; ++i) m.Picture(1, 1, true);
        w = m.Take();
        CHECK(w.hitches == 2 && w.recovered == 0 && w.recovering == 10 + 29);   // (the hitch picture itself restarts the clean run; its own hold is not recovery time)
        m.Picture(1, 1, true);
        w = m.Take();
        CHECK(w.recovered == 1 && w.recoverWorst == 10);   // (to the start of the clean half second: the ten pictures before the second hitch)
    }
    {   // an open episode is carried over a window and reported when it ends
        FeelMeter m;
        m.Picture(1, 1, true);
        m.Picture(8, 1, true);
        for (int i = 0; i < 20; ++i) m.Picture(2, 1, true);
        FeelMeter::Window w = m.Take();
        CHECK(w.hitches == 1 && w.recovered == 0 && w.recovering == 40);
        for (int i = 0; i < 30; ++i) m.Picture(1, 1, true);
        w = m.Take();
        CHECK(w.hitches == 0 && w.recovered == 1 && w.recoverWorst == 40);
    }
    {   // not in play, an unknown hold and a gap over 2 s count nothing and end an open episode
        FeelMeter m;
        m.Picture(1, 1, true);
        m.Picture(9, 1, true);
        m.Picture(1, 1, false);
        m.Picture(0, 1, true);
        m.Picture(500, 1, true);
        for (int i = 0; i < 40; ++i) m.Picture(1, 1, true);
        const FeelMeter::Window w = m.Take();
        CHECK(w.pictures == 42 && w.hitches == 1 && w.recovered == 0 && w.recovering == 0);
    }
    {   // the line, and the histogram a tool adds up
        FeelMeter m;
        for (int i = 0; i < 285; ++i) m.Picture(1, 1, true);
        for (int i = 0; i < 5; ++i) m.Picture(2, 1, true);
        m.Picture(6, 1, true);
        m.Picture(40, 1, true);
        char line[512];
        const int n = FeelMeter::Format(line, sizeof line, m.Take());
        CHECK(n > 0 && n < 512);
        CHECK(std::strstr(line, "feel: ") == line && std::strstr(line, "target 1 vblank, 292 pictures") && std::strstr(line, "interval median 16.7 p95 16.7 p99 33.4 worst 667.3 ms"));
        CHECK(std::strstr(line, "missed refreshes 49 (longest run 39)") && std::strstr(line, "hitches 2") && std::strstr(line, "hist 1:285 2:5 6:1 24:1"));
        std::printf("%s\n", line);
        char small[64];
        CHECK(FeelMeter::Format(small, sizeof small, FeelMeter::Window()) >= 0);   // (a short buffer is not overrun)
    }
    std::printf(fails ? "feel_meter_test: %d FAILED\n" : "feel_meter_test: ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
