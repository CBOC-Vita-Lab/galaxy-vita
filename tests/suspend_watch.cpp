// port/suspend_watch.h: "suspended for N s, resumed" against a clock that was set, and how the previous run ended from the end of its log.
// With file names as arguments: prints what EndOfRun says of each (real logs).
#include "port/suspend_watch.h"
#include <cstdio>
#include <cstdlib>
#include <string>

using port::EndOfRun;
using port::RunEnd;
using Seen = port::SuspendWatch::Seen;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static RunEnd End(const std::string& s) { return EndOfRun(s.data(), s.size()); }

int main(int argc, char** argv) {
    if (argc > 1) {
        for (int i = 1; i < argc; ++i) {
            FILE* f = std::fopen(argv[i], "rb");
            if (!f) continue;
            static char tail[8192];
            std::fseek(f, 0, SEEK_END);
            const long size = std::ftell(f);
            std::fseek(f, size > 8192 ? size - 8192 : 0, SEEK_SET);
            const size_t n = std::fread(tail, 1, sizeof tail, f);
            std::fclose(f);
            std::printf("%s: %s\n", argv[i], port::EndOfRunText(EndOfRun(tail, n)));
        }
        return 0;
    }
    uint64_t t = 63000000000000000ull;
    port::SuspendWatch w;
    for (int i = 0; i < 100; ++i) CHECK(w.Look(t += 100000, false) == Seen::Nothing);
    CHECK(w.Look(t += 700000, false) == Seen::Nothing);              // a slow look is no suspend
    CHECK(w.Look(t += 63000000, true) == Seen::Resumed && w.Seconds() == 63);
    CHECK(w.Look(t += 100000, true) == Seen::Nothing);               // a second report of the same resume says nothing more
    CHECK(w.Look(t += 5000000, false) == Seen::Nothing);             // the report comes two looks later
    CHECK(w.Look(t += 100000, false) == Seen::Nothing);
    CHECK(w.Look(t += 100000, true) == Seen::Resumed && w.Seconds() == 5);
    int said = 0;
    w.Look(t += 3600000000ull, false);                               // the console set its clock
    for (int i = 0; i < 30; ++i) if (w.Look(t += 100000, false) == Seen::ClockOnly) { ++said; CHECK(w.Seconds() == 3600); }
    CHECK(said == 1);
    CHECK(w.Look(t -= 7200000000ull, false) == Seen::Nothing);       // set back
    CHECK(w.Look(0, false) == Seen::Nothing && w.Look(t += 100000, false) == Seen::Nothing);  // a clock that could not be read

    const std::string play = "10:00:00.000 floor: 5.0 s, 300 pictures\n10:00:05.000 limits: 300 pictures\n";
    const std::string away = "10:00:05.100 power: suspend callback (0x00500000)\n";
    CHECK(End("") == RunEnd::Unknown);
    CHECK(End(play) == RunEnd::Cut);
    CHECK(End(play + away) == RunEnd::WhileAway);
    CHECK(End(play + away + "10:00:05.150 hitch: 1\n") == RunEnd::WhileAway);
    CHECK(End(play + away + "10:01:08.000 power: suspended for 63 s, resumed (the same run goes on)\n" + play) == RunEnd::Cut);
    CHECK(End(play + away + "10:01:08.000 power: app resume callback (0x00200000)\n") == RunEnd::Cut);
    std::string on = away;
    for (int i = 0; i < 60; ++i) on += "10:00:06.000 floor: 5.0 s\n";
    CHECK(End(on) == RunEnd::Cut);                                   // the start-up report of 3.2.4 and older, and the game went on
    CHECK(End("10:00:00.000 power: state at start 0x00401000 (not a suspend)\n" + play) == RunEnd::Cut);
    CHECK(End(play + "10:00:06.000 exit: sceKernelExitProcess(0) called from 0x81000000\n10:00:06.001 launchguard: cleared (clean exit)\n") == RunEnd::Exit);
    CHECK(End(play + "10:00:06.000 settings: restarting the game (asked for in Settings)\n") == RunEnd::Restart);
    CHECK(End(play + "10:00:06.000 settings: restarting the game (asked for in Settings)\n10:00:06.000 settings: restart returned 0x80020000; saved\n") == RunEnd::Cut);
    CHECK(End(play + "10:00:06.000 FATAL: abort() called from 0x81000000\n10:00:06.000 exit: x\n") == RunEnd::Fatal);
    CHECK(End("spend callback (0x00500000)\n" + play + "10:00:05.100 power: suspend call") == RunEnd::Cut);  // cut lines at both ends
    std::printf(failures ? "suspend watch: %d FAILED\n" : "suspend watch: PASS\n", failures);
    return failures != 0;
}
