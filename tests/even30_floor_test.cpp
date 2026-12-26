// GXV_EVEN30_FLOOR (frame_pace.h PresentSync::SetFloor): at an even 30 a picture later than the largest latency used to go up the moment it was ready. The real PresentSync in a small closed
// pipeline: a game thread that makes one picture every two turns, a front end, a GPU, and a display callback that holds a picture until its vblank, with room for two pictures between
// neighbours (the display queue's size): a held picture makes the ones before it wait, as on the console. A MODEL: it says whether the floor evens the holds and what it costs, not what a console measures.
//   g++ -std=c++17 -O1 -Iplatform/include tests/even30_floor_test.cpp -o /tmp/even30_floor && /tmp/even30_floor
#include "port/frame_pace.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
using port::pace::PresentSync;
static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)
static const double P = 16683.35;   // us
struct Res { unsigned n = 0, h[5] = {}; double fps = 0, lat = 0; unsigned uneven() const { return n - h[2]; } };
// gameMs: the drawn and the undrawn turn together; feMs, gpuMs: a picture's; jitter: +- ms on each. floorV: 1 or 2.
static Res Run(double gameMs, double feMs, double gpuMs, double jitter, unsigned floorV, bool even30 = true) {
    PresentSync sync; sync.Configure(true, 1, 5, 5, 4);
    PresentSync::Latency24 l; l.on = true; l.catchUp = true; l.regretPics = 1200; l.probeMax = 14400; l.calmBase = 450; sync.ConfigureLatency24(l); sync.SetExternalDrop(true);
    uint32_t seed = 77; auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return 2.0 * ((seed >> 8) / 16777216.0) - 1.0; };
    const unsigned N = 1800; const double turns = even30 ? 2 : 1;
    std::vector<double> g(N), f(N), u(N), c(N);   // each stage: when it let go of picture i
    Res r; uint32_t last = 0; double first = 0, end = 0;
    for (unsigned i = 0; i < N; ++i) {
        auto at = [&](const std::vector<double>& v, int k) { return k >= 0 ? v[static_cast<size_t>(k)] : 0.0; };
        const int k = static_cast<int>(i);
        double t0 = std::max(at(g, k - 1), at(f, k - 3));                       // the game waits while the front end has two pictures waiting
        t0 = std::max(t0, i * turns * P);                                       // and never runs ahead of the clock
        g[i] = t0 + (gameMs + jitter * rnd()) * 1000;
        f[i] = std::max(std::max(g[i], at(f, k - 1)) + (feMs + jitter * rnd()) * 1000, at(u, k - 2));
        u[i] = std::max(std::max(f[i], at(u, k - 1)) + (gpuMs + jitter * rnd()) * 1000, at(c, k - 2));   // three display buffers
        const double enter = std::max(u[i], at(c, k - 1));
        const uint32_t earliest = 1000 + static_cast<uint32_t>(enter / P) + 1, stamp = 1000 + static_cast<uint32_t>(t0 / P);
        sync.SetFloor(even30 ? floorV : 1); sync.AllowDrop(false);
        const uint32_t target = sync.Target(earliest, true, static_cast<uint16_t>(stamp));
        sync.NoteBacklog(i && enter - at(c, k - 1) < 1200);
        c[i] = target != earliest ? (target - 1 - 1000) * P : enter + 50;
        sync.Shown(target, target != earliest);
        if (i > 300) { const uint32_t h = target - last; ++r.h[h < 4 ? h : 4]; ++r.n; r.lat += target - stamp; end = target; } else first = target;
        last = target;
    }
    r.lat /= r.n; r.fps = r.n / ((end - first) * P / 1e6);
    return r;
}
int main() {
    for (double game : {30.0, 32.5, 33.2, 33.7, 34.5}) for (double jit : {0.5, 2.0, 4.0}) {
        const Res a = Run(game, 22.4, 16.6, jit, 1), b = Run(game, 22.4, 16.6, jit, 2);
        std::printf("pair of turns %.1f ms +- %.1f: holds 1/2/3/4+ %4u/%4u/%4u/%u, %.2f fps, %.1f vblanks -> %4u/%4u/%4u/%u, %.2f fps, %.1f vblanks\n", game, jit, a.h[1], a.h[2], a.h[3], a.h[4], a.fps, a.lat, b.h[1], b.h[2], b.h[3], b.h[4], b.fps, b.lat);
        CHECK(b.h[1] == 0);                       // no picture for one refresh
        CHECK(b.fps > a.fps - 0.35);              // and the rate stays
        CHECK(b.uneven() <= a.uneven() + 5);
        CHECK(b.lat <= a.lat + 3.5);                // (worst at +- 4 ms on every stage: the backlog the queue holds)
    }
    {   // not at an even 30: SetFloor(1) is what it was
        const Res a = Run(15.0, 12, 14, 1.0, 1, false), b = Run(15.0, 12, 14, 1.0, 2, false);
        CHECK(a.h[1] == b.h[1] && a.h[2] == b.h[2] && a.fps == b.fps && a.h[1] > a.n * 9 / 10);
    }
    std::printf("%s\n", g_fail ? "FAILED" : "even30 floor: no single-refresh hold, the rate kept, 60 untouched");
    return g_fail ? 1 : 0;
}
