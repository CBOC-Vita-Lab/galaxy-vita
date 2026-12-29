#pragma once
// When a loader stops asking for a file (GXV_DVD_GIVEUP_S, dvd.cpp DVDReadPrio; tests/load_giveup.cpp).
//
// The loaders of the original (FileRipper, JKRDvdRipper, JKRDvdAramRipper) ask again at every picture until the read succeeds: a disc that is put back
// ends the wait. On a memory card a file can be gone for good (deleted after its size was noted) or lie in a damaged place: the game then stood still
// for ever and log.txt did not say why. Two ways out, both far beyond any hiccup of a card:
//   the card answers ten times, half a second apart, that there is no such file;
//   the reads of one file have failed for `limit` in all. A step counts for at most 5 s (a console that slept in between), and a resume starts anew.
#include <stdint.h>

namespace port::loadgiveup {

enum class Next { Ask, Look, Stop };  // ask again; look whether the file is there (then call Looked); stop
constexpr unsigned kLookEvery = 30;   // failed reads (one per picture)
constexpr unsigned kGoneTimes = 10;
constexpr int64_t kLongestStepNs = 5000000000ll;

struct Watch {
    uint32_t entry = ~0u;
    unsigned tries = 0, gone = 0;
    int64_t lastNs = 0, spentNs = 0;

    void Start(uint32_t e, int64_t now) { *this = Watch{}; entry = e; lastNs = now; }
    // One more failed read of `entry`.
    Next Failed(int64_t now, int64_t limitNs) {
        const int64_t step = now - lastNs;
        spentNs += step < 0 ? 0 : step > kLongestStepNs ? kLongestStepNs : step;
        lastNs = now;
        if (spentNs >= limitNs) return Next::Stop;
        return ++tries % kLookEvery == 0 ? Next::Look : Next::Ask;
    }
    // True: gone for good.
    bool Looked(bool there) { gone = there ? 0 : gone + 1; return gone >= kGoneTimes; }
};

// A few loader threads can wait at the same time. nullptr is never returned: the one that has waited longest without a word makes room.
template <int N> struct Watches {
    Watch at[N];
    Watch* Find(uint32_t entry) { for (Watch& w : at) if (w.entry == entry) return &w; return nullptr; }
    Watch& Take() { Watch* w = &at[0]; for (Watch& o : at) { if (o.entry == ~0u) return o; if (o.lastNs < w->lastNs) w = &o; } return *w; }
};

}  // namespace port::loadgiveup
