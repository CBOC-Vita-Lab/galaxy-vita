// rgraph (3.1.2): the pure logic of the tile-aware frame plan. No GL, no SDK: tests/rgraph_test.cpp drives it; vgx_backend_gl.cpp (namespace rg) uses it.
//
// The Vita's GPU is tile-based: every GXM scene loads its colour and depth/stencil surfaces at its beginning and stores them at its end, whether or
// not anything needs them. The back end's depth plan (dplan, GXV_DEPTHPLAN) already lowers the EFB's depth load / store from the picture's events
// (read, write, whole overwrite, leave). What this file adds:
//   - ZClear (GXV_RG_ZCLEAR): the game's constant clears that the front end has PROVEN (GXV_CLEARQ's mark: a rectangle over the whole EFB inside a whole
//     scissor, depth ALWAYS + write, one constant depth, no discard) count as whole-depth overwrites in the plan wherever they are in the picture, not only
//     when a scene happens to begin with them. MR::clearZBuffer (the depth-only clear between the 3D and the 2D) is the case: a scene that an image
//     effect's capture begins before it no longer loads depth, and the scene before that capture no longer stores it.
//   - StSpan: the stencil plane shares the depth surface, so a dropped depth load / store drops the stencil too. The span of the picture's stencil
//     work is tracked on its own and any scene boundary inside it keeps its load / store.
//   - Plan / Tally: the liveness chain and the per-scene decision written once more, without the back end, for the census ("what would the picture
//     need with this rule") and for the host test, which checks it against a brute-force model of the console's depth memory.
//   - Sink (census only): a whole clear followed, with no depth event in between, by a capture could be made after the capture instead; counted, not done.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vgx {
namespace rgraph {

// The plan's depth events of a position (the same bits as dplan's: static_assert in the back end).
enum : uint8_t { kRead = 1, kWrite = 2, kFull = 4, kLeave = 8 };

// ---- the stencil's lifetime in a picture ----------------------------------------------------------------------------------------------------------
// Fed with every EFB draw that carries a stencil operation, in order. A boundary at position x (a scene's first position, or the position that
// ends it) is inside the span when stencil work was done before x and more comes at or after x: the stencil written before must survive it.
// Unknown beginnings and ends are taken as live: a picture whose first stencil draw is not a window's opening clear may use the stencil of the
// picture before (fromBefore), one whose last stencil draw is not the window's closing test may leave it for the next (toAfter).
struct StSpan {
    uint32_t first = UINT32_MAX, last = 0;
    bool any = false, fromBefore = false, toAfter = false;
    void Reset() { *this = StSpan{}; }
    // winBegin: the draw opens a window with a clear of the whole stencil (ST_ZERO | ST_WINBEGIN); closes: the window's fill test (ST_TEST).
    void Note(uint32_t pos, bool winBegin, bool closes) {
        if (!any) { any = true; first = pos; fromBefore = !winBegin; }
        last = pos;
        toAfter = !closes;
    }
    bool Crosses(uint32_t x) const { return any && (fromBefore || first < x) && (toAfter || x <= last); }
};

// ---- the plan (the same chain as PlanFrame's reverse pass) -----------------------------------------------------------------------------------------
struct Need { bool load = false, store = false; };

struct Plan {
    size_t positions = 0;
    std::vector<uint8_t> live;                                  // depth live at the position, before its own events (size positions + 1)
    std::vector<uint32_t> nextLeave, nextRead, nextWrite, nextFull;
    // ev: positions + 1 entries (the last one 0). tailLive: the next picture may read what this one leaves.
    void Build(const uint8_t* ev, size_t n, bool tailLive = true) {
        positions = n;
        const uint32_t none = static_cast<uint32_t>(n);
        live.assign(n + 1, 0);
        nextLeave.assign(n + 1, none); nextRead.assign(n + 1, none); nextWrite.assign(n + 1, none); nextFull.assign(n + 1, none);
        live[n] = tailLive ? 1 : 0;
        for (size_t p = n; p-- > 0;) {
            const uint8_t e = ev[p];
            const uint32_t here = static_cast<uint32_t>(p);
            live[p] = (e & kRead) ? 1 : ((e & kFull) ? 0 : live[p + 1]);
            nextLeave[p] = ((p + 1 < n && (ev[p + 1] & kLeave)) || p + 1 == n) ? here + 1 : nextLeave[p + 1];
            nextRead[p] = (e & kRead) ? here : nextRead[p + 1];
            nextWrite[p] = (e & kWrite) ? here : nextWrite[p + 1];
            nextFull[p] = (e & kFull) ? here : nextFull[p + 1];
        }
    }
    uint32_t End(size_t b) const { return nextLeave[b]; }
    // What an EFB scene that begins at b needs (vgx::s26::DecideDepth's rule): it stores when it changes the depth and a read comes after it before the
    // next whole overwrite; it loads when it reads before overwriting all of it, or when it stores without overwriting all of it.
    Need Scene(size_t b) const {
        Need n;
        if (b >= positions) return Need{true, true};
        const uint32_t e = nextLeave[b];
        const bool rd = nextRead[b] < e, wr = nextWrite[b] < e, fl = nextFull[b] < e;
        const bool readFirst = rd && (!fl || nextRead[b] < nextFull[b]);
        n.store = (wr || fl) && live[e] != 0;
        n.load = readFirst || (n.store && !fl);
        return n;
    }
    // The same with the stencil's span: a boundary inside it keeps what the default rule asks (the caller's `dflt`).
    Need SceneSt(size_t b, const StSpan& st, Need dflt = Need{true, true}) const {
        Need n = Scene(b);
        if (b < positions) {
            if (st.Crosses(static_cast<uint32_t>(b))) n.load = true;
            if (st.Crosses(nextLeave[b]) && !n.store) {
                n.store = true;
                // (a store the depth rule did not ask for stores the depth too: unless the scene overwrites all of it, the rest must have been loaded)
                if (nextFull[b] >= nextLeave[b]) n.load = true;
            }
        }
        return Need{dflt.load && n.load, dflt.store && n.store};
    }
};

// ---- the census: the EFB scenes the events imply and what they need ------------------------------------------------------------------------------
// The EFB's scenes as the positions give them: one begins at position 0 and after every position that leaves the EFB (the leaving command itself
// draws elsewhere; the EFB's next scene begins with the position after it, the copy's own clear at 2i+1 included).
struct Tally {
    uint32_t scenes = 0, loads = 0, stores = 0;
};
inline Tally Count(const uint8_t* ev, size_t n, bool tailLive, const StSpan* st = nullptr) {
    Plan p;
    p.Build(ev, n, tailLive);
    Tally t;
    size_t b = 0;
    while (b < n) {
        // (a position that leaves the EFB is not the EFB's: the scene begins after it)
        if (ev[b] & kLeave) { ++b; continue; }
        const Need need = st ? p.SceneSt(b, *st) : p.Scene(b);
        // a stretch with no depth event at all neither loads nor stores, and vitaGL begins a scene only when something is drawn: it is counted only
        // when something of it touches the depth, or it needs the surface
        const uint32_t e = p.nextLeave[b];
        const bool touches = p.nextRead[b] < e || p.nextWrite[b] < e || p.nextFull[b] < e;
        if (touches || need.load || need.store) {
            ++t.scenes;
            t.loads += need.load ? 1u : 0u;
            t.stores += need.store ? 1u : 0u;
        }
        b = e;
    }
    return t;
}

// ---- the sink (census only) ---------------------------------------------------------------------------------------------------------------------
// A whole overwrite at position f, then no depth event up to the first position L > f that leaves the EFB without reading the depth, then the EFB
// again: making the clear after L instead (at L + 1) is the same picture, the scene before L no longer stores and the scene after L no longer loads.
// Returns how many such places the events hold; `moved` (optional, positions + 1 entries) gets the events with the clears moved.
inline uint32_t SinkCount(const uint8_t* ev, size_t n, std::vector<uint8_t>* moved = nullptr) {
    if (moved) moved->assign(ev, ev + n + 1);
    uint32_t found = 0;
    for (size_t f = 0; f < n; ++f) {
        if (!(ev[f] & kFull) || (ev[f] & (kRead | kLeave))) continue;
        size_t L = f + 1;
        while (L < n && !(ev[L] & (kRead | kWrite | kFull | kLeave))) ++L;
        if (L >= n || !(ev[L] & kLeave) || (ev[L] & (kRead | kWrite | kFull))) continue;
        if (L + 1 >= n || (ev[L + 1] & (kLeave | kRead))) continue; // (the slot after it must be the EFB's, and free of a read)
        ++found;
        if (moved) {
            (*moved)[f] = static_cast<uint8_t>((*moved)[f] & ~(kFull | kWrite));
            (*moved)[L + 1] = static_cast<uint8_t>((*moved)[L + 1] | kFull | kWrite);
        }
    }
    return found;
}

} // namespace rgraph
} // namespace vgx
