// mem312: the slab arena's 16-byte-aligned kind (port_vita_arena_alloc16, GXV_HOSTNEW_ARENA) on the host: the real vita_rend_arena.cpp compiled with
// PORT_ARENA_HOST_TEST (every thread is owner 0 there, the carve and the lists are the console's).
#include "../vita/vgx-game/vita_rend_arena.cpp"
#include <cstdarg>
#include <random>
#include <set>
#include <vector>

extern "C" {
void* __real_malloc(size_t n) { return std::malloc(n); }
void __real_free(void* p) { std::free(p); }
void* __real_realloc(void* p, size_t n) { return std::realloc(p, n); }
void* __real_calloc(size_t a, size_t b) { return std::calloc(a, b); }
size_t __real_malloc_usable_size(void*) { return 0; }
int __real_setvbuf(FILE* f, char* b, int m, size_t s) { return setvbuf(f, b, m, s); }
void __real__free_r(struct _reent*, void* p) { std::free(p); }
void* __real__realloc_r(struct _reent*, void* p, size_t n) { return std::realloc(p, n); }
void* port_vita_arena_alloc16(size_t);
void port_vita_arena_stats_line(char*, unsigned);
}

static int gFail = 0;
static void Require(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++gFail; } }

int main(int argc, char** argv) {
    const bool on = argc > 1 && std::strcmp(argv[1], "on") == 0;
    if (on) setenv("GXV_HOSTNEW_ARENA", "1", 1); else unsetenv("GXV_HOSTNEW_ARENA");
    setenv("GXV_MALLOC_ARENA", "1", 1);
    port_vita_rend_arena_init();
    port_vita_rend_arena_register_game();
    Require(port_vita_rend_arena_active() == 1, "arena active");
    if (!on) {
        Require(port_vita_arena_alloc16(64) == nullptr, "switch off: no 16-aligned arena block");
        std::printf("vita_arena_align16 (off): %s\n", gFail ? "FAILED" : "all passed");
        return gFail ? 1 : 0;
    }
    // sizes and alignment
    std::vector<void*> blocks;
    for (size_t sz : {1u, 8u, 16u, 17u, 24u, 25u, 32u, 33u, 100u, 255u, 257u, 1000u, 4096u, 5000u, 16384u}) {
        void* p = port_vita_arena_alloc16(sz);
        Require(p != nullptr, "alloc16 served");
        if (!p) continue;
        Require((reinterpret_cast<uintptr_t>(p) & 15u) == 0, "16-aligned payload");
        Require(__wrap_malloc_usable_size(p) >= sz, "usable size covers the request");
        Require((__wrap_malloc_usable_size(p) & 15u) == 0, "class size is a multiple of 16");
        std::memset(p, 0xA5, sz);
        blocks.push_back(p);
    }
    Require(port_vita_arena_alloc16(16385) == nullptr, "above 16 KiB: newlib's job");
    for (void* p : blocks) __wrap_free(p);
    // lists are separate: a freed 16-aligned block is not handed to malloc, and comes back to alloc16 (LIFO)
    {
        void* a = port_vita_arena_alloc16(64);
        __wrap_free(a);
        void* m = __wrap_malloc(64);
        Require(m != a, "a 16-aligned block never serves malloc");
        void* b = port_vita_arena_alloc16(64);
        Require(b == a, "a freed 16-aligned block serves the next one of its class");
        void* c = port_vita_arena_alloc16(40);  // class 48
        Require(c != nullptr && c != a, "second class block");
        __wrap_free(b); __wrap_free(c); __wrap_free(m);
        // a malloc'd (8-aligned) free block is not handed to alloc16
        void* m2 = __wrap_malloc(64);
        __wrap_free(m2);
        void* d = port_vita_arena_alloc16(64);
        Require(d != m2, "a malloc block never serves alloc16");
        __wrap_free(d);
    }
    // realloc of a 16-aligned block: shrink in place, grow to a copy
    {
        char* p = static_cast<char*>(port_vita_arena_alloc16(48));
        std::memset(p, 7, 48);
        void* q = __wrap_realloc(p, 40);
        Require(q == p, "shrink in place");
        char* g = static_cast<char*>(__wrap_realloc(p, 400));
        Require(g != nullptr && g[0] == 7 && g[39] == 7, "grow copies");
        __wrap_free(g);
    }
    // random mix of malloc / alloc16 / free with content checks (single owner)
    {
        std::mt19937 rng(12345);
        struct Live { unsigned char* p; size_t n; unsigned char tag; bool al; };
        std::vector<Live> live;
        std::set<uintptr_t> seen;
        for (int i = 0; i < 200000; ++i) {
            if (live.size() < 3000 && (live.empty() || rng() % 100 < 55)) {
                const size_t n = 1 + (rng() % 2 ? rng() % 200 : rng() % 16000);
                const bool al = rng() % 2;
                unsigned char* p = static_cast<unsigned char*>(al ? port_vita_arena_alloc16(n) : __wrap_malloc(n));
                if (!p) continue;
                if (al) Require((reinterpret_cast<uintptr_t>(p) & 15u) == 0, "mix: aligned");
                const unsigned char tag = static_cast<unsigned char>(rng());
                std::memset(p, tag, n);
                live.push_back({p, n, tag, al});
                seen.insert(reinterpret_cast<uintptr_t>(p));
            } else if (!live.empty()) {
                const size_t k = rng() % live.size();
                Live l = live[k];
                bool good = true;
                for (size_t b = 0; b < l.n; ++b) if (l.p[b] != l.tag) { good = false; break; }
                Require(good, "mix: no overlap, contents intact");
                __wrap_free(l.p);
                live[k] = live.back(); live.pop_back();
            }
        }
        for (const Live& l : live) __wrap_free(l.p);
    }
    // exhaustion: the slab fills, then null (never a crash), counted as misses
    {
        std::vector<void*> all;
        for (;;) { void* p = port_vita_arena_alloc16(16384); if (!p) break; all.push_back(p); }
        std::printf("big blocks served before the slab ran out: %zu\n", all.size());
        Require(g_owners[0].nMiss16 >= 1, "the miss is counted");
        for (void* p : all) __wrap_free(p);
        Require(all.empty() || port_vita_arena_alloc16(16384) != nullptr, "freed blocks serve again");
    }
    char line[400];
    port_vita_arena_stats_line(line, sizeof line);
    Require(std::strstr(line, "game") && std::strstr(line, "render"), "stats line names the owners");
    std::printf("%s\n", line);
    std::printf("vita_arena_align16 (on): %s\n", gFail ? "FAILED" : "all passed");
    return gFail ? 1 : 0;
}
