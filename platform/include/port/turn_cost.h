#pragma once
// GXV_TURN_COST_LOG (default 1, log only): what a game turn costs, by kind, every 5 s. The logs give the game thread's time of DRAWN turns only; at Honeyhive the pictures shown hang on the
// undrawn ones as much (60 game turns a second must fit whatever is shown: each undrawn turn buys back a refresh less its own length). Kinds: a picture after a picture, a picture after an
// undrawn turn, an undrawn turn. `work` runs from the turn's start to its end before the retrace wait (it includes a wait for the front end); `after` is the rest to the next turn's start: the
// retrace wait. Gaps over 80 ms (a load, a stall) are left out. No rule reads any of it. Pure: tests/turn_cost_test.cpp.
#include <cstddef>
#include <cstdint>
#include <stdio.h>  // (unqualified snprintf: game units map it to port_snprintf)

namespace port {

class TurnCost {
public:
    enum Kind : int { kDrawnAfterDrawn = 0, kDrawnAfterUndrawn = 1, kUndrawn = 2, kKinds = 3 };
    // The start of every turn, before its decision.
    void Begin(int64_t nowNs) {
        if (open_ && doneNs_ >= startNs_ && doneNs_ <= nowNs && nowNs - startNs_ <= 80000000) {
            const int k = !drawn_ ? kUndrawn : prevDrawn_ ? kDrawnAfterDrawn : kDrawnAfterUndrawn;
            ++n_[k];
            work_[k] += doneNs_ - startNs_;
            after_[k] += nowNs - doneNs_;
        }
        if (open_) prevDrawn_ = drawn_;
        startNs_ = nowNs;
        doneNs_ = -1;
        open_ = false;
        if (!winNs_) winNs_ = nowNs;
    }
    void Decision(bool drawn) { drawn_ = drawn; open_ = true; }
    void Done(int64_t nowNs) { if (open_ && doneNs_ < 0) doneNs_ = nowNs; }
    // Every 5 s: the line, and the window starts again. False: nothing to say (also a window without undrawn turns: `drawn` is in the governor's line then).
    bool Report(int64_t nowNs, char* out, size_t cap) {
        if (nowNs - winNs_ < 5000000000ll) return false;
        const bool say = n_[kUndrawn] >= 5;
        if (say)
            snprintf(out, cap, "turn-cost: %.1f s: a turn's work: drawn after a drawn one %.2f ms (%u), drawn after an undrawn one %.2f ms (%u), undrawn %.2f ms (%u); then waited for the retrace %.2f / %.2f / %.2f ms",
                     (nowNs - winNs_) / 1e9, Ms(work_, 0), n_[0], Ms(work_, 1), n_[1], Ms(work_, 2), n_[2], Ms(after_, 0), Ms(after_, 1), Ms(after_, 2));
        for (int k = 0; k < kKinds; ++k) { n_[k] = 0; work_[k] = after_[k] = 0; }
        winNs_ = nowNs;
        return say;
    }

private:
    double Ms(const int64_t* v, int k) const { return n_[k] ? static_cast<double>(v[k]) / 1e6 / n_[k] : 0.0; }
    unsigned n_[kKinds] = {};
    int64_t work_[kKinds] = {}, after_[kKinds] = {};
    int64_t startNs_ = 0, doneNs_ = -1, winNs_ = 0;
    bool open_ = false, drawn_ = true, prevDrawn_ = true;
};

}  // namespace port
