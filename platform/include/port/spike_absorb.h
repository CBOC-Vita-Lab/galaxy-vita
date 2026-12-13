#pragma once
// GXV_SPIKE_ABSORB (pace312, default 0 = off, exactly as before; 1 = the credit and the display guard; 2 = the credit only. Inside: Config::level 2 = both, 1 = credit only): a front-end spike that costs no picture. Pure logic (no clock, no globals):
// tests/spike_absorb_test.cpp runs this code with the real PresentSync and the real LegacySkip.
//
// WHY. At plain 60 the front end ("vgx-player") is the slowest stage (15.2 ms against the 16.7 ms turn) and nothing is queued behind it: the back end (13.7 ms wall) and the GPU wait for it. Two things take a
// picture away when the front end has a spike (20 ms against 15 ms):
//   (a) the game thread's skip rule (port/perf.cpp FrameskipDecide, frame_pace.h LegacySkip) asks, at the start of a turn, how many pictures the back end has queued and not finished (port_vgx_backend_pending) and
//       leaves the turn's picture out at PETARI_PIPE_DEPTH (2). The job of the turn before last is normally finished 2 * 16.7 - (15.2 + 13.7) = 4.5 ms before that question; a front-end spike of more than that
//       leaves it still running, pending is 2, and the turn is left out for good: a missed refresh that no queue depth (GXV_INFLIGHT) can stop, because the rule's limit is its own (the allowance of
//       GXV_PENDING_HOLD25 is 0 below L 4);
//   (b) the display callback (PresentSync) holds a picture until its turn's vblank + L. L is brought down to where the pictures have a few ms of margin (GXV_LATENCY24, GXV_DRAIN33), so a picture that comes
//       later than that misses its vblank, and the one before it stays up for two refreshes.
// The picture of (a) would have been in time: the back end is faster than the turn (13.7 < 16.7) and drains an extra job in a turn or two, and the callback holds every picture to its slot whatever the
// queue held, so a second job in the back end's queue costs no latency as long as the picture still meets its slot.
//
// WHAT (level 1, the credit). The guard watches the pictures that go at 60 (one turn a picture) and finds the spikes:
//   spike   a picture that was ready more than spikeUs after the usual (an average of the turn-start-to-ready time of the pictures that were not spikes), or came after its slot (a late one), and that is not a
//           hitch (over hitchUs: a shader, a load: not this guard's); a late picture that only waited behind the callback before it is the chain's and not a new spike (censored);
//   armed   for holdUs (3 s) after the last spike;
//   credit  while armed, and while the last onTimeNeed (4) pictures all met their slot (a back end that really is behind makes a picture late and takes it away at once, as GXV_PENDING_HOLD25's does),
//           the skip rule's pending count is one less: a second picture in the back end's queue no longer leaves a turn out. The extra picture is drained by the back end in a turn or two; after holdUs
//           without a spike the credit is gone and everything is as before.
// WHAT (level 2, the display guard, costs up to a refresh of latency in stages with spikes): a spike that missed its slot, or met it by less than nearUs (8 ms) is at risk; raiseAt (2) of them among the last 32
//   raise L by ONE (PresentSync::SpikeRaise), at most maxExtra (1) above where the episode began; while armed a picture that came within nearUs of its vblank is no evidence for a lower L (NoteTight); and the
//   drain's given-up picture is held back while the extra refresh is kept. After holdUs the usual lowering and the drain take it back. The hold doubles (to 24 s) when the guard is back within 30 s of an episode.
// A stage with no spikes is never touched. Which turns are drawn is decided by the same rules as before (the credit moves one number in them); the turn count, the game's time, the even 60 / even 30 rules, the
// lockstep of a multiplayer session and the Quality mode (it has no PresentSync callback) are not read or written. Pictures that do not advance one turn (an even 30, a skipped turn before them, the second
// picture of a pair) are not observed at all.
#include <cstdint>
#include <cstdio>

