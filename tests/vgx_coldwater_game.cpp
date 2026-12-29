// The game's half of tests/vgx_coldwater_gl.cpp: MarioActor::drawColdWaterDamage and drawRasterScroll as they are (decomp Game/Player/MarioActorSpecialDraw.cpp),
// TDDraw::setup (Game/Util/DirectDraw.cpp) and the console's GX library, on a MarioActor made of zeroes. Built with the game's flags by
// tools/test_vgx_coldwater_gl.sh. What stands in: the scene heap, the camera, the screen's sizes.
#include "Game/Player/Mario.hpp"
#include "Game/Player/MarioActor.hpp"
#include "Game/Player/MarioSwim.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DirectDraw.hpp"
#include "Game/Util/MemoryUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include <JSystem/JKernel/JKRSolidHeap.hpp>
#include "port/host_vector.h"
#include <JSystem/JUtility/JUTTexture.hpp>
#include <JSystem/JUtility/JUTVideo.hpp>
#include <cstdlib>
#include <cstring>
#include <revolution/gx.h>
#include <revolution/mtx.h>
#include "port/gx_fifo.h"

extern "C" {
void* hx_guest_alloc(u32 bytes);
void hx_fifo_init(void);
void hx_fifo_flush(void);
u32 port_host_to_phys(const void* p);  // (tests/bloom_fast_gl_gx.c)
}
namespace {
constexpr int kW = 640, kH = 456;
GXRenderModeObj sMode;
alignas(16) unsigned char sVideo[512];
s32 sHeapFree = 8 << 20;
alignas(64) unsigned char sActorMem[sizeof(MarioActor)], sMarioMem[sizeof(Mario)], sSwimMem[sizeof(MarioSwim)];
MarioActor* const sActor = reinterpret_cast< MarioActor* >(sActorMem);
u8 *sReadback = nullptr, *sOwn = nullptr;
}  // namespace
extern "C" void port_heap_guard_register(const char*, PortHeapGuardFn, void*) {
}
JUTVideo* JUTVideo::sManager = reinterpret_cast< JUTVideo* >(sVideo);
namespace MR {
    s32 getFrameBufferWidth() {
        return kW;
    }
    s32 getScreenWidth() {
        return 832;
    }
    bool isScreen16Per9() {
        return true;
    }
    void loadViewMtx() {
    }
    void loadProjectionMtx() {
    }
    const TPos3f& getCameraViewMtx() {
        static TPos3f m;
        PSMTXIdentity(m.mMtx);
        return m;
    }
    void setDefaultViewportAndScissor() {
        GXSetViewport(0.0f, 0.0f, kW, kH, 0.0f, 1.0f);
        GXSetScissor(0, 0, kW, kH);
    }
    f32 getNearZ() {
        return 100.0f;
    }
    f32 getFarZ() {
        return 800000.0f;
    }
    const ResTIMG* getScreenResTIMG() {
        return nullptr;
    }
    JKRSolidHeap* getSceneHeapGDDR3() {
        return reinterpret_cast< JKRSolidHeap* >(sVideo);  // (only asked for its free size)
    }
    CurrentHeapRestorer::CurrentHeapRestorer(JKRHeap*) {
    }
    CurrentHeapRestorer::~CurrentHeapRestorer() {
    }
}  // namespace MR
// (the screen capture's texture, as portColdWaterWarmDraw binds it: an RGB565 copy target)
void JUTTexture::storeTIMG(const ResTIMG*, u8) {
}
JUTTexture::~JUTTexture() {
}
void JUTTexture::load(GXTexMapID id) {
    GXTexObj texture;
    GXInitTexObj(&texture, sOwn, kW, kH, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXLoadTexObj(&texture, id);
}
s32 JKRHeap::getFreeSize() {
    return sHeapFree;
}
void* operator new[](size_t bytes, int) {
    return hx_guest_alloc(static_cast< u32 >(bytes));
}
void operator delete[](void* p) noexcept {  // (the guest arena's pieces are not malloc's)
    if (p != nullptr && port_host_to_phys(p) - 0x00100000u >= (24u << 20)) {
        free(p);
    }
}
void operator delete[](void* p, size_t) noexcept {
    operator delete[](p);
}

extern "C" void cw_init(void) {
    sMode.fbWidth = kW;
    sMode.efbHeight = kH;
    *reinterpret_cast< GXRenderModeObj** >(sVideo + sizeof(void*)) = &sMode;  // (JUTVideo::mRenderObj, after the vtable pointer)
    hx_fifo_init();
    static u8 fifo[64];
    GXInit(fifo, sizeof fifo);
    GXSetPixelFmt(GX_PF_RGBA6_Z24, GX_ZC_LINEAR);
    GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
    sActor->mMario = reinterpret_cast< Mario* >(sMarioMem);
    sActor->mMario->mSwim = reinterpret_cast< MarioSwim* >(sSwimMem);
    sReadback = static_cast< u8* >(hx_guest_alloc(kW * kH * 4));
    sOwn = static_cast< u8* >(hx_guest_alloc(kW * kH * 2));
}
// kind: 0 dry, 1 cold water, 2 the raster scroll, 3 a GX_REPLACE put-back that writes its alpha, 4 cold water with a scene heap that has no room
extern "C" void cw_frame(int n, int kind) {
    MR::setDefaultViewportAndScissor();
    TDDraw::setup(0, 0, 2);
    GXSetAlphaUpdate(GX_TRUE);
    for (int i = 0; i < 64; i++) {  // the scene: blocks of colour, alpha 40 (not the 255 the RGB565 conversion gives)
        const f32 x = 104.0f * (i & 7), y = 57.0f * (i >> 3);
        const u32 c = (((i * 53 + n * 7) & 255) << 24) | (((i * 97 + 30) & 255) << 16) | (((i * 29 + n * 3) & 255) << 8) | 40u;
        TDDraw::drawFillBox(TVec3f(x, y, 0.0f), TVec3f(x + 104.0f, y + 57.0f, 0.0f), c);
    }
    GXSetAlphaUpdate(GX_FALSE);
    sActor->_37C = n;
    sActor->mMario->mSwim->mColdWaterDamageInterval = 120 - n * 3;
    if (kind == 1 || kind == 4) {
        if (kind == 4) {
            sHeapFree = 0;
        }
        sActor->drawColdWaterDamage();
        sHeapFree = 8 << 20;
    } else if (kind == 2) {
        sActor->drawRasterScroll(6.0f, 60, 50.0f);
    } else if (kind == 3) {
        GXSetTexCopySrc(0, 0, kW, kH);
        GXSetTexCopyDst(kW, kH, GX_TF_RGB565, GX_FALSE);
        GXCopyTex(sOwn, GX_FALSE);
        GXTexObj texture;
        GXInitTexObj(&texture, sOwn, kW, kH, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
        TDDraw::setup(1, 0, 2);
        GXSetAlphaUpdate(GX_TRUE);
        GXLoadTexObj(&texture, GX_TEXMAP0);
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        for (int i = 0; i < 4; i++) {
            const f32 u = i == 1 || i == 2 ? 1.0f : 0.0f, v = i >= 2 ? 1.0f : 0.0f;
            GXPosition3f32(832.0f * u, 456.0f * v, 0.0f);
            GXTexCoord2f32(u, v);
        }
        GXEnd();
    }
    GXSetTexCopySrc(0, 0, kW, kH);
    GXSetTexCopyDst(kW, kH, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(sReadback, GX_FALSE);
    hx_fifo_flush();
}
// GXV_COLD_WARM: the warm-up draws of Game/System/PortRehearse.cpp, its scope around them (the GX library's state put back after)
void portColdWaterWarmDraw();
static void marker(u32 kind) {
    __PortGXFifo_u8(0x61);
    __PortGXFifo_u32((0xFFu << 24) | kind);
}
extern "C" void cw_warm(void) {
    GXSetTexCopySrc(0, 0, kW, kH);
    GXSetTexCopyDst(kW, kH, GX_TF_RGB565, GX_FALSE);
    GXCopyTex(sOwn, GX_FALSE);
    static u8 saved[sizeof(GXData)];
    std::memcpy(saved, gx, sizeof saved);
    marker(PORT_GX_MARK_WARM_BEGIN);
    portColdWaterWarmDraw();
    marker(PORT_GX_MARK_WARM_END);
    std::memcpy(gx, saved, sizeof saved);
}
// (a new scene: GameSystemSceneController::exeDestroyScene gives the copy back)
extern "C" void port_raster_image_drop(void);
extern "C" void cw_new_scene(void) {
    port_raster_image_drop();
}
