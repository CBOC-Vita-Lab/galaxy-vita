// GXV_TURN_COST_LOG (port/turn_cost.h): each turn lands in its kind with its own work and wait; stalls and turns without an end are left out.
//   g++ -std=c++17 -Wall -Wextra -Iplatform/include tests/turn_cost_test.cpp -o /tmp/turn_cost && /tmp/turn_cost
#include "port/turn_cost.h"
#include <cstdio>
int main() {
    port::TurnCost c;
    int64_t t = 1000000000;
    char line[400] = "";
    int fail = 0, said = 0;
    // picture 18 + 2 ms, picture 20 + 1, undrawn 10 + 0; now and then a stall of 100 ms and a turn whose end is never noted.
    for (int i = 0; i < 400 && !said; ++i) {
        const int k = i % 3;
        c.Begin(t);
        said = c.Report(t, line, sizeof line);
        if (said) break;
        c.Decision(k != 2);
        const int64_t work = k == 0 ? 18000000 : k == 1 ? 20000000 : 10000000, wait = k == 0 ? 2000000 : k == 1 ? 1000000 : 0;
        if (i == 30) { c.Done(t + work); t += 100000000; continue; }
        if (i == 60) { t += work + wait; continue; }
        c.Done(t + work);
        t += work + wait;
        c.Done(t);   // (a second end of the same turn changes nothing)
    }
    std::printf("%s\n", line);
    double s = 0, a = 0, b = 0, u = 0, wa = 0, wb = 0, wu = 1; unsigned na = 0, nb = 0, nu = 0;
    const int got = std::sscanf(line, "turn-cost: %lf s: a turn's work: drawn after a drawn one %lf ms (%u), drawn after an undrawn one %lf ms (%u), undrawn %lf ms (%u); then waited for the retrace %lf / %lf / %lf ms",
                                &s, &a, &na, &b, &nb, &u, &nu, &wa, &wb, &wu);
    // (the first turn of all has no turn before it and counts as after a drawn one: 18 ms among the 20s)
    if (!said || got != 10 || a < 19.95 || a > 20.0 || b != 18.0 || u != 10.0 || wb != 2.0 || wa < 1.0 || wa > 1.05 || wu != 0.0 || na < 90 || nb < 90 || nu < 90) fail = 1;
    port::TurnCost d;   // every turn drawn: no line
    t = 1;
    for (int i = 0; i < 700; ++i) { d.Begin(t); if (d.Report(t, line, sizeof line)) fail = 1; d.Decision(true); d.Done(t + 9000000); t += 16683350; }
    std::printf("%s\n", fail ? "FAILED" : "ok");
    return fail;
}
