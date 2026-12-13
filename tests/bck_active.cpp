// Replay the keeper's decision boundary, not the particle simulation. The
// reference walk visits every binding and records the ordered observable work.
#include "port/bck_active.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

static const char* names[] = {nullptr, "run", "jump", "fall", "land", "hold"};
static const char run2[] = "run";

struct Binding {
    const char* registered = nullptr;
    const char* mPortLookupName = nullptr;
    int mPortLookupIndex = -1;
    bool mContinueAnimEnd = false;
    bool isRegisteredBck(const char* name) {
        if (!name) return false;
        if (mPortLookupName != name) {
            mPortLookupName = name;
            mPortLookupIndex = registered && !std::strcmp(registered, name) ? 0 : -1;
        }
        return mPortLookupIndex >= 0;
    }
};
struct Emitter { Binding* _24; unsigned id; };

struct Work {
    unsigned calls = 0, checks = 0;
    uint64_t digest = 5381;
    void visit(Emitter* e, const char* current, const char* prev, unsigned frame) {
        ++calls;
        Binding* info = e->_24;
        if (!info) return;
        unsigned event = 0;
        if (info->isRegisteredBck(current)) event = 1 + frame % 3;
        else if (info->mContinueAnimEnd) event = 4 + frame % 2;
        else if (current != prev) event = 6;
        if (event) digest = digest * 33u + (8u * e->id + event);
    }
};

static void mutateDuringVisit(bool append) {
    Binding b{"run"};
    Emitter selected{&b, 0}, idle{nullptr, 1};
    std::vector<Emitter*> list(20, &idle);
    list[3] = &selected;
    port::bck::Plan plan;
    for (int turn = 0; turn < 2; ++turn) {
        int work = 0;
        plan.Run(list, names[1], names[1], false, 1, [&](Emitter* e) {
            if (e->_24 && e->_24->isRegisteredBck(names[1])) {
                ++work;
                if (turn == 1 && work == 1) {
                    if (append) list.push_back(&selected);
                    else {
                        idle._24 = &b;
                        port::bck::BindingsChanged();
                    }
                }
            }
        }, [](unsigned, unsigned) { assert(false); });
        assert(work == (turn == 0 ? 1 : append ? 2 : 17));
    }
}

static Work run(unsigned n, int mode, bool bench) {
    std::mt19937 rng(n + 907u);
    std::vector<Binding> bindings(n);
    std::vector<Emitter> emitters(n);
    std::vector<Emitter*> list;
    for (unsigned i = 0; i < n; ++i) {
        bindings[i].registered = names[i % 32 == 0 ? 1 : 2 + rng() % 4];
        bindings[i].mContinueAnimEnd = i % 37 == 5;
        emitters[i] = {i % 9 == 8 ? nullptr : &bindings[i], i};
        list.push_back(&emitters[i]);
    }
    Work result;
    port::bck::Plan plan;
    const char* current = names[1];
    const char* previous = nullptr;
    for (unsigned frame = 0; frame < (bench ? 100000u : 16000u); ++frame) {
        bool reset = false;
        if (!bench) {
            if (rng() % 11 == 0) current = rng() % 4 ? names[rng() % 6] : run2;
            reset = rng() % 59 == 0;
            if (n && rng() % 71 == 0) {
                unsigned i = rng() % n;
                bindings[i].registered = names[rng() % 6];
                bindings[i].mPortLookupName = nullptr;
                bindings[i].mContinueAnimEnd = !bindings[i].mContinueAnimEnd;
                emitters[i]._24 = &bindings[i];
                port::bck::BindingsChanged();
            }
        }
        auto visit = [&](Emitter* e) { result.visit(e, current, previous, frame); };
        if (mode < 0) {
            for (auto* e : list) visit(e);
        } else {
            plan.Run(list, current, previous, reset, mode, visit, [&](unsigned count, unsigned bad) {
                result.checks += count;
                assert(!bad);
            });
        }
        previous = current;
    }
    return result;
}

int main() {
    mutateDuringVisit(false);
    mutateDuringVisit(true);
    unsigned checks = 0;
    for (unsigned n : {0u, 1u, 7u, 8u, 15u, 16u, 17u, 33u, 64u, 256u, 600u}) {
        const Work ref = run(n, -1, false);
        for (int mode : {0, 1, 2}) {
            const Work r = run(n, mode, false);
            assert(r.digest == ref.digest);
            if (mode != 1 || n < 8) assert(r.calls == ref.calls);
            if (mode == 2) checks += r.checks;
        }
    }
    assert(checks > 0);
    std::printf("bck-active: %u skip decisions, zero mismatches\n", checks);
    using Clock = std::chrono::steady_clock;
    for (unsigned n : {8u, 64u, 600u}) {
        uint64_t ref = 0;
        for (int mode : {-1, 1, 1, -1}) {
            const auto start = Clock::now();
            const Work r = run(n, mode, true);
            if (!ref) ref = r.digest;
            assert(r.digest == ref);
            std::printf("bck-active: %u entries mode %d: %u visits, %.2f ms\n", n, mode, r.calls,
                        std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        }
    }
}
