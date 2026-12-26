// The front end's cells (platform/vgx/src/vgx_fe_order.h, GXV_FE_ORDER) against plain vectors, with random work: entries that grow, move and go, scenes that end with
// all, some or none of their entries, the switch on and off in between. Checked: every vector's words, whole lines, no two cells over each other, the calling order of a
// fresh scene, and that nothing is left when the last entry has gone. (tools/test_vgx_fe_order.sh: AddressSanitizer finds a cell used after its block went back.)
#include "vgx_fe_order.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

static int bad = 0;
#define CHECK(c) do { if (!(c)) { if (++bad < 10) std::printf("line %d: %s\n", __LINE__, #c); } } while (0)
static vgx::feorder::Arena arena;
static long fromHeap = 0, cells = 0;
template <typename T> struct A {
    using value_type = T;
    A() = default;
    template <typename U> A(const A<U>&) {}
    T* allocate(size_t n) {
        void* p = arena.Take(n * sizeof(T));
        if (p) CHECK(reinterpret_cast<uintptr_t>(p) % 32 == 0);
        ++(p ? cells : fromHeap);
        return static_cast<T*>(p ? p : ::operator new(n * sizeof(T)));
    }
    void deallocate(T* p, size_t n) { if (!arena.Give(p, n * sizeof(T))) ::operator delete(p); }
    template <typename U> bool operator==(const A<U>&) const { return true; }
    template <typename U> bool operator!=(const A<U>&) const { return false; }
};
struct Entry { std::vector<uint8_t, A<uint8_t>> bytes; std::vector<uint32_t, A<uint32_t>> delta; std::vector<uint8_t> b0; std::vector<uint32_t> d0; };

int main() {
    std::mt19937 rng(11);
    std::vector<Entry> es;
    auto fill = [&](Entry& e) {
        e.b0.resize(rng() % 50 == 0 ? 8000 + rng() % 2000 : 1 + rng() % 600);
        for (uint8_t& b : e.b0) b = static_cast<uint8_t>(rng());
        e.d0.resize(10 + rng() % 120);
        for (uint32_t& w : e.d0) w = static_cast<uint32_t>(rng());
        e.bytes.assign(e.b0.begin(), e.b0.end());
        e.delta.clear();
        e.delta.reserve(e.d0.size());
        e.delta.insert(e.delta.end(), e.d0.begin(), e.d0.end());
    };
    size_t mostBlocks = 0;
    for (int scene = 0; scene < 60; ++scene) {
        arena.on = scene % 7 != 6;
        const size_t kept = es.size();
        std::vector<const uint32_t*> order;
        for (int i = 0; i < 700; ++i) { es.emplace_back(); fill(es.back()); }
        if (arena.on) { // a fresh scene's cells lie in the order they were made in, but for the step to the next block
            size_t near = 0;
            for (size_t i = kept + 1; i < es.size(); ++i) {
                const char* const a = reinterpret_cast<const char*>(es[i - 1].delta.data() + es[i - 1].delta.size());
                const char* const b = reinterpret_cast<const char*>(es[i].delta.data());
                near += b >= a && b < a + 2048;
            }
            CHECK(near > 600);
        }
        for (int it = 0; it < 3000; ++it) {
            const size_t k = rng() % es.size();
            switch (rng() % 4) {
            case 0: fill(es[k]); break;                                   // written again with other bytes
            case 1: std::swap(es[k], es[rng() % es.size()]); break;      // moved
            case 2: es[k] = std::move(es.back()); es.pop_back(); break;  // gone
            default: es.emplace_back(); fill(es.back());
            }
        }
        std::vector<std::pair<const char*, const char*>> at;
        for (const Entry& e : es) {
            CHECK(e.bytes.size() == e.b0.size() && !std::memcmp(e.bytes.data(), e.b0.data(), e.b0.size()));
            CHECK(e.delta.size() == e.d0.size() && !std::memcmp(e.delta.data(), e.d0.data(), e.d0.size() * 4));
            at.push_back({reinterpret_cast<const char*>(e.bytes.data()), reinterpret_cast<const char*>(e.bytes.data() + e.bytes.size())});
            at.push_back({reinterpret_cast<const char*>(e.delta.data()), reinterpret_cast<const char*>(e.delta.data() + e.delta.size())});
        }
        std::sort(at.begin(), at.end());
        for (size_t i = 1; i < at.size(); ++i) CHECK(at[i - 1].second <= at[i].first);
        mostBlocks = std::max(mostBlocks, arena.Blocks());
        // the scene ends: every entry goes (GXV_SL_SCENEDROP=2), some stay (=1), or all do
        if (scene % 3 != 2) es.clear();
        else if (scene % 2) es.erase(std::remove_if(es.begin(), es.end(), [&](const Entry&) { return rng() % 4 != 0; }), es.end());
        arena.Retire();
        if (es.empty()) CHECK(arena.Blocks() == 0 && arena.Live() == 0);
        for (const Entry& e : es) CHECK(!std::memcmp(e.delta.data(), e.d0.data(), e.d0.size() * 4)); // (a kept entry's block stays)
    }
    es.clear();
    arena.Retire();
    CHECK(arena.Blocks() == 0 && arena.Live() == 0);
    std::printf("vgx_fe_order: %s: %ld cells, %ld blocks of the heap's, at most %zu blocks of 64 KiB\n", bad ? "FAIL" : "PASS", cells, fromHeap, mostBlocks);
    return bad != 0;
}
