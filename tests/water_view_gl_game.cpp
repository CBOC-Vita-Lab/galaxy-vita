// The sea and the view under water (#60) through the PRODUCTION code: decomp OceanBowl.cpp, OceanRingDrawer.cpp, WaterCameraFilter.cpp, BloomEffect.cpp, ImageEffectLocalUtil.cpp, the
// console's GX library, the vgx front end and the GLES back end on Mesa (tools/test_water_view_gl.sh; the harness of tests/bloom_fast_gl_{game,main,gx}). No game data: the textures
// are made here. A picture: sky, a chequered sea bed, pillars and a swimming box in the depth buffer, the game's marked "Indirect" capture, the sea, and under water the filter and
// the glow of the surface. Environment:
//   WV_SEA=bowl|ring   whose surface;  WV_WET=1  the camera under water;  WV_YAW / WV_PITCH degrees, WV_MOVE units (to the right) a picture;  WV_SWIM  units the box moves a picture
//   WV_WAVES=1  the game's own waves (OceanBowlPoint / WaterPoint, moving) instead of a low swell at rest;  WV_EYE  the camera's height above the water (850), WV_DOWN degrees down (24)
//   WV_AHEAD=1 the ring's far side before the camera;  WV_RING its radius;  WV_OTHER_STAGE=1 a stage without the glow under water;  WV_MASK_SHARP=1 a mask with a hard edge
//   WV_STEP  game turns a picture (2: an even 30);  WV_ALPHA  the filter's (255);  WV_MASK_OTHER=1  a mask of a format port/ocean_live.h does not read
#define hg_frame hg_bloom_frame
#include "bloom_fast_gl_game.cpp"
#undef hg_frame
#include "Game/Map/OceanBowl.hpp"
#include "Game/Map/OceanBowlBloomDrawer.hpp"
#include "Game/Map/OceanBowlPoint.hpp"
#include "Game/Map/OceanRing.hpp"
#include "Game/Map/OceanRingDrawer.hpp"
#include "Game/Map/WaterInfo.hpp"
#include "Game/Map/WaterPoint.hpp"
#include "Game/Screen/WaterCameraFilter.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/MtxUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/RailUtil.hpp"
#include "Game/Util/SchedulerUtil.hpp"
#include "port/ocean_mesh.h"

namespace {
f32 sView[12];
TVec3f sPlayer(0.0f, -60.0f, 0.0f), sEye(0.0f, 0.0f, 0.0f);
bool sWet = false, sRingSea = false;
JUTTexture* sScreen = nullptr;
OceanBowl* sBowl = nullptr;
OceanBowlBloomDrawer* sBowlBloom = nullptr;
OceanRing* sRing = nullptr;
OceanRingDrawer* sRingDrawer = nullptr;
WaterCameraFilter* sFilter = nullptr;

template < class T >
T* blank() {
    return static_cast< T* >(std::calloc(1, sizeof(T) + 64));
}
// A GX texture: I8 (one byte) or IA8 (intensity, alpha) of a function of the texel.
template < class F >
ResTIMG* image(int w, int h, GXTexFmt fmt, u8 wrap, F&& value) {
    const u32 bytes = GXGetTexBufferSize(w, h, fmt, GX_FALSE, 1);
    ResTIMG* t = static_cast< ResTIMG* >(hx_guest_alloc(bytes + 64));
    t->mFormat = fmt;
    t->mWidth = w;
    t->mHeight = h;
    t->mWrapS = t->mWrapT = wrap;
    t->mMinType = t->mMagType = GX_LINEAR;
    t->mImageNum = 1;
    t->mImageDataOffset = 32;
    u8* p = reinterpret_cast< u8* >(t) + 32;
    const int bh = 4, bw = fmt == GX_TF_I8 ? 8 : 4;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            u8* b = p + ((y / bh) * (w / bw) + x / bw) * 32;
            const u8 v = static_cast< u8 >(value(x, y));
            if (fmt == GX_TF_I8) {
                b[(y % 4) * 8 + x % 8] = v;
            } else {
                b[((y % 4) * 4 + x % 4) * 2] = b[((y % 4) * 4 + x % 4) * 2 + 1] = v;
            }
        }
    }
    return t;
}
ResTIMG *sWater = nullptr, *sIndirect = nullptr, *sMask = nullptr;
}  // namespace

