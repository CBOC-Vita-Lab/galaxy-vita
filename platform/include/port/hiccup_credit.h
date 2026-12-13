#pragma once

#include <cstdint>

namespace port::hiccup {

constexpr uint32_t kGrantAfterUs = 25000;
constexpr uint32_t kCleanServiceUs = 20000;
constexpr unsigned kRecoveryFrames = 3;

// An adaptive limit can leave an existing slot idle. The explicitly
// selected latency cap and the size of the physical pool are hard limits.
constexpr bool CanBorrow(unsigned pending, unsigned adaptive, unsigned cap, unsigned pool, bool free) {
    return free && pending != 0 && pending == adaptive && pending < pool && (!cap || pending < cap);
}

struct Request {
    bool enabled = false;
    bool spareReady = false;
    bool settledPlay = false;
    bool atQueueLimit = false;
    bool rendererBusy = false;
    uint32_t rendererServiceUs = 0;
};

struct Stats {
    uint64_t eligible = 0;
    uint64_t granted = 0;
    uint32_t highWater = 0;
};

// One credit can cover one confirmed service-time spike. It cannot re-arm until
// the extra buffer is back and the queue has drained through clean frames.
class Credit {
public:
    bool TryGrant(const Request& r) {
        if (!r.enabled || !r.spareReady || !r.settledPlay || !r.atQueueLimit || !r.rendererBusy || r.rendererServiceUs < kGrantAfterUs) {
            if (!r.rendererBusy || !r.atQueueLimit || !r.settledPlay) candidateSeen_ = false;
            return false;
        }
        if (candidateSeen_) return false;
        candidateSeen_ = true;
        ++stats_.eligible;
        if (debt_) return false;
        debt_ = true;
        ++stats_.granted;
        return true;
    }

    void Completed(uint32_t serviceUs, uint32_t queued, uint32_t limit, bool spareInUse) {
        if (serviceUs <= kCleanServiceUs) {
            if (cleanFrames_ < kRecoveryFrames) ++cleanFrames_;
            candidateSeen_ = false;
        } else {
            cleanFrames_ = 0;
            candidateSeen_ = true;
        }
        if (debt_ && !spareInUse && queued <= limit && cleanFrames_ >= kRecoveryFrames) debt_ = false;
    }

    void ObserveQueue(uint32_t queued) {
        if (queued > stats_.highWater) stats_.highWater = queued;
    }

    bool HasDebt() const { return debt_; }
    const Stats& GetStats() const { return stats_; }

private:
    Stats stats_{};
    unsigned cleanFrames_ = 0;
    bool candidateSeen_ = false;
    bool debt_ = false;
};

} // namespace port::hiccup
