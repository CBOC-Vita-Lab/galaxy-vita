// GXV_AUTOMIP_MIRROR through the real texture cache: a cut-out texture (RGB5A3, 64 x 64) given the port's own mip levels is stored linear on the Vita, where the GPU cannot
// mirror. Drawn with a MIRROR wrap it must stay one level (stored swizzled), also when a bind or a warm-up without the mirror came first; a repeated or clamped one keeps its levels.
//   GXV_AUTOMIP=1 GXV_AUTOMIP_ALPHA=1 vgx_automip_mirror fixed     GXV_AUTOMIP_MIRROR=1 ... vgx_automip_mirror old
#include "vgx_state.h"
#include "vgx_texdecode.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
namespace hle { void RegisterGuestRam(const void* hostBase, uint32_t size); }
}
namespace {
void Require(bool ok, const char* why) { if (!ok) { std::printf("FAIL: %s\n", why); std::exit(1); } }
alignas(4096) uint8_t g_ram[1u << 18];
size_t g_used = 0;
uint8_t* Leaf(int seed) { // RGB5A3, 4x4 tiles, big endian: green where the leaf is, see-through elsewhere
    uint8_t* p = g_ram + g_used;
    size_t o = 0;
    for (int ty = 0; ty < 64; ty += 4) for (int tx = 0; tx < 64; tx += 4) for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x, o += 2) {
        const int px = tx + x, py = ty + y;
        const uint16_t v = (px + py * 2 + seed) % 23 < 14 ? uint16_t(0x8000 | (px & 31) << 10 | 0x1F << 5 | (py & 31)) : uint16_t(0);
        p[o] = uint8_t(v >> 8); p[o + 1] = uint8_t(v);
    }
    g_used += (o + 4095) & ~size_t(4095);
    return p;
}
size_t Bind(uint8_t* d, uint8_t ws, uint8_t wt, bool* mirror) { // the levels of the texture's last upload
    auto& s = vgx::g.tex[0];
    s.valid = true; s.avail = 64 * 64 * 2;
    s.obj.data = d; s.obj.width = s.obj.height = 64; s.obj.format = 5; s.obj.wrapS = ws; s.obj.wrapT = wt; s.obj.minFilter = vgx::FILT_LINEAR; s.obj.magFilter = 1;
    vgx::TexBind b; uint16_t w = 0, h = 0;
    Require(vgx::ResolveTexture(0, b, w, h), "resolved");
    Require(b.wrapS == ws && b.wrapT == wt, "the wrap the game asked for");
    size_t levels = 0;
    for (const auto& u : vgx::Pending().uploads) if (u.texId == b.texId) { levels = u.levels.size(); *mirror = u.mirrorWrap; }
    return levels;
}
}
int main(int argc, char** argv) {
    const bool fixed = argc == 2 && std::string(argv[1]) == "fixed";
    vgx::hle::RegisterGuestRam(g_ram, sizeof g_ram);
    vgx::ResetState(); vgx::g.bpTexStale = 0; vgx::Pending().clear();
    const uint8_t M = vgx::WRAP_MIRROR, C = vgx::WRAP_CLAMP, R = vgx::WRAP_REPEAT;
    bool m = false;
    uint8_t *a = Leaf(0), *b = Leaf(5), *c = Leaf(9), *d = Leaf(13);
    const size_t first = Bind(a, M, C, &m);
    std::printf("%s: mirrored from its first bind: %zu level(s)%s\n", argv[1], first, first > 1 && m ? ": stored linear, the mirrored half is wrong" : "");
    Require(first == (fixed ? 1u : 7u) && m, "mirrored first");
    const size_t warm = Bind(b, C, C, &m), then = Bind(b, C, M, &m);
    std::printf("%s: warmed up without the mirror: %zu levels, then drawn mirrored: %zu level(s)%s\n", argv[1], warm, then, then > 1 ? ": stored linear, the mirrored half is wrong" : "");
    Require(warm == 7 && then == (fixed ? 1u : 7u), "warmed up, then mirrored");
    const size_t ups = vgx::Pending().uploads.size();
    for (int i = 0; i < 3; ++i) { Bind(b, C, M, &m); Bind(b, C, C, &m); Bind(a, M, C, &m); }
    Require(vgx::Pending().uploads.size() == ups, "no texture goes up again and again");
    Require(Bind(c, R, R, &m) == 7 && Bind(d, C, C, &m) == 7, "a repeated and a clamped cut-out keep their levels");
    std::printf("PASS: automip mirror %s\n", argv[1]);
}
