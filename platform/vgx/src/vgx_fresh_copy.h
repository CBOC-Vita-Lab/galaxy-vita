// GXV_HRW_COPY_CARRY (default 1; 0 = as before): an EFB copy the game makes in an update between a picture's display copy and a 60 Assist partial draw.
// The partial draw's buffer goes to the render thread as "not a picture" (vgx_galaxy.cpp, replay36): its copies are not executed, and the buffer is cleared, so such a copy was lost.
// The one the game makes there is CameraCover's (movement() captures the picture before a camera hop, draw() then covers the screen with it for up to three turns): the cover then
// showed whatever the screen-capture texture held last, an arbitrarily old picture. The copy is put first in the next picture's buffer instead, where the same copy made in a drawn
// turn's update already is; the EFB still holds the last picture shown there.
// Carried: plain colour copies with no clear, before any draw or picture command of the buffer (the draws are the partial draw's and never reach the EFB). A texture freed later in the
// same buffer is not carried (the copy would name a freed id). Pure: tests/capture_stale_test.cpp.
#pragma once
#include "vgx_cmd.h"
#include <vector>

namespace vgx::freshcopy {
struct Result { unsigned carried = 0, dropped = 0; };
inline Result Collect(const CmdBuf& b, std::vector<CopyTexCmd>& out) {
    Result r;
    out.clear();
    bool open = true;
    for (const Cmd& x : b.cmds) {
        switch (x.type) {
        case CMD_COPY_TEX: {
            if (x.arg >= b.copyTex.size()) { ++r.dropped; break; }
            const CopyTexCmd& c = b.copyTex[x.arg];
            if (!open || !c.texId || c.depth || c.skip || c.fromPass || c.passMore || c.fill || c.srcTex || c.dstTexW || c.clear.enable) { ++r.dropped; break; }
            for (size_t i = 0; i < out.size(); ++i)
                if (out[i].texId == c.texId) { out.erase(out.begin() + static_cast<std::ptrdiff_t>(i)); break; }
            out.push_back(c);
            break;
        }
        case CMD_TEX_FREE:
            for (size_t i = 0; i < out.size(); ++i)
                if (out[i].texId == x.arg) { out.erase(out.begin() + static_cast<std::ptrdiff_t>(i)); ++r.dropped; break; }
            break;
        case CMD_DRAW: case CMD_COPY_DISP: case CMD_PRESENT: case CMD_SET_TARGET: case CMD_PASS_BEGIN: open = false; break;
        default: break;
        }
    }
    r.carried = static_cast<unsigned>(out.size());
    return r;
}
inline void Put(CmdBuf& b, const std::vector<CopyTexCmd>& list) {
    for (const CopyTexCmd& c : list) {
        b.copyTex.push_back(c);
        b.cmds.push_back(Cmd{CMD_COPY_TEX, static_cast<uint32_t>(b.copyTex.size() - 1)});
    }
}
} // namespace vgx::freshcopy
