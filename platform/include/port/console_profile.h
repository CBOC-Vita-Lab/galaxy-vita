// The separate default set of a console with less CPU than the one the port is tuned on (500 MHz and four cores).
// Pure selection logic (tests/console_profile_test.cpp); vita/vgx-game/entry.cpp measures the console and writes the values.
//
// Two facts, measured, not asked: the ARM clock (the loop in entry.cpp: 496-500 with a clock plug-in, 440-444 without one) and
// whether the fourth core is proven (port/core_layout.h: CapUnlocker). They are independent: overclocked without the fourth core,
// and the fourth core without an overclock, are both possible. The GPU runs at 222 MHz on every one, so nothing here touches it.
// A PS TV is the same hardware on a larger screen: it is reported, and gets the same set, so nothing added here may rest on the
// 5-inch screen.
//
//   GXV_CONSOLE_PROFILE=1 (default): the set below, each value only where env.txt set none; =0: nothing.
#pragma once

namespace port::consoleprofile {

constexpr unsigned kOverclockedMHz = 470;  // (the same limit DeferredArmClockRequest uses)

enum class Class : unsigned char {
    Full,      // overclocked and four cores: what every default was measured on
    NoCore3,   // overclocked, three cores
    NoClock,   // four cores, 444 MHz
    Stock,     // 444 MHz and three cores
    Unknown,   // no clock reading: treated as Full (nothing changes)
};

inline Class Classify(unsigned armMHz, bool core3) {
    if (armMHz == 0) return Class::Unknown;
    const bool oc = armMHz >= kOverclockedMHz;
    if (oc) return core3 ? Class::Full : Class::NoCore3;
    return core3 ? Class::NoClock : Class::Stock;
}

inline const char* Name(Class c) {
    switch (c) {
    case Class::Full: return "overclocked, four cores";
    case Class::NoCore3: return "overclocked, three cores";
    case Class::NoClock: return "444 MHz, four cores";
    case Class::Stock: return "444 MHz, three cores";
    default: return "clock unknown";
    }
}

inline bool Reduced(Class c) { return c == Class::NoCore3 || c == Class::NoClock || c == Class::Stock; }

struct Value { const char* name; const char* value; };

// The governors of the far-detail cuts (port/fegov.h) wait for one hot 5 s window instead of two before they raise a level: on
// less CPU the view that needs it is over budget by more, and ten seconds of it are ten seconds below 60. The levels, the budgets
// and the way back are unchanged, so nothing is cut that the full console would not cut in the same view.
inline constexpr Value kReducedSet[] = {
    {"GXV_FE_GOV_UP", "1"},
    {"GXV_GAME_GOV_UP", "1"},
};

// `set(name, value)` must keep a value that is already there. Returns how many were handed to it.
template <class Get, class Set> int Apply(Class c, Get get, Set set) {
    const char* sw = get("GXV_CONSOLE_PROFILE");
    if (sw && sw[0] == '0' && sw[1] == 0) return 0;
    if (!Reduced(c)) return 0;
    int n = 0;
    for (const Value& v : kReducedSet) {
        const char* cur = get(v.name);
        if (cur && *cur) continue;
        set(v.name, v.value);
        ++n;
    }
    return n;
}

}  // namespace port::consoleprofile
