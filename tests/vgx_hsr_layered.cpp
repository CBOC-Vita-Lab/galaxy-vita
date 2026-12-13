#include "vgx_hsrorder.h"

#include <cassert>
#include <cstdio>
#include <vector>

using namespace vgx;
namespace {
constexpr int W = 12, H = 4, N = W * H;
struct Shape { uint32_t mask = 0; int z = 0, color = 0; };
struct Pic { CmdBuf buf; std::vector<Shape> shapes; };

uint32_t Mask(int x, int y, int w, int h) {
    uint32_t m = 0;
    for (int py = y; py < y + h; ++py) for (int px = x; px < x + w; ++px) m |= 1u << (py * W + px);
    return m;
}
void Add(Pic& p, uint8_t kind, int x, int y, int w, int h, int z, int color, uint8_t depthFunc = CMP_LEQUAL) {
    DrawRec d;
    d.prim = PRIM_TRIANGLES;
    d.idxCount = 3;
    d.rs.depthTest = 1; d.rs.depthWrite = 1; d.rs.depthFunc = depthFunc;
    d.rs.colorWrite = d.rs.alphaWrite = 1;
    d.rs.blend = kind == 2;
    d.fsId = kind == 1 ? 1 : 0;
    d.exX = static_cast<int16_t>(x); d.exY = static_cast<int16_t>(y);
    d.exW = static_cast<int16_t>(w); d.exH = static_cast<int16_t>(h);
    const uint32_t index = static_cast<uint32_t>(p.buf.draws.size());
    d.ublock[UB_PROJ] = 32; d.ublock[UB_MV] = 0;
    p.buf.draws.push_back(d);
    p.buf.cmds.push_back(Cmd{CMD_DRAW, index});
    p.shapes.push_back(Shape{Mask(x, y, w, h), z, color});
}
void AddBarrier(Pic& p) { p.buf.cmds.push_back(Cmd{CMD_TEX_UPLOAD, 0}); }
int Discard(uint16_t fs) { return fs == 1 ? 1 : 0; }
std::vector<int> DrawOrder(const CmdBuf& b) {
    std::vector<int> out;
    for (const Cmd& c : b.cmds) if (c.type == CMD_DRAW) out.push_back(static_cast<int>(c.arg));
    return out;
}
// (a CmdBuf{.cmds = ...} designated initialiser trips -Wmissing-field-initializers under -Werror once CmdBuf has members without defaults)
std::vector<int> DrawOrder(const std::vector<Cmd>& cmds) {
    CmdBuf b;
    b.cmds = cmds;
    return DrawOrder(b);
}
struct Image { int color[N], depth[N]; bool operator==(const Image& o) const {
    for (int i = 0; i < N; ++i) if (color[i] != o.color[i] || depth[i] != o.depth[i]) return false;
    return true;
} };
Image Render(const Pic& p, const std::vector<Cmd>& cmds) {
    Image f;
    for (int i = 0; i < N; ++i) { f.color[i] = 0; f.depth[i] = 1000; }
    for (const Cmd& c : cmds) {
        if (c.type != CMD_DRAW) continue;
        const DrawRec& d = p.buf.draws[c.arg];
        const Shape& s = p.shapes[c.arg];
        for (int px = 0; px < N; ++px) {
            if (!(s.mask & (1u << px))) continue;
            const bool pass = d.rs.depthFunc == CMP_LESS ? s.z < f.depth[px] : s.z <= f.depth[px];
            if (!pass) continue;
            if (d.rs.blend) f.color[px] = (f.color[px] * 3 + s.color * 5 + 7) % 997;
            else f.color[px] = s.color;
            if (d.rs.depthWrite) f.depth[px] = s.z;
        }
    }
    return f;
}
struct PixelOracle : hsr::TieOracle {
    const Pic* pic = nullptr;
    unsigned calls = 0;
    void Pair(const CmdBuf&, const DrawRec& t, const DrawRec& o, hsr::PairInfo& pi) override {
        ++calls;
        const size_t ti = static_cast<size_t>(&t - pic->buf.draws.data());
        const size_t oi = static_cast<size_t>(&o - pic->buf.draws.data());
        const Shape& a = pic->shapes[ti]; const Shape& b = pic->shapes[oi];
        pi = hsr::PairInfo{};
        if ((a.mask & b.mask) && a.z == b.z) { pi.why = hsr::kTContact; return; }
        pi.why = hsr::kTFree; pi.freeWhy = hsr::kFDepth;
    }
};
}

