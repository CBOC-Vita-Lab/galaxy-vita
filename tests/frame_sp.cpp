// core0 (11 Dec 2026): host test of GXV_FRAMESP (platform/include/port/frame_sp.h): "a local's address inside the frame thread's packed stack range" against
// thread identity, with real threads. Each of 12 threads (stack sizes 64 KiB .. 4 MiB, the console's game thread has 4 MiB) packs its own range from
// pthread_getattr_np, then every thread tests addresses of its own frames (shallow, deep in a recursion, near the low end in a large local array) against
// every thread's word: the answer must be "inside" for its own word and "outside" for all the others. Then the packing rules: ranges that do not fit
// (unaligned base or size, 0, more than 4095 pages, wrapping) give 0; random ranges answer every address like the plain test base <= a < base + size,
// including the first and last byte and one byte beyond either end. -DFRAMESP_NEG=1: the negative control (the size not looked at): must FAIL.
//   tools/test_core0.sh
#include <pthread.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "port/frame_sp.h"
using namespace port::framesp;

#ifdef FRAMESP_NEG
static bool In(uintptr_t word, uintptr_t a) { return a >= (word & ~kPageMask); }   // (the control: no upper end)
#else
static bool In(uintptr_t word, uintptr_t a) { return Inside(word, a); }
#endif
static const int kThreads = 12;
static std::atomic<uintptr_t> gWord[kThreads];
static std::atomic<int> gReady{0}, gGo{0};
static std::atomic<unsigned long long> gChecks{0}, gBad{0};

static uintptr_t SelfWord() {
    pthread_attr_t attr;
    if (pthread_getattr_np(pthread_self(), &attr) != 0) return 0;
    void* base = nullptr;
    size_t size = 0;
    const int rc = pthread_attr_getstack(&attr, &base, &size);
    pthread_attr_destroy(&attr);
    return rc == 0 ? Pack(reinterpret_cast<uintptr_t>(base), size) : 0;
}
static void TestHere(int self, uintptr_t here) {
    for (int t = 0; t < kThreads; ++t) {
        const uintptr_t w = gWord[t].load();
        if (w == 0) continue;
        const bool want = t == self;
        gChecks.fetch_add(1, std::memory_order_relaxed);
        if (In(w, here) != want && gBad.fetch_add(1) < 8) std::printf("  WRONG: thread %d's address %p against thread %d's range: %s\n", self, reinterpret_cast<void*>(here), t, want ? "outside" : "inside");
    }
}
static __attribute__((noinline)) void Deep(int self, int depth) {
    volatile char pad[512];
    pad[0] = static_cast<char>(depth);
    TestHere(self, PORT_FRAMESP_HERE());
    TestHere(self, reinterpret_cast<uintptr_t>(&pad[0]));
    if (depth > 0) Deep(self, depth - 1);
    pad[1] = pad[0];
}
struct Arg { int self; size_t stack; };
static void* Run(void* p) {
    const Arg a = *static_cast<Arg*>(p);
    gWord[a.self].store(SelfWord());
    gReady.fetch_add(1);
    while (gGo.load() == 0) sched_yield();
    for (int rep = 0; rep < 200; ++rep) {
        TestHere(a.self, PORT_FRAMESP_HERE());
        Deep(a.self, static_cast<int>(a.stack / 4096));   // (about a quarter of the stack: 512+ bytes a level)
    }
    return nullptr;
}
int main() {
    // real threads
    pthread_t th[kThreads];
    Arg args[kThreads];
    static const size_t kSizes[kThreads] = {64u << 10, 128u << 10, 256u << 10, 1u << 20, 2u << 20, 4u << 20, 4u << 20, 68u << 10, 132u << 10, 1028u << 10, 3u << 20, 512u << 10};
    for (int t = 0; t < kThreads; ++t) {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        if (pthread_attr_setstacksize(&attr, kSizes[t]) != 0) { std::printf("frame_sp: FAIL: stack size\n"); return 1; }
        args[t] = Arg{t, kSizes[t]};
        if (pthread_create(&th[t], &attr, Run, &args[t]) != 0) { std::printf("frame_sp: FAIL: thread\n"); return 1; }
        pthread_attr_destroy(&attr);
    }
    while (gReady.load() < kThreads) sched_yield();
    int usable = 0;
    for (int t = 0; t < kThreads; ++t) usable += gWord[t].load() != 0 ? 1 : 0;
    gGo.store(1);
    for (int t = 0; t < kThreads; ++t) pthread_join(th[t], nullptr);
    if (usable < kThreads / 2) { std::printf("frame_sp: FAIL: only %d of %d thread stacks could be packed\n", usable, kThreads); return 1; }
    // the main thread is none of them
    TestHere(-1, PORT_FRAMESP_HERE());
    // the packing rules
    unsigned long long rules = 0, rulesBad = 0;
    const uintptr_t kBase = static_cast<uintptr_t>(0x91d01000u);   // (the console's game thread stack in the log of 11 Dec: 0x91d01000 + 4 MiB)
    struct { uintptr_t base, size; bool ok; } cases[] = {
        {kBase, 4u << 20, true},     {kBase, 4096, true},          {kBase, 4095u * 4096u, true}, {kBase, 4096u * 4096u, false}, {kBase + 4, 4u << 20, false},
        {kBase, (4u << 20) + 8, false}, {0, 4u << 20, false},      {kBase, 0, false},            {~static_cast<uintptr_t>(0) - 4095, 8192, false},
    };
    for (const auto& c : cases) {
        ++rules;
        if ((Pack(c.base, c.size) != 0) != c.ok) { ++rulesBad; std::printf("  WRONG: Pack(%p, %zu) %s\n", reinterpret_cast<void*>(c.base), static_cast<size_t>(c.size), c.ok ? "refused" : "accepted"); }
    }
    uint32_t x = 99;
    for (int rep = 0; rep < 200000; ++rep) {
        x = x * 1664525u + 1013904223u;
        const uintptr_t base = (static_cast<uintptr_t>(x >> 4) & 0xFFFFFu) * kPage + 0x10000u;
        x = x * 1664525u + 1013904223u;
        const uintptr_t size = (1 + (x >> 8) % 4095u) * kPage;
        const uintptr_t w = Pack(base, size);
        if (w == 0) { if (base + size >= base) ++rulesBad; continue; }
        const uintptr_t probes[] = {base, base + size - 1, base - 1, base + size, base + size / 2, base + size + kPage * 5000u, base - kPage, 0, ~static_cast<uintptr_t>(0)};
        for (uintptr_t a : probes) {
            x = x * 1664525u + 1013904223u;
            for (uintptr_t q : {a, base + (static_cast<uintptr_t>(x) % (size * 3)) - size}) {
                const bool want = q >= base && q - base < size;
                ++rules;
                if (In(w, q) != want) ++rulesBad;
            }
        }
    }
    std::printf("frame_sp: %d threads (%d stacks packed): %llu address tests, %llu wrong; packing rules: %llu tests, %llu wrong\n", kThreads, usable, gChecks.load(), gBad.load(), rules, rulesBad);
    const bool bad = gBad.load() != 0 || rulesBad != 0;
    std::printf(bad ? "frame_sp: FAIL\n" : "frame_sp: PASS\n");
    return bad ? 1 : 0;
}
