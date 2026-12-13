// envcache (GXV_ENVCACHE, default 0): getenv answered from a small table while the environment has not changed.
//
// The console's newlib getenv walks the whole environ array with strncmp (several hundred names after entry.cpp's setenv defaults) and takes the
// environment lock (vita/vgx-game/entry.cpp __env_lock: a compare-and-swap on the thread's TLS word). A profile of Beach Bowl (40 s) put 2.7 % of the
// game thread into _findenv_r + strncmp and ~2 % of the front end and of the render thread into strncmp: something asks for a switch per frame, per
// draw or per object instead of once. There are ~900 getenv call sites; most keep their answer in a PORT_HOT_KNOB / VGX_KNOB / function-local static,
// the rest cannot be found without a census. This file makes EVERY getenv cheap and exact, so it does not matter which ones they are.
//
// What is cached is the POINTER the C library's getenv returned (or "not set"), not a copy of the text. That is exactly what the library hands out
// today: newlib's _setenv_r overwrites a value in place when the new one is not longer and otherwise puts a new string in the slot WITHOUT freeing the
// old one; unsetenv shifts the array of pointers and frees nothing. So a returned pointer stays readable for the life of the process and keeps showing
// whatever the library's string says, as it does now. A table hit is therefore the same pointer (same bytes, same in-place update) the walk would find
// while the structure of the environment is unchanged.
//
// The structure changes only through setenv / unsetenv / putenv. Those are wrapped (vita/vgx-game/env_wrap.cpp, -Wl,--wrap=...) and each
// bumps g_envGeneration AFTER the library call returned. A table entry carries the generation read BEFORE its getenv ran, and is served only while
// the generation is still that number:
//   - an entry fetched before a change is tagged with an older generation than the one the change leaves behind: never served;
//   - an entry fetched while a change was in flight (after the library call, before the bump) is tagged old too: never served;
//   - once setenv has returned, the generation has moved, so the next getenv of ANY name asks the library: a change is seen at once;
//   - a getenv that overlaps a setenv may answer with the old value (it was the answer at some instant of the call), as the library's own would.
// Lock-free: a reader loads the generation, then does a seqlock read of ONE of two 64-byte slots (no store, no lock, no atomic read-modify-write);
// a miss asks the library and tries to publish the answer with one compare-and-swap on that slot's sequence word (a failed attempt is dropped).
//
// GXV_ENVCACHE=0 (default): __wrap_getenv is two relaxed loads, a compare and a tail call into the library. =1: the table.
// The switch is looked up with the library's getenv at the first call and again after every change of the environment (env.txt and the defaults are
// set one name at a time at start-up), never from the fast path. Names longer than 47 bytes are never cached.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace port {
namespace envcache {

// The environment's generation: starts at 1 (0 marks an empty table entry), +1 after every setenv / unsetenv / putenv has returned.
inline std::atomic<uint32_t> g_envGeneration{1};
inline uint32_t Generation() { return g_envGeneration.load(std::memory_order_acquire); }
// Call AFTER the change was made (the wrappers do; a host test that edits its own environment must too).
inline void NoteChange() { g_envGeneration.fetch_add(1, std::memory_order_acq_rel); }

constexpr uint32_t kSets = 128;       // two slots each
constexpr uint32_t kNameWords = 12;   // 48 bytes: names of up to 47 bytes and the NUL
constexpr uint32_t kMaxName = kNameWords * 4 - 1;

struct Slot {   // (all zero = empty; constant-initialised, so a getenv from another file's static initialiser meets a valid table)
    std::atomic<uint32_t> seq{0};     // odd: being written
    std::atomic<uint32_t> gen{0};     // the generation read before the library's getenv ran; 0 = empty
    std::atomic<uint32_t> hash{0};
    std::atomic<uintptr_t> value{0};  // the library's answer; 0 = not set
    std::atomic<uint32_t> name[kNameWords]{};
};
inline Slot g_slots[kSets * 2];

// ---- the switch ---------------------------------------------------------------------------------------------------------------------------
inline std::atomic<uint32_t> g_modeGen{0};   // the generation g_mode was read at (0: never)
inline std::atomic<int> g_mode{0};
template <class Real>
__attribute__((noinline)) bool ReadMode(uint32_t gen, Real real) {
    const char* e = real("GXV_ENVCACHE");
    const int m = e && *e && std::strtol(e, nullptr, 0) != 0 ? 1 : 0;
    g_mode.store(m, std::memory_order_relaxed);
    g_modeGen.store(gen, std::memory_order_release);
    return m != 0;
}
template <class Real>
inline bool Enabled(uint32_t gen, Real real) {
    if (__builtin_expect(g_modeGen.load(std::memory_order_acquire) == gen, 1)) return g_mode.load(std::memory_order_relaxed) != 0;
    return ReadMode(gen, real);
}

// ---- the table ----------------------------------------------------------------------------------------------------------------------------
// `real` is the library's getenv (a callable taking const char*, returning const char* / char*).
template <class Real>
inline const char* Lookup(const char* name, Real real) {
    if (__builtin_expect(name == nullptr, 0)) return real(name);
    const uint32_t gen = Generation();
    if (!Enabled(gen, real)) return real(name);
    uint32_t packed[kNameWords] = {};
    char* const bytes = reinterpret_cast<char*>(packed);
    uint32_t h = 2166136261u;   // FNV-1a
    uint32_t len = 0;
    for (;; ++len) {
        if (__builtin_expect(len > kMaxName, 0)) return real(name);   // too long to keep: always the library's
        const char c = name[len];
        if (!c) break;
        bytes[len] = c;
        h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    }
    const uint32_t words = (len + 4) / 4;   // the words that hold the name and its NUL; the rest of both are zero
    Slot* const way0 = &g_slots[(h % kSets) * 2];
    Slot* const way[2] = {way0, way0 + 1};
    for (int w = 0; w < 2; ++w) {
        Slot& s = *way[w];
        const uint32_t s1 = s.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) || s.gen.load(std::memory_order_relaxed) != gen || s.hash.load(std::memory_order_relaxed) != h) continue;
        bool same = true;
        for (uint32_t i = 0; i < words; ++i)
            if (s.name[i].load(std::memory_order_relaxed) != packed[i]) { same = false; break; }
        const uintptr_t v = s.value.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (same && s.seq.load(std::memory_order_relaxed) == s1) return reinterpret_cast<const char*>(v);
    }
    // A miss: ask the library, then keep the answer under the generation read BEFORE the call. Stale ways first, else the way the hash picks.
    const char* const r = real(name);
    Slot* victim = way[(h >> 16) & 1u];
    for (int w = 0; w < 2; ++w)
        if (way[w]->gen.load(std::memory_order_relaxed) != gen) { victim = way[w]; break; }
    uint32_t sq = victim->seq.load(std::memory_order_relaxed);
    if (!(sq & 1u) && victim->seq.compare_exchange_strong(sq, sq + 1u, std::memory_order_acquire, std::memory_order_relaxed)) {
        std::atomic_thread_fence(std::memory_order_release);   // (the odd sequence word is visible before any field changes)
        victim->gen.store(gen, std::memory_order_relaxed);
        victim->hash.store(h, std::memory_order_relaxed);
        victim->value.store(reinterpret_cast<uintptr_t>(r), std::memory_order_relaxed);
        for (uint32_t i = 0; i < kNameWords; ++i) victim->name[i].store(packed[i], std::memory_order_relaxed);
        victim->seq.store(sq + 2u, std::memory_order_release);
    }
    return r;
}

// How many table entries hold an answer of the current generation (the "envcache:" log line; not for hot paths).
inline uint32_t LiveEntries() {
    const uint32_t gen = Generation();
    uint32_t n = 0;
    for (const Slot& s : g_slots) n += s.gen.load(std::memory_order_relaxed) == gen ? 1u : 0u;
    return n;
}
// For host tests: forget everything (not thread-safe).
inline void ResetForTest() {
    for (Slot& s : g_slots) { s.seq.store(0, std::memory_order_relaxed); s.gen.store(0, std::memory_order_relaxed); s.hash.store(0, std::memory_order_relaxed); s.value.store(0, std::memory_order_relaxed); }
    g_modeGen.store(0, std::memory_order_relaxed);
    g_mode.store(0, std::memory_order_relaxed);
}

}  // namespace envcache
}  // namespace port
