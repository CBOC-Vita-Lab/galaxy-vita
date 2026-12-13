// robust-io: host proof of port/io_retry.h (a transient open failure is retried with 5/10/15 ms pauses; other errors and a persistent failure are not waited for forever).
// g++ -std=c++17 -Iplatform/include tests/io_retry.cpp -o /tmp/io_retry && /tmp/io_retry
#include "port/io_retry.h"

#include <vector>

using namespace port::ioretry;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static int gCalls = 0, gFailFirst = 0, gErr = ENODEV;
static std::vector<unsigned> gSleeps;
static FILE* Open(const char* p, const char* m) {
    if (gCalls++ < gFailFirst) { errno = gErr; return nullptr; }
    return std::fopen(p, m);
}
static void Sleep(unsigned ms) { gSleeps.push_back(ms); }
static Ops Fake() { Ops o; o.open = Open; o.sleepMs = Sleep; return o; }
static void Reset(int failFirst, int err) { gCalls = 0; gFailFirst = failFirst; gErr = err; gSleeps.clear(); }

int main() {
    // 1. one transient failure, then success: one pause of 5 ms
    Reset(1, ENODEV);
    FILE* f = OpenRetry("/dev/null", "rb", Fake());
    CHECK(f && gCalls == 2 && gSleeps.size() == 1 && gSleeps[0] == 5);
    if (f) std::fclose(f);
    // 2. three transient failures: 5/10/15 ms, the fourth try opens
    Reset(3, EIO);
    f = OpenRetry("/dev/null", "rb", Fake());
    CHECK(f && gCalls == 4 && gSleeps.size() == 3 && gSleeps[0] == 5 && gSleeps[1] == 10 && gSleeps[2] == 15);
    if (f) std::fclose(f);
    // 3. a failure that never ends: gives up after the fourth try
    Reset(100, ENODEV);
    CHECK(!OpenRetry("/dev/null", "rb", Fake()) && gCalls == 4);
    // 4. an error that is not transient (no space, no permission): no retry, no wait
    Reset(100, ENOSPC);
    CHECK(!OpenRetry("/dev/null", "rb", Fake()) && gCalls == 1 && gSleeps.empty());
    // 5. strikes: the third failed round in a row gives up; a success in between starts over
    Strikes s;
    CHECK(!s.Fail() && !s.Fail());
    s.Ok();
    CHECK(!s.Fail() && !s.Fail() && s.Fail());
    std::printf(fails ? "io_retry: %d FAILED\n" : "io_retry: all passed\n", fails);
    return fails ? 1 : 0;
}