// ---- the game's helpers those files ask for
void JUTTexture::storeTIMG(const ResTIMG* p, u8) {
    mTIMG = p;
    mImage = reinterpret_cast< u8* >(const_cast< ResTIMG* >(p)) + p->mImageDataOffset;
    mPalette = nullptr;
    mWrapS = p->mWrapS;
    mWrapT = p->mWrapT;
    mMinType = p->mMinType;
    mMagType = p->mMagType;
    mMinLod = mMaxLod = mLodBias = 0;
    initTexObj();
}
void* operator new[](std::size_t n, int) {
    return hx_guest_alloc(static_cast< u32 >(n));
}
namespace MR {
    bool isValidDraw(const LiveActor*) {
        return true;
    }
    bool isCameraInWater() {
        return sWet;
    }
    TVec3f* getPlayerPos() {
        return &sPlayer;
    }
    TVec3f* getPlayerCenterPos() {
        return &sPlayer;
    }
    void resetTextureCacheSize() {
    }
    const ResTIMG* getScreenResTIMG() {
        return sScreen->mTIMG;
    }
    const ResTIMG* loadTexFromArc(const char*, const char* pName) {
        return std::strcmp(pName, "WaterIndirect.bti") == 0 ? sIndirect : std::strcmp(pName, "Mask.bti") == 0 ? sMask : sWater;
    }
    bool isLoopRail(const LiveActor*) {
        return true;
    }
    s32 getScreenWidth() {
        return 640;
    }
    bool calcScreenPosition(TVec2f* p, const TVec3f&) {
        p->x = 320.0f;
        p->y = 228.0f;
        return true;
    }
    bool calcNormalizedScreenPosition(TVec3f* p, const TVec3f&) {
        p->x = p->y = p->z = 0.0f;
        return true;
    }
    void makeMtxRotate(MtxPtr m, f32, f32, f32 z) {
        PSMTXIdentity(m);
        const f32 r = z * 3.14159265f / 180.0f;
        m[0][0] = m[1][1] = std::cos(r);
        m[1][0] = std::sin(r);
        m[0][1] = -m[1][0];
    }
    TVec3f getCamZdir() {
        return TVec3f(-sView[8], -sView[9], -sView[10]);
    }
    const TVec3f getCamPos() {
        return sEye;
    }
    void loadTexProjectionMtx(u32 id) {  // (DrawUtil.cpp: the picture's own coordinates)
        const f32 ty = std::tan(22.5f * 3.14159265f / 180.0f), tx = ty * (16.0f / 9.0f);
        Mtx m;
        for (int j = 0; j < 4; j++) {
            m[0][j] = 0.5f / tx * sView[j] - 0.5f * sView[8 + j];
            m[1][j] = -0.5f / ty * sView[4 + j] - 0.5f * sView[8 + j];
            m[2][j] = -sView[8 + j];
        }
        GXLoadTexMtxImm(m, id, GX_MTX3x4);
    }
    ProhibitSchedulerAndInterrupts::ProhibitSchedulerAndInterrupts(bool) {
    }
    ProhibitSchedulerAndInterrupts::~ProhibitSchedulerAndInterrupts() {
    }
}  // namespace MR
f32 WaterAreaFunction::getCameraWaterDepth() {
    return -sEye.y;
}
WaterPoint* OceanRing::getPoint(int x, int y) const {
    return mWaterPoints[y * mStride + x];
}
extern "C" int __PortGXReplayOk(void) {
    return 1;
}

