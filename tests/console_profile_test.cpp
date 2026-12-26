// Host test of the console's default set (platform/include/port/console_profile.h): which console gets it, and that a value
// env.txt set stays. No kernel: the clock and the fourth core are arguments.
#include "port/console_profile.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

using namespace port::consoleprofile;

static void Require(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}

static std::map<std::string, std::string> gEnv;
static const char* Get(const char* name) {
    const auto it = gEnv.find(name);
    return it == gEnv.end() ? nullptr : it->second.c_str();
}
static void Set(const char* name, const char* value) { gEnv.emplace(name, value); }

int main() {
    Require(Classify(0, true) == Class::Unknown && Classify(0, false) == Class::Unknown, "no reading is unknown");
    Require(Classify(496, true) == Class::Full && Classify(500, true) == Class::Full, "overclock + fourth core");
    Require(Classify(494, false) == Class::NoCore3, "overclock without the fourth core");
    Require(Classify(442, true) == Class::NoClock && Classify(436, true) == Class::NoClock, "fourth core without overclock");
    Require(Classify(444, false) == Class::Stock && Classify(333, false) == Class::Stock, "stock, and slower than stock");
    Require(Classify(kOverclockedMHz, false) == Class::NoCore3 && Classify(kOverclockedMHz - 1, false) == Class::Stock, "the limit");

    for (Class c : {Class::Full, Class::Unknown}) {
        gEnv.clear();
        Require(Apply(c, Get, Set) == 0 && gEnv.empty(), "the tuned console and an unknown one are left alone");
    }
    for (Class c : {Class::NoCore3, Class::NoClock, Class::Stock}) {
        gEnv.clear();
        Require(Apply(c, Get, Set) == 2, "both values on a reduced console");
        Require(gEnv["GXV_FE_GOV_UP"] == "1" && gEnv["GXV_GAME_GOV_UP"] == "1", "the values");
        Require(Apply(c, Get, Set) == 0, "a second call changes nothing");
    }
    gEnv = {{"GXV_FE_GOV_UP", "4"}};
    Require(Apply(Class::Stock, Get, Set) == 1 && gEnv["GXV_FE_GOV_UP"] == "4" && gEnv["GXV_GAME_GOV_UP"] == "1", "env.txt wins");
    gEnv = {{"GXV_CONSOLE_PROFILE", "0"}};
    Require(Apply(Class::Stock, Get, Set) == 0 && gEnv.size() == 1, "the switch turns it off");
    gEnv = {{"GXV_CONSOLE_PROFILE", "1"}};
    Require(Apply(Class::Stock, Get, Set) == 2, "1 is the default");
    std::puts("console_profile: ok");
    return 0;
}
