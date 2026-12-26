// GXV_NPOT_MIRROR (vgx_npotmirror.h) through the real texture cache: half an emblem (one side a power of two and mirrored, the other not) must
// show what the GX shows. Reference: the GX's own rule per axis (mirror: coord & size decides the reflection; clamp), bilinear.
//   GXV_NPOT_MIRROR=1 vgx_npot_mirror on     GXV_NPOT_MIRROR=0 vgx_npot_mirror off
#include "vgx_state.h"
#include "vgx_texdecode.h"
#include "vgx_npotmirror.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
namespace hle { void RegisterGuestRam(const void* hostBase, uint32_t size); }
extern "C" int vgx2_tex_peek(const void* slotP, uint64_t tlutHash, void* outBind, uint16_t* w, uint16_t* h, int* ret, void** entry);
}
namespace {
void Require(bool ok, const char* why) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); } }
int Wrap(int c, int n, int mode) { // the GX's rule (size - 1 as a mask)
    if (mode == vgx::WRAP_CLAMP) return std::clamp(c, 0, n - 1);
    if (mode == vgx::WRAP_MIRROR && (c & n)) c = ~c;
    return c & (n - 1);
}
double Sample(const std::vector<uint8_t>& t, int w, int h, int bpp, int ch, int ws, int wt, double u, double v) {
    const double x = u * w - 0.5, y = v * h - 0.5;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const double fx = x - x0, fy = y - y0;
    auto at = [&](int i, int j) { return double(t[(size_t(Wrap(j, h, wt)) * w + Wrap(i, w, ws)) * bpp + ch]); };
    return (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
}
// a smooth-edged blob with a band that reaches the axis of symmetry in part of the height (the emblem's mouth), as GX I8 (8 x 4 tiles)
std::vector<uint8_t> Mask(int w, int h, bool sideways) {
    std::vector<uint8_t> px(size_t(w) * h), gx(vgx::TexLevelSize(w, h, 1));
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const double a = sideways ? double(y) / h : double(x) / w, b = sideways ? double(x) / w : double(y) / h;
        const double hole = 0.75 - std::hypot(1 - a, b - 0.5) * 1.2, mouth = std::min(a - 0.5, 0.2 - std::fabs(b - 0.72));
        const double open = std::min(hole, -mouth);
        px[size_t(y) * w + x] = uint8_t(std::clamp(0.5 - open * 20, 0.0, 1.0) * 255);
    }
    size_t o = 0;
    for (int ty = 0; ty < h; ty += 4) for (int tx = 0; tx < w; tx += 8) for (int y = 0; y < 4; ++y) for (int x = 0; x < 8; ++x, ++o)
        gx[o] = (ty + y < h && tx + x < w) ? px[size_t(ty + y) * w + tx + x] : 0;
    return gx;
}
// Guest memory: what the cache's write counters know.
alignas(4096) uint8_t g_ram[1u << 20];
size_t g_used = 0;
struct Img { uint8_t* p; size_t n; };
Img Put(const std::vector<uint8_t>& v) {
    Img i{g_ram + g_used, v.size()};
    Require(g_used + v.size() <= sizeof g_ram, "guest memory");
    std::memcpy(i.p, v.data(), v.size());
    g_used = (g_used + v.size() + 63) & ~size_t(63);
    return i;
}
void Slot(const Img& d, int w, int h, uint32_t fmt, uint8_t ws, uint8_t wt) {
    auto& s = vgx::g.tex[0];
    s.valid = true; s.avail = uint32_t(d.n);
    s.obj.data = d.p; s.obj.width = uint16_t(w); s.obj.height = uint16_t(h); s.obj.format = fmt;
    s.obj.wrapS = ws; s.obj.wrapT = wt; s.obj.minFilter = vgx::FILT_LINEAR; s.obj.magFilter = 1;
}
}
int main(int argc, char** argv) {
    Require(argc == 2, "usage: on|off");
    const bool on = std::string(argv[1]) == "on";
    vgx::hle::RegisterGuestRam(g_ram, sizeof g_ram);
    vgx::ResetState(); vgx::g.bpTexStale = 0; vgx::Pending().clear();
    const int M = vgx::WRAP_MIRROR, C = vgx::WRAP_CLAMP, R = vgx::WRAP_REPEAT;
    size_t ups = 0;
    struct Case { int w, h; bool sideways; } cases[] = {{128, 120, false}, {64, 228, false}, {256, 456, false}, {120, 128, true}, {304, 64, true}};
    for (const Case& k : cases) {
        const Img d = Put(Mask(k.w, k.h, k.sideways));
        const int ws = k.sideways ? C : M, wt = k.sideways ? M : C;
        std::vector<uint8_t> src(size_t(k.w) * k.h);
        vgx::DecodeTextureI8(d.p, k.w, k.h, 1, src.data());
        vgx::TexBind b; uint16_t w = 0, h = 0;
        Slot(d, k.w, k.h, 1, uint8_t(C), uint8_t(C)); // (a warm-up binds it clamped first)
        Require(vgx::ResolveTexture(0, b, w, h) && vgx::Pending().uploads.size() == ++ups, "clamped: uploaded once");
        Require(vgx::Pending().uploads.back().width == k.w && vgx::Pending().uploads.back().height == k.h, "clamped: as it is");
        Slot(d, k.w, k.h, 1, uint8_t(ws), uint8_t(wt));
        void* entry = nullptr; int ret = 0; vgx::TexBind p; uint16_t pw = 0, ph = 0;
        Require(vgx::vgx2_tex_peek(&vgx::g.tex[0], 0, &p, &pw, &ph, &ret, &entry) == (on ? 0 : 1), "the second worker leaves the first mirrored bind to the full path");
        Require(vgx::ResolveTexture(0, b, w, h) && w == k.w && h == k.h, "mirrored: resolved, the game's size kept");
        if (on) ++ups;
        Require(vgx::Pending().uploads.size() == ups, on ? "mirrored: uploaded again once" : "off: nothing uploaded again");
        for (int i = 0; i < 3; ++i) Require(vgx::ResolveTexture(0, b, w, h) && vgx::Pending().uploads.size() == ups, "a hit afterwards");
        Require(vgx::vgx2_tex_peek(&vgx::g.tex[0], 0, &p, &pw, &ph, &ret, &entry) == 1 && p.texId == b.texId && p.wrapS == b.wrapS && p.wrapT == b.wrapT, "both paths bind alike");
        const auto& up = vgx::Pending().uploads.back();
        const int bpp = up.format == vgx::TF_I8 ? 1 : up.format == vgx::TF_LA88 ? 2 : 4;
        Require(up.levels[0].size() == size_t(up.width) * up.height * bpp, "whole level");
        if (on) Require(b.wrapS == ws && b.wrapT == wt && vgx::npotmirror::Pow2(up.width) && vgx::npotmirror::Pow2(up.height) && up.mirrorWrap, "mirror kept, both sides powers of two");
        else Require(b.wrapS == C && b.wrapT == C, "off: clamped");
        double worst = 0, sum = 0, worst2 = 0; size_t n = 0, bad2 = 0, n2 = 0;
        for (double v = 0.0013; v < (k.sideways ? 2 : 1); v += 0.0061) for (double u = 0.0017; u < (k.sideways ? 1 : 2); u += 0.0059) {
            const double e = std::fabs(Sample(up.levels[0], up.width, up.height, bpp, 0, b.wrapS, b.wrapT, u, v) - Sample(src, k.w, k.h, 1, 0, ws, wt, u, v));
            const bool second = (k.sideways ? v : u) > 1;
            worst = std::max(worst, e); sum += e; ++n;
            if (second) { ++n2; bad2 += e > 128; worst2 = std::max(worst2, e); }
        }
        std::printf("%s %dx%d -> %ux%u: mean error %.2f, worst %.0f of 255; mirrored half: %.1f %% of it wrong by more than half\n", argv[1], k.w, k.h, unsigned(up.width), unsigned(up.height), sum / n, worst,
                    100.0 * bad2 / n2);
        if (on) Require(sum / n < 1.5 && bad2 == 0, "the picture is the GX's");
        else Require(bad2 > n2 / 20, "off: the second half repeats the last column (the reported picture)");
        if (on) { // back to a clamped bind: the same texture, nothing uploaded
            Slot(d, k.w, k.h, 1, uint8_t(C), uint8_t(C));
            Require(vgx::ResolveTexture(0, b, w, h) && vgx::Pending().uploads.size() == ups && b.wrapS == C && b.wrapT == C, "clamped again: no upload");
        }
    }
    { // not this case: a repeat, a mirror along the odd side, two odd sides: clamped as before; two powers of two: untouched
        struct { int w, h, s, t, es, et; } o[] = {{128, 120, R, C, C, C}, {128, 120, C, M, C, C}, {120, 120, M, M, C, C}, {128, 64, M, C, M, C}};
        for (auto& c : o) {
            Slot(Put(Mask(c.w, c.h, false)), c.w, c.h, 1, uint8_t(c.s), uint8_t(c.t));
            vgx::TexBind b; uint16_t w = 0, h = 0;
            Require(vgx::ResolveTexture(0, b, w, h) && vgx::Pending().uploads.size() == ++ups && b.wrapS == c.es && b.wrapT == c.et, "other cases as before");
            Require(vgx::Pending().uploads.back().width == c.w && vgx::Pending().uploads.back().height == c.h, "other cases: size as it is");
        }
    }
    { // IA8 (LA88) and RGB5A3 (RGBA8): both channels sets go the same way
        for (uint32_t fmt : {3u, 5u}) {
            std::vector<uint8_t> v(vgx::TexLevelSize(128, 120, fmt));
            for (size_t i = 0; i < v.size(); ++i) v[i] = uint8_t(i * 7 + (i >> 8) * 13);
            Slot(Put(v), 128, 120, fmt, uint8_t(M), uint8_t(C));
            vgx::TexBind b; uint16_t w = 0, h = 0;
            Require(vgx::ResolveTexture(0, b, w, h) && vgx::Pending().uploads.size() == ++ups, "uploaded once (first bind mirrored)");
            Require(vgx::Pending().uploads.back().height == (on ? 256 : 120) && b.wrapS == (on ? M : C), "other formats");
        }
    }
    std::printf("PASS: npot mirror %s\n", argv[1]);
}
