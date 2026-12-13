// Fixed-tick game speed under the two presentation policies. This is a model,
// not console data: the renderer supplies no additional back-pressure here.
#include "speed31_model.h"
#include <cassert>

int main() {
    for (bool quality : {false, true}) {
        for (double pair : {25., 30., 34., 36., 40., 44.}) {
            m31::Scn s;
            s.quality = quality;
            s.guard = true;
            s.steady = true;
            s.slipMax = 0;
            s.snap = true;
            s.N = 9.6;
            s.budgetMs = 20;
            s.pair = [=](double) { return pair; };
            s.leakPm = 5;
            s.graceMs = 3000;
            auto before = m31::Run(s);
            s.graceMs = 750;
            auto after = m31::Run(s);
            std::printf("%s %.0f ms pair: speed %.3f -> %.3f%%, pictures %.2f -> %.2f/s, worst 1s %.2f%%\n",
                        quality ? "Quality" : "Performance (30 cadence)", pair, before.speed, after.speed,
                        before.fps, after.fps, after.worst1s);
            // No cover transition: the entire schedule must remain identical.
            assert(before.hash == after.hash);
            s.loadAtS = 0;
            s.loadS = .3;
            s.seconds = 3.3;
            s.graceMs = 3000;
            before = m31::Run(s);
            s.graceMs = 750;
            after = m31::Run(s);
            const auto activeTurns = [](const m31::Res& a) {
                return static_cast<unsigned>(std::count_if(a.turnStart.begin(), a.turnStart.end(),
                    [](int64_t t) { return t >= 5 * m31::P + m31::Ms(300); }));
            };
            std::printf("post-load first 3s: turns %u -> %u, longest hold %u -> %u refreshes\n",
                        activeTurns(before), activeTurns(after), before.longestHold, after.longestHold);
            if (pair <= 30) assert(before.hash == after.hash);
            assert(after.turnStart.size() + 1 >= before.turnStart.size());
            if (!quality && pair >= 36) assert(activeTurns(after) > activeTurns(before));
        }
    }
    // An undrawn turn still advances one tick. No catch-up during a load or pause.
    using namespace port::pace;
    SpeedGuard guard;
    guard.Configure(MakeSpeedGuardConfigPm(true, 20, 100, 1, 750, 1));
    guard.BeginTurn(0, false, true);
    guard.BeginTurn(700000000, true, false);
    guard.BeginTurn(760000000, true, false);
    assert(guard.Window().turns == 0);
    guard.EndDecision(1);
    guard.BeginTurn(760000000 + SpeedGuard::kPeriodNs, true, false);
    assert(guard.Window().turns == 1 && guard.Window().speedPct() == 100.);
    guard.BeginTurn(1760000000, true, false);
    assert(guard.Window().turns == 1 && guard.Window().exclNs > 1000000000);
}
