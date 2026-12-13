#pragma once
// sim312 (GXV_SIM_EXACT, default 0 = census only; port/perf.cpp): the simulation's clock against the display's, in whole refreshes.
//
// The rule the owner asked for: exactly 60 game turns a second of real time when the CPU can afford it, no speed-up beyond catching up a bounded
// backlog. What the game loop does: a turn that draws (or is left out with code 1) ends in the game's retrace wait, which takes ONE retrace message
// from a queue of one (JUTVideo: a retrace that finds the queue full is dropped); a turn left out because it is late (code 2) does not wait. So
//     turns = retrace messages taken + no-wait turns,   retraces = messages taken + messages dropped
// and the game runs at exactly 60 when every no-wait turn stands for one dropped retrace. The legacy rule (frame_pace.h LegacySkip) grants a no-wait
// turn when the turn starts half a refresh (8.34 ms) or more behind, whether or not a retrace was lost. A turn that starts 9-16 ms late has lost none:
// the next turns, if they are short, take the queued message at once and are back in phase by themselves with every picture drawn. The no-wait turn
// on top of that is a turn no refresh paid for: the game runs one turn ahead for good, and a picture was left out for it. Console, 3.1.2 tour, Comet
// Observatory: 303-305 turns in every 5.00 s window (101.0-101.6 % of real time) with 14-27 late skips in it.
//
// This class counts both sides (every turn, any mode; one subtraction a turn) and, for GXV_SIM_EXACT=1, gives the skip rule the exact test:
//     owed = retraces since the last sync - turns since the last sync        (whole refreshes the game is behind)
// owed >= 1: a retrace was dropped: one no-wait turn is due. owed == 0: on time or late by less than a refresh: draw. owed < 0: a no-wait turn was
// taken that no retrace paid for (the legacy rule, or the speed guard's extra turn): counted as a GAINED turn and the level is taken back to 0 (the
// game is in phase again one turn ahead: an event, not a state). The backlog is bounded: owed over `cap` (4, the legacy rule's 66.7 ms debt cap) is
// dropped, and what the legacy rule forgives (a stall over GXV_STALL_FORGIVE, the slip, the speed guard's ownership) is dropped here too.
// Not in a lockstep session (perf.cpp: the switch is ignored there) and not in Quality mode's fixed-30 controller (it does not use LegacySkip).
// Pure; tests/sim_clock_test.cpp runs it with LegacySkip on a model of the game loop and the retrace queue.
#include <cstdint>
#include <stdio.h>  // (unqualified snprintf: game units map it to port_snprintf)

