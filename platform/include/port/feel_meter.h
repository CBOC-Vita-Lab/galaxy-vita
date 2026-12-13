#pragma once
// feel312 (GXV_FEEL_LOG, default 1 in logging builds; log only): frame-time CONSISTENCY, which the averages ("shown 57 fps") cannot show.
// One "feel:" line per 5 s of pictures, from the vblank every picture was put on (the display callback knows it), for pictures in play only:
//   interval      the display interval of a picture (the vblanks the picture before it stayed up, x 16.683 ms): median, p95, p99 and worst
//   missed        refreshes on which a new picture was due (the rhythm's target: 1 vblank at 60, 2 at an even 30) and none came, and the longest
//                 run of them in a row (a hold of 5 vblanks at a 1-vblank target is a run of 4)
//   below 55      the time spent in half-second slices whose picture rate was under 55 a second (under 27.5 at a 2-vblank target: 11/12 of the target)
//   hitches       holds of target + 3 vblanks or more (67 ms at 60, 83 ms at 30), and the RECOVERY of each episode: the time from the hitch picture
//                 to the start of the first half second (30 vblanks) without a late picture. A second hitch before that belongs to the same episode.
//   hist          the holds themselves ("1:285 2:5 6:1"), so that a tool can add windows up and take a stage's percentiles exactly (tools/tourstat.py)
// Pure and integer (one histogram increment and a few adds a picture; no clock read, no sort): the display callback's thread has a 4 KiB stack.
// One writer (that thread). tests/feel_meter_test.cpp.
#include <cstdint>
#include <stdio.h>  // (unqualified snprintf: game units map it to port_snprintf)

namespace port::pace {

class FeelMeter {
public:
    static constexpr unsigned kBins = 24;          // holds 1..23 vblanks, 24 = that or more (400 ms)
    static constexpr unsigned kGap = 120;          // a hold over this (2 s) is a load or a pause, not a hitch: it breaks the sequence
    static constexpr unsigned kHitchExtra = 3;     // a hitch: target + this many vblanks or more
    static constexpr unsigned kClean = 30;         // recovered: this many vblanks in a row without a late picture
    static constexpr unsigned kSlice = 30;         // the "below 55" slices, vblanks
    struct Window {
        uint32_t pictures = 0, vblanks = 0, hist[kBins + 1] = {}, worst = 0;
        uint32_t missed = 0, missedRun = 0, slowVblanks = 0;
        uint32_t hitches = 0, recovered = 0, recoverSum = 0, recoverWorst = 0, recovering = 0;
        unsigned target = 1;
        // the hold (vblanks) that `permille` of the window's pictures were at or under
        unsigned Pct(unsigned permille) const {
            if (!pictures) return 0;
            const uint64_t need = (static_cast<uint64_t>(pictures) * permille + 999) / 1000;
            uint64_t seen = 0;
            for (unsigned h = 1; h <= kBins; ++h) {
                seen += hist[h];
                if (seen >= need) return h;
            }
            return kBins;
        }
    };
    // hold: vblanks since the picture before (0: unknown); target: the rhythm's own hold (1 or 2); inPlay: this picture and the one before were in play.
    void Picture(uint32_t hold, unsigned target, bool inPlay) {
        if (hold == 0 || hold > kGap || !inPlay) { Break(); return; }
        if (target < 1) target = 1;
        w_.target = target;
        ++w_.pictures;
        w_.vblanks += hold;
        ++w_.hist[hold < kBins ? hold : kBins];
        if (hold > w_.worst) w_.worst = hold;
        const uint32_t over = hold > target ? hold - target : 0;
        w_.missed += over;
        if (over > w_.missedRun) w_.missedRun = over;
        // the half-second slices
        slicePics_ += 1;
        sliceVbl_ += hold;
        if (sliceVbl_ >= kSlice) {
            if (static_cast<uint64_t>(slicePics_) * target * 12u < static_cast<uint64_t>(sliceVbl_) * 11u) w_.slowVblanks += sliceVbl_;
            slicePics_ = sliceVbl_ = 0;
        }
        // hitches and their recovery
        const bool hitch = hold >= target + kHitchExtra;
        if (hitch) {
            ++w_.hitches;
            if (!recovering_) { recovering_ = true; sinceHitch_ = 0; }
            clean_ = 0;
        } else if (recovering_) {
            sinceHitch_ += hold;
            clean_ = over ? 0 : clean_ + hold;
            if (clean_ >= kClean) {
                const uint32_t r = sinceHitch_ - clean_;
                ++w_.recovered;
                w_.recoverSum += r;
                if (r > w_.recoverWorst) w_.recoverWorst = r;
                recovering_ = false;
            }
        }
    }
    // A load, a menu, a closed screen: the sequence starts again (an open episode is dropped: its recovery was not seen).
    void Break() { slicePics_ = sliceVbl_ = 0; recovering_ = false; clean_ = 0; sinceHitch_ = 0; }
    Window Take() {
        Window r = w_;
        r.recovering = recovering_ ? sinceHitch_ : 0;
        w_ = Window();
        return r;
    }
    static constexpr double kMs = 16.68335;
    // "feel: 4.9 s in play, target 1 vblank, 291 pictures: interval median 16.7 p95 16.7 p99 33.4 worst 100.1 ms; missed refreshes 9 (longest run 5); below 55 fps 500 ms; hitches 1, recovered 1 (mean 150 ms, worst 150 ms), recovering 0 ms; hist 1:285 2:5 6:1"
    static int Format(char* out, size_t n, const Window& w) {
        int len = snprintf(out, n,
            "feel: %.1f s in play, target %u vblank, %u pictures: interval median %.1f p95 %.1f p99 %.1f worst %.1f ms; missed refreshes %u (longest run %u); "
            "below %s fps %u ms; hitches %u, recovered %u (mean %u ms, worst %u ms), recovering %u ms; hist",
            w.vblanks * kMs / 1000.0, w.target, static_cast<unsigned>(w.pictures), w.Pct(500) * kMs, w.Pct(950) * kMs, w.Pct(990) * kMs, w.worst * kMs,
            static_cast<unsigned>(w.missed), static_cast<unsigned>(w.missedRun),   // (uint32_t is unsigned long on the console: %u wants unsigned)
            w.target >= 2 ? "27.5" : "55", static_cast<unsigned>(w.slowVblanks * kMs + 0.5), static_cast<unsigned>(w.hitches), static_cast<unsigned>(w.recovered),
            w.recovered ? static_cast<unsigned>(w.recoverSum * kMs / w.recovered + 0.5) : 0u, static_cast<unsigned>(w.recoverWorst * kMs + 0.5),
            static_cast<unsigned>(w.recovering * kMs + 0.5));
        if (len < 0) return len;
        for (unsigned h = 1; h <= kBins && static_cast<size_t>(len) + 16 < n; ++h)
            if (w.hist[h]) len += snprintf(out + len, n - len, " %u:%u", h, static_cast<unsigned>(w.hist[h]));
        return len;
    }

private:
    Window w_;
    uint32_t slicePics_ = 0, sliceVbl_ = 0, sinceHitch_ = 0, clean_ = 0;
    bool recovering_ = false;
};

}  // namespace port::pace
