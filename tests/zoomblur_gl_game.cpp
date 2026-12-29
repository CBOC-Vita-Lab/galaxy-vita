// GXV_ZOOMBLUR_FIX host proof (#56, the streaks at the switch to first person), the game's half; tools/test_zoomblur_gl.sh. The PRODUCTION FullScreenBlur.cpp and DirectDraw.cpp
// on the console's GX library, the vgx front end and the GLES back end on Mesa (the renderer's half is tests/clipblur_gl_main.cpp).
// Per picture, in the order of GameScene::draw3D: the scene, the blur, the screen capture (the "Indirect" one, which the NEXT picture's blur reads), a read-back, the display copy.
// ZB_HW=1 is the reference, the console: an EFB of 528 rows (CB_EFBH=528), and the offset 1584 taken as the hardware takes it, 464 rows down.
// Stands in for: JUTTexture's GX calls, the render mode, MR::* (their GX calls), the player's 128x64 texture.
#include "Game/Screen/FullScreenBlur.hpp"
#include "Game/Util/DirectDraw.hpp"
#include "JSystem/JUtility/JUTTexture.hpp"
#include "JSystem/JUtility/JUTVideo.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <revolution/gx.h>
#include <revolution/mtx.h>

extern "C" {
void* hx_guest_alloc(u32 bytes);
void hx_fifo_init(void);
void hx_fifo_flush(void);
void hx_mark(int which);
}

namespace {
constexpr int kW = 640, kH = 456;
GXRenderModeObj sMode;
alignas(16) unsigned char sVideo[512];
JUTTexture *sScreen = nullptr, *sBlur = nullptr;
u8 *sReadback = nullptr, *sXfb = nullptr;
bool hardware() {
    static const bool on = std::getenv("ZB_HW") != nullptr;
    return on;
}
}  // namespace
JUTVideo* JUTVideo::sManager = reinterpret_cast< JUTVideo* >(sVideo);

// (FullScreenBlur.cpp is compiled with GXSetScissorBoxOffset renamed to this)
extern "C" void zbScissorBoxOffset(s32 x, s32 y) {
    if (!hardware()) {
        GXSetScissorBoxOffset(x, y);
        return;
    }
    const f32 row = y == 1584 ? 464.0f : 0.0f;  // (-1584 wraps to 464)
    GXSetViewport(0.0f, row, kW, kH, 0.0f, 1.0f);
    GXSetScissor(0, static_cast< u32 >(row), kW, row != 0.0f ? 64 : kH);
}

