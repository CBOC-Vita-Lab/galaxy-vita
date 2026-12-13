#pragma once
#include <cstdint>

namespace vgx::split {
// Player-owned only. Batch signals, never queue data: normal publication,
// all drain/settlement barriers and the reader's ownership stay independent.
struct WakePlan {
    uint32_t previous = 0, tail = 0, cooldown = 0;
    uint32_t threshold(uint32_t jobs) const {
        if (!tail) return 16;
        if (jobs < 16 || jobs >= tail) return 8;
        return 32;
    }
    void finish(uint32_t jobs, int64_t drainNs) {
        if (drainNs > 750000) cooldown = 8;
        else if (cooldown) --cooldown;
        const uint32_t delta = jobs > previous ? jobs - previous : previous - jobs;
        tail = !cooldown && jobs >= 192 && delta <= jobs / 8 ? jobs - 48 : 0;
        previous = jobs;
    }
};
}
