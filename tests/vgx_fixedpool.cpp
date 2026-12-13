// mem312: vgx_fixedpool.h on the host (the real header; over-aligned new is the host's).
#include "vgx_fixedpool.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <set>
#include <vector>

static int gFail = 0;
static void Require(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++gFail; } }

struct alignas(32) Obj { uint32_t a = 7; uint64_t b = 9; std::vector<int> v; char pad[100]; };

int main() {
    vgx::FixedPool<sizeof(Obj), 32, 64> pool;
    Require(sizeof(Obj) % 32 == 0, "object size is a multiple of its alignment");
    std::vector<Obj*> live;
    std::set<uintptr_t> addrs;
    for (int i = 0; i < 1000; ++i) {
        void* m = pool.Alloc();
        Require(m != nullptr, "alloc");
        Require((reinterpret_cast<uintptr_t>(m) & 31u) == 0, "32-aligned slot");
        Require(addrs.insert(reinterpret_cast<uintptr_t>(m)).second, "no slot handed out twice");
        Obj* o = new (m) Obj();
        o->v.push_back(i);
        live.push_back(o);
    }
    Require(pool.Live() == 1000 && pool.Peak() == 1000, "counts");
    Require(pool.Chunks() == (1000 + 62) / 63, "63 objects per chunk (slot 0 links the chunk)");
    for (size_t i = 0; i < live.size(); ++i) Require(live[i]->a == 7 && live[i]->v[0] == static_cast<int>(i), "objects intact");
    // free half in random order, allocate again: slots are reused, the pool does not grow
    std::mt19937 rng(1);
    for (size_t i = live.size(); i > 1; --i) std::swap(live[i - 1], live[rng() % i]);
    const unsigned chunks = pool.Chunks();
    for (int i = 0; i < 500; ++i) { live.back()->~Obj(); pool.Free(live.back()); live.pop_back(); }
    Require(pool.Live() == 500, "live after frees");
    for (int i = 0; i < 500; ++i) {
        Obj* o = new (pool.Alloc()) Obj();
        Require(addrs.count(reinterpret_cast<uintptr_t>(o)) == 1, "reused a known slot");
        live.push_back(o);
    }
    Require(pool.Chunks() == chunks, "no growth when slots are free");
    Require(pool.Owns(live[0]), "owns while nothing was refused");
    for (Obj* o : live) { o->~Obj(); pool.Free(o); }
    Require(pool.Live() == 0 && pool.Peak() == 1000, "all freed, peak kept");
    pool.ReleaseAll();
    Require(pool.Chunks() == 0 && pool.HeldBytes() == 0, "released");
    std::printf("vgx_fixedpool: %s\n", gFail ? "FAILED" : "all passed");
    return gFail ? 1 : 0;
}
