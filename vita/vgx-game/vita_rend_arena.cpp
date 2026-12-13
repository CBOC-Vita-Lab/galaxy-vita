// Lock-free 3-owner segregated slab malloc arena for PS Vita:
//   * Owner 0: game thread   (4 MiB)
//   * Owner 1: player thread (2 MiB)
//   * Owner 2: render thread (2 MiB)
//
// Design invariants:
//   * Zero thread_local / __thread inside malloc/free paths (avoids emutls->calloc recursion).
//   * Contiguous 8 MiB slab carved from newlib's 96 MiB heap (~87.5 MiB left for large/non-owner
//     allocs) so IsArenaPtr() is a 2-instruction range check and every arena pointer falls inside
//     vitaGL's VGL_MEM_EXTERNAL / sceGxmMapMemory range.
//   * Owner check via 1-cycle CP15 TPIDRURO read (mrc p15, 0, rd, c13, c0, 3), with single-bind
//     atomic CAS + thread-ID verification and unregister-on-exit hook so TPIDRURO reuse cannot
//     alias two live threads onto one owner's non-atomic localFree lists.
//   * 8-byte Hdr with kMagic=0xA7E4 / kFreed=0xDEAD atomic halfword CAS double-free guard.
//   * Cross-thread frees push onto a lock-free MPSC remote Treiber stack drained on owner alloc().
//   * Belt-and-suspenders FILE* safety: wraps setvbuf + _free_r + _realloc_r and exports per-owner bypass push/pop.

#include "vita_rend_arena.h"

#ifdef __vita__
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#else
#include <unistd.h>
#endif

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

extern "C" void port_log_summary(const char* fmt, ...) __attribute__((weak));

extern "C" {
void* __real_malloc(size_t size);
void __real_free(void* ptr);
void* __real_realloc(void* ptr, size_t size);
void* __real_calloc(size_t nmemb, size_t size);
size_t __real_malloc_usable_size(void* ptr);
int __real_setvbuf(FILE* stream, char* buf, int mode, size_t size);
void __real__free_r(struct _reent* r, void* ptr);
void* __real__realloc_r(struct _reent* r, void* ptr, size_t size);
}