namespace port {
namespace spike {

struct Config {
    bool on = false;
    int level = 1;                 // GXV_SPIKE_ABSORB: 1 the credit, 2 the credit and the display guard
    unsigned onTimeNeed = 4;       // pictures in a row that met their slot before the credit is given
    uint32_t spikeUs = 2500;       // GXV_SPIKE_US: later than the usual by this much = a spike
    uint32_t hitchUs = 12000;      // GXV_SPIKE_HITCH_US: later than the usual by more than this is a hitch, not a spike (it moves the usual instead)
    uint32_t nearUs = 8000;        // GXV_SPIKE_MARGIN_US: a spike that met its slot by less than this is at risk; while armed the same limit is the "tight" margin of the lowering evidence
    uint32_t holdUs = 3000000;     // GXV_SPIKE_HOLD_MS: armed this long after the last at-risk picture
    uint32_t holdMaxUs = 24000000; // (the longest the hold doubles to)
    uint32_t logUs = 5000000;      // the log line's period
    unsigned raiseAt = 2;          // GXV_SPIKE_RAISE: at-risk pictures among the last 32 that raise L by one
    unsigned maxExtra = 1;         // GXV_SPIKE_EXTRA: the most vblanks the guard keeps above where its episode began
    unsigned raiseGap = 90;        // pictures between two raises
};

// One stamped picture, between PresentSync::Target and Shown (the callback's facts; unknown ones as said).
struct Pic {
    uint64_t nowUs = 0;
    unsigned step = 0;        // the turns this picture advanced since the stamped picture before it (0: not known)
    bool second = false;      // the second picture of a GXV_HRW pair
    bool censored = false;    // it entered right after the previous callback returned: its readiness is only known to be no later
    bool late = false;        // natural > L (ready after its slot's vblank), not beyond the largest L
    bool overload = false;    // natural > the largest L (a hitch)
    int32_t readyUs = -1;     // from its turn's start to the callback's entry; < 0 not known
    int32_t marginUs = -1;    // from the entry to the vblank of its slot (the wait it will make included); < 0 not known
    int32_t toNextUs = -1;    // from the entry to the first vblank it can be shown on (the lowering rule's own margin, GXV_DRAIN33_MARGIN_US's); < 0 not known
    unsigned lat = 0;         // L now
    unsigned maxLat = 0;      // the largest L
};

struct Verdict {
    bool observed = false, spike = false, absorbed = false, missed = false, atRisk = false;
    bool raise = false;       // the caller makes PresentSync::SpikeRaise() after Shown
    bool tight = false;       // the caller gives PresentSync::NoteTight(true): this picture is no evidence for a lower L
};

struct Stats {
    uint32_t creditPics = 0, pendSum = 0, pend2 = 0, pendMax = 0;   // credit: pictures with it on; the back end's pending count at the flips (sum, those with 2 or more, the largest)
    uint32_t pictures = 0, observed = 0, seen = 0, absorbed = 0, missed = 0, atRisk = 0, hitches = 0, followers = 0, raises = 0, dropVetoes = 0, armedPics = 0, tightPics = 0;
    uint64_t extraSum = 0;
    unsigned extraMax = 0;
};

class Absorb {
public:
    void Configure(const Config& c) {
        c_ = c;
        if (c_.raiseAt < 1) c_.raiseAt = 1;
        if (c_.raiseAt > 32) c_.raiseAt = 32;
        if (c_.maxExtra < 1) c_.maxExtra = 1;
        if (c_.maxExtra > 3) c_.maxExtra = 3;
        if (c_.holdMaxUs < c_.holdUs) c_.holdMaxUs = c_.holdUs;
        Reset();
        stats_ = Stats();
    }
    void Reset() {
        haveUsual_ = false;
        usualUs_ = 0;
        bits_ = 0;
        onTime_ = 0;
        rhythm60_ = false;
        sinceRaise_ = 1000000u;
        armedUntil_ = 0;
        episode_ = false;
        lBase_ = 0;
        extra_ = 0;
        hold_ = c_.holdUs;
        lastEpisodeEndUs_ = 0;
        haveEnd_ = false;
        lastSpikeUs_ = 0;
    }
    bool On() const { return c_.on; }
    const Config& Cfg() const { return c_; }
    bool Armed(uint64_t nowUs) const { return nowUs < armedUntil_; }
    unsigned Extra() const { return extra_; }
    // GXV_DRAIN33: its drop is held back while an extra picture is deliberately kept (the caller counts it with NoteDropVeto when it does hold one back).
    bool HoldingExtra(uint64_t nowUs) const { return c_.on && c_.level >= 2 && episode_ && extra_ > 0 && Armed(nowUs); }
    // The skip rule's credit (pictures the pending count may hold on top of its limit): 1 while armed at the 60 rhythm with the last pictures on time, else 0.
    unsigned Allowance(uint64_t nowUs) const { return c_.on && rhythm60_ && Armed(nowUs) && onTime_ >= c_.onTimeNeed && pendRate_ < 0.25f ? 1u : 0u; }
    // The back end's pending count at a flip (for the line: how often the credit let a second picture in).
    void NotePending(unsigned n) { pendRate_ += ((n >= 2 ? 1.0f : 0.0f) - pendRate_) * (1.0f / 32.0f); stats_.pendSum += n; if (n >= 2) ++stats_.pend2; if (n > stats_.pendMax) stats_.pendMax = n; }
    void NoteDropVeto() { ++stats_.dropVetoes; }

