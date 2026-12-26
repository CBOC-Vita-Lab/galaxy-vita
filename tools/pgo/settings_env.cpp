// Host helper of tools/pgo/gen_vita_env.py: what the console's Settings start-up (vita/vgx-game/settings_runtime.cpp
// port_settings_startup -> NativeStartup -> port::settings::ApplyStartup) adds to the environment on a fresh console
// (no env.txt, no settings file: the default Config, Safe Saves on), after entry.cpp's own defaults are set. The
// harness has no Settings start-up, so without this layer a profile is recorded with the start-up values of the
// picture mode (GXV_AUTOQ_TARGET=30, GXV_HRW=0, no governors ...) instead of what the console runs.
//
//   env -i <entry.cpp defaults> settings_env [60|30]    -> the whole environment afterwards, one NAME=VALUE a line
//
// 60 (default) = Performance ("Smooth Motion", the release default), 30 = Quality ("Full Detail").
// Built and run by gen_vita_env.py (clang++ -std=c++20, the four sources it names); nothing of it goes into a game build.
#include "port/mode_keys.h"
#include "port/perf312.h"
#include "port/perf_defaults.h"
#include "port/player_settings.h"
#include "port/prewarm312.h"
#include "port/quality_set.h"
#include "port/settings_launch.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern char** environ;
// the language list comes from the disc on the console; the start-up only reads it for the language row
extern "C" int port_language_count() { return 0; }
extern "C" const char* port_language_name(int) { return ""; }
extern "C" void port_language_set(const char*) {}

int main(int argc, char** argv) {
    const bool q30 = argc > 1 && std::strcmp(argv[1], "30") == 0;
    // entry.cpp takes these snapshots right after env.txt is read, before any default: a fresh console has no env.txt
    auto none = [](const char*) -> const char* { return nullptr; };
    port::qualityset::SnapshotUser(none);
    port::modekeys::SnapshotUser(none);
    port::perfdefaults::SnapshotUser(none);
    // GXV_PREWARM312's members (port/prewarm312.h FanOut: GXV_TEXWARM=1, GXV_DL_KEEP_MIB=6 ...): entry.cpp writes them before their own "0" defaults, which then
    // do not take; the generator reads those defaults only, so what the fan-out wrote is put back over them here (a fresh console has no env.txt to win).
    port::prewarm312::FanOut(port::prewarm312::ModeFromText(std::getenv("GXV_PREWARM312")), [](const char*) { return false; },
                             [](const char* name, const char* value) { setenv(name, value, 1); });
    // The 3.1.2 bundle (GXV_PERF312=1), which entry.cpp applies after its own defaults and again, for the picture, after the start-up below. It sits in
    // perf312.h, not in entry.cpp's text, so the generator did not see it: the profiles recorded up to 3.2.3 ran with the whole bundle off.
    const int perf312 = port::perf312::Bundle();
    port::perf312::Apply(perf312);
    auto c = port::settings::DefaultConfig(port::controls::GetControlApi());
    c.safeSaves = true;   // (NativeRetire: always on in 3.0)
    if (q30) c.fpsLimit = 30, c.performance60 = false;
    const auto overrides = port::settings::ApplyStartup(c, true);
    port::perf312::ApplyPicture(perf312);
    for (char** e = environ; *e; ++e) std::printf("%s\n", *e);
    std::fprintf(stderr, "settings_env: picture mode %s, %u start-up override(s)", port::settings::Mode30(c) ? "Quality (30)" : "Performance (60)",
                 static_cast< unsigned >(overrides.size()));
    for (const auto& o : overrides) std::fprintf(stderr, " %s=%s", o.key.c_str(), o.rawValue.c_str());
    std::fprintf(stderr, "\n");
    return 0;
}