namespace {
void worldDraw() {
    setupColourDraw(false, true, true);
    Mtx44 p;
    C_MTXPerspective(p, 45.0f, 16.0f / 9.0f, 10.0f, 100000.0f);
    GXSetProjection(p, GX_PERSPECTIVE);
    GXLoadPosMtxImm(MR::getCameraViewMtx(), GX_PNMTX0);
}
void corner(f32 x, f32 y, f32 z, int r, int g, int b) {
    GXPosition3f32(x, y, z);
    GXColor4u8(r, g, b, 255);
}
void box(f32 x, f32 y0, f32 y1, f32 z, f32 w, int r, int g, int b) {
    const f32 c[4][2] = {{x - w, z - w}, {x + w, z - w}, {x + w, z + w}, {x - w, z + w}};
    GXBegin(GX_QUADS, GX_VTXFMT1, 20);
    for (int i = 0; i < 4; i++) {
        const int j = (i + 1) & 3, d = i * 14;
        corner(c[i][0], y0, c[i][1], r - d, g - d, b - d);
        corner(c[j][0], y0, c[j][1], r - d, g - d, b - d);
        corner(c[j][0], y1, c[j][1], r - d, g - d, b - d);
        corner(c[i][0], y1, c[i][1], r - d, g - d, b - d);
    }
    for (int i = 0; i < 4; i++) {
        corner(c[i][0], y1, c[i][1], r, g, b);
    }
    GXEnd();
}
void drawWorld(int n) {
    setupColourDraw(true, true, true);
    const u8 sky[4][3] = {{40, 70, 140}, {60, 90, 170}, {150, 170, 200}, {120, 150, 190}};
    gradQuad(0, 0, kW, kH, 9999, sky);
    worldDraw();
    for (int z = -8; z < 8; z++) {
        GXBegin(GX_QUADS, GX_VTXFMT1, 64);
        for (int x = -8; x < 8; x++) {
            const int k = ((x + z) & 1) ? 70 : 0, h = (x * 37 + z * 91) & 63;
            const f32 X = x * 400.0f, Z = z * 400.0f;
            corner(X, -500, Z, 110 + k + h / 4, 100 + k, 70 + h / 2);
            corner(X + 400, -500, Z, 110 + k + h / 4, 100 + k, 70 + h / 2);
            corner(X + 400, -500, Z + 400, 110 + k + h / 4, 100 + k, 70 + h / 2);
            corner(X, -500, Z + 400, 110 + k + h / 4, 100 + k, 70 + h / 2);
        }
        GXEnd();
    }
    box(-700, -500, 300, -500, 120, 200, 180, 150);
    box(600, -500, -80, 200, 90, 190, 90, 80);
    box(200, -500, 500, -1500, 200, 90, 160, 80);
    box(-200 + n * envF("WV_SWIM"), -260, -120, 250, 60, 235, 60, 50);  // (the swimmer)
}
// The game's waves (OceanBowlPoint::calcHeightStatic, WaterPoint::calcHeight) after `t` turns.
void moveSea(f32 t) {
    if (std::getenv("WV_WAVES") == nullptr) {
        return;
    }
    for (int x = 0; x < 25; x++) {
        for (int y = 0; y < 25; y++) {
            OceanBowlPoint* pt = sBowl->getPoint(x, y);
            pt->mVertexPosition.y = 30.0f * std::sin(-0.04f * t + 0.003f * pt->mPosition.x + 0.003f * pt->mPosition.z) + 40.0f * std::sin(-0.04f * t + 0.003f * pt->mPosition.z);
        }
    }
    for (int i = 0; sRing != nullptr && i < sRing->mWaterPointNum; i++) {
        WaterPoint* pt = sRing->mWaterPoints[i];
        const f32 across = (i % 15) * 171.42857f, along = (i / 15) * 200.0f, edge = std::min(std::min(i % 15, 14 - i % 15) * 0.5f, 1.0f);
        pt->mPosition.y = edge * (80.0f * std::sin(-0.04f * t + 0.003f * across + 0.0003f * along) + 100.0f * std::sin(-0.06f * t + 0.0025f * along));
    }
}
void makeSea() {
    sWater = image(64, 64, GX_TF_I8, GX_REPEAT, [](int x, int y) {
        const f32 k = 6.2831853f / 64;
        return 105 + 50 * std::sin(k * (3 * x + y)) + 45 * std::cos(k * (2 * y - x)) + 18 * std::sin(k * (9 * x + 7 * y));
    });
    sIndirect = image(32, 32, GX_TF_IA8, GX_REPEAT, [](int x, int y) { return 128 + 60 * std::sin(6.2831853f / 32 * (x + 2 * y)); });
    const int side = std::getenv("WV_MASK_SHARP") ? 64 : 32;
    sMask = image(side, side, std::getenv("WV_MASK_OTHER") ? GX_TF_CMPR : GX_TF_I8, GX_CLAMP, [side](int x, int y) {
        const f32 c = side * 11.0f / 32.0f, dx = (x - c) / c, dy = (y - c) / c, r = std::sqrt(dx * dx + dy * dy);
        if (side == 64) {  // (an edge of one texel, the worst a mask can have)
            return r < 0.8f ? 255.0f : 0.0f;
        }
        return r < 0.6f ? 255.0f : r > 1.0f ? 60.0f : 255.0f - (r - 0.6f) / 0.4f * 195.0f;
    });
    sScreen = makeTexture(1.0f, GX_TF_RGB565);
    sBowl = blank< OceanBowl >();
    sBowl->mUp.y = 1.0f;
    sBowl->mRadius = 6000.0f;
    sBowl->_A98 = 5.0f / 120.0f;
    sBowl->mWaterTex = new JUTTexture(sWater, 0);
    sBowl->mWaterIndirectTex = new JUTTexture(sIndirect, 0);
    sBowl->mMaskTex = new JUTTexture(sMask, 0);
    f32** const arrays[4] = {&sBowl->mVtxTex0Array, &sBowl->mVtxTex1Array, &sBowl->mVtxTex2Array, &sBowl->mVtxTex3Array};
    const f32 rate[4] = {0.05f, 0.05f, 0.1f, 5.0f / 120.0f};
    for (int a = 0; a < 4; a++) {  // (OceanBowl::initPoints)
        f32* p = *arrays[a] = static_cast< f32* >(hx_guest_alloc(24 * 25 * 4 * sizeof(f32)));
        for (int x = 0; x < 24; x++) {
            for (int y = 0; y < 25; y++, p += 4) {
                p[0] = (x + 1) * rate[a];
                p[2] = x * rate[a];
                p[1] = p[3] = y * rate[a];
            }
        }
    }
    for (int x = 0; x < 25; x++) {
        for (int y = 0; y < 25; y++) {
            OceanBowlPoint* pt = blank< OceanBowlPoint >();
            pt->mPosition.set((y - 12) * 200.0f, 0.0f, (x - 12) * 200.0f);
            pt->mVertexPosition.set(pt->mPosition);
            pt->mVertexPosition.y = 20.0f * std::sin(0.003f * pt->mPosition.x) + 15.0f * std::sin(0.004f * pt->mPosition.z);
            pt->mAlpha = x < 3 ? x * 85 : 255;  // (the bowl's rim)
            sBowl->setPoint(x, y, pt);
        }
    }
    sBowlBloom = blank< OceanBowlBloomDrawer >();
    sBowlBloom->mHost = sBowl;
    if (sRingSea) {
        sRing = blank< OceanRing >();
        sRing->mSegCount = 60;
        sRing->mStride = 15;
        sRing->mWaterPointNum = 900;
        sRing->mWaterPoints = static_cast< WaterPoint** >(std::calloc(900, sizeof(WaterPoint*)));
        const f32 r = envF("WV_RING") > 0 ? envF("WV_RING") : 2600.0f;
        for (int i = 0; i < 900; i++) {
            WaterPoint* pt = sRing->mWaterPoints[i] = blank< WaterPoint >();
            const f32 a = 6.2831853f * (i / 15) / 60, d = r + (i % 15 - 7) * 171.4f;
            pt->mOrigPos.set(d * std::sin(a), 0.0f, (std::getenv("WV_AHEAD") ? -1.0f : 1.0f) * (r - d * std::cos(a)));  // (WV_AHEAD: the far side is before the camera)
            pt->mPosition.set(pt->mOrigPos);
            pt->mAlpha = 255;
        }
        sRingDrawer = new OceanRingDrawer(sRing);  // (its display lists: alpha 1, no waves)
        for (int i = 0; i < 900; i++) {
            WaterPoint* pt = sRing->mWaterPoints[i];
            pt->mAlpha = 60 + (std::min(i % 15, 14 - i % 15) * 65 > 195 ? 195 : std::min(i % 15, 14 - i % 15) * 65);
            pt->mPosition.y = 20.0f * std::sin(0.003f * pt->mPosition.x);
        }
    }
    sFilter = blank< WaterCameraFilter >();
    sFilter->mWaterAlpha = std::getenv("WV_ALPHA") ? envF("WV_ALPHA") : 255.0f;
    const GXColor c = {30, 34, 0, 0};
    sFilter->mWaterColor.mGXColor = c;
    sFilter->mScreenTex = makeTexture(1.0f, GX_TF_RGB565);
    sFilter->mFilterTex = new JUTTexture(sIndirect, 0);
    sBloom->_18 = 40 / 255.0f;  // (WaterAreaHolder::movement)
    sBloom->_1C = 20 / 255.0f;
}
}  // namespace