    Verdict Observe(const Pic& p) {
        Verdict v;
        if (!c_.on) return v;
        ++stats_.pictures;
        // the episode: how far above where the guard began L now is
        if (episode_ && p.lat <= lBase_) {
            episode_ = false;
            lastEpisodeEndUs_ = p.nowUs;
            haveEnd_ = true;
        }
        extra_ = episode_ && p.lat > lBase_ ? p.lat - lBase_ : 0;
        if (Armed(p.nowUs)) ++stats_.armedPics;
        if (p.late || p.overload) onTime_ = 0;
        else if (onTime_ < 1000000u) ++onTime_;
        rhythm60_ = !p.second && p.step == 1;
        if (Allowance(p.nowUs)) ++stats_.creditPics;
        stats_.extraSum += extra_;
        if (extra_ > stats_.extraMax) stats_.extraMax = extra_;
        if (p.second || p.step != 1) return v;   // not a picture of the 60 rhythm
        v.observed = true;
        ++stats_.observed;
        if (sinceRaise_ < 1000000u) ++sinceRaise_;
        bits_ <<= 1;                             // (this picture's bit: set in Finish when it is at risk)
        bool spike = false, missed = false;
        if (p.overload) {                        // beyond every L: a hitch (a shader, a load, a wipe), not a spike
            ++stats_.hitches;
            return Finish(v, p, false);
        }
        if (p.late) {
            if (p.censored) {                    // behind the picture before it in the chain: that one was the spike
                ++stats_.followers;
                return Finish(v, p, false);
            }
            spike = missed = true;
        } else if (!p.censored && p.readyUs >= 0) {
            const double r = static_cast<double>(p.readyUs);
            if (!haveUsual_) {
                usualUs_ = r;
                haveUsual_ = true;
            } else {
                const double d = r - usualUs_;
                if (d > static_cast<double>(c_.hitchUs)) {
                    ++stats_.hitches;            // a level change or a hitch: the usual follows it quickly, it is not counted
                    usualUs_ += d / 4;
                    return Finish(v, p, false);
                }
                if (d > static_cast<double>(c_.spikeUs)) spike = true;   // (a spike does not move the usual)
                else usualUs_ += d / 16;
            }
        }
        v.spike = spike;
        if (spike) {
            ++stats_.seen;
            if (missed) { ++stats_.missed; v.missed = true; }
            else { ++stats_.absorbed; v.absorbed = true; }
        }
        const bool risky = missed || (spike && p.marginUs >= 0 && static_cast<uint32_t>(p.marginUs) < c_.nearUs);
        return Finish(v, p, risky, spike);
    }

    const Stats& GetStats() const { return stats_; }
    void ClearStats() { stats_ = Stats(); }
    unsigned LBase() const { return lBase_; }
    bool Episode() const { return episode_; }
    uint32_t HoldUs() const { return hold_; }

