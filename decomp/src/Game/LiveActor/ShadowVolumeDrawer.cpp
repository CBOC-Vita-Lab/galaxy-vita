#include "Game/LiveActor/ShadowVolumeDrawer.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Scene/SceneObjHolder.hpp"
#include "Game/Util/DrawUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#ifdef TARGET_PC
#include <stdint.h>
#include "port/gx_fifo.h"  // (imp45: the stream's write position, for the volume census)
#endif

namespace {
    static Color8 sShapeColor(0xC0, 0xC0, 0, 4);
    static Color8 sDebugShapeColor(0xFF, 0, 0, 0x80);
};  // namespace

ShadowVolumeDrawInit::ShadowVolumeDrawInit() : NameObj("\x83\x56\x83\x83\x83\x68\x83\x45\x83\x7b\x83\x8a\x83\x85\x81\x5b\x83\x80\x95\x60\x89\xe6\x8f\x89\x8a\xfa\x89\xbb") {
    MR::registerPreDrawFunction(MR::Functor(&MR::setupShadowVolumeDraw), MR::DrawType_ShadowVolume);
}

ShadowVolumeDrawer::ShadowVolumeDrawer(const char* pName) : ShadowDrawer(pName) {
    mStartDrawShapeOffset = 0.0f;
    mEndDrawShapeOffset = 0.0f;
    mIsCutDropShadow = false;
    MR::createSceneObj(SceneObj_ShadowVolumeDrawInit);
    MR::connectToScene(this, MR::MovementType_None, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_ShadowVolume);
}

void ShadowVolumeDrawer::setStartDrawShepeOffset(f32 offs) {
    mStartDrawShapeOffset = offs;
}

void ShadowVolumeDrawer::setEndDrawShepeOffset(f32 offs) {
    mEndDrawShapeOffset = offs;
}

void ShadowVolumeDrawer::onCutDropShadow() {
    mIsCutDropShadow = true;
}

void ShadowVolumeDrawer::offCutDropShadow() {
    mIsCutDropShadow = false;
}

void ShadowVolumeDrawer::calcBaseDropPosition(TVec3f* pVec) const {
    calcBaseDropPosition(pVec, getController());
}

void ShadowVolumeDrawer::calcBaseDropPosition(TVec3f* pPosition, const ShadowController* pController) const {
    TVec3f position;
    TVec3f direction;
    pController->getDropPos(&position);
    pController->getDropDir(&direction);
    pPosition->set(position + direction * mStartDrawShapeOffset);
}

f32 ShadowVolumeDrawer::calcBaseDropLength() const {
    return calcBaseDropLength(getController());
}

f32 ShadowVolumeDrawer::calcBaseDropLength(const ShadowController* pController) const {
    f32 length = pController->getDropLength();

    if (mIsCutDropShadow) {
        if (pController->isProjected()) {
            length = pController->getProjectionLength();
        }
    }

    f32 endOffset = mEndDrawShapeOffset;
    f32 startOffset = mStartDrawShapeOffset;
    length += -startOffset + endOffset;
    return length;
}

void ShadowVolumeDrawer::loadModelDrawMtx() const {
}

void ShadowVolumeDrawer::drawShape() const {
}

bool ShadowVolumeDrawer::isDraw() const {
    return getController()->isDraw();
}

#ifdef TARGET_PC
// imp45 (22 Nov): the census of the volume pass for the "turn-prof: shadows" line (GXV_TURN_PROF=2 / GXV_DRAW_PROF=2 only; platform/src/port/perf.cpp):
// drawers asked, volumes drawn, the stream bytes and the time of one volume. Nothing changes without the profile.
extern "C" int port_draw_part_on(void);
extern "C" void port_shv_note(int drawn, unsigned bytes, long long ns);
extern "C" int64_t port_host_time_ns(void);
// GXV_SHV_KNOB (core0, 11 Dec; default 0; exact): "is a draw-part profile on?" is asked once or twice by every shadow volume of every
// picture (port_draw_part_on: a call, two more inside it; 0.8 % of the game thread in the Beach Bowl sampling profile of 11 Dec) and the
// answer never changes in a run: both switches behind it (GXV_TURN_PROF, GXV_DRAW_PROF) are read once and kept. With the switch on the
// answer is kept here too (one load and a compare, port/hot_knob.h); 2 = verify: the kept answer is compared with the call at every
// volume and a difference is logged (the call's answer is used). 0: the call, as before.
#include "port/hot_knob.h"
#include <cstdlib>
extern "C" void port_log_summary(const char* fmt, ...);
static inline int PortShvProfOn() {
    // (kept: 0 / 1 the answer; 2 ask every time (the switch is off); 4 / 5 verify, the answer in bit 0)
    const int kept = PORT_HOT_KNOB(int, [] {
        const char* e = getenv("GXV_SHV_KNOB");
        const int mode = e != nullptr && *e == '1' ? 1 : e != nullptr && *e == '2' ? 2 : 0;
        if (mode == 0) {
            return 2;
        }
        const int on = port_draw_part_on() != 0 ? 1 : 0;
        port_log_summary("shv-knob: GXV_SHV_KNOB=%d: the draw-part profile switch is kept (%d)%s", mode, on, mode == 2 ? "; verify: asked again at every volume" : "");
        return mode == 2 ? 4 + on : on;
    }());
    if (__builtin_expect(kept <= 1, 1)) {
        return kept;
    }
    const int now = port_draw_part_on() != 0 ? 1 : 0;
    if (__builtin_expect(kept >= 4 && (kept & 1) != now, 0)) {
        static unsigned sBad = 0;
        if (sBad++ < 8) {
            port_log_summary("shv-knob: MISMATCH: kept %d, the call says %d", kept & 1, now);
        }
    }
    return now;
}
#endif

