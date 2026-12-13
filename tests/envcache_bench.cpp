// envcache micro-benchmark: the cost of one getenv of a switch, with a 500-name environment (the console's, after entry.cpp's defaults), through
//   library   the C library's getenv, as every site calls it today
//   off       the wrapper with GXV_ENVCACHE=0 (two loads, a compare, the library's call)
//   table     the wrapper with GXV_ENVCACHE=1, every name already in the table (the steady state)
//   mixed     table, with a setenv of an unrelated name every 1000 reads (the generation moves: each name is fetched once more after it)
// The names are the shapes the port reads: set (early and late in the array), and not set (the walk's worst case: the whole array).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "port/env_cache.h"

struct Lib {
    const char* operator()(const char* n) const { return std::getenv(n); }
};
static double Run(const char* label, const std::vector<std::string>& names, long iters, int mode, double base) {
    volatile const char* sink = nullptr;
    const auto t0 = std::chrono::steady_clock::now();
    for (long i = 0; i < iters; ++i) {
        const char* n = names[static_cast<size_t>(i) % names.size()].c_str();
        if (mode == 0) sink = std::getenv(n);
        else sink = port::envcache::Lookup(n, Lib{});
        if (mode == 3 && i % 1000 == 999) { setenv("GXV_UNRELATED", (i & 1) ? "a" : "b", 1); port::envcache::NoteChange(); }
    }
    const auto t1 = std::chrono::steady_clock::now();
    (void)sink;
    const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(iters);
    std::printf("  %-8s %8.1f ns / getenv%s\n", label, ns, base > 0 ? ("   (" + std::to_string(base / ns).substr(0, 5) + "x faster than the library)").c_str() : "");
    return ns;
}
int main() {
    for (int i = 0; i < 500; ++i) setenv(("GXV_BENCH_SWITCH_" + std::to_string(i)).c_str(), std::to_string(i).c_str(), 1);
    std::vector<std::string> names = {"GXV_BENCH_SWITCH_3", "GXV_BENCH_SWITCH_250", "GXV_BENCH_SWITCH_499", "GXV_HRW_FRESH_VIEW", "GXV_PB_DEMO", "GXV_POPIN_LOG",
                                      "GXV_CLIPCENSUS", "GXV_THINFADE_TICKS", "PETARI_MOVIE", "GXV_ANIM_PROF", "GXV_PAR_PRIO", "GXV_MATCALM_RUNS"};
    const long iters = 4000000;
    std::printf("environment: %d names; %zu names read round-robin (3 set, %zu not set)\n", 500 + 1, names.size(), names.size() - 3);
    port::envcache::ResetForTest();
    const double lib = Run("library", names, iters, 0, 0);
    Run("off", names, iters, 1, lib);                          // GXV_ENVCACHE unset
    setenv("GXV_ENVCACHE", "1", 1);
    port::envcache::NoteChange();
    Run("table", names, iters, 1, lib);
    Run("mixed", names, iters, 3, lib);
    // the same for a single name that is not set (a switch with no value: the common case), worst case for the library
    std::vector<std::string> one = {"GXV_MATCALM_RUNS"};
    std::printf("one name, not set:\n");
    const double lib1 = Run("library", one, iters, 0, 0);
    Run("table", one, iters, 1, lib1);
    return 0;
}
