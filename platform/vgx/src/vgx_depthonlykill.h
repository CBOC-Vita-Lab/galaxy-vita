#pragma once

#include "vgx_cmd.h"

namespace vgx::depthonly {

struct Context {
    int width = 0, height = 0;
    int samples = 1;
    bool noHrw = false;
    bool noPass = false;
    bool noOverscan = false;
    bool noDiscard = false;
    bool noStencil = false;
};

inline bool FullDepthClear(const DrawRec& d, const Context& c) {
    const RenderState& rs = d.rs;
    return (d.depthMark & 2u) && c.width > 0 && c.height > 0 && c.samples == 1 && c.noHrw && c.noPass && c.noOverscan && c.noDiscard && c.noStencil &&
           d.prim == PRIM_TRIANGLES && d.idxCount > 0 && !d.cover && !d.coverCull && !d.stOp && !d.occ && !d.hud && !d.owner &&
           !rs.blend && !rs.colorWrite && !rs.alphaWrite && !rs.dstAlphaZero && rs.depthTest && rs.depthWrite && (rs.depthFunc & 7u) == CMP_ALWAYS &&
           rs.zNear == rs.zFar && rs.cull == CULL_NONE && d.exX == 0 && d.exY == 0 && d.exW == c.width && d.exH == c.height &&
           rs.scX == 0 && rs.scY == 0 && rs.scW == c.width && rs.scH == c.height && rs.vpX == 0.0f && rs.vpY == 0.0f &&
           rs.vpW == static_cast<float>(c.width) && rs.vpH == static_cast<float>(c.height);
}

} // namespace vgx::depthonly
