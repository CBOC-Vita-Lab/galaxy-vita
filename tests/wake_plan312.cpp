#include "vgx_wake_plan.h"
#include <cassert>
#include <cstdio>

int main() {
    vgx::split::WakePlan p;
    p.finish(400, 500000);
    assert(!p.tail);
    p.finish(402, 550000);
    assert(p.tail == 354);
    int calls = 0;
    for (unsigned jobs = 0, n = 0; jobs < 402; ++jobs) {
        if (++n >= p.threshold(jobs)) { ++calls; n = 0; }
    }
    assert(calls < 402 / 16 && p.threshold(401) == 8);
    std::printf("wake-plan: 402 uniform jobs: %d signals requested vs 25 fixed\n", calls);
    p.finish(398, 1000000);
    for (int i = 0; i < 8; ++i) {
        assert(p.threshold(100) == 16);
        p.finish(400, 100000);
    }
    assert(p.threshold(100) == 32);
    p.finish(600, 200000);
    assert(!p.tail);
    p.finish(160, 200000);
    p.finish(160, 200000);
    assert(!p.tail);
}
