// GXV_HRW_COPY_CARRY (platform/vgx/src/vgx_fresh_copy.h): which EFB copies of a partial draw's buffer are moved to the next picture.
#include "vgx_fresh_copy.h"
#include <cstdio>
using namespace vgx;
static int bad = 0;
#define CHECK(e) do { if (!(e)) { ++bad; std::printf("FAIL line %d: %s\n", __LINE__, #e); } } while (0)
static void Copy(CmdBuf& b, uint32_t tex, bool clear = false, bool pass = false) {
    CopyTexCmd c; c.texId = tex; c.dstW = 640; c.dstH = 456; c.clear.enable = clear; c.fromPass = pass;
    b.copyTex.push_back(c); b.cmds.push_back(Cmd{CMD_COPY_TEX, static_cast<uint32_t>(b.copyTex.size() - 1)});
}
int main() {
    std::vector<CopyTexCmd> out;
    { CmdBuf b; Copy(b, 7); for (int i = 0; i < 27; ++i) b.cmds.push_back(Cmd{CMD_DRAW, 0}); // (the console's case: a copy at command 0 of 28)
      auto r = freshcopy::Collect(b, out); CHECK(r.carried == 1 && r.dropped == 0 && out[0].texId == 7);
      CmdBuf n; freshcopy::Put(n, out); CHECK(n.cmds.size() == 1 && n.cmds[0].type == CMD_COPY_TEX && n.copyTex[n.cmds[0].arg].texId == 7 && n.copyTex[0].dstW == 640);
      auto r2 = freshcopy::Collect(n, out); CHECK(r2.carried == 1); } // (still carried when another partial draw comes before a picture)
    { CmdBuf b; b.cmds.push_back(Cmd{CMD_DRAW, 0}); Copy(b, 7); auto r = freshcopy::Collect(b, out); CHECK(r.carried == 0 && r.dropped == 1); }
    { CmdBuf b; Copy(b, 7, true); Copy(b, 8, false, true); auto r = freshcopy::Collect(b, out); CHECK(r.carried == 0 && r.dropped == 2); }
    { CmdBuf b; Copy(b, 7); Copy(b, 8); b.cmds.push_back(Cmd{CMD_TEX_FREE, 7}); auto r = freshcopy::Collect(b, out); CHECK(r.carried == 1 && out[0].texId == 8); } // (freed: never named again)
    { CmdBuf b; Copy(b, 7); Copy(b, 7); auto r = freshcopy::Collect(b, out); CHECK(r.carried == 1); }
    { CmdBuf b; auto r = freshcopy::Collect(b, out); CHECK(r.carried == 0 && r.dropped == 0); }
    std::printf("hrw_copy_carry_test: %s\n", bad ? "FAILED" : "ok");
    return bad != 0;
}