extern "C" void hg_frame(int n, int) {
    static WaterInfo* sInfo = nullptr;
    if (sBowl == nullptr) {
        sWet = std::getenv("WV_WET") != nullptr;
        sRingSea = std::getenv("WV_SEA") != nullptr && std::strcmp(std::getenv("WV_SEA"), "ring") == 0;
        makeSea();
        sInfo = blank< WaterInfo >();
        sInfo->mSurfaceNormal.y = 1.0f;
        sInfo->mOceanRing = sRingSea ? sRing : nullptr;
        gTestWater = sWet ? sInfo : nullptr;
        gTestView = sView;
        gTestWaterStage = std::getenv("WV_OTHER_STAGE") == nullptr;
    }
    ImageEffectLocalUtil::portPictureTick();
    sCamTurns += envF("WV_STEP") > 0 ? static_cast< u32 >(envF("WV_STEP")) : 1u;  // (CameraRotChecker: once a game turn)
    const f32 t = n * (envF("WV_STEP") > 0 ? envF("WV_STEP") : 1.0f), k = 3.14159265f / 180.0f;
    const f32 yaw = t * envF("WV_YAW") * k, pitch = ((sWet ? 14.0f : std::getenv("WV_DOWN") ? -envF("WV_DOWN") : -24.0f) + t * envF("WV_PITCH")) * k;
    sEye.set(t * envF("WV_MOVE"), sWet ? -330.0f : envF("WV_EYE") > 0 ? envF("WV_EYE") : 850.0f, sWet ? 1100.0f : 1500.0f);
    moveSea(t);
    const f32 cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const f32 rows[3][3] = {{cy, 0.0f, -sy}, {sy * sp, cp, cy * sp}, {sy * cp, -sp, cy * cp}};  // (right, up, back)
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            sView[i * 4 + j] = rows[i][j];
        }
        sView[i * 4 + 3] = -(rows[i][0] * sEye.x + rows[i][1] * sEye.y + rows[i][2] * sEye.z);
    }
    sInfo->mSurfacePos.set(sEye.x, 0.0f, sEye.z);
    port::ocean::MeshInvalidate(sBowl);
    // the waves' textures go on
    sBowl->mTexU0 = 1.0f - 0.0008f * t;
    sBowl->mTexV0 = 1.0f - 0.0008f * t;
    sBowl->mTexU1 = 1.0f - 0.001f * t;
    sBowl->mTexV1 = 0.0008f * t;
    if (sRingDrawer) {
        sRingDrawer->_C = 1.0f - 0.003f * t;
        sRingDrawer->_10 = 1.0f - 0.001f * t;
        sRingDrawer->_14 = 1.0f - 0.002f * t;
        sRingDrawer->_18 = 0.001f * t;
    }
    GXSetViewport(0.0f, 0.0f, kW, kH, 0.0f, 1.0f);
    GXSetScissor(0, 0, kW, kH);
    drawWorld(static_cast< int >(t));
    hx_fifo_flush();
    hx_mark(0);
    port_gx_marker(10u | (7u << 8));  // (CaptureScreenDirector::captureIfAllow)
    sScreen->capture(0, 0, GX_TF_RGB565, false, 0);
    MR::reinitGX();
    worldDraw();
    if (sRingSea) {
        sRingDrawer->draw();
    } else {
        sBowl->OceanBowl::draw();
    }
    if (sWet) {
        sFilter->drawBody();
        MR::reinitGX();
        sBloom->preDraw();
        if (!ImageEffectLocalUtil::portBloomReusingNow()) {
            worldDraw();
            if (sRingSea) {
                sRingDrawer->drawBloom();
            } else {
                sBowlBloom->OceanBowlBloomDrawer::draw();
            }
        }
        MR::reinitGX();
        sBloom->postDraw();
    }
    hx_fifo_flush();
    hx_mark(1);
    GXSetCopyFilter(GX_FALSE, sMode.sample_pattern, GX_FALSE, sMode.vfilter);
    GXSetTexCopySrc(0, 0, kW, kH);
    GXSetTexCopyDst(kW, kH, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(sReadback, GX_FALSE);
    GXPixModeSync();
    GXSetCopyClear(GXColor{0, 0, 0, 255}, 0xFFFFFF);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXCopyDisp(sXfb, GX_TRUE);
    hx_fifo_flush();
}
