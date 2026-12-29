// tools/test_water_leg.sh: the "@cold" / "@water" test legs (platform/include/port/water_leg.h).
#include "port/water_leg.h"
#include <cstdio>
using namespace port::waterleg;
static int bad = 0;
#define CHECK(c) do { if (!(c)) { ++bad; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main() {
    CHECK(!Parse(nullptr).on && !Parse("").on && !Parse("boss:600").on && !Parse("10/20/30").on && !Parse("colder").on && !Parse("waterfall:2").on);
    Spec s = Parse("cold");
    CHECK(s.on && s.coldOnly && s.area == 1 && s.depth == 200.0f && s.seconds == 12.0f);
    s = Parse("water:3:150:5");
    CHECK(s.on && !s.coldOnly && s.area == 3 && s.depth == 150.0f && s.seconds == 5.0f);
    s = Parse("cold::300");   // (an empty field keeps its default)
    CHECK(s.on && s.area == 1 && s.depth == 300.0f && s.seconds == 12.0f);
    s = Parse("cold:0:-4:0");
    CHECK(s.on && s.area == 1 && s.depth == 200.0f && s.seconds == 12.0f);
    s = Parse("cold:1:200:5");
    int in = 0, out = 0, wet = 0;
    for (unsigned t = 0; t < 1200; ++t) {
        const Event e = At(s, t);
        in += e == kIn;
        out += e == kOut;
        wet += InWater(s, t);
        if (e != kNone) CHECK(t % 300 == 0 && (e == kIn) == InWater(s, t));
    }
    CHECK(in == 2 && out == 2 && wet == 600 && At(s, 0) == kIn && At(s, 300) == kOut);
    CHECK(At(Spec(), 0) == kNone && !InWater(Spec(), 0));
    CHECK(DepthIn(1000.0f, 200.0f) == 200.0f && DepthIn(160.0f, 200.0f) == 120.0f && DepthIn(0.0f, 200.0f) == 200.0f);
    std::printf(bad ? "water leg: FAILED\n" : "water leg: ok\n");
    return bad != 0;
}
