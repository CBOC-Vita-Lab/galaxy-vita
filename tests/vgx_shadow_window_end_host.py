"""Compile and exercise the actual shadow-window bound helper with host stubs."""
import os
from pathlib import Path
import re
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
source = (root / "platform/vgx/src/vgx_draw.cpp").read_text()


def function(decl):
    start = source.index(decl + " {")
    depth = 0
    for pos in range(source.index("{", start), len(source)):
        if source[pos] == "{":
            depth += 1
        elif source[pos] == "}":
            depth -= 1
            if depth == 0:
                return source[start:pos + 1]
    raise AssertionError(f"unterminated function: {decl}")


helper = function("static size_t ShadowWindowEnd(const CmdBuf& buf)")

# These are deliberately separate from the extracted helper: they protect the
# distinction between bounded classification and whole-buffer hazard checks.
stencil = function("void ShadowStencilPass(size_t windowEnd)")
gate = function("void SilhGatePass(size_t windowEnd)")
assert re.search(r"for \(size_t i = 0; i < n && !g_ssStale\.empty\(\); \+\+i\)", stencil)
assert "std::min(n, windowEnd)" in stencil and "std::min(n, windowEnd)" in gate
assert re.search(r"for \(size_t q = 0; q < n && !other", stencil)
assert re.search(r"for \(size_t q = 0; q < n && !other", gate)
assert "for (; j < n; ++j)" in stencil and "for (; j < n; ++j)" in gate

fixture = r'''#include <cassert>
#include <cstddef>
#include <vector>
enum { CMD_OTHER, CMD_SET_TARGET, CMD_COPY_TEX };
struct Cmd { int type; unsigned arg; };
struct Mat { float m[4][4]{}; };
struct CopyTexCmd {
    struct { int x=0, y=0, w=64, h=64; } src;
    int dstW=64, dstH=64;
    unsigned srcTex=0;
    bool fromPass=false, depth=false, fill=false;
    unsigned texId=1;
    Mat mat{};
};
struct CmdBuf { std::vector<Cmd> cmds; std::vector<CopyTexCmd> copyTex; };
bool SsMatIsAlpha(const CopyTexCmd& c) {
    for (int r=0; r<4; ++r) for (int col=0; col<4; ++col) {
        const float v=c.mat.m[r][col];
        if (col<3 && v!=0.0f) return false;
        if (col==3 && v!=0.0f && v!=1.0f) return false;
    }
    return c.mat.m[3][3]==1.0f;
}
static CopyTexCmd capture() {
    CopyTexCmd c;
    c.mat.m[3][3]=1.0f;
    return c;
}
'''

main = r'''int main() {
    CmdBuf b;
    b.copyTex.push_back(capture());
    b.cmds={{CMD_OTHER,0},{CMD_COPY_TEX,0},{CMD_OTHER,0},{CMD_OTHER,0}};
    assert(ShadowWindowEnd(b)==2); // later commands without a capture are outside classification

    b.copyTex.push_back(capture());
    b.cmds.push_back({CMD_COPY_TEX,1});
    assert(ShadowWindowEnd(b)==5); // last eligible endpoint wins

    b.cmds.push_back({CMD_SET_TARGET,0});
    b.cmds.push_back({CMD_OTHER,0});
    assert(ShadowWindowEnd(b)==6); // target boundary is included; following unrelated work is not

    b.copyTex.push_back(capture());
    b.cmds.push_back({CMD_COPY_TEX,2});
    assert(ShadowWindowEnd(b)==8); // captures after a target remain discoverable (new target dimensions)

    b.copyTex[2].srcTex=88; // hazard/source-texture copies are not endpoints
    assert(ShadowWindowEnd(b)==6);
    b.copyTex[2]=capture();
    b.copyTex[2].src.x=1;
    assert(ShadowWindowEnd(b)==6);
    b.copyTex[2]=capture();
    b.copyTex[2].mat.m[0][0]=1.0f; // non-alpha matrix
    assert(ShadowWindowEnd(b)==6);

    b.copyTex[2]=capture();
    b.copyTex[2].texId=0;
    assert(ShadowWindowEnd(b)==6);

    b.copyTex[2]=capture();
    b.copyTex[2].fromPass=true;
    assert(ShadowWindowEnd(b)==6);

    b.copyTex[2]=capture();
    b.cmds.erase(b.cmds.begin()); // prior gate mutation/drop: recomputing bound tracks shifted commands
    assert(ShadowWindowEnd(b)==7);

    b.cmds={{CMD_OTHER,0},{CMD_SET_TARGET,0},{CMD_OTHER,0}};
    assert(ShadowWindowEnd(b)==2); // no capture: only retain the latest target boundary

    b.cmds={{CMD_OTHER,0},{CMD_OTHER,0}};
    assert(ShadowWindowEnd(b)==0); // no target and no possible capture
}
'''

with tempfile.TemporaryDirectory(prefix="vgx-shadow-window-") as tmp:
    cpp = Path(tmp) / "fixture.cpp"
    exe = Path(tmp) / "fixture"
    cpp.write_text(fixture + helper + main)
    subprocess.run([os.environ.get("CXX", "clang++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

print("PASS actual ShadowWindowEnd helper; whole-buffer stale/read/fill hazard checks remain unbounded")
