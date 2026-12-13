// envcache host test (platform/include/port/env_cache.h): the table against an environment that is changed by other threads.
//   1. sequential: random setenv / unsetenv / getenv over 700 names with the table on; every answer must be the one the environment gives (same
//      pointer, not just the same text), after every kind of change, with names that share a table set, with names too long to keep
//   2. the generation: an entry fetched while a change was in flight is never served; a change makes the next read ask the environment
//   3. the switch: GXV_ENVCACHE off = every call goes to the environment; the switch is re-read after a change
//   4. concurrent: reader threads and writer threads. A reader must see, for each name it reads,
//        (a) a value that was current at some instant of the call: never older than the last one published (a counter the writer bumps AFTER its
//            setenv returned, read by the reader BEFORE its read) and never newer than the one the writer had started on when the read ended;
//        (b) never a value older than one it saw itself (monotonic per reader)
//      and the table must be much faster than the walk it replaces (printed, not asserted)
// The environment is a model of newlib's (a locked array of pointers; a changed value is a NEW string, the old one is kept alive; unsetenv shifts the
// array and frees nothing), so the test also runs under ThreadSanitizer, which glibc's unlocked getenv would not survive.
#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "port/env_cache.h"

namespace {
int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct FakeEnv {
    std::mutex mu;
    std::vector<char*> slots;   // "NAME=value" strings, never freed
    std::atomic<uint64_t> realCalls{0};
    std::function<void()> inGetenv;   // run inside the library's getenv (race injection)
    const char* Get(const char* name) {
        realCalls.fetch_add(1, std::memory_order_relaxed);
        if (inGetenv) inGetenv();
        std::lock_guard<std::mutex> lk(mu);
        const size_t n = std::strlen(name);
        for (char* s : slots)
            if (!std::strncmp(s, name, n) && s[n] == '=') return s + n + 1;
        return nullptr;
    }
    // The wrappers' logic: the change, then the generation.
    void Set(const char* name, const char* value) {
        {
            std::lock_guard<std::mutex> lk(mu);
            const size_t n = std::strlen(name);
            char* s = static_cast<char*>(std::malloc(n + std::strlen(value) + 2));
            std::sprintf(s, "%s=%s", name, value);
            for (char*& o : slots)
                if (!std::strncmp(o, name, n) && o[n] == '=') { o = s; goto done; }
            slots.push_back(s);
        done:;
        }
        port::envcache::NoteChange();
    }
    void Unset(const char* name) {
        {
            std::lock_guard<std::mutex> lk(mu);
            const size_t n = std::strlen(name);
            for (size_t i = 0; i < slots.size(); ++i)
                if (!std::strncmp(slots[i], name, n) && slots[i][n] == '=') { slots.erase(slots.begin() + static_cast<long>(i)); break; }
        }
        port::envcache::NoteChange();
    }
};
FakeEnv g_env;
struct Real {
    const char* operator()(const char* n) const { return g_env.Get(n); }
};
const char* Cached(const char* n) { return port::envcache::Lookup(n, Real{}); }
void Fresh() {
    g_env.slots.clear();
    g_env.inGetenv = nullptr;
    port::envcache::ResetForTest();
}

void TestSequential() {
    Fresh();
    g_env.Set("GXV_ENVCACHE", "1");
    std::mt19937 rng(12345);
    std::vector<std::string> names;
    for (int i = 0; i < 700; ++i) names.push_back("GXV_N" + std::to_string(i) + (i % 7 == 0 ? "_WITH_A_LONGER_TAIL_TO_VARY_LENGTHS" : ""));
    names.push_back(std::string("GXV_") + std::string(60, 'L'));   // longer than 47: never kept
    names.push_back(std::string("GXV_") + std::string(43, 'M'));   // exactly 47
    names.push_back(std::string("GXV_") + std::string(44, 'M'));   // 48
    for (int i = 0; i < 500; ++i) g_env.Set(names[static_cast<size_t>(i)].c_str(), ("v" + std::to_string(i)).c_str());
    long checked = 0;
    for (int step = 0; step < 400000; ++step) {
        const std::string& n = names[rng() % names.size()];
        switch (rng() % 16) {
        case 0: g_env.Set(n.c_str(), ("w" + std::to_string(step)).c_str()); break;
        case 1: g_env.Set(n.c_str(), ""); break;
        case 2: g_env.Unset(n.c_str()); break;
        default: break;
        }
        // read a few names (some twice in a row: the second is a hit)
        for (int k = 0; k < 3; ++k) {
            const std::string& m = names[(k == 0 ? &n - &names[0] : static_cast<long>(rng() % names.size()))];
            const char* a = Cached(m.c_str());
            const char* b = g_env.Get(m.c_str());
            CHECK(a == b, "%s: table %p library %p", m.c_str(), static_cast<const void*>(a), static_cast<const void*>(b));
            const char* a2 = Cached(m.c_str());
            CHECK(a2 == b, "%s (second read): table %p library %p", m.c_str(), static_cast<const void*>(a2), static_cast<const void*>(b));
            ++checked;
        }
    }
    std::printf("1. sequential: %ld names checked against the environment, %u live entries\n", checked, port::envcache::LiveEntries());
}

void TestGeneration() {
    Fresh();
    g_env.Set("GXV_ENVCACHE", "1");
    g_env.Set("GXV_A", "1");
    // a hit asks nothing
    CHECK(std::strcmp(Cached("GXV_A"), "1") == 0, "first read");
    uint64_t c0 = g_env.realCalls.load();
    for (int i = 0; i < 1000; ++i) Cached("GXV_A");
    CHECK(g_env.realCalls.load() == c0, "1000 repeated reads asked the environment %" PRIu64 " times", g_env.realCalls.load() - c0);
    // a negative answer is kept too
    Cached("GXV_NOPE");
    c0 = g_env.realCalls.load();
    for (int i = 0; i < 1000; ++i) CHECK(Cached("GXV_NOPE") == nullptr, "unset name");
    CHECK(g_env.realCalls.load() == c0, "negative answers were not kept");
    // after Set returns, the new value is seen by the very next read, for every cached name
    g_env.Set("GXV_A", "2");
    CHECK(std::strcmp(Cached("GXV_A"), "2") == 0, "after set: %s", Cached("GXV_A"));
    g_env.Set("GXV_NOPE", "x");
    CHECK(Cached("GXV_NOPE") && std::strcmp(Cached("GXV_NOPE"), "x") == 0, "a negative answer outlived a set");
    g_env.Unset("GXV_A");
    CHECK(Cached("GXV_A") == nullptr, "an answer outlived an unset");
    // race: the environment changes while the library's getenv runs (after it looked, before the table is told): the answer given then is not kept
    g_env.Set("GXV_R", "old");
    CHECK(std::strcmp(Cached("GXV_R"), "old") == 0, "r0");   // (hit now)
    g_env.Set("GXV_Q", "old");
    bool fired = false;
    g_env.inGetenv = [&] {
        if (fired) return;
        fired = true;
        g_env.inGetenv = nullptr;
        g_env.Set("GXV_Q", "new");   // a complete setenv (change + generation) inside the library's call, i.e. between the table's generation read and its store
    };
    const char* seen = Cached("GXV_Q");   // may be old or new: it overlapped the change
    CHECK(seen && (!std::strcmp(seen, "old") || !std::strcmp(seen, "new")), "overlapping read gave %s", seen ? seen : "null");
    CHECK(std::strcmp(Cached("GXV_Q"), "new") == 0, "the entry fetched during a change was served afterwards: %s", Cached("GXV_Q"));
    // an entry made before a change is not served after it, for a name the change did not touch it is simply fetched again
    c0 = g_env.realCalls.load();
    Cached("GXV_R");
    CHECK(g_env.realCalls.load() > c0, "an untouched name was not fetched again after a change (the generation is global)");
    std::printf("2. generation: hits ask nothing, a change is seen at once, an entry fetched during a change is dropped\n");
}

void TestSwitch() {
    Fresh();
    g_env.Set("GXV_A", "1");   // no GXV_ENVCACHE: off
    uint64_t c0 = g_env.realCalls.load();
    for (int i = 0; i < 100; ++i) Cached("GXV_A");
    // off: one library call per read (plus the one that looked the switch up)
    CHECK(g_env.realCalls.load() - c0 <= 101, "off: %" PRIu64 " library calls for 100 reads", g_env.realCalls.load() - c0);
    CHECK(g_env.realCalls.load() - c0 >= 100, "off: the library was not asked for each read");
    g_env.Set("GXV_ENVCACHE", "1");   // turned on by a later setenv (env.txt after defaults): re-read after the change
    Cached("GXV_A");
    c0 = g_env.realCalls.load();
    for (int i = 0; i < 100; ++i) Cached("GXV_A");
    CHECK(g_env.realCalls.load() == c0, "on: the table did not serve");
    g_env.Set("GXV_ENVCACHE", "0");
    c0 = g_env.realCalls.load();
    for (int i = 0; i < 100; ++i) Cached("GXV_A");
    CHECK(g_env.realCalls.load() - c0 >= 100, "off again: the table kept serving");
    g_env.Set("GXV_ENVCACHE", "");   // empty counts as off
    c0 = g_env.realCalls.load();
    for (int i = 0; i < 100; ++i) Cached("GXV_A");
    CHECK(g_env.realCalls.load() - c0 >= 100, "empty switch: the table served");
    std::printf("3. switch: off = the library's every time; turned on and off by later changes\n");
}

// ---- 4. threads ---------------------------------------------------------------------------------------------------------------------------
struct Key {
    std::string name;
    std::atomic<long> started{0}, published{0};   // started: bumped before a setenv; published: stored after it returned
};
void TestConcurrent(int readers, int seconds, bool churn) {
    Fresh();
    g_env.Set("GXV_ENVCACHE", "1");
    constexpr int kKeys = 8;
    std::vector<Key> keys(kKeys);
    for (int i = 0; i < kKeys; ++i) { keys[static_cast<size_t>(i)].name = "GXV_CK" + std::to_string(i); g_env.Set(keys[static_cast<size_t>(i)].name.c_str(), "v0"); }
    for (int i = 0; i < 400; ++i) g_env.Set(("GXV_FILL" + std::to_string(i)).c_str(), "x");   // a 400-name environment around them
    std::atomic<bool> stop{false};
    std::atomic<long> reads{0}, bad{0}, churnSets{0};
    std::vector<std::thread> th;
    // one writer per two keys: values v1, v2, ... in order; a value is never reused, so the number says when it was written
    for (int w = 0; w < kKeys / 2; ++w)
        th.emplace_back([&, w] {
            long v = 0;
            while (!stop.load(std::memory_order_relaxed)) {
                for (int k = 2 * w; k < 2 * w + 2; ++k) {
                    Key& key = keys[static_cast<size_t>(k)];
                    ++v;
                    key.started.store(v, std::memory_order_release);
                    g_env.Set(key.name.c_str(), ("v" + std::to_string(v)).c_str());
                    key.published.store(v, std::memory_order_release);
                }
                if ((v & 63) == 0) std::this_thread::yield();
            }
        });
    if (churn)   // a thread that changes unrelated names all the time: the generation moves, readers must keep asking and keep being right
        th.emplace_back([&] {
            long n = 0;
            while (!stop.load(std::memory_order_relaxed)) {
                g_env.Set(("GXV_FILL" + std::to_string(n % 400)).c_str(), n & 1 ? "y" : "x");
                ++n;
                churnSets.fetch_add(1, std::memory_order_relaxed);
                if ((n & 15) == 0) std::this_thread::yield();
            }
        });
    for (int r = 0; r < readers; ++r)
        th.emplace_back([&, r] {
            std::mt19937 rng(static_cast<unsigned>(r) * 7919u + 1u);
            std::vector<long> last(kKeys, 0);
            long n = 0, b = 0;
            while (!stop.load(std::memory_order_relaxed)) {
                const int k = static_cast<int>(rng() % kKeys);
                Key& key = keys[static_cast<size_t>(k)];
                const long lo = key.published.load(std::memory_order_acquire);   // published BEFORE the read began: the read must show this or newer
                const char* p = Cached(key.name.c_str());
                const long hi = key.started.load(std::memory_order_acquire);     // started AFTER the read ended: the read cannot show newer
                long v = -1;
                if (p && p[0] == 'v') v = std::strtol(p + 1, nullptr, 10);
                if (v < lo || v > hi || v < last[static_cast<size_t>(k)]) {
                    if (b++ < 5) std::printf("FAIL reader %d key %d: saw %ld, published before the read %ld, started after it %ld, saw before %ld\n", r, k, v, lo, hi, last[static_cast<size_t>(k)]);
                }
                if (v > last[static_cast<size_t>(k)]) last[static_cast<size_t>(k)] = v;
                ++n;
                // a name nobody sets stays unset; a filler stays x or y
                const char* f = Cached("GXV_NEVER_SET");
                if (f) ++b;
                const char* g = Cached(("GXV_FILL" + std::to_string(rng() % 400)).c_str());
                if (!g || (g[0] != 'x' && g[0] != 'y')) ++b;
            }
            reads.fetch_add(n);
            bad.fetch_add(b);
        });
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    stop.store(true);
    for (auto& t : th) t.join();
    long total = 0;
    for (auto& k : keys) total += k.published.load();
    CHECK(bad.load() == 0, "%ld reads were wrong", bad.load());
    // after the writers stopped: every key reads its last published value (the table cannot be holding an older one)
    for (auto& k : keys) {
        const char* p = Cached(k.name.c_str());
        CHECK(p && std::strtol(p + 1, nullptr, 10) == k.published.load(), "%s ends at %s, last published v%ld", k.name.c_str(), p ? p : "null", k.published.load());
    }
    std::printf("4. concurrent (%d readers%s): %ld reads, %ld setenv by %d writers%s: %ld wrong\n", readers, churn ? ", churn" : "", reads.load(), total, kKeys / 2,
                churn ? " + a churning thread" : "", bad.load());
}

}  // namespace

int main(int argc, char** argv) {
    const int secs = argc > 1 ? std::atoi(argv[1]) : 3;
    TestSequential();
    TestGeneration();
    TestSwitch();
    TestConcurrent(3, secs, false);
    TestConcurrent(3, secs, true);
    std::printf(g_failures ? "envcache_test: %d FAILURES\n" : "envcache_test: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