namespace {

constexpr uint32_t kNumOwners = 3u;
constexpr size_t kOwnerSlabBytes[kNumOwners] = {
    4u * 1024u * 1024u,
    2u * 1024u * 1024u,
    2u * 1024u * 1024u,
};
constexpr size_t kTotalSlabBytes = kOwnerSlabBytes[0] + kOwnerSlabBytes[1] + kOwnerSlabBytes[2];
// port_vita_rend_arena_init() carves 8 MiB inside newlib's 96 MiB memblock (already reserved at
// CRT init via _newlib_heap_size_user), so every arena pointer automatically falls within
// vitaGL's VGL_MEM_EXTERNAL range and sceGxmMapMemory mapping. Require >= 205 MiB free USER_RW
// before port_boot() allocates ~180 MiB so abnormally low RAM skips cleanly.
constexpr size_t kMinFreeUserBytes = 205u * 1024u * 1024u;
constexpr uint32_t kNumClasses = 28u;
constexpr uint16_t kMagic = 0xA7E4u;
constexpr uint16_t kFreed = 0xDEADu;
// mem312: a block of the 16-byte-aligned kind (port_host_alloc, the game's host `new`) has this bit in clsIdx and lives on its own free lists, so a
// block carved for 8-byte alignment is never handed out as 16-aligned.
constexpr uint8_t kAl16 = 0x80u;
// The largest class the 16-aligned kind serves: 16384 bytes (a std::vector's growth steps, strings, hash nodes, std::function state ...); bigger blocks are
// rare, live long and go to newlib as before.
constexpr uint32_t kMaxClass16 = 22u;

// 28 size classes (16..262144), all multiples of 8 for 8-byte aligned payloads.
constexpr size_t kClassSizes[kNumClasses] = {
    16u,     24u,     32u,     48u,     64u,
    96u,     128u,    160u,    192u,    256u,
    320u,    384u,    512u,    768u,    1024u,
    1536u,   2048u,   3072u,   4096u,   6144u,
    8192u,   12288u,  16384u,  32768u,  65536u,
    131072u, 196608u, 262144u,
};

struct alignas(8) Hdr {
    uint16_t magic;
    uint8_t ownerIdx;
    uint8_t clsIdx;
    uint32_t reqSize;
};
static_assert(sizeof(Hdr) == 8u, "Hdr must be 8 bytes to preserve 8-byte payload alignment");

struct alignas(64) OwnerArena {
    uintptr_t tp;
    int32_t tid;
    uintptr_t base;
    uintptr_t bump;
    uintptr_t limit;
    int32_t bypassDepth;
    // mem312 (owner thread writes, a logging thread may read): arena hits, 16-byte-aligned hits (host `new`), requests that found no room in the slab
    // and went to newlib, and the same for the 16-aligned kind.
    uint32_t nAlloc, nAlloc16, nMiss, nMiss16;
    Hdr* localFree[kNumClasses];
    Hdr* localFree16[kNumClasses];
    alignas(64) Hdr* remoteFree[kNumClasses];
    Hdr* remoteFree16[kNumClasses];
};

OwnerArena g_owners[kNumOwners] = {};
uintptr_t g_arenaBase = 0;
uintptr_t g_arenaSize = 0;
int g_active = 0;
int g_initDone = 0;
#ifdef __vita__
void* g_arenaRaw = nullptr;
#endif
int g_alloc16On = 0;  // mem312: GXV_HOSTNEW_ARENA (default 0): port_host_alloc's 16-aligned small blocks come from the slab
void* g_oomReserve = nullptr;
int g_oomLock = 0;

static inline uintptr_t ReadTp() noexcept {
#if defined(__vita__) || (defined(__arm__) && !defined(__thumb2_only__))
    uintptr_t tp = 0;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
    return tp;
#elif defined(__ARM_ARCH)
    uintptr_t tp = 0;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
    return tp;
#else
    return reinterpret_cast<uintptr_t>(&g_owners[0]);
#endif
}

static inline bool IsArenaPtr(const void* p) noexcept {
    const uintptr_t size = __atomic_load_n(&g_arenaSize, __ATOMIC_ACQUIRE);
    if (__builtin_expect(size == 0u, 0)) return false;
    const uintptr_t base = __atomic_load_n(&g_arenaBase, __ATOMIC_RELAXED);
    return (reinterpret_cast<uintptr_t>(p) - base) < size;
}

static inline int FindClass(size_t size) noexcept {
    if (size > kClassSizes[kNumClasses - 1u]) return -1;
    if (size <= 16u) return 0;
    uint32_t lo = 0u;
    uint32_t hi = kNumClasses - 1u;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) >> 1;
        if (kClassSizes[mid] >= size) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return static_cast<int>(lo);
}

static void RegisterOwner(uint32_t idx) noexcept {
    if (idx >= kNumOwners) return;
    const uintptr_t tp = ReadTp();
    if (tp == 0u) return;
#ifdef __vita__
    const int32_t tid = static_cast<int32_t>(sceKernelGetThreadId());
#else
    const int32_t tid = static_cast<int32_t>(idx + 1u);
#endif
    // Prevent a single thread from claiming two different owner slots.
    for (uint32_t i = 0u; i < kNumOwners; ++i) {
        if (i != idx && __atomic_load_n(&g_owners[i].tp, __ATOMIC_ACQUIRE) == tp) {
            return;
        }
    }
    // Single-bind CAS: idempotent for the owning thread, ignores any foreign thread once bound.
    uintptr_t expected = 0u;
    if (__atomic_compare_exchange_n(&g_owners[idx].tp, &expected, tp, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&g_owners[idx].tid, tid, __ATOMIC_RELEASE);
    }
}

static void UnregisterCurrentOwner() noexcept {
    const uintptr_t tp = ReadTp();
    if (tp == 0u) return;
#ifdef __vita__
    const int32_t tid = static_cast<int32_t>(sceKernelGetThreadId());
#else
    const int32_t tid = 0;
#endif
    for (uint32_t i = 0u; i < kNumOwners; ++i) {
        if (__atomic_load_n(&g_owners[i].tp, __ATOMIC_ACQUIRE) == tp) {
#ifdef __vita__
            if (__atomic_load_n(&g_owners[i].tid, __ATOMIC_ACQUIRE) != tid) continue;
#else
            (void)tid;
#endif
            g_owners[i].bypassDepth = 0;
            __atomic_store_n(&g_owners[i].tp, static_cast<uintptr_t>(0u), __ATOMIC_RELEASE);
            __atomic_store_n(&g_owners[i].tid, 0, __ATOMIC_RELEASE);
            return;
        }
    }
}

