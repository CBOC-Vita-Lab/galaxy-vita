// GXV_OCEAN_LIVE=2 (port/ocean_live.h has the arithmetic): the first of the sea's two draws, "what the water takes from the picture behind it", in GX. Included by
// decomp Game/Map/OceanBowl.cpp and OceanRingDrawer.cpp after the GX headers.
#pragma once

#include <cstdlib>
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/Color.hpp"
#include "port/diagnostics.h"
#include "port/hot_knob.h"
#include "port/ocean_live.h"
#include <revolution/gx.h>

namespace port::oceanlive {
inline int Mode() {
    return PORT_HOT_KNOB(int, [] {
        const char* e = getenv("GXV_OCEAN_LIVE");
        const char* f = getenv("GXV_IND_FLAT");
        const int m = e != nullptr && *e != 0 ? atoi(e) : 2;
        return f != nullptr && *f != '0' && *f != 0 && (m == 1 || m == 2) ? m : 0;
    }());
}
inline FoldMeter FoldMeterNow() {
    const TPos3f& m = MR::getCameraViewMtx();
    float view[3][4];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            view[i][j] = m.mMtx[i][j];
        }
    }
    const f32 ty = tanf(MR::getFovy() * (3.14159265f / 360.0f));
    return FoldMeter(view, ty * MR::getAspect(), ty);
}
// May this picture's sea go without its copy? Counts for the log (game thread).
inline bool Decide(const FoldMeter& meter) {
    static unsigned live = 0, copy = 0;
    static FoldHold hold;
    const bool byCopy = hold.Copy(meter.Folded());
    ++(byCopy ? copy : live);
    if ((live + copy) % 1800 == 0) {
        port_log_summary("ocean-live: of 1800 drawn seas %u without a copy of the picture, %u with one (the sea lies over itself: a low camera)", live, copy);
        live = copy = 0;
    }
    return !byCopy;
}
// The state both materials share: over the picture as it is, picture x (1 - the draw's colour); behind the scene's depth, which it leaves alone.
inline void ShadeState(const GXColor& tint) {
    GXLoadPosMtxImm(MR::getCameraViewMtx(), GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetNumIndStages(0);
    GXSetNumTevStages(1);
    GXSetTevDirect(GX_TEVSTAGE0);
    GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
    const Color8 take(255 - tint.r, 255 - tint.g, 255 - tint.b, 255);
    GXSetChanMatColor(GX_COLOR0A0, take);
    GXSetTevColor(GX_TEVREG0, take);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_ZERO, GX_BL_INVSRCCLR, GX_LO_NOOP);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    GXSetZCompLoc(GX_TRUE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
}
// Where the sea hides everything (a = 1 at every vertex): the flat colour of MR::fillScreen. The vertex format is the caller's (its display lists).
inline void ShadeMaterialFlat(const GXColor& tint) {
    ShadeState(tint);
    GXSetNumTexGens(0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_A0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}
// a by the vertex (ShadeVertex): the bloom's drawTexture material with the ramp as its texture.
inline void ShadeMaterial(const GXColor& tint) {
    alignas(32) static u8 sRamp[kRampW * kRampH];
    static GXTexObj sObj;
    static bool sMade = false;
    if (!sMade) {
        sMade = true;
        for (int i = 0; i < kRampW * kRampH; i++) {
            sRamp[i] = RampTexel(i % kRampW);
        }
        GXInitTexObj(&sObj, sRamp, kRampW, kRampH, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    }
    ShadeState(tint);
    GXClearVtxDesc();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXLoadTexObj(&sObj, GX_TEXMAP0);
}
inline void ShadeVertex(const TVec3f& pos, f32 a) {
    GXPosition3f32(pos.x, pos.y, pos.z);
    GXTexCoord2f32(RampU(a), 0.5f);
}
// The texture in the copy's place (a black texel): the usual material then gives the waves alone.
inline void LoadBlack(GXTexMapID map) {
    alignas(32) static u8 sBlack[32];
    static GXTexObj sObj;
    static bool sMade = false;
    if (!sMade) {
        sMade = true;
        GXInitTexObj(&sObj, sBlack, 8, 8, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    }
    GXLoadTexObj(&sObj, map);
}
}  // namespace port::oceanlive