namespace port::pace {

class SimClock {
public:
    enum Drop : int { kCap = 0, kStall = 1, kOwned = 2 };
    struct Window {
        uint32_t turns = 0, retraces = 0, gained = 0, owedMax = 0, dropped[3] = {}, lateTaken = 0, lateDenied = 0, catchUp = 0, resyncs = 0;
        uint32_t Dropped() const { return dropped[0] + dropped[1] + dropped[2]; }
        // the slowest whole second of the window (60 refreshes, counted from the last sync): its turns, its longest turn-to-turn gap and its turns of over 20 ms.
        // One long gap and few long turns: a hitch. Many long turns: sustained overload. 0 turns: no whole second yet.
        uint32_t slowTurns = 0, slowGapUs = 0, slowLong = 0;
    };
    void Configure(int capTurns) { cap_ = capTurns < 1 ? 1 : (capTurns > 16 ? 16 : capTurns); }
    // The start of every turn. retrace: the display's retrace counter (VIGetRetraceCount). reset: a load, a scene change, a pause, a gap of 15 refreshes: nothing to catch up with.
    // Returns the whole refreshes owed (0..cap).
    // gapUs: the time since the turn before began (0: not known), for the slowest second's census only.
    int Begin(uint32_t retrace, bool reset, uint32_t gapUs = 0) {
        if (!have_ || reset) {
            have_ = true;
            base_ = retrace;
            turns_ = 0;
            last_ = retrace;
            if (reset) ++w_.resyncs;
            secAt_ = retrace; secTurns_ = secGapUs_ = secLong_ = 0;
        }
        if (retrace - secAt_ >= 60) {   // (a whole second of refreshes has passed: was it the slowest?)
            const uint32_t per60 = secTurns_ * 60u / (retrace - secAt_);
            // (fewest turns; of equals, the one with the longest turn)
            if (!w_.slowTurns || per60 < w_.slowTurns || (per60 == w_.slowTurns && secGapUs_ > w_.slowGapUs)) { w_.slowTurns = per60 ? per60 : 1; w_.slowGapUs = secGapUs_; w_.slowLong = secLong_; }
            secAt_ = retrace; secTurns_ = secGapUs_ = secLong_ = 0;
        }
        ++secTurns_;
        if (gapUs > secGapUs_) secGapUs_ = gapUs;
        if (gapUs > 20000) ++secLong_;
        w_.retraces += retrace - last_;
        last_ = retrace;
        int owed = static_cast<int32_t>(retrace - base_) - static_cast<int32_t>(turns_);
        if (owed < 0) {   // (a turn no refresh paid for)
            w_.gained += static_cast<uint32_t>(-owed);
            base_ -= static_cast<uint32_t>(-owed);
            owed = 0;
        } else if (owed > cap_) {
            w_.dropped[kCap] += static_cast<uint32_t>(owed - cap_);
            base_ += static_cast<uint32_t>(owed - cap_);
            owed = cap_;
        }
        ++turns_;
        ++w_.turns;
        owed_ = owed;
        if (static_cast<uint32_t>(owed) > w_.owedMax) w_.owedMax = static_cast<uint32_t>(owed);
        return owed;
    }
    int Owed() const { return owed_; }
    // The legacy rule dropped its debt for this turn (why: kStall or kOwned): what is owed is dropped too.
    void Forgive(Drop why) {
        if (owed_ <= 0) return;
        w_.dropped[why] += static_cast<uint32_t>(owed_);
        base_ += static_cast<uint32_t>(owed_);
        owed_ = 0;
    }
    // The turn's decision, for the census. legacyBehind: the half-refresh rule would leave the turn out as late; noWait: the turn's final code is 2 (it takes no retrace).
    void Decision(bool legacyBehind, bool noWait) {
        if (legacyBehind) { if (owed_ >= 1) ++w_.lateTaken; else ++w_.lateDenied; }
        if (noWait && owed_ >= 1) ++w_.catchUp;
    }
    Window Take() { Window r = w_; w_ = Window(); return r; }
    static unsigned U(uint32_t v) { return static_cast<unsigned>(v); }   // (uint32_t is unsigned long on the console: %u wants unsigned)
    // "sim-exact: GXV_SIM_EXACT=0, 5.0 s: turns 303, retraces 300; ahead 3 turns ...": `acting` 0 = census (the legacy rule decides), 1 = the exact rule decides.
    static int Format(char* out, size_t n, const Window& w, int acting, double seconds) {
        return snprintf(out, n,
            "sim-exact: GXV_SIM_EXACT=%d, %.1f s: turns %u, retraces %u; ahead %u turns (no-wait turns no lost refresh paid for: game speed over 100 %%); owed at most %u refreshes; "
            "dropped %u turns of game time (over the cap %u, stall forgiven %u, left to the speed guard or the slip %u); half-refresh late skips: with a lost refresh %u, not taken %u "
            "(no refresh was lost%s); catch-up turns %u; resyncs %u; slowest second %u turns (longest turn %.1f ms, %u turns over 20 ms)",
            acting, seconds, U(w.turns), U(w.retraces), U(w.gained), U(w.owedMax), U(w.Dropped()), U(w.dropped[kCap]), U(w.dropped[kStall]), U(w.dropped[kOwned]), U(w.lateTaken),
            U(w.lateDenied), acting ? ": the turn drew" : "; census only: the legacy rule took them", U(w.catchUp), U(w.resyncs), U(w.slowTurns), w.slowGapUs / 1000.0, U(w.slowLong));
    }

private:
    Window w_;
    uint32_t base_ = 0, turns_ = 0, last_ = 0;
    uint32_t secAt_ = 0, secTurns_ = 0, secGapUs_ = 0, secLong_ = 0;
    int owed_ = 0, cap_ = 4;
    bool have_ = false;
};

}  // namespace port::pace