    // "spike-absorb: ..." (every logUs): what the guard saw and what it cost. `lat` L now; `turnToFlip` the mean vblanks from a turn to its flip over the window (PresentSync's own figure).
    static int FormatLine(char* out, unsigned cap, const Stats& s, const Config& c, double seconds, unsigned lat, double turnToFlip) {
        const double n = s.pictures ? static_cast<double>(s.pictures) : 1.0;
        const double extraL = static_cast<double>(s.extraSum) / n, queue = static_cast<double>(s.pend2) / n;
        return snprintf(out, cap,
                        "spike-absorb: GXV_SPIKE_ABSORB=%d, %.1f s: %u pictures, %u at 60 observed; spikes seen %u (ready %.1f ms or more after the usual, or late): absorbed %u (met their slot), missed %u, "
                        "hitches %u, behind a late one %u; credit on for %.0f %% of the pictures (a second picture in the back end's queue at %.1f %% of the flips, most %u); "
                        "level 2: at risk %u, L raised %u time(s), drain drops held back %u; extra latency %.2f pictures (L raised %.2f, queue %.2f); turn to flip %.2f vblanks, L %u",
                        (c.level >= 2 ? 1 : 2), seconds, s.pictures, s.observed, s.seen, c.spikeUs / 1000.0, s.absorbed, s.missed, s.hitches, s.followers, 100.0 * s.creditPics / n, 100.0 * s.pend2 / n, s.pendMax,
                        s.atRisk, s.raises, s.dropVetoes, extraL + queue, extraL, queue, turnToFlip, lat);
    }

private:
    Verdict Finish(Verdict v, const Pic& p, bool risky, bool spike = false) {
        if (risky) bits_ |= 1u;
        return Decide(v, p, risky, spike);
    }
    Verdict Decide(Verdict v, const Pic& p, bool risky, bool spike) {
        if (spike) {
            // armed by any spike, raised only by one that was at risk: while spikes keep coming (also the ones the extra refresh absorbs) L is not taken back
            // the hold doubles when the guard is back soon after an episode, and starts again after a long calm
            if (!Armed(p.nowUs)) {
                if (lastSpikeUs_ && p.nowUs - lastSpikeUs_ >= 60000000u) hold_ = c_.holdUs;
                else if (haveEnd_ && p.nowUs - lastEpisodeEndUs_ < 30000000u) hold_ = hold_ * 2 > c_.holdMaxUs ? c_.holdMaxUs : hold_ * 2;
            }
            armedUntil_ = p.nowUs + hold_;
            lastSpikeUs_ = p.nowUs;
        }
        if (c_.level < 2) return v;
        if (risky) {
            ++stats_.atRisk;
            v.atRisk = true;
            const unsigned recent = static_cast<unsigned>(__builtin_popcount(bits_));
            const bool room = !episode_ || (p.lat > lBase_ ? p.lat - lBase_ : 0u) < c_.maxExtra;
            if (recent >= c_.raiseAt && sinceRaise_ >= c_.raiseGap && p.lat < p.maxLat && room) {
                if (!episode_) {
                    episode_ = true;
                    lBase_ = p.lat;
                }
                v.raise = true;
                ++stats_.raises;
                bits_ = 0;
                sinceRaise_ = 0;
                extra_ = p.lat + 1 - lBase_;
                if (extra_ > stats_.extraMax) stats_.extraMax = extra_;
            }
        }
        // while armed, a picture that met its slot by less than the spikes' reach is no evidence for a lower L
        if (Armed(p.nowUs) && p.toNextUs >= 0 && static_cast<uint32_t>(p.toNextUs) < c_.nearUs) {
            v.tight = true;
            ++stats_.tightPics;
        }
        return v;
    }
    Config c_;
    Stats stats_;
    double usualUs_ = 0;
    bool haveUsual_ = false;
    uint32_t bits_ = 0;
    float pendRate_ = 0.0f;   // share of recent pictures with 2+ in the back end: over a quarter = the back end itself is behind, no credit
    uint32_t onTime_ = 0;
    bool rhythm60_ = false;
    uint32_t sinceRaise_ = 1000000u;
    uint64_t armedUntil_ = 0, lastEpisodeEndUs_ = 0, lastSpikeUs_ = 0;
    bool episode_ = false, haveEnd_ = false;
    unsigned lBase_ = 0, extra_ = 0;
    uint32_t hold_ = 3000000;
};

}  // namespace spike
}  // namespace port