static int FindOwner(uintptr_t tp) noexcept {
    if (tp == 0u) return -1;
    for (uint32_t i = 0u; i < kNumOwners; ++i) {
        if (__atomic_load_n(&g_owners[i].tp, __ATOMIC_ACQUIRE) == tp) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

static inline Hdr* PopRemoteNext(Hdr* node) noexcept {
    return *reinterpret_cast<Hdr* const*>(node + 1);
}

static inline void SetRemoteNext(Hdr* node, Hdr* next) noexcept {
    *reinterpret_cast<Hdr**>(node + 1) = next;
}

static void* ArenaAlloc(int ownerIdx, int clsIdx, size_t reqSize) noexcept {
    OwnerArena& oa = g_owners[ownerIdx];
    Hdr* blk = oa.localFree[clsIdx];
    if (blk != nullptr) {
        oa.localFree[clsIdx] = PopRemoteNext(blk);
    } else {
        Hdr* remote = __atomic_exchange_n(&oa.remoteFree[clsIdx], nullptr, __ATOMIC_ACQUIRE);
        if (remote != nullptr) {
            blk = remote;
            Hdr* tail = PopRemoteNext(remote);
            while (tail != nullptr) {
                Hdr* nxt = PopRemoteNext(tail);
                SetRemoteNext(tail, oa.localFree[clsIdx]);
                oa.localFree[clsIdx] = tail;
                tail = nxt;
            }
        } else {
            const size_t stride = sizeof(Hdr) + kClassSizes[clsIdx];
            if (oa.bump + stride > oa.limit) {
                // Scan higher classes up to 4x stride and split one block before falling back to __real_malloc.
                Hdr* big = nullptr;
                uint32_t dCls = 0u;
                const size_t maxStride = stride * 4u;
                for (uint32_t d = static_cast<uint32_t>(clsIdx) + 1u; d < kNumClasses; ++d) {
                    const size_t dStride = sizeof(Hdr) + kClassSizes[d];
                    if (dStride > maxStride) break;
                    if (oa.localFree[d] != nullptr) {
                        big = oa.localFree[d];
                        oa.localFree[d] = PopRemoteNext(big);
                        dCls = d;
                        break;
                    }
                    if (__atomic_load_n(&oa.remoteFree[d], __ATOMIC_RELAXED) != nullptr) {
                        Hdr* remote = __atomic_exchange_n(&oa.remoteFree[d], nullptr, __ATOMIC_ACQUIRE);
                        if (remote != nullptr) {
                            big = remote;
                            Hdr* tail = PopRemoteNext(remote);
                            while (tail != nullptr) {
                                Hdr* nxt = PopRemoteNext(tail);
                                SetRemoteNext(tail, oa.localFree[d]);
                                oa.localFree[d] = tail;
                                tail = nxt;
                            }
                            dCls = d;
                            break;
                        }
                    }
                }
                if (big == nullptr) return nullptr;
                const size_t dStride = sizeof(Hdr) + kClassSizes[dCls];
                const size_t pieces = dStride / stride;
                if (pieces <= 1u) {
                    // Cannot split into >= 2 pieces; keep class dCls so no slab bytes are lost.
                    big->ownerIdx = static_cast<uint8_t>(ownerIdx);
                    big->clsIdx = static_cast<uint8_t>(dCls);
                    big->reqSize = static_cast<uint32_t>(reqSize);
                    __atomic_store_n(&big->magic, kMagic, __ATOMIC_RELEASE);
                    return static_cast<void*>(big + 1);
                }
                uint8_t* const q = reinterpret_cast<uint8_t*>(big);
                blk = big;
                for (size_t i = 1u; i < pieces; ++i) {
                    Hdr* rem = reinterpret_cast<Hdr*>(q + i * stride);
                    rem->ownerIdx = static_cast<uint8_t>(ownerIdx);
                    rem->clsIdx = static_cast<uint8_t>(clsIdx);
                    rem->reqSize = 0u;
                    __atomic_store_n(&rem->magic, kFreed, __ATOMIC_RELEASE);
                    SetRemoteNext(rem, oa.localFree[clsIdx]);
                    oa.localFree[clsIdx] = rem;
                }
                const size_t tailOff = pieces * stride;
                const size_t tailBytes = dStride - tailOff;
                if (tailBytes >= sizeof(Hdr) + kClassSizes[0]) {
                    const size_t availPayload = tailBytes - sizeof(Hdr);
                    int remCls = -1;
                    for (int rc = clsIdx - 1; rc >= 0; --rc) {
                        if (kClassSizes[rc] <= availPayload) {
                            remCls = rc;
                            break;
                        }
                    }
                    if (remCls >= 0) {
                        Hdr* rem = reinterpret_cast<Hdr*>(q + tailOff);
                        rem->ownerIdx = static_cast<uint8_t>(ownerIdx);
                        rem->clsIdx = static_cast<uint8_t>(remCls);
                        rem->reqSize = 0u;
                        __atomic_store_n(&rem->magic, kFreed, __ATOMIC_RELEASE);
                        SetRemoteNext(rem, oa.localFree[remCls]);
                        oa.localFree[remCls] = rem;
                    }
                }
            } else {
                blk = reinterpret_cast<Hdr*>(oa.bump);
                oa.bump += stride;
            }
        }
    }
    blk->ownerIdx = static_cast<uint8_t>(ownerIdx);
    blk->clsIdx = static_cast<uint8_t>(clsIdx);
    blk->reqSize = static_cast<uint32_t>(reqSize);
    __atomic_store_n(&blk->magic, kMagic, __ATOMIC_RELEASE);
    return static_cast<void*>(blk + 1);
}

// mem312: the 16-byte-aligned kind. Same slab, same bump pointer (the 8 bytes before an aligned header are skipped when the bump is not already at 8 mod
// 16, so the payload, which follows the 8-byte header, is at 0 mod 16), its own free lists, no splitting of bigger blocks (a miss goes to newlib).
// clsIdx is the smallest class with a size that is a multiple of 16 (24 -> 32).
static inline int FindClass16(size_t size) noexcept {
    int c = FindClass(size);
    if (c < 0) return -1;
    while ((kClassSizes[c] & 15u) != 0u) ++c;
    return c <= static_cast<int>(kMaxClass16) ? c : -1;
}

static void* ArenaAlloc16(int ownerIdx, int clsIdx, size_t reqSize) noexcept {
    OwnerArena& oa = g_owners[ownerIdx];
    Hdr* blk = oa.localFree16[clsIdx];
    if (blk != nullptr) {
        oa.localFree16[clsIdx] = PopRemoteNext(blk);
    } else {
        Hdr* remote = __atomic_exchange_n(&oa.remoteFree16[clsIdx], nullptr, __ATOMIC_ACQUIRE);
        if (remote != nullptr) {
            blk = remote;
            Hdr* tail = PopRemoteNext(remote);
            while (tail != nullptr) {
                Hdr* nxt = PopRemoteNext(tail);
                SetRemoteNext(tail, oa.localFree16[clsIdx]);
                oa.localFree16[clsIdx] = tail;
                tail = nxt;
            }
        } else {
            uintptr_t b = oa.bump;
            if ((b & 15u) != 8u) b += 8u;
            const size_t stride = sizeof(Hdr) + kClassSizes[clsIdx];
            if (b + stride > oa.limit) return nullptr;
            blk = reinterpret_cast<Hdr*>(b);
            oa.bump = b + stride;
        }
    }
    blk->ownerIdx = static_cast<uint8_t>(ownerIdx);
    blk->clsIdx = static_cast<uint8_t>(clsIdx) | kAl16;
    blk->reqSize = static_cast<uint32_t>(reqSize);
    __atomic_store_n(&blk->magic, kMagic, __ATOMIC_RELEASE);
    return static_cast<void*>(blk + 1);
}

static inline void OomLogLine(const char* msg, size_t len) noexcept {
#ifdef __vita__
    (void)len;
    sceClibPrintf("%s", msg);
#else
    const ssize_t rc = write(2, msg, len);
    (void)rc;
#endif
}

static void OomHandler() {
    while (__atomic_exchange_n(&g_oomLock, 1, __ATOMIC_ACQUIRE) != 0) {
#ifdef __vita__
        sceKernelDelayThread(100);
#endif
    }
    void* reserve = __atomic_exchange_n(&g_oomReserve, nullptr, __ATOMIC_ACQ_REL);
    if (reserve != nullptr) {
        __real_free(reserve);
        __atomic_store_n(&g_oomLock, 0, __ATOMIC_RELEASE);
        static constexpr char kReleased[] = "arena: OOM - released 512 KiB emergency reserve\n";
        OomLogLine(kReleased, sizeof(kReleased) - 1u);
        return;
    }
    // No emergency reserve left; uninstall so standard C++ terminates cleanly instead of spinning.
    std::set_new_handler(nullptr);
    __atomic_store_n(&g_oomLock, 0, __ATOMIC_RELEASE);
    static constexpr char kExhausted[] = "arena: OOM fatal - emergency reserve exhausted\n";
    OomLogLine(kExhausted, sizeof(kExhausted) - 1u);
}

}  // namespace

extern "C" {

void port_vita_rend_arena_init(void) {
    if (__atomic_exchange_n(&g_initDone, 1, __ATOMIC_ACQ_REL) != 0) return;

    if (g_oomReserve == nullptr) {
        void* res = __real_malloc(512u * 1024u);
        __atomic_store_n(&g_oomReserve, res, __ATOMIC_RELEASE);
        std::set_new_handler(OomHandler);
    }

    const char* env = std::getenv("GXV_MALLOC_ARENA");
    const int wantOn = (env && *env) ? std::atoi(env) : 1;
    if (wantOn <= 0) {
        if (port_log_summary) port_log_summary("arena: disabled by GXV_MALLOC_ARENA=0");
        return;
    }

    {
        const char* e16 = std::getenv("GXV_HOSTNEW_ARENA");
        __atomic_store_n(&g_alloc16On, (e16 && *e16) ? std::atoi(e16) : 0, __ATOMIC_RELAXED);
    }
#if defined(__vita__) || defined(PORT_ARENA_HOST_TEST)
#ifdef __vita__
    SceKernelFreeMemorySizeInfo memInfo{};
    memInfo.size = sizeof(memInfo);
    if (sceKernelGetFreeMemorySize(&memInfo) >= 0 &&
        static_cast<size_t>(memInfo.size_user) < kMinFreeUserBytes) {
        if (port_log_summary) {
            port_log_summary("arena: skipped (free USER_RW %u MiB < %u MiB)",
                             static_cast<unsigned>(memInfo.size_user >> 20),
                             static_cast<unsigned>(kMinFreeUserBytes >> 20));
        }
        return;
    }
#endif

    void* raw = __real_malloc(kTotalSlabBytes + 64u);
    if (raw == nullptr) {
        if (port_log_summary) {
            port_log_summary("arena: __real_malloc(%u MiB) failed; falling back to newlib heap",
                             static_cast<unsigned>(kTotalSlabBytes >> 20));
        }
        return;
    }
#ifdef __vita__
    g_arenaRaw = raw;
#endif
    uintptr_t slab = (reinterpret_cast<uintptr_t>(raw) + 63u) & ~static_cast<uintptr_t>(63u);
    const uintptr_t baseAddr = slab;
    for (uint32_t i = 0u; i < kNumOwners; ++i) {
        const size_t ownerBytes = kOwnerSlabBytes[i];
        g_owners[i].base = slab;
        g_owners[i].bump = slab;
        g_owners[i].limit = slab + ownerBytes;
        slab += ownerBytes;
    }
    __atomic_store_n(&g_arenaBase, baseAddr, __ATOMIC_RELEASE);
    __atomic_store_n(&g_arenaSize, kTotalSlabBytes, __ATOMIC_RELEASE);
    __atomic_store_n(&g_active, 1, __ATOMIC_RELEASE);
    if (port_log_summary) {
        port_log_summary("arena: active %u+%u+%u MiB slabs at 0x%08x (GXV_MALLOC_ARENA=%d)",
                         static_cast<unsigned>(kOwnerSlabBytes[0] >> 20),
                         static_cast<unsigned>(kOwnerSlabBytes[1] >> 20),
                         static_cast<unsigned>(kOwnerSlabBytes[2] >> 20),
                         static_cast<unsigned>(baseAddr), wantOn);
    }
#endif
}

// mem312: a 16-byte-aligned block of `size` bytes for the calling thread's owner slab, or null (switch off, arena off, a thread that is no owner, a size above
// 16 KiB, a bypass scope, the owner's slab full): the caller then takes newlib's memalign as before. Freed by free() like any arena block.
void* port_vita_arena_alloc16(size_t size) {
    if (__atomic_load_n(&g_alloc16On, __ATOMIC_RELAXED) == 0 || __atomic_load_n(&g_active, __ATOMIC_ACQUIRE) == 0) return nullptr;
    const int cls = FindClass16(size);
    if (cls < 0) return nullptr;
    const int owner = FindOwner(ReadTp());
    if (owner < 0 || g_owners[owner].bypassDepth != 0) return nullptr;
    void* p = ArenaAlloc16(owner, cls, size);
    if (p != nullptr) ++g_owners[owner].nAlloc16; else ++g_owners[owner].nMiss16;
    return p;
}

// mem312: one compact line for the basic log: per owner, how much of its slab the bump pointer has used (the slab is carved once and its blocks are
// recycled by size class, never given back), the arena hits, 16-aligned hits, and the requests the slab could not serve (they went to newlib).
void port_vita_arena_stats_line(char* out, unsigned size) {
    if (out == nullptr || size == 0u) return;
    out[0] = '\0';
    if (__atomic_load_n(&g_active, __ATOMIC_ACQUIRE) == 0) return;
    static const char* const kNames[kNumOwners] = {"game", "player", "render"};
    unsigned n = 0u;
    n += static_cast<unsigned>(std::snprintf(out + n, size - n, "slabs (used/size KiB, hits, 16-aligned hits, misses to newlib, 16-aligned misses; host new into slab %s):",
                                              g_alloc16On ? "on" : "off"));
    for (uint32_t i = 0u; i < kNumOwners && n < size; ++i) {
        const OwnerArena& oa = g_owners[i];
        n += static_cast<unsigned>(std::snprintf(out + n, size - n, " %s %u/%u %u %u %u %u;", kNames[i],
                                                  static_cast<unsigned>((oa.bump - oa.base) >> 10), static_cast<unsigned>((oa.limit - oa.base) >> 10),
                                                  oa.nAlloc, oa.nAlloc16, oa.nMiss, oa.nMiss16));
    }
}

void port_vita_rend_arena_register_game(void) { RegisterOwner(0u); }
void port_vita_rend_arena_register_player(void) { RegisterOwner(1u); }
void port_vita_rend_arena_register_render(void) { RegisterOwner(2u); }
void port_vita_rend_arena_unregister_current(void) { UnregisterCurrentOwner(); }
int port_vita_rend_arena_active(void) { return __atomic_load_n(&g_active, __ATOMIC_ACQUIRE); }

void port_vita_arena_bypass_push(void) {
    const int owner = FindOwner(ReadTp());
    if (owner >= 0) ++g_owners[owner].bypassDepth;
}

void port_vita_arena_bypass_pop(void) {
    const int owner = FindOwner(ReadTp());
    if (owner >= 0 && g_owners[owner].bypassDepth > 0) --g_owners[owner].bypassDepth;
}

void* __wrap_malloc(size_t size) {
    if (__atomic_load_n(&g_active, __ATOMIC_ACQUIRE) != 0) {
        const int cls = FindClass(size);
        if (cls >= 0) {
            const int owner = FindOwner(ReadTp());
            if (owner >= 0 && g_owners[owner].bypassDepth == 0) {
                void* p = ArenaAlloc(owner, cls, size);
                if (p != nullptr) { ++g_owners[owner].nAlloc; return p; }
                ++g_owners[owner].nMiss;
            }
        }
    }
    return __real_malloc(size);
}

void __wrap_free(void* ptr) {
    if (ptr == nullptr) return;
    if (IsArenaPtr(ptr)) {
        Hdr* hdr = static_cast<Hdr*>(ptr) - 1;
        uint16_t expected = kMagic;
        if (!__atomic_compare_exchange_n(&hdr->magic, &expected, kFreed, false,
                                         __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            return;
        }
        const uint8_t owner = hdr->ownerIdx;
        const bool al16 = (hdr->clsIdx & kAl16) != 0u;
        const uint8_t cls = hdr->clsIdx & static_cast<uint8_t>(~kAl16);
        if (owner >= kNumOwners || cls >= kNumClasses) return;

        const uintptr_t tp = ReadTp();
        OwnerArena& oa = g_owners[owner];
        Hdr** const local = al16 ? &oa.localFree16[cls] : &oa.localFree[cls];
        Hdr** const remoteHead = al16 ? &oa.remoteFree16[cls] : &oa.remoteFree[cls];
        if (tp != 0u && tp == __atomic_load_n(&oa.tp, __ATOMIC_RELAXED)) {
            SetRemoteNext(hdr, *local);
            *local = hdr;
        } else {
            Hdr* head = __atomic_load_n(remoteHead, __ATOMIC_RELAXED);
            do {
                SetRemoteNext(hdr, head);
            } while (!__atomic_compare_exchange_n(remoteHead, &head, hdr, true,
                                                  __ATOMIC_RELEASE, __ATOMIC_RELAXED));
        }
        return;
    }
    __real_free(ptr);
}

void __wrap__free_r(struct _reent* r, void* ptr) {
    if (ptr != nullptr && IsArenaPtr(ptr)) {
        __wrap_free(ptr);
        return;
    }
    __real__free_r(r, ptr);
}

void* __wrap_realloc(void* ptr, size_t size) {
    if (ptr == nullptr) return __wrap_malloc(size);
    if (size == 0u) {
        __wrap_free(ptr);
        return nullptr;
    }
    if (IsArenaPtr(ptr)) {
        Hdr* hdr = static_cast<Hdr*>(ptr) - 1;
        const uint8_t rcls = hdr->clsIdx & static_cast<uint8_t>(~kAl16);
        if (__atomic_load_n(&hdr->magic, __ATOMIC_RELAXED) != kMagic || rcls >= kNumClasses) {
            return nullptr;
        }
        const size_t cap = kClassSizes[rcls];
        if (size <= cap) {
            hdr->reqSize = static_cast<uint32_t>(size);
            return ptr;
        }
        void* np = __wrap_malloc(size);
        if (np == nullptr) return nullptr;
        std::memcpy(np, ptr, cap);
        __wrap_free(ptr);
        return np;
    }
    return __real_realloc(ptr, size);
}

void* __wrap__realloc_r(struct _reent* r, void* ptr, size_t size) {
    if (ptr != nullptr && IsArenaPtr(ptr)) {
        return __wrap_realloc(ptr, size);
    }
    return __real__realloc_r(r, ptr, size);
}

void* __wrap_calloc(size_t nmemb, size_t size) {
    size_t total = 0u;
    if (__builtin_mul_overflow(nmemb, size, &total)) return nullptr;
    if (__atomic_load_n(&g_active, __ATOMIC_ACQUIRE) != 0) {
        const int cls = FindClass(total);
        if (cls >= 0) {
            const int owner = FindOwner(ReadTp());
            if (owner >= 0 && g_owners[owner].bypassDepth == 0) {
                void* p = ArenaAlloc(owner, cls, total);
                if (p != nullptr) {
                    ++g_owners[owner].nAlloc;
                    std::memset(p, 0, total);
                    return p;
                }
                ++g_owners[owner].nMiss;
            }
        }
    }
    return __real_calloc(nmemb, size);
}

size_t __wrap_malloc_usable_size(void* ptr) {
    if (ptr == nullptr) return 0u;
    if (IsArenaPtr(ptr)) {
        const Hdr* hdr = static_cast<const Hdr*>(ptr) - 1;
        const uint8_t ucls = hdr->clsIdx & static_cast<uint8_t>(~kAl16);
        if (__atomic_load_n(&hdr->magic, __ATOMIC_RELAXED) != kMagic || ucls >= kNumClasses) {
            return 0u;
        }
        return kClassSizes[ucls];
    }
    return __real_malloc_usable_size(ptr);
}

int __wrap_setvbuf(FILE* stream, char* buf, int mode, size_t size) {
    port_vita_arena_bypass_push();
    const int rc = __real_setvbuf(stream, buf, mode, size);
    port_vita_arena_bypass_pop();
    return rc;
}

}  // extern "C"