int main() {
    unsigned failures = 0;
    auto check = [&](bool ok, const char* name) { std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name); failures += !ok; };
    hsr::Scratch s;
    {
        Pic p;
        Add(p, 1, 0, 0, 2, 2, 40, 11); // T
        Add(p, 2, 7, 0, 2, 2, 40, 21); // B1
        Add(p, 0, 3, 0, 2, 2, 20, 31); // O
        Add(p, 2, 10, 0, 2, 2, 40, 41); // B2
        Add(p, 2, 0, 3, 2, 1, 40, 51); // B3, same row but separated by one px
        const auto original = p.buf.cmds;
        const bool moved = hsr::PlanLayered(p.buf, Discard, true, s);
        const auto order = DrawOrder(s.out);
        check(moved && order == std::vector<int>({2, 0, 1, 3, 4}), "disjoint O/T/B pairs reach stable O,T,B layers");
        check(Render(p, original) == Render(p, s.out), "layered reordering preserves visible colour and depth");
        check(order[2] == 1 && order[3] == 3 && order[4] == 4, "blended subsequence order is unchanged");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        Add(p, 0, 2, 0, 2, 2, 10, 22);
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(DrawOrder(s.out) == std::vector<int>({0, 1}), "touching extents inside the one-pixel guard remain pinned");
        check(Render(p, p.buf.cmds) == Render(p, s.out), "margin refusal preserves the image");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 4, 2, 10, 11); // T
        Add(p, 0, 0, 0, 4, 2, 10, 22); // O, exact tie and same function
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(DrawOrder(s.out) == std::vector<int>({0, 1}), "overlapping equal-depth cutout/solid stays in original order without proof");
        check(Render(p, p.buf.cmds) == Render(p, s.out), "tie guard retains the original visible winner");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 4, 2, 10, 11, CMP_LEQUAL);
        Add(p, 0, 0, 0, 4, 2, 10, 22, CMP_LESS);
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(DrawOrder(s.out) == std::vector<int>({1, 0}), "different LESS/LEQUAL functions safely resolve equal depth");
        check(Render(p, p.buf.cmds) == Render(p, s.out), "different depth-function reorder preserves the visible winner");
    }
    {
        Pic p;
        p.buf.uni.resize(64, 0.0f);
        Add(p, 1, 0, 0, 4, 2, 20, 11);
        Add(p, 0, 0, 0, 4, 2, 10, 22);
        PixelOracle oracle; oracle.pic = &p;
        hsr::PlanLayered(p.buf, Discard, true, s, &oracle);
        check(oracle.calls > 0 && DrawOrder(s.out) == std::vector<int>({1, 0}), "exact same-transform depth proof permits a no-tie overlap");
        check(Render(p, p.buf.cmds) == Render(p, s.out), "oracle-approved overlap preserves visible pixels and depth");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 4, 2, 10, 11);
        Add(p, 0, 0, 0, 4, 2, 10, 22);
        PixelOracle oracle; oracle.pic = &p;
        hsr::PlanLayered(p.buf, Discard, true, s, &oracle);
        check(DrawOrder(s.out) == std::vector<int>({0, 1}), "exact oracle tie remains pinned");
        check(Render(p, p.buf.cmds) == Render(p, s.out), "oracle tie pin preserves the original visible winner");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        Add(p, 2, 0, 0, 4, 2, 20, 22);
        Add(p, 0, 0, 0, 2, 2, 5, 33);
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(DrawOrder(s.out) == std::vector<int>({0, 1, 2}), "overlapping blend remains a barrier to cross-class movement");
        check(Render(p, p.buf.cmds) == Render(p, s.out), "blend overlap refusal preserves the image");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        Add(p, 2, 4, 0, 2, 2, 20, 22);
        p.buf.draws[1].exW = 0;
        Add(p, 0, 8, 0, 2, 2, 5, 33);
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(DrawOrder(s.out) == std::vector<int>({0, 1, 2}), "unknown blended extent is a hard barrier");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        AddBarrier(p);
        Add(p, 0, 8, 0, 2, 2, 5, 22);
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(s.out[0].arg == 0 && s.out[1].type == CMD_TEX_UPLOAD && s.out[2].arg == 1, "non-draw command remains a fixed barrier");
    }
    {
        Pic p;
        p.buf.targets.push_back(SetTargetCmd{});
        p.buf.cmds.push_back(Cmd{CMD_SET_TARGET, 0});
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        Add(p, 0, 8, 0, 2, 2, 5, 22);
        hsr::PlanLayered(p.buf, Discard, true, s);
        check(DrawOrder(s.out) == std::vector<int>({0, 1}), "target change disables EFB-extent proofs for subsequent draws");
    }
    {
        Pic p;
        p.buf.targets.push_back(SetTargetCmd{64, 64});
        p.buf.cmds.push_back(Cmd{CMD_SET_TARGET, 0});
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        Add(p, 0, 8, 0, 2, 2, 5, 22);
        hsr::PlanLayered(p.buf, Discard, true, s, nullptr, hsr::kMaxScan, true, nullptr, 64, 64);
        check(DrawOrder(s.out) == std::vector<int>({1, 0}), "matching known target retains the validated extent proof");
    }
    {
        Pic p;
        Add(p, 1, 0, 0, 2, 2, 10, 11);
        Add(p, 0, 8, 0, 2, 2, 5, 22);
        hsr::PlanLayered(p.buf, Discard, true, s, nullptr, 0);
        check(DrawOrder(s.out) == std::vector<int>({0, 1}), "work-budget exhaustion rejects the segment without partial movement");
    }
    if (failures) std::printf("FAIL: %u layered HSR checks\n", failures);
    return failures ? 1 : 0;
}
