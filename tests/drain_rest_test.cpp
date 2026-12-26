// GXV_DRAIN33_REST (port/drain33.h): the display drain leaves a queue of one picture alone when it is back soon after it was drained. The real rule classes on the model of
// tests/pending_pay_model.cpp. A MODEL with made-up costs: it shows what the rules do, not how often a console gets there.
//   g++ -std=c++17 -O2 -Wall -Wextra -Iplatform/include tests/drain_rest_test.cpp -o /tmp/drain_rest && /tmp/drain_rest
#define main pending_pay_main
#include "pending_pay_model.cpp"
#undef main
int main() {
    using port::drain33::Config; using port::drain33::Drain;
    {   // the rule by itself, 60 pictures a second, camera still; the queue is back 100 pictures after every drain
        auto run = [](unsigned rest, unsigned depth, unsigned back, unsigned pics, bool quiet) {
            Drain d; Config c; c.on = true; c.restPics = rest; d.Configure(c);
            unsigned drops = 0, since = 1000000;
            for (unsigned k = 1; k <= pics; ++k) { ++since; if (d.Allow(k * 16683ull, since >= back, 1, quiet, depth)) { d.Dropped(k * 16683ull); ++drops; since = 0; } }
            return drops;
        };
        CHECK(run(0, 1, 100, 36000, false) > 250);       // 10 minutes: before, one every 130 pictures
        CHECK(run(600, 1, 100, 36000, false) <= 9);      // rests of 600, 1200, 2400, 4800, 7200 ...
        CHECK(run(600, 2, 100, 36000, false) == run(0, 2, 100, 36000, false));   // two waiting: as before
        CHECK(run(600, 1, 100, 36000, true) == run(0, 1, 100, 36000, true));     // behind a cover: as before
        CHECK(run(600, 1, 2400, 36000, false) == run(0, 1, 2400, 36000, false)); // a queue every 40 s (a hitch now and then): every one drained
    }
    double sum[3][3] = {}; int n = 0;
    for (double hitch : {0.0, 40.0}) for (double g : {8.0, 11.4, 14.8}) for (double f : {8.0, 11.2, 14.4, 16.0}) for (double sp : {0.0, 0.01, 0.05}) for (int still : {0, 1}) {
        Scn s; s.seconds = 240; s.initL = 3; s.pay = true; s.game.ms = 10; s.gpu = {g, 0.8, 60, 0.8, sp, 8}; s.fe = {f, 0.2, 60, 0.2, sp / 2, 6}; s.still = still; s.seed = 1 + n; s.hitchEveryS = hitch; s.hitchMs = 60;
        Res r[3];
        for (int k = 0; k < 3; ++k) { s.drain = k > 0; s.rest = k == 2 ? 600 : 0; r[k] = Run(s); sum[k][0] += r[k].missed * 12; sum[k][1] += r[k].drops; sum[k][2] += r[k].padMs; }
        CHECK(r[2].missed <= r[1].missed + 0.05 && r[2].padMs <= r[1].padMs + 16.7);
        ++n;
    }
    const char* const name[3] = {"no drain", "drain", "drain, rest 600"};
    for (int k = 0; k < 3; ++k) std::printf("%-16s mean of %d runs: missed refreshes a minute %5.2f, pictures given up a minute %5.2f, pad to flip %5.1f ms\n", name[k], n, sum[k][0] / n, sum[k][1] / n, sum[k][2] / n);
    {   Scn s; s.seconds = 600; s.initL = 3; s.pay = true; s.game.ms = 10; s.gpu = {9.7, 0.2, 60, 0.2, 0.01, 8}; s.fe = {14.4, 0.2, 60, 0.2, 0.005, 6}; s.still = 1; Res r[3];
        for (int k = 0; k < 3; ++k) { s.drain = k > 0; s.rest = k == 2 ? 600 : 0; r[k] = Run(s);
            std::printf("the case in drain33.h, 10 minutes, %-16s missed a minute %5.1f, given up %5.1f, pad to flip %5.1f ms\n", name[k], r[k].missed * 12, r[k].drops, r[k].padMs); }
        CHECK(r[1].missed * 12 > 10 && r[2].missed * 12 < 2); }
    std::printf("%s\n", g_fail ? "FAILED" : "ok: drain_rest_test");
    return g_fail != 0;
}
