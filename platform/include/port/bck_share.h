// GXV_BCK_SHARE (anim312; default 0 in the engine, 1 in the 3.1.2 candidate bundle, 2 = verify): joint transforms of a key animation (BCK,
// J3DAnmTransformKey::calcTransform) shared between models within one turn.
//
// calcTransform(frame, joint) is a pure function of the animation's immutable tables, the frame (bit pattern) and the joint number.
// Models that play the same animation at the same frame (coins, star bits, flowers, a swarm started together) evaluate the same
// (animation, frame bits, joint) again and again; each evaluation is nine channel searches plus Hermite interpolations. A small direct-
// mapped table, valid for one game turn only (the epoch advances at the turn's start, so a freed and reused animation object can never
// be answered from an earlier turn), hands the second and later evaluations the first one's three fields.
//
// Exact: the table holds the function's own output for exactly its inputs; a hit copies it. The padding word of J3DTransformInfo is
// never written (the original does not write it either). Game thread only (port_on_frame_thread): the par-anim worker's walk calls
// calcTransform too and always computes. Lockstep is not involved (no game state is read or written).
//
// Cost guard: a lookup costs a hash and one cache line, a hit saves the evaluation. A window of kWindow lookups with fewer than
// 1 hit in 10 pauses the table for kPause turns (the evaluation runs as before), then probes again.
//
//   GXV_BCK_SHARE=0|1|2   (2: every hit is also computed the original way and compared; the original's answer is used; the "bck-share:" line
//                          counts mismatches, which must be 0)
//
// Memory: 512 entries x 48 bytes = 24 KiB of static storage.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "port/hot_knob.h"

namespace port::bckshare {

struct Xf {  // the three fields calcTransform writes (J3DTransformInfo without its pad word)
    float sx, sy, sz;
    int16_t rx, ry, rz;
    int16_t pad;
    float tx, ty, tz;
};
static_assert(sizeof(Xf) == 32, "Xf");

struct Entry {
    const void* anm;
    uint32_t frame;
    uint32_t epoch;
    uint16_t joint;
    uint16_t pad;
    Xf x;
};

constexpr unsigned kEntries = 512;  // a power of two
constexpr uint32_t kWindow = 2048;  // lookups judged together
constexpr uint32_t kMinHitsPer10 = 1;
constexpr uint32_t kPause = 300;  // turns

struct Table {
    Entry e[kEntries];
    uint32_t epoch = 1;
    uint32_t pause = 0;            // turns left with the table off
    uint32_t winLookups = 0, winHits = 0;
    uint64_t stores0 = 0;
    uint64_t lookups = 0, hits = 0, stores = 0, checked = 0, bad = 0, pauses = 0, paused = 0;  // since the start
    uint64_t windowLookups = 0, windowHits = 0;                                                // since the last line
};

// One table, constant-initialised (no guard byte, no barrier): only the game thread touches it.
inline Table gTable{};

inline uint32_t Slot(const void* anm, uint32_t fb, uint32_t joint) {
    uint32_t h = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(anm)) * 0x9E3779B1u;
    h = (h ^ fb) * 0x85EBCA77u;
    h = (h ^ joint) * 0xC2B2AE3Du;
    return h >> 23;  // 9 bits = kEntries
}
static_assert(kEntries == 512, "Slot shifts by 32 - 9");

// GXV_BCK_SHARE: 0 (unset), 1, 2 (read once, without a barrier: port/hot_knob.h).
inline int Mode() {
    return PORT_HOT_KNOB(int, [] { const char* e = std::getenv("GXV_BCK_SHARE"); return e && *e ? (std::atoi(e) == 2 ? 2 : std::atoi(e) == 1 ? 1 : 0) : 0; }());
}

inline bool Active(const Table& t) { return t.pause == 0; }

// The turn's start: the epoch moves on (nothing from an earlier turn is answered), a pause runs down, a full window is judged.
inline void TurnBegin(Table& t) {
    ++t.epoch;
    if (t.epoch == 0) {  // (wrapped: clear, as at the start)
        std::memset(t.e, 0, sizeof t.e);
        t.epoch = 1;
    }
    if (t.pause) {
        --t.pause;
        ++t.paused;
        return;
    }
    if (t.winLookups >= kWindow) {
        if (t.winHits * 10u < t.winLookups * kMinHitsPer10) {
            t.pause = kPause;
            ++t.pauses;
        }
        t.winLookups = t.winHits = 0;
    }
}

inline void ToXf(Xf* o, float sx, float sy, float sz, int16_t rx, int16_t ry, int16_t rz, float tx, float ty, float tz) {
    o->sx = sx; o->sy = sy; o->sz = sz;
    o->rx = rx; o->ry = ry; o->rz = rz;
    o->pad = 0;
    o->tx = tx; o->ty = ty; o->tz = tz;
}

inline bool Same(const Xf& a, const Xf& b) {
    return std::memcmp(&a.sx, &b.sx, 12) == 0 && a.rx == b.rx && a.ry == b.ry && a.rz == b.rz && std::memcmp(&a.tx, &b.tx, 12) == 0;
}

// Answers from the table (1: *out filled, nothing to compute) or leaves the slot for Store (0). mode 2 never answers: it only counts
// the would-be hits and hands them to Check.
inline int Lookup(Table& t, const void* anm, uint32_t fb, uint32_t joint, Xf* out, int mode, Entry** slot, bool* wouldHit) {
    ++t.lookups;
    ++t.winLookups;
    ++t.windowLookups;
    Entry& s = t.e[Slot(anm, fb, joint)];
    *slot = &s;
    *wouldHit = false;
    if (s.epoch == t.epoch && s.anm == anm && s.frame == fb && s.joint == joint) {
        ++t.hits;
        ++t.winHits;
        ++t.windowHits;
        if (mode == 2) {
            *wouldHit = true;
            return 0;
        }
        *out = s.x;
        return 1;
    }
    return 0;
}

inline void Store(Table& t, Entry* s, const void* anm, uint32_t fb, uint32_t joint, const Xf& x) {
    s->anm = anm;
    s->frame = fb;
    s->joint = static_cast<uint16_t>(joint);
    s->epoch = t.epoch;
    s->x = x;
    ++t.stores;
}

// mode 2: the original's answer for a slot that would have hit, compared with the table's.
inline void Check(Table& t, const Entry& s, const Xf& computed) {
    ++t.checked;
    if (!Same(s.x, computed)) ++t.bad;
}

}  // namespace port::bckshare
