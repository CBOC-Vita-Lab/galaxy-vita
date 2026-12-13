// GXV_COLL_PF host check (gamehot): the zone scan of CollisionCategorizedKeeper::checkStrikeBall / checkStrikeLine with and without the
// look-ahead hints. The part model has the real object's layout (translation of the base matrix at 0x40.., flag at 0xCC, radius at 0xD8, 0xF4 bytes)
// and the objects are spread through a churned heap, as the game's are. It compares the answers (the indices that pass the sphere test, in order) of the
// two loops for many queries and times both. The hints cannot change an answer (they read nothing the loop uses); the comparison is the proof that
// the loop's structure is unchanged by the edit. The time is a host number (x86 caches), not the console's.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

struct Part {
    unsigned char pad0[0x40];
    float tx, pad1[3], ty, pad2[3], tz;  // 0x40, 0x50, 0x60
    unsigned char pad3[0xCC - 0x64];
    bool on;
    unsigned char pad4[0xD8 - 0xCD];
    float radius;
    unsigned char pad5[0xF4 - 0xDC];
};
static_assert(sizeof(Part) == 0xF4, "layout");
static_assert(__builtin_offsetof(Part, tx) == 0x40 && __builtin_offsetof(Part, tz) == 0x60 && __builtin_offsetof(Part, on) == 0xCC &&
                  __builtin_offsetof(Part, radius) == 0xD8, "offsets");

static inline void Hint(Part* const* a, int i, int n) {
    if (i + 4 < n) {
        const char* p = reinterpret_cast<const char*>(a[i + 4]);
        __builtin_prefetch(p + 0xCC);
        __builtin_prefetch(p + 0xD8);
        __builtin_prefetch(p + 0x40);
        __builtin_prefetch(p + 0x60);
    }
}
template <bool Pf>
static int Scan(Part* const* a, int n, float qx, float qy, float qz, float r, int* out) {
    int hits = 0;
    for (int i = 0; i < n; i++) {
        if (Pf) Hint(a, i, n);
        const Part* p = a[i];
        if (!p->on) continue;
        const float rad = r + p->radius;
        const float dx = std::fabs(p->tx - qx);
        if (rad < dx) continue;
        const float dy = std::fabs(p->ty - qy);
        if (rad < dy) continue;
        const float dz = std::fabs(p->tz - qz);
        if (rad < dz) continue;
        if (dx * dx + dy * dy + dz * dz > rad * rad) continue;
        out[hits++] = i;
    }
    return hits;
}

int main(int argc, char** argv) {
    srand(12345);
    const int N = argc > 1 ? atoi(argv[1]) : 600;
    std::vector<Part*> parts;
    std::vector<void*> junk;
    for (int i = 0; i < N; i++) {  // (interleave other allocations of mixed sizes, free half of them: a churned heap)
        for (int k = 0; k < 6; k++) junk.push_back(malloc(16 + rand() % 400));
        Part* p = static_cast<Part*>(malloc(sizeof(Part)));
        memset(p, 0, sizeof(Part));
        p->tx = (rand() % 20000) - 10000.0f;
        p->ty = (rand() % 6000) - 3000.0f;
        p->tz = (rand() % 20000) - 10000.0f;
        p->on = (rand() % 10) != 0;
        p->radius = 50.0f + rand() % 1500;
        parts.push_back(p);
    }
    for (size_t k = 0; k < junk.size(); k += 2) free(junk[k]);
    const int Q = argc > 2 ? atoi(argv[2]) : 20000;
    struct Qr { float x, y, z, r; };
    std::vector<Qr> qs(Q);
    for (auto& q : qs) q = {(rand() % 20000) - 10000.0f, (rand() % 6000) - 3000.0f, (rand() % 20000) - 10000.0f, 20.0f + rand() % 100};
    std::vector<int> a(N), b(N);
    long diff = 0, total = 0;
    for (const auto& q : qs) {
        const int ha = Scan<false>(parts.data(), N, q.x, q.y, q.z, q.r, a.data());
        const int hb = Scan<true>(parts.data(), N, q.x, q.y, q.z, q.r, b.data());
        total += ha;
        if (ha != hb || memcmp(a.data(), b.data(), sizeof(int) * ha) != 0) diff++;
    }
    using clk = std::chrono::steady_clock;
    long sink = 0;
    double best[2] = {1e9, 1e9};
    for (int rep = 0; rep < 5; rep++) {
        for (int pf = 0; pf < 2; pf++) {
            const auto t0 = clk::now();
            for (const auto& q : qs) sink += pf ? Scan<true>(parts.data(), N, q.x, q.y, q.z, q.r, a.data()) : Scan<false>(parts.data(), N, q.x, q.y, q.z, q.r, a.data());
            const double ns = std::chrono::duration<double, std::nano>(clk::now() - t0).count() / Q;
            if (ns < best[pf]) best[pf] = ns;
        }
    }
    printf("coll_pf: %d queries over %d parts, %ld passing tests, %ld queries with a different answer (must be 0)\n", Q, N, total, diff);
    printf("coll_pf: host time per query: plain %.0f ns, with hints %.0f ns (%.2fx) [x86 caches, not the console's; sink %ld]\n", best[0], best[1],
           best[0] / best[1], sink);
    return diff == 0 ? 0 : 1;
}
