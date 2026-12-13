#include "port/par_spec.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <thread>
#include <unistd.h>

using namespace port::par;

namespace {
struct Batch {
    unsigned split, n, generation;
    std::atomic<unsigned> visits[1024];
    unsigned output[1024];
    std::atomic<bool> reached{false}, release{false};
};

void Job(void* ptr, uint32_t i) {
    auto& b = *static_cast<Batch*>(ptr);
    assert(i < b.n);
    assert(b.visits[i].fetch_add(1, std::memory_order_relaxed) == 0);
    if (i == b.split) {
        b.reached.store(true);
        while (!b.release.load()) std::this_thread::yield();
    } else if (i == b.split + 1) {
        b.release.store(true);
    } else if (!(i % 53)) {
        std::this_thread::yield();
    }
    b.output[i] = b.generation * 1024 + i;
}

void Meet(void* ptr) {
    auto& b = *static_cast<Batch*>(ptr);
    while (!b.reached.load()) std::this_thread::yield();
    if (b.split + 1 == b.n) b.release.store(true);
}
}

int main() {
    alarm(60);
    auto& worker = *new SpecWorker;
    std::atomic<uint8_t> items[1024];
    Batch b{};
    uint32_t waited = 9;
    assert(!ForkJoin(worker, items, Job, nullptr, &b, 1, &waited) && !waited);
    assert(worker.Start(1, 0));
    assert(!ForkBegin(worker, items, Job, &b, 0));
    auto run = [&](unsigned n, unsigned meet) {
        b.split = meet;
        b.n = n;
        ++b.generation;
        b.reached.store(false);
        b.release.store(false);
        for (unsigned i = 0; i < n; ++i) b.visits[i].store(0);
        auto mainFn = meet < n ? Meet : nullptr;
        if (b.generation % 2) {
            assert(ForkBegin(worker, items, Job, &b, n));
            ForkEnd(worker, items, Job, mainFn, &b, n, &waited);
        } else {
            assert(ForkJoin(worker, items, Job, mainFn, &b, n, &waited));
        }
        for (unsigned i = 0; i < n; ++i) {
            assert(b.output[i] == b.generation * 1024 + i);
            assert(b.visits[i].load() == 1 && items[i].load() == kJobDone);
        }
    };
    for (unsigned n : {1u, 2u, 31u, 64u, 1024u})
        for (unsigned i = 0; i < n; ++i) run(n, i);
    for (unsigned i = 0; i < 4096; ++i) run(1 + ((163*i) % 1024), 1024);
    std::printf("PASS: %u particle batches, exactly-once and completion visible\n", b.generation);
    std::fflush(stdout);
    _exit(0); // A SpecWorker is process-lifetime.
}
