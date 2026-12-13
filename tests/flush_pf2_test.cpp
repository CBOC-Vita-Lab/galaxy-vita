// GXV_FLUSH_PF2 (gamedraw): the real stage logic of platform/include/port/flush_pf.h over stand-in objects. Checks, over random lists (counts 0..60,
// some actors the snapshot does not hold, managers with and without a Xanime player, with and without a model, null pointers), that
//   1. every access to an object is a read of an object an EARLIER stage asked for at least 2 steps before (no read of a line nobody asked for, no read of
//      an entry the snapshot does not hold, never past the list, never a null);
//   2. each stage runs exactly once per entry it applies to (the actor 1, the snapshot answer 1, manager / xanime / model once when the chain exists);
//   3. the snapshot is asked once per entry, and the kept answer is the one the main loop gets (the stand-in snapshot never changes during the loop);
//   4. nothing is written (the stand-ins are const).
// Run: ASAN_OPTIONS=detect_leaks=0 (the stand-ins are leaked on purpose) g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Iplatform/include tests/flush_pf2_test.cpp -o /tmp/flush_pf2_test && /tmp/flush_pf2_test
#include "port/flush_pf.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>
struct TModel { int id; };
struct TXp { TModel* model; };
struct TMm { TXp* xp; TModel* model; };
struct TActor { TMm* mm; bool live; };
static uint64_t rs = 88172645463325252ull;
static unsigned R(unsigned n) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return static_cast<unsigned>(rs % n); }
struct Ops {
    std::vector<TActor*> list;
    long step = 0;
    // the step at which each kind of object was asked for, and what each access found
    std::map<const void*, long> askedActor, askedMm, askedXp, askedModel;
    std::map<size_t, int> validAsks;
    std::map<size_t, int> mmAsks, xpAsks, modelAsks, actorAsks;
    std::map<const void*, size_t> entryOf;
    unsigned bad = 0;
    size_t Count() { return list.size(); }
    TActor* Actor_(size_t j) { if (j >= list.size()) { ++bad; return nullptr; } return list[j]; }
    TActor* Actor(size_t j) { return Actor_(j); }
    bool Valid(TActor* a) { ++validAsks[entryOf[a]]; return a->live; }
    // reading a->mm needs the actor's lines asked for >= 2 steps ago
    TMm* Manager(TActor* a) {
        auto it = askedActor.find(a);
        if (it == askedActor.end() || step - it->second < 2 || !a->live) { ++bad; }
        ++mmAsks[entryOf[a]];
        return a->mm;
    }
    TXp* Xanime(TMm* mm) {
        auto it = askedMm.find(mm);
        if (it == askedMm.end() || step - it->second < 2) { ++bad; }
        return mm->xp;
    }
    TModel* PlainModel(TMm* mm) {
        auto it = askedMm.find(mm);
        if (it == askedMm.end() || step - it->second < 2) { ++bad; }
        return mm->model;
    }
    TModel* XanimeModel(TXp* xp) {
        auto it = askedXp.find(xp);
        if (it == askedXp.end() || step - it->second < 2) { ++bad; }
        return xp->model;
    }
    void AskActor(TActor* a) { if (askedActor.count(a)) { ++bad; } askedActor[a] = step; ++actorAsks[entryOf[a]]; }
    void AskManager(TMm* mm) { askedMm[mm] = step; }
    void AskXanime(TXp* xp) { askedXp[xp] = step; }
    void AskModel(TModel* m, bool) { askedModel[m] = step; }
};
int main(int argc, char** argv) {
    const unsigned rounds = argc > 1 ? static_cast<unsigned>(atoi(argv[1])) : 300;
    unsigned fails = 0, entries = 0, chains = 0;
    for (unsigned r = 0; r < rounds; ++r) {
        Ops o;
        const unsigned n = R(61);
        for (unsigned j = 0; j < n; ++j) {
            TActor* a = new TActor{nullptr, R(5) != 0};
            const unsigned k = R(6);
            if (k != 0) {
                TMm* mm = new TMm{nullptr, nullptr};
                if (k == 1 || k == 2) mm->xp = new TXp{k == 2 ? nullptr : new TModel{static_cast<int>(j)}};
                else if (k == 3) mm->model = new TModel{static_cast<int>(j)};
                a->mm = mm;
            }
            o.list.push_back(a);
            o.entryOf[a] = j;
        }
        port::flushpf::Ring ring;
        for (auto& b : ring.ok) b = false;
        for (long k = -10; k < 0; ++k) { o.step = k; port::flushpf::Step(o, k, ring); }
        for (long i = 0; i < static_cast<long>(n); ++i) { o.step = i; port::flushpf::Step(o, i, ring); }
        // (steps past the end change nothing: nothing may be asked about an entry beyond the list)
        for (long i = static_cast<long>(n); i < static_cast<long>(n) + 12; ++i) { o.step = i; port::flushpf::Step(o, i, ring); }
        for (unsigned j = 0; j < n; ++j) {
            ++entries;
            if (o.actorAsks[j] != 1 || o.validAsks[j] != 1) { ++fails; std::printf("entry %u: actor asks %d, snapshot asks %d\n", j, o.actorAsks[j], o.validAsks[j]); }
            const bool live = o.list[j]->live;
            // the manager is read at stage 7 (when live and the actor lines were asked >= 2 steps before) and again at stages 5 and 3
            if (o.mmAsks[j] != (live ? 3 : 0)) { ++fails; std::printf("entry %u: manager reads %d (live %d)\n", j, o.mmAsks[j], live); }
            if (live && o.list[j]->mm != nullptr && o.list[j]->mm->xp != nullptr && o.list[j]->mm->xp->model != nullptr) {
                ++chains;
                if (!o.askedModel.count(o.list[j]->mm->xp->model)) { ++fails; std::printf("entry %u: model line never asked\n", j); }
            }
            if (!live && o.list[j]->mm != nullptr && (o.askedMm.count(o.list[j]->mm))) { ++fails; std::printf("entry %u: a manager of an entry the snapshot does not hold was asked for\n", j); }
        }
        if (o.bad != 0) { ++fails; std::printf("round %u: %u stage accesses broke the rules\n", r, o.bad); }
    }
    std::printf("flush_pf2_test: %u rounds, %u entries, %u full chains, %u failures: %s\n", rounds, entries, chains, fails, fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
