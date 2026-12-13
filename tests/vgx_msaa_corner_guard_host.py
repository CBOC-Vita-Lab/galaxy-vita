"""Compile and exercise the actual CornerNextPicture body with host stubs."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "platform/vgx/src/vgx_draw.cpp").read_text()
def function(decl):
    start = source.index(decl + " {")
    return source[start:source.index("\n}", start) + 2]

body = "\n".join(function(decl) for decl in (
    "inline bool CornerPassActive()", "inline bool SfBoundsWanted()", "void CornerNextPicture()"))

fixture = r'''#include <cassert>
#include <cstdlib>
#include <cstring>
#include <atomic>
struct EfbRect { int x = 0, y = 0, w = 160, h = 160; };
struct RenderState { int scX = 0, scY = 0, scW = 960, scH = 544; };
struct { RenderState rs; } cur;
struct Track { bool have = false; EfbRect rm; };
static std::atomic<int> g_cpAutoOff{0};
static bool g_skipMsaaCorner = false;
static Track g_cornerTrack, g_cpRm;
static int samples = 1, mode = 1, logs = 0;
static bool stencil, shadow;
bool SsTileWanted() { return stencil; }
bool ShadowFillOn() { return shadow; }
int EnvInt(const char* key, int fallback) {
    const char* value = std::getenv(key);
    return value ? std::atoi(value) : fallback;
}
int Samples() { return samples; }
int (*port_vgx_efb_samples)() = Samples;
int CornerPassMode() { return mode; }
void LogSummary(const char*, ...) { ++logs; }
void (*port_log_summary)(const char*, ...) = LogSummary;
'''

main = r'''int main(int argc, char** argv) {
    assert(argc == 2);
    if (!std::strcmp(argv[1], "cycle")) {
        samples = 1; g_cornerTrack.have = g_cpRm.have = true;
        CornerNextPicture();
        assert(!g_skipMsaaCorner && g_cornerTrack.have && g_cpRm.have);
        assert(SfBoundsWanted());
        samples = 2; CornerNextPicture();
        assert(g_skipMsaaCorner && !g_cornerTrack.have && !g_cpRm.have);
        g_cornerTrack.have = g_cpRm.have = true; // cannot leak across the guarded interval
        assert(!SfBoundsWanted());
        stencil = true;
        assert(SfBoundsWanted());
        stencil = false; shadow = true;
        assert(SfBoundsWanted());
        shadow = false;
        samples = 1; CornerNextPicture();
        assert(!g_skipMsaaCorner && !g_cornerTrack.have && !g_cpRm.have);
        assert(logs == 2 && !SfBoundsWanted());
    } else if (!std::strcmp(argv[1], "default")) {
        samples = 2; g_cornerTrack.have = g_cpRm.have = true;
        CornerNextPicture();
        assert(!g_skipMsaaCorner && g_cornerTrack.have && g_cpRm.have && logs == 0);
        assert(SfBoundsWanted());
    } else if (!std::strcmp(argv[1], "false")) {
        samples = 2; g_cornerTrack.have = g_cpRm.have = true;
        CornerNextPicture();
        assert(!g_skipMsaaCorner && g_cornerTrack.have && g_cpRm.have && logs == 0);
        assert(SfBoundsWanted());
    } else if (!std::strcmp(argv[1], "other-mode")) {
        samples = 4; mode = 2; g_cornerTrack.have = g_cpRm.have = true;
        CornerNextPicture();
        assert(!g_skipMsaaCorner && g_cornerTrack.have && g_cpRm.have && logs == 0);
        assert(SfBoundsWanted());
    } else return 2;
}
'''

with tempfile.TemporaryDirectory(prefix="msaa-corner-") as tmp:
    cpp = Path(tmp) / "fixture.cpp"
    exe = Path(tmp) / "fixture"
    cpp.write_text(fixture + body + main)
    subprocess.run([os.environ.get("CXX", "clang++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", str(cpp), "-o", str(exe)], check=True)
    for case, setting in (("cycle", "1"), ("default", None), ("false", "0"), ("other-mode", "1")):
        env = os.environ.copy()
        env.pop("GXV_MSAA_CORNER_GUARD", None)
        if setting is not None:
            env["GXV_MSAA_CORNER_GUARD"] = setting
        subprocess.run([str(exe), case], env=env, check=True)
print("PASS actual CornerNextPicture host fixture: 1x->2x->1x invalidation, default/off, mode 2, stencil state preserved")
