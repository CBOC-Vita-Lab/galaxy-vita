// Guest RAM classification and write generations (see vgx_guestmem.cpp).
#pragma once
#include <atomic>
#include <cstdint>

namespace vgx {
constexpr uint64_t kNotGuest = ~0ull;
// Sum of the write-generation counters under [p, p+n); kNotGuest when the
// range is not (entirely) inside registered guest RAM.
uint64_t GuestWriteGeneration(const void* p, uint32_t n);
// GXV_FE_PREFETCH: a cache hint for the counters GuestWriteGeneration(p, n) will read (the first and the last); nothing else.
void GuestWriteGenerationPrefetch(const void* p, uint32_t n);
bool IsGuestRam(const void* p, uint32_t n);
bool HaveGuestRam(); // has the runtime registered its memory banks?
// Changes whenever any write notification arrives (to detect a write that
// raced with a decode). GuestWriteStarted() advances before per-page counters
// are incremented; GuestWriteEpoch() advances after.
uint64_t GuestWriteStarted();
uint64_t GuestWriteEpoch();
// Whether a write notification numbered [from, to) (epochs, as GuestWriteEpoch counts them) touched any of
// the byte ranges, or cannot be told apart from one that did (the log of recent notifications is short).
// A decode that ran while unrelated data was flushed is not "raced"; only a write over what it read is.
struct HostRange { const void* p; uint32_t n; };
// GXV_GEN_RELAX (default 1): the front end's per-call checks (state-list hits, retained and cached list hits) read the epoch and the generations
// without the acquire barrier GuestWriteEpoch / GuestWriteGeneration carry (a `dmb ish` on the console's ARMv7 after every load: 2 to 5 of them per
// call, each waiting until the front end's stream of stores has drained). The order the protocol needs is kept with ONE fence:
//   const uint64_t epoch = GuestWriteEpochFe();
//   if (entry.checkedEpoch != epoch) { GuestFenceAfterEpoch(); gens = GuestWriteGenerationFe(...); ... }
// (the epoch is read before the generations it vouches for: a write that completes between the two moves the epoch the entry records only
// past a generation read that already includes it, never the other way round); and, as before, an acquire fence between the generations and
// any read of guest bytes (the callers that read bytes after a generation that differs have one). A path that finds the epoch it recorded reads
// no counter and no guest byte after it. GXV_GEN_RELAX=0: the acquire loads as before.
uint64_t GuestWriteEpochRelaxed();
uint64_t GuestWriteGenerationRelaxed(const void* p, uint32_t n);
int GenRelaxInit(); // (reads GXV_GEN_RELAX once)
extern std::atomic<int32_t> g_genRelax;
inline bool GenRelax() {
    int32_t v = g_genRelax.load(std::memory_order_relaxed);
    if (__builtin_expect(v < 0, 0)) v = GenRelaxInit();
    return v != 0;
}
inline uint64_t GuestWriteEpochFe() { return GenRelax() ? GuestWriteEpochRelaxed() : GuestWriteEpoch(); }
inline void GuestFenceAfterEpoch() { if (GenRelax()) std::atomic_thread_fence(std::memory_order_acquire); }
inline uint64_t GuestWriteGenerationFe(const void* p, uint32_t n) { return GenRelax() ? GuestWriteGenerationRelaxed(p, n) : GuestWriteGeneration(p, n); }
bool GuestWritesTouch(uint64_t from, uint64_t to, const HostRange* ranges, int count);
}