#ifdef TARGET_PC
// GXV_SHV_REPEAT (shvbatch, 22 Dec): the far faces of every volume of the pass first, one after the other under one state; at the pass's end
// (port_shadow_volume_flush, GameScene::draw3D) the near faces' state once, and the renderer makes the same draws again with it
// (platform/vgx/src/vgx_draw.cpp "shadow volume batch"). Half the calls of this function's GX work, and the renderer can join the volumes.
#include "port/compat.h"
extern "C" int port_vgx_shv_mode(void);  // (platform/src/gx/vgx_galaxy.cpp; 0: off, or a renderer without it)
extern "C" void __GXSetDirtyState(void);
static bool sPortShvOpen = false;
extern "C" void port_shadow_volume_flush(void) {
    if (!sPortShvOpen) {
        return;
    }
    sPortShvOpen = false;
    GXSetCullMode(GX_CULL_BACK);
    GXSetBlendMode(GX_BM_SUBTRACT, GX_BL_ZERO, GX_BL_ZERO, GX_LO_COPY);
    __GXSetDirtyState();  // (the cull mode is written with the next draw's state: here there is no next draw)
    port_gx_marker(PORT_GX_MARK_SHV | (PORT_SHV_REPEAT << 8));
    GXSetCullMode(GX_CULL_NONE);
    GXSetColorUpdate(1);
    GXSetDstAlpha(1, 0);
}
#endif

void ShadowVolumeDrawer::draw() const {
    if (!isDraw()) {
#ifdef TARGET_PC
        if (__builtin_expect(PortShvProfOn() != 0, 0)) {
            port_shv_note(0, 0, 0);
        }
#endif
        return;
    }
#ifdef TARGET_PC
    const bool portProf = PortShvProfOn() != 0;
    const unsigned char* const portP0 = portProf ? __PortGXFifoPtr : nullptr;
    const int64_t portT0 = portProf ? port_host_time_ns() : 0;
    if (port_vgx_shv_mode() != 0) {
        if (!sPortShvOpen) {
            sPortShvOpen = true;
            GXSetTevColor(GX_TEVREG0, reinterpret_cast< GXColor& >(::sShapeColor));
            GXSetColorUpdate(0);
            GXSetDstAlpha(0, 0);
            GXSetCullMode(GX_CULL_FRONT);
            GXSetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_COPY);
            port_gx_marker(PORT_GX_MARK_SHV | (PORT_SHV_BEGIN << 8));
        }
        port_gx_marker(PORT_GX_MARK_SHV | (PORT_SHV_VOLUME << 8));
        loadModelDrawMtx();
        drawShape();
        if (portProf) {
            const unsigned char* const p1 = __PortGXFifoPtr;
            port_shv_note(1, p1 >= portP0 && p1 - portP0 < 65536 ? static_cast< unsigned >(p1 - portP0) : 0u, static_cast< long long >(port_host_time_ns() - portT0));
        }
        return;
    }
#endif
    loadModelDrawMtx();
    GXColor shapeColor = reinterpret_cast< GXColor& >(::sShapeColor);
    GXSetTevColor(GX_TEVREG0, shapeColor);
    GXSetColorUpdate(0);
    GXSetDstAlpha(0, 0);
    GXSetCullMode(GX_CULL_FRONT);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_COPY);
    drawShape();
    GXSetCullMode(GX_CULL_BACK);
    GXSetBlendMode(GX_BM_SUBTRACT, GX_BL_ZERO, GX_BL_ZERO, GX_LO_COPY);
    drawShape();
    GXSetCullMode(GX_CULL_NONE);
    GXSetColorUpdate(1);
    GXSetDstAlpha(1, 0);
#ifdef TARGET_PC
    if (portProf) {
        const unsigned char* const p1 = __PortGXFifoPtr;
        port_shv_note(1, p1 >= portP0 && p1 - portP0 < 65536 ? static_cast< unsigned >(p1 - portP0) : 0u, static_cast< long long >(port_host_time_ns() - portT0));
    }
#endif
}

ShadowVolumeDrawInit::~ShadowVolumeDrawInit() {
}
