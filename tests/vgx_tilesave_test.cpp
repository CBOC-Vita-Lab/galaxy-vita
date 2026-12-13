// GXV_TILESAVE (gpu-beach): the pure logic of vgx_tilesave.h: the scan of a picture's commands for a marked tile save, the tripwire and the log line.
// No GL, no SDK (tools/test_vgx_tilesave.sh; the production path with pictures is tools/test_vgx_tilesave_gl.sh).
#include "vgx_tilesave.h"

#include <cstdio>
#include <cstring>

using namespace vgx;
namespace ts = vgx::tilesave;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

namespace {
constexpr uint32_t kSave = 7, kHalf = 8, kGlow = 9;
const EfbRect kTile{0, 0, 160, 114};

CopyTexCmd Copy(uint32_t tex, EfbRect src, int dw, int dh) {
    CopyTexCmd c;
    c.gxFmt = 4;
    c.texId = tex;
    c.src = src;
    c.dstW = static_cast<uint16_t>(dw);
    c.dstH = static_cast<uint16_t>(dh);
    for (int r = 0; r < 3; ++r) c.mat[r][r] = 1.0f;
    c.add[3] = 1.0f; // (RGB565: alpha reads 1)
    return c;
}
DrawRec Quad(EfbRect ex, uint32_t tex, bool blend) {
    DrawRec d;
    d.vtxCount = 4;
    d.idxCount = 6;
    d.exX = ex.x; d.exY = ex.y; d.exW = ex.w; d.exH = ex.h;
    d.rs.blend = blend ? 1 : 0;
    d.rs.colorWrite = 1;
    d.rs.alphaWrite = 0;
    d.rs.depthTest = 0;
    d.rs.depthWrite = 0;
    d.cover = blend ? 0 : 1;
    if (tex) { d.texMask = 1; d.tex[0].texId = tex; }
    return d;
}
struct Pic {
    CmdBuf b;
    size_t saveAt = SIZE_MAX, putAt = SIZE_MAX;
    void draw(const DrawRec& d) { b.draws.push_back(d); b.cmds.push_back(Cmd{CMD_DRAW, static_cast<uint32_t>(b.draws.size() - 1)}); }
    void copy(const CopyTexCmd& c) { b.copyTex.push_back(c); b.cmds.push_back(Cmd{CMD_COPY_TEX, static_cast<uint32_t>(b.copyTex.size() - 1)}); }
    void pass(EfbRect r) { PassCmd p; p.rect = r; b.passes.push_back(p); b.cmds.push_back(Cmd{CMD_PASS_BEGIN, static_cast<uint32_t>(b.passes.size() - 1)}); }
};
// The simple bloom's folded chain as the front end leaves it: scene, save, half copy, [pass: 2 gated draws -> copy], put-back, glow add, HUD, present.
// isolated false: the chain's draws are EFB draws (no pass was made).
Pic Chain(bool isolated, bool marked = true) {
    Pic p;
    p.draw(Quad(EfbRect{0, 0, 640, 456}, 0, false));          // the scene
    CopyTexCmd save = Copy(kSave, kTile, 160, 114);
    save.tileSave = marked ? 1 : 0;
    p.saveAt = p.b.cmds.size();
    p.copy(save);
    p.copy(Copy(kHalf, EfbRect{0, 0, 640, 456}, 320, 228));   // the EFB box-halved
    const EfbRect cell{0, 0, 40, 28};
    if (isolated) p.pass(cell);
    p.draw(Quad(cell, kHalf, false));
    p.draw(Quad(cell, kHalf, true));
    CopyTexCmd out = Copy(kGlow, cell, 40, 28);
    out.fromPass = isolated;
    p.copy(out);
    p.putAt = p.b.cmds.size();
    p.draw(Quad(kTile, kSave, false));                         // the put-back
    p.draw(Quad(EfbRect{0, 0, 640, 456}, kGlow, true));        // the glow add
    p.draw(Quad(EfbRect{20, 20, 64, 64}, 0, true));            // a HUD quad over the tile
    p.b.copyDisp.emplace_back();
    p.b.cmds.push_back(Cmd{CMD_COPY_DISP, 0});
    p.b.cmds.push_back(Cmd{CMD_PRESENT, 0});
    return p;
}
ts::Reason Run(const Pic& p, size_t* put = nullptr, uint32_t host = 0) { return ts::Scan(p.b, p.saveAt, host, put); }
} // namespace