namespace MR {
    s32 getScreenWidth() {
        return kW;
    }
    s32 getScreenHeight() {
        return kH;
    }
    void setDefaultViewportAndScissor() {
        GXSetViewport(0.0f, 0.0f, kW, kH, 0.0f, 1.0f);
        GXSetScissor(0, 0, kW, kH);
    }
    void loadProjectionMtx() {
    }
    void loadViewMtx() {
    }
    const ResTIMG* getScreenResTIMG() {
        return sScreen->mTIMG;
    }
    JUTTexture* getFullScreenBlurTexture() {
        return sBlur;
    }
    void nonFilteredCapture(JUTTexture* pTexture, s16 x, s16 y) {
        GXSetCopyFilter(GX_FALSE, sMode.sample_pattern, GX_FALSE, sMode.vfilter);
        pTexture->capture(x, y, (GXTexFmt)pTexture->getFormat(), false, 0);
    }
    void reinitGX() {  // (J3DSys::reinitGX + DrawUtil's GXSetAlphaUpdate(GX_FALSE): as tests/bloom_fast_gl_game.cpp)
        static u8* nullTexGuest = nullptr;
        if (!nullTexGuest) {
            nullTexGuest = static_cast< u8* >(hx_guest_alloc(64));
        }
        const GXColor black = {0, 0, 0, 0}, white = {255, 255, 255, 255};
        GXSetNumChans(0);
        GXSetNumTexGens(1);
        GXSetNumTevStages(1);
        GXSetNumIndStages(0);
        GXSetCullMode(GX_CULL_BACK);
        GXSetCoPlanar(GX_FALSE);
        GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
        GXSetChanCtrl(GX_COLOR1A1, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
        GXSetChanAmbColor(GX_COLOR0A0, black);
        GXSetChanAmbColor(GX_COLOR1A1, black);
        GXSetChanMatColor(GX_COLOR0A0, white);
        GXSetChanMatColor(GX_COLOR1A1, white);
        GXSetCurrentMtx(GX_PNMTX0);
        for (int i = 0; i < 8; i++) {
            GXSetTexCoordGen2(GXTexCoordID(i), GX_TG_MTX2x4, GXTexGenSrc(GX_TG_TEX0 + i), GX_IDENTITY, GX_FALSE, 0x7D);
        }
        GXTexObj texObj;
        GXInitTexObj(&texObj, nullTexGuest, 4, 4, GX_TF_IA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        for (int i = 0; i < 8; i++) {
            GXLoadTexObj(&texObj, GXTexMapID(i));
        }
        for (int i = 0; i < 16; i++) {
            GXSetTevOrder(GXTevStageID(i), GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
        }
        GXSetTevColor(GX_TEVREG0, white);
        GXSetTevColor(GX_TEVREG1, white);
        GXSetTevColor(GX_TEVREG2, white);
        GXSetTevKColor(GX_KCOLOR0, white);
        GXSetTevKColor(GX_KCOLOR1, white);
        GXSetTevKColor(GX_KCOLOR2, white);
        GXSetTevKColor(GX_KCOLOR3, white);
        for (int i = 0; i < 16; i++) {
            GXSetTevColorIn(GXTevStageID(i), GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
            GXSetTevColorOp(GXTevStageID(i), GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GXTevStageID(i), GX_CA_RASA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
            GXSetTevAlphaOp(GXTevStageID(i), GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevKColorSel(GXTevStageID(i), GX_TEV_KCSEL_1_4);
            GXSetTevKAlphaSel(GXTevStageID(i), GX_TEV_KASEL_1);
            GXSetTevSwapMode(GXTevStageID(i), GX_TEV_SWAP0, GX_TEV_SWAP0);
        }
        GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
        GXSetTevSwapModeTable(GX_TEV_SWAP1, GX_CH_RED, GX_CH_RED, GX_CH_RED, GX_CH_ALPHA);
        GXSetTevSwapModeTable(GX_TEV_SWAP2, GX_CH_GREEN, GX_CH_GREEN, GX_CH_GREEN, GX_CH_ALPHA);
        GXSetTevSwapModeTable(GX_TEV_SWAP3, GX_CH_BLUE, GX_CH_BLUE, GX_CH_BLUE, GX_CH_ALPHA);
        GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        for (int i = 0; i < 16; i++) {
            GXSetTevDirect(GXTevStageID(i));
        }
        GXSetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        GXSetColorUpdate(GX_TRUE);
        GXSetAlphaUpdate(GX_TRUE);
        GXSetDither(GX_TRUE);
        GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 1.0f, black);
        GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
        GXSetZCompLoc(GX_TRUE);
    }
}  // namespace MR

void JUTTexture::initTexObj() {
    GXInitTexObj(&mObj, mImage, mTIMG->mWidth, mTIMG->mHeight, static_cast< GXTexFmt >(mTIMG->mFormat), static_cast< GXTexWrapMode >(mWrapS),
                 static_cast< GXTexWrapMode >(mWrapT), GX_FALSE);
    GXInitTexObjLOD(&mObj, static_cast< GXTexFilter >(mMinType), static_cast< GXTexFilter >(mMagType), mMinLod / 8.0f, mMaxLod / 8.0f, mLodBias / 100.0f,
                    mTIMG->mBiasClamp, mTIMG->mDoEdgeLod, static_cast< GXAnisotropy >(mTIMG->mMaxAnisotropy));
}
void JUTTexture::load(GXTexMapID id) {
    GXLoadTexObj(&mObj, id);
}
void JUTTexture::capture(int x, int y, GXTexFmt format, bool mipmap, GXBool clear) {
    if (mFlag & 0x1) {
        if (mipmap) {
            GXSetTexCopySrc(x, y, mTIMG->mWidth * 2, mTIMG->mHeight * 2);
        } else {
            GXSetTexCopySrc(x, y, mTIMG->mWidth, mTIMG->mHeight);
        }
        GXSetTexCopyDst(mTIMG->mWidth, mTIMG->mHeight, format, mipmap);
        GXCopyTex(mImage, clear);
        GXPixModeSync();
    }
}
JUTTexture::~JUTTexture() {
}
void JUTTexture::storeTIMG(const ResTIMG* pTimg, u8) {
    mTIMG = pTimg;
    mImage = reinterpret_cast< u8* >(const_cast< ResTIMG* >(pTimg)) + pTimg->mImageDataOffset;
    mPalette = nullptr;
    mWrapS = pTimg->mWrapS;
    mWrapT = pTimg->mWrapT;
    mMinType = pTimg->mMinType;
    mMagType = pTimg->mMagType;
    mMinLod = mMaxLod = 0;
    mLodBias = 0;
    initTexObj();
}

namespace {
JUTTexture* makeTexture(int w, int h) {  // (as JUTTexture(w, h, GX_TF_RGB565))
    const u32 bytes = GXGetTexBufferSize(w, h, GX_TF_RGB565, GX_FALSE, 1);
    ResTIMG* timg = static_cast< ResTIMG* >(hx_guest_alloc(bytes + sizeof(ResTIMG)));
    std::memset(timg, 0, sizeof(ResTIMG));
    timg->mFormat = GX_TF_RGB565;
    timg->mWidth = w;
    timg->mHeight = h;
    timg->mWrapS = GX_CLAMP;
    timg->mWrapT = GX_CLAMP;
    timg->mMinType = GX_LINEAR;
    timg->mMagType = GX_LINEAR;
    timg->mImageNum = 1;
    timg->mImageDataOffset = sizeof(ResTIMG);
    JUTTexture* t = new JUTTexture();
    t->storeTIMG(timg, static_cast< u8 >(0));
    t->setCaptureFlag(true);
    return t;
}
void vtx(f32 x, f32 y, u8 r, u8 g, u8 b) {
    GXPosition3f32(x, y, -100.0f);
    GXColor4u8(r, g, b, 255);
}
void quad(f32 x0, f32 y0, f32 x1, f32 y1, u8 r, u8 g, u8 b) {
    GXBegin(GX_QUADS, GX_VTXFMT1, 4);
    vtx(x0, y0, r, g, b);
    vtx(x1, y0, r, g, b);
    vtx(x1, y1, r, g, b);
    vtx(x0, y1, r, g, b);
    GXEnd();
}
// A sky over a floor of coloured stripes (what the picture's last row is made of), with blocks in it; it moves sideways with the picture number.
void drawScene(int n) {
    MR::reinitGX();
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    Mtx m;
    PSMTXIdentity(m);
    GXLoadPosMtxImm(m, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    Mtx44 p;
    C_MTXOrtho(p, 0.0f, kH, 0.0f, kW, 0.0f, 10000.0f);
    GXSetProjection(p, GX_ORTHOGRAPHIC);
    GXSetViewport(0.0f, 0.0f, kW, kH, 0.0f, 1.0f);
    GXSetScissor(0, 0, kW, kH);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    quad(0, 0, kW, 250, 90, 140, 210);
    const f32 shift = std::getenv("ZB_STILL") ? 0.0f : 6.0f * n;
    for (int i = -1; i < 17; ++i) {
        const f32 x = i * 40.0f + std::fmod(shift, 80.0f) - 40.0f;
        if (i & 1) {
            quad(x, 250, x + 40, kH, 40, 90, 30);
        } else {
            quad(x, 250, x + 40, kH, 220, 200, 120);
        }
    }
    quad(120 + shift, 120, 200 + shift, 330, 200, 40, 40);
    quad(400 + shift, 60, 520 + shift, 130, 250, 250, 240);
    quad(300, 200, 340, 300, 30, 30, 60);
}
}  // namespace

extern "C" void hg_init(int) {
    hx_fifo_init();
    static u8 fifoDummy[64];
    GXInit(fifoDummy, sizeof fifoDummy);
    sMode = GXNtsc480IntDf;
    sMode.fbWidth = kW;
    sMode.efbHeight = kH;
    sMode.xfbHeight = kH;
    *reinterpret_cast< GXRenderModeObj** >(sVideo + sizeof(void*)) = &sMode;
    GXSetPixelFmt(GX_PF_RGBA6_Z24, GX_ZC_LINEAR);
    GXSetCopyFilter(GX_FALSE, sMode.sample_pattern, GX_FALSE, sMode.vfilter);
    GXSetDispCopySrc(0, 0, kW, kH);
    GXSetDispCopyDst(kW, kH);
    sReadback = static_cast< u8* >(hx_guest_alloc(GXGetTexBufferSize(kW, kH, GX_TF_RGBA8, GX_FALSE, 1)));
    sXfb = static_cast< u8* >(hx_guest_alloc(kW * kH * 2));
    sScreen = makeTexture(kW, kH);
    sBlur = makeTexture(128, 64);
}

extern "C" void hg_frame(int n) {
    drawScene(n);
    hx_fifo_flush();
    hx_mark(0);
    // (CenterScreenBlur::start(20, 15, 80, 5, 10), the switch to first person: 2 turns a picture; from the second picture on, as the first has nothing captured yet)
    const f32 rate = n < 2 ? 0.0f : std::fmin((n - 2) * 2 / 5.0f, 1.0f);
    if (n >= 2 && !std::getenv("ZB_OFF")) {
        const u8 alpha = static_cast< u8 >(80 * rate);
        MR::drawFullScreenBlur(15.0f * rate, 15.0f * rate, alpha, alpha);
    }
    hx_fifo_flush();
    hx_mark(1);
    GXSetViewport(0.0f, 0.0f, kW, kH, 0.0f, 1.0f);
    GXSetScissor(0, 0, kW, kH);
    GXSetCopyFilter(GX_FALSE, sMode.sample_pattern, GX_FALSE, sMode.vfilter);
    sScreen->capture(0, 0, GX_TF_RGB565, false, 0);
    GXSetTexCopySrc(0, 0, kW, kH);
    GXSetTexCopyDst(kW, kH, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(sReadback, GX_FALSE);
    GXPixModeSync();
    GXSetCopyClear(GXColor{0, 0, 0, 0}, 0xFFFFFF);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXCopyDisp(sXfb, GX_TRUE);
    hx_fifo_flush();
}
