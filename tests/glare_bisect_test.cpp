// GXV_GLARE_BISECT's schedule (platform/include/port/glare_bisect.h): off without the switch; one step after the other, each for the same time, round and round.
#include "port/glare_bisect.h"
#include <cstdio>
#include <cstring>
int main(int argc, char**) {
    using namespace port::glarebisect;
    int bad = 0;
#define CHECK(c) do { if (!(c)) { ++bad; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
    if (argc == 1) { // no switch
        CHECK(Seconds() == 0.0f && !Turn(5.0) && Now() == kShipped);
    } else { // GXV_GLARE_BISECT=4
        CHECK(Seconds() == 4.0f && Now() == kShipped);
        int changes = 0;
        for (int turn = 0; turn < 60 * 4 * kSteps + 60; ++turn) {
            changes += Turn(turn / 60.0);
            CHECK(Now() == (turn / 240) % kSteps);
            CHECK(Is(static_cast<Step>(Now())) && std::strcmp(Name(Now()), "?") != 0);
        }
        CHECK(changes == kSteps && Now() == kShipped); // (every step once, then step 0 again)
    }
    CHECK(StepAt(-1.0, 4.0f) == 0 && StepAt(7.9, 4.0f) == 1 && std::strcmp(Name(kSteps), "?") == 0);
    std::printf(bad ? "glare bisect: FAILED\n" : "glare bisect: ok\n");
    return bad != 0;
}