int main() {
    {
        auto c = Copy(kSave, kTile, 160, 114);
        for (const auto size : {std::pair{960,544}, std::pair{896,512}, std::pair{720,404}, std::pair{848,480}}) {
            CHECK(ts::ExactGrid(c, 640, 456, size.first, size.second));
        }
        CHECK(!ts::ExactGrid(c, 640, 456, 608, 346));
        CHECK(!ts::ExactGrid(c, 640, 456, 959, 544));
        CHECK(!ts::ExactGrid(c, 640, 456, 0, 0));
        CHECK(!ts::ExactGrid(c, 640, 480, 960, 544));
        c.src.x = 1;
        CHECK(!ts::ExactGrid(c, 640, 456, 960, 544));
    }
    { // the isolated chain: left out, and the put-back is found
        Pic p = Chain(true);
        size_t put = 0;
        CHECK(Run(p, &put) == ts::kDropped);
        CHECK(put == p.putAt);
    }
    { // the chain drawn in the EFB (the original chain, or a pass that was not isolated): the tile was drawn into
        Pic p = Chain(false);
        CHECK(Run(p) == ts::kTouched);
    }
    { // host facts: multisampled EFB / a capture frame / a 60 Assist pair's buffer
        Pic p = Chain(true);
        CHECK(Run(p, nullptr, 1) == ts::kHost);
        CHECK(Run(p, nullptr, 0x100) == ts::kHost);
    }
    { // copy shapes that are refused
        Pic p = Chain(true);
        CopyTexCmd& c = p.b.copyTex[p.b.cmds[p.saveAt].arg];
        const CopyTexCmd keep = c;
        c.dstW = 80; CHECK(Run(p) == ts::kCopyShape); c = keep;                 // not 1:1
        c.clear.enable = true; CHECK(Run(p) == ts::kCopyShape); c = keep;       // clears
        c.depth = true; CHECK(Run(p) == ts::kCopyShape); c = keep;
        c.fromPass = true; CHECK(Run(p) == ts::kCopyShape); c = keep;
        c.fill = true; CHECK(Run(p) == ts::kCopyShape); c = keep;
        c.skip = true; CHECK(Run(p) == ts::kCopyShape); c = keep;
        c.srcTex = 3; CHECK(Run(p) == ts::kCopyShape); c = keep;
        c.mat[0][0] = 0.257f; CHECK(Run(p) == ts::kCopyShape); c = keep;        // an intensity conversion
        c.add[1] = 0.1f; CHECK(Run(p) == ts::kCopyShape); c = keep;
        c.mat[3][3] = 1.0f; c.add[3] = 0.0f; CHECK(Run(p) == ts::kDropped);     // (the alpha row is free: the put-back writes no alpha)
    }
    { // put-back shapes that are refused
        Pic p = Chain(true);
        DrawRec& d = p.b.draws[p.b.cmds[p.putAt].arg];
        const DrawRec keep = d;
        d.rs.blend = 1; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.cover = 0; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.rs.alphaWrite = 1; CHECK(Run(p) == ts::kPutShape); d = keep;          // it would change the tile's alpha
        d.rs.colorWrite = 0; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.rs.depthWrite = 1; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.rs.depthTest = 1; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.rs.dstAlphaZero = 1; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.stOp = ST_TEST; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.joined = 1; CHECK(Run(p) == ts::kPutShape); d = keep;                 // merged with another draw
        d.vtxCount = 8; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.idxCount = 0; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.texMask = 2; d.tex[1].texId = kSave; CHECK(Run(p) == ts::kPutShape); d = keep;
        p.b.copyTex[0].gxFmt = 6; CHECK(Run(p) == ts::kCopyShape); p.b.copyTex[0].gxFmt = 4;
        d.exW = 159; CHECK(Run(p) == ts::kPutShape); d = keep;                  // not the save's rectangle
        d.exX = 1; CHECK(Run(p) == ts::kPutShape); d = keep;
        d.texMask = 3; d.tex[1].texId = kGlow; CHECK(Run(p) == ts::kPutShape); d = keep; // two textures
        CHECK(Run(p) == ts::kDropped);
    }
    { // another reader of the save: inside the pass, after the put-back, before the save, an atlas copy
        Pic p = Chain(true);
        p.b.draws[p.b.cmds[p.saveAt + 3].arg].tex[0].texId = kSave; // (the pass's first draw)
        CHECK(Run(p) == ts::kSharedRead);
        Pic q = Chain(true);
        q.b.draws[q.b.cmds[q.putAt + 1].arg].tex[0].texId = kSave;  // (the glow add)
        CHECK(Run(q) == ts::kSharedRead);
        Pic r = Chain(true);
        r.b.draws[r.b.cmds[0].arg].texMask = 1;
        r.b.draws[r.b.cmds[0].arg].tex[0].texId = kSave;            // (the scene's draw reads an earlier picture's save)
        CHECK(Run(r) == ts::kEarlierRead);
        Pic s = Chain(true);
        s.b.copyTex[s.b.cmds[s.saveAt + 1].arg].srcTex = kSave;     // (an atlas copy out of the save)
        CHECK(Run(s) == ts::kSharedRead);
    }
    { // a reader after the texture was written again is the new copy's: no refusal
        Pic p = Chain(true);
        // insert, after the glow add: a new copy into the save's texture, then a draw of it
        Pic q;
        q.b = p.b;
        q.saveAt = p.saveAt;
        q.b.cmds.resize(p.putAt + 2);
        q.copy(Copy(kSave, kTile, 160, 114));
        q.draw(Quad(EfbRect{300, 300, 160, 114}, kSave, false));
        q.b.cmds.push_back(Cmd{CMD_PRESENT, 0});
        CHECK(Run(q) == ts::kDropped);
        auto& write = q.b.copyTex.back();
        write.skip = 1; CHECK(Run(q) == ts::kSharedRead);
        write.skip = 0; write.dstTexW = 320; CHECK(Run(q) == ts::kSharedRead);
    }
    { // boundaries and things drawn into the tile between the two
        Pic p = Chain(true);
        // an EFB draw over the tile between the save and the put-back, outside the pass
        Pic q;
        q.b = p.b;
        q.saveAt = p.saveAt;
        q.b.cmds.insert(q.b.cmds.begin() + static_cast<std::ptrdiff_t>(p.putAt), Cmd{CMD_DRAW, static_cast<uint32_t>(q.b.draws.size())});
        q.b.draws.push_back(Quad(EfbRect{100, 100, 100, 100}, 0, true));
        CHECK(Run(q) == ts::kTouched);
        q.b.draws.back() = Quad(EfbRect{200, 100, 100, 100}, 0, true);          // beside the tile: fine
        CHECK(Run(q) == ts::kDropped);
        q.b.draws.back() = Quad(EfbRect{100, 100, 100, 100}, 0, true);
        q.b.draws.back().rs.colorWrite = 0;                                     // over the tile, no colour written: fine
        CHECK(Run(q) == ts::kDropped);
        // a clear of the tile by the pass's copy
        Pic c = Chain(true);
        c.b.copyTex[c.b.cmds[c.putAt - 1].arg].clear.enable = true;
        CHECK(Run(c) == ts::kTouched);
        // the put-back draws another texture: a draw over the tile
        Pic n = Chain(true);
        n.b.draws[n.b.cmds[n.putAt].arg].tex[0].texId = kGlow;
        CHECK(Run(n) == ts::kTouched);
        // the picture ends before a put-back: at the display copy, or with no display copy at all
        Pic e;
        e.saveAt = 0;
        { CopyTexCmd sv = Copy(kSave, kTile, 160, 114); sv.tileSave = 1; e.copy(sv); }
        e.draw(Quad(EfbRect{200, 200, 64, 64}, 0, true));
        e.b.cmds.push_back(Cmd{CMD_PRESENT, 0});
        CHECK(Run(e) == ts::kNoPutBack);
        e.b.cmds.pop_back();
        e.b.copyDisp.emplace_back();
        e.b.cmds.push_back(Cmd{CMD_COPY_DISP, 0});
        e.b.cmds.push_back(Cmd{CMD_PRESENT, 0});
        CHECK(Run(e) == ts::kBoundary);
        // the save's texture written again before the put-back
        Pic w = Chain(true);
        w.b.copyTex[w.b.cmds[w.saveAt + 1].arg].texId = kSave;
        CHECK(Run(w) == ts::kBoundary);
        // a target change before the put-back
        Pic t = Chain(true);
        t.b.targets.emplace_back();
        t.b.cmds.insert(t.b.cmds.begin() + static_cast<std::ptrdiff_t>(t.putAt), Cmd{CMD_SET_TARGET, 0});
        CHECK(Run(t) == ts::kBoundary);
        // freed before the put-back
        Pic f = Chain(true);
        f.b.cmds.insert(f.b.cmds.begin() + static_cast<std::ptrdiff_t>(f.putAt), Cmd{CMD_TEX_FREE, kSave});
        CHECK(Run(f) == ts::kBoundary);
    }
    { // the tripwire
        ts::StaleSet set;
        Pic p = Chain(true);
        size_t put = 0;
        CHECK(Run(p, &put) == ts::kDropped);
        const size_t dropAt[1] = {p.saveAt}, putAt[1] = {put};
        CHECK(ts::StaleWalk(p.b, set, dropAt, putAt, 1) == 0); // (its own put-back goes with it: no stale read)
        CHECK(set.Has(kSave) && set.n == 1);
        // the next picture leaves it out again: still nothing read
        CHECK(ts::StaleWalk(p.b, set, dropAt, putAt, 1) == 0);
        // a picture that makes the save (not marked: e.g. a 60 Assist pair) takes the texture out of the set, and its put-back is no stale read
        Pic k = Chain(true, false);
        CHECK(ts::StaleWalk(k.b, set, nullptr, nullptr, 0) == 0);
        CHECK(!set.Has(kSave) && set.n == 0);
        // a picture that reads the save without making it, after it was left out: a stale read
        set.Add(kSave);
        Pic r;
        r.draw(Quad(kTile, kSave, false));
        r.b.cmds.push_back(Cmd{CMD_PRESENT, 0});
        CHECK(ts::StaleWalk(r.b, set, nullptr, nullptr, 0) == 1);
        // freed: out of the set
        Pic f;
        f.b.cmds.push_back(Cmd{CMD_TEX_FREE, kSave});
        CHECK(ts::StaleWalk(f.b, set, nullptr, nullptr, 0) == 0);
        CHECK(set.n == 0);
        // Stop rather than silently losing an earlier omission.
        for (uint32_t i = 1; i <= 12; ++i) set.Add(100 + i);
        CHECK(set.n == ts::StaleSet::kMax && set.overflow && !set.Has(112) && set.Has(101));
        set.overflow = false;
        unsigned stale = 0;
        CHECK(!ts::CheckPlan(p.b, set, dropAt, putAt, 1, stale) && !stale);
        CHECK(!set.overflow && set.Has(101) && !set.Has(kSave));
        set = {};
        CHECK(ts::CheckPlan(p.b, set, dropAt, putAt, 1, stale) && set.Has(kSave));
        auto& first = p.b.draws[p.b.cmds[0].arg];
        first.texMask = 128; first.tex[7].texId = kSave;
        CHECK(!ts::CheckPlan(p.b, set, dropAt, putAt, 1, stale) && stale == 1);
        CHECK(!set.Has(kSave)); // the retained save has now replaced it
        set.Add(kSave);
        auto partial = Copy(kSave, kTile, 160, 114);
        partial.dstTexW = 320;
        Pic atlas;
        atlas.copy(partial);
        atlas.draw(Quad(kTile, kSave, false));
        CHECK(!ts::CheckPlan(atlas.b, set, nullptr, nullptr, 0, stale) && stale == 1 && set.Has(kSave));
    }
    { // the census line: a window
        ts::Census c;
        char line[700];
        CHECK(c.Line(line, sizeof line, 3, 1) == 0);
        c.Picture(); c.Note(ts::kDropped);
        c.Picture(); c.Note(ts::kDropped);
        CHECK(c.Line(line, sizeof line, 3, 1) == 0);
        c.Picture(); c.Note(ts::kTouched);
        CHECK(c.Line(line, sizeof line, 3, 1) > 0);
        CHECK(std::strstr(line, "GXV_TILESAVE=1: 3 pictures with a marked save, 3 saves, 2 left out") != nullptr);
        CHECK(std::strstr(line, "tile drawn into 1") != nullptr);
        CHECK(std::strstr(line, "stale reads 0 (must be 0)") != nullptr);
        std::printf("%s\n", line);
        CHECK(c.saves == 0 && c.pictures == 0 && c.dropped == 0);
        CHECK(c.Line(line, sizeof line, 0, 1) == 0); // (0: never)
        for (int i = 0; i < 3; ++i) { c.Picture(); c.Note(ts::kDropped); }
        c.staleReads = 2; c.selfOff = true;
        CHECK(c.Line(line, sizeof line, 3, 2) > 0);
        CHECK(std::strstr(line, "3 would be left out") != nullptr && std::strstr(line, "kept: none") != nullptr && std::strstr(line, "SWITCHED OFF") != nullptr);
        std::printf("%s\n", line);
    }
    std::printf("%s: %d checks, %d failures\n", g_fail ? "FAILED" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
