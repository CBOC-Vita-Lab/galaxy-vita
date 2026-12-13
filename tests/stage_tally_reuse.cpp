#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../platform/vgx/src/vgx_stage_tally.h"

struct Rec { uint64_t vs, fs; uint32_t lb; };
struct Set { std::vector<Rec> recs; };
using Sets = std::unordered_map<uint32_t, Set>;
using Ids = std::unordered_map<uint64_t, uint16_t>;

int main() {
    using namespace vgx::stagetally;
    const uint32_t player = 0x504C5952u, target = 0x54415247u, other = 0x4F544852u;
    Sets sets{{target, {{{1, 11, 0x100}}},}, {other, {{{1, 11, 0x200}, {2, 12, 0x300}}}}, {player, {{{3, 13, 0x400}}}}};
    Ids vs{{1, 1}, {2, 2}, {3, 3}}, fs{{11, 1}, {12, 2}, {13, 3}};
    Cache cache;
    CntMap cached;
    Order cachedOrder;
    bool rebuilt = false;
    auto skip = [](uint32_t) { return false; };

    Dependencies deps;
    for (const auto& kv : sets) for (const auto& r : kv.second.recs) {
        deps.Note(r.vs);
        deps.Note(r.fs);
    }
    if (deps.MayRead(4) || !deps.MayRead(2) || !deps.MayRead(12)) return 1;
    // Adding a shader that has no users leaves the tally intact.
    unsigned generation = 7;
    cache.Select(sets, 4, generation, target, player, vs, fs, 1, skip, cached, cachedOrder, &rebuilt);
    if (!rebuilt) return 1;
    cached.clear(); cachedOrder.clear();
    vs.emplace(4, 4);
    if (deps.MayRead(4)) ++generation;
    cache.Select(sets, 4, generation, target, player, vs, fs, 1, skip, cached, cachedOrder, &rebuilt);
    if (rebuilt) { std::puts("FAIL: irrelevant registration rebuilt the tally"); return 1; }

    // A map-affecting registration changes the generation and must refresh to the plain result.
    sets.at(other).recs.push_back({4, 15, 0x500});
    deps.Note(4);
    deps.Note(15);
    cached.clear(); cachedOrder.clear();
    cache.Select(sets, 5, generation, target, player, vs, fs, 1, skip, cached, cachedOrder, &rebuilt);
    if (!rebuilt) return 1;
    // A newly resolved fragment in an existing record must invalidate without a count change.
    fs.emplace(15, 4);
    if (deps.MayRead(15)) ++generation;
    CntMap plain;
    PlainTally(sets, target, player, vs, fs, plain);
    cached.clear(); cachedOrder.clear();
    cache.Select(sets, 5, generation, target, player, vs, fs, 1, skip, cached, cachedOrder, &rebuilt);
    if (!rebuilt || cachedOrder.size() != plain.size()) { std::puts("FAIL: relevant registration did not refresh"); return 1; }
    for (const auto& item : plain) {
        const auto it = cached.find(item.first);
        if (it == cached.end() || it->second.n != item.second.n || it->second.lb != item.second.lb) {
            std::puts("FAIL: refreshed tally differs from plain tally"); return 1;
        }
    }
    std::puts("stage_tally_reuse: ok");
    return 0;
}
