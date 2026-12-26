#include "Game/System/MainLoopFramework.hpp"
#include "port/game_progress.h"
#include "Game/System/DrawSyncManager.hpp"
#include "Game/Util/BothDirList.hpp"
#include "Game/Util/SchedulerUtil.hpp"
#include <JSystem/J2DGraph/J2DOrthoGraph.hpp>
#include <JSystem/JUtility/JUTAssert.hpp>
#include <JSystem/JUtility/JUTConsole.hpp>
#include <JSystem/JUtility/JUTDirectPrint.hpp>
#include <JSystem/JUtility/JUTVideo.hpp>
#include <JSystem/JUtility/JUTXfb.hpp>
#include <revolution/gx/GXRegs.h>
#include <runtime.h>

#if defined(TARGET_PC)
#include <atomic>
#include "port/drawdone_other.h"
#include "port/turn_prof.h"  // (GXV_ENDWAIT_LOG: port_endwait_begin / _end)
// GXV_DRAWDONE_DEFER (platform/include/port/drawdone_defer.h, platform/src/port/perf.cpp): the end-of-turn wait for the front end may be made later.
extern "C" int port_gx_drawdone_defer_mode(void);
extern "C" void port_gx_drawdone_armed(void);
extern "C" int port_gx_drawdone_must_wait(int point);
extern "C" void port_gx_drawdone_waited(int64_t ns);
extern "C" void port_gx_drawdone_settle(int point);
extern "C" void GXWaitDrawDone(void);
extern "C" int port_frameskip_two_in_one(void);  // (perf.cpp, GXV_TURN_ELASTIC)
// GXV_DRAWDONE_OTHER (port/drawdone_other.h): the thread that arms the deferred wait (the game thread), set at its first arm.
static OSThread* sDrawDoneOwner = nullptr;
#endif

MainLoopFramework* MainLoopFramework::sManager;

MR::BothDirList< MainLoopFrameworkAlarm > MainLoopFrameworkAlarm::sList(false);

GXTexObj clear_z_tobj;

Mtx e_mtx = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};

#if defined(__MWERKS__) || defined(__BIG_ENDIAN__)
u32 clearZTexData[] ATTRIBUTE_ALIGN(32) = {0x00FF00FF, 0x00FF00FF, 0x00FF00FF, 0x00FF00FF, 0x00FF00FF, 0x00FF00FF, 0x00FF00FF, 0x00FF00FF,
                                           0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
#else
// Texture memory is big-endian: Z24X8 texels of 0xFFFFFF (far).
u32 clearZTexData[] ATTRIBUTE_ALIGN(32) = {0xFF00FF00, 0xFF00FF00, 0xFF00FF00, 0xFF00FF00, 0xFF00FF00, 0xFF00FF00, 0xFF00FF00, 0xFF00FF00,
                                           0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
#endif

namespace {
    s32 getDisplayingXfbIndex() NO_INLINE;

    void waitForTick(u32, u16);

    void waitDrawDoneAndSetAlarm();

    void handleGXAbortAlarm(OSAlarm*, OSContext*);
};  // namespace

void MainLoopFramework::ctor_subroutine(bool useAlpha) {
    mClearColor = (GXColor){0, 0, 0, 0};
    mClearZ = 0xffffff;
    mDispCopyGamma = GX_GM_1_0;
    mCopyClamp = GX_CLAMP_TOP | GX_CLAMP_BOTTOM;
    _C = 1;
    mRetraceCount = 1;
    mTickDuration = 0;
    mUseAlpha = useAlpha;
    mUseVFilter = true;
    mCombinationRatio = 0.0f;
    mTick = OSGetTick();
    mLastFrameTime = 0;
    mLastVideoTickDelta = 0;
    mSingleBufferIndex = 0;
    _3E = 0;
    GXInitTexObj(&clear_z_tobj, clearZTexData, 4, 4, GX_TF_Z24X8, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&clear_z_tobj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    mRenderInterval = 1;
    mRenderCounter = 0;
    mDoRenderFrame = false;
    mPreRenderCallback = nullptr;
}

MainLoopFramework::~MainLoopFramework() {
    if (JUTVideo::getManager()) {
        waitBlanking(2);
    }
    JUTXfb::destroyManager();
}

MainLoopFramework* MainLoopFramework::createManager(const GXRenderModeObj* pRenderModeObj, void* xfb1, void* xfb2, void* xfb3, bool useAlpha) {
    if (pRenderModeObj) {
        JUTVideo::getManager()->setRenderMode(pRenderModeObj);
    }
    if (!sManager) {
        sManager = new MainLoopFramework(xfb1, xfb2, xfb3, useAlpha);
    }
    return sManager;
}

void callDirectDraw() {
    u16 efbHeight, fbWidth;
    fbWidth = JUTVideo::getManager()->getRenderMode()->fbWidth;
    efbHeight = JUTVideo::getManager()->getRenderMode()->efbHeight;
    void* pXfb = JUTXfb::sManager->getDrawingXfb();
    JUTDirectPrint::sDirectPrint->changeFrameBuffer(pXfb, fbWidth, efbHeight);
    JUTAssertion::flushMessage();
}

#pragma push
#pragma global_optimizer off
void MainLoopFramework::prepareCopyDisp() {
    u16 fbWidth = JUTVideo::getManager()->getRenderMode()->fbWidth;
    u16 efbHeight = JUTVideo::getManager()->getRenderMode()->efbHeight;
    u16 xfbHeight = JUTVideo::getManager()->getRenderMode()->xfbHeight;
    f32 yscale = GXGetYScaleFactor(efbHeight, xfbHeight);
    u16 nlines = GXGetNumXfbLines(efbHeight, yscale);
    GXSetCopyClear(mClearColor, mClearZ);
    GXSetDispCopySrc(0, 0, fbWidth, efbHeight);
    GXSetDispCopyDst(fbWidth, nlines);
    GXSetDispCopyYScale(yscale);
    VIFlush();
    GXRenderModeObj* pMode = JUTVideo::getManager()->getRenderMode();
    u8* pVFilter = pMode->vfilter;
    GXSetCopyFilter(pMode->aa, pMode->sample_pattern, mUseVFilter, pVFilter);
    GXSetCopyClamp((GXFBClamp)mCopyClamp);
    GXSetDispCopyGamma((GXGamma)mDispCopyGamma);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    if (mUseAlpha) {
        GXSetAlphaUpdate(GX_TRUE);
    }
}
#pragma pop

#ifdef TARGET_PC
// GXV_HRW (hrw27): the draw-done a partial draw owes the GX FIFO, as a picture's end owes it (the writes after it wait while the front end decodes it; vgx_galaxy.cpp port_hrw_fresh_draw).
extern "C" void port_hrw_fresh_finish(void) {
    ::waitDrawDoneAndSetAlarm();
}
#endif

void MainLoopFramework::drawendXfb_single() {
    JUTXfb* pXfbMgr = JUTXfb::sManager;
    if (pXfbMgr->mDrawingXfbIndex >= 0) {
        prepareCopyDisp();
        ::waitDrawDoneAndSetAlarm();
        GXFlush();
        pXfbMgr->mDrawnXfbIndex = pXfbMgr->mDrawingXfbIndex;
    }
}

void MainLoopFramework::exchangeXfb_double() {
    JUTXfb* pXfbMgr = JUTXfb::sManager;
    if (pXfbMgr->mDrawnXfbIndex == pXfbMgr->mDisplayingXfbIndex) {
        if (pXfbMgr->mDrawingXfbIndex >= 0) {
            if (mPreRenderCallback) {
                mPreRenderCallback();
            }
            prepareCopyDisp();
            GXCopyDisp(pXfbMgr->getDrawingXfb(), GX_TRUE);
            if (!_C) {
                pXfbMgr->mDrawnXfbIndex = pXfbMgr->mDrawingXfbIndex;
                GXDrawDone();
                JUTVideo::dummyNoDrawWait();
            } else {
                JUTVideo::drawDoneStart();
            }
            if (!_C) {
                callDirectDraw();
            }
        }
        s16 lastIdx = pXfbMgr->mDrawingXfbIndex;
        pXfbMgr->mDrawnXfbIndex = lastIdx;
        pXfbMgr->mDrawingXfbIndex = lastIdx >= 0 ? lastIdx ^ 1 : 0;
    } else {
        clearEfb(mClearColor);
        if (pXfbMgr->mDrawingXfbIndex < 0) {
            pXfbMgr->mDrawingXfbIndex = 0;
        }
    }
}

namespace {
    s32 getDisplayingXfbIndex() {
        return JUTXfb::getManager()->getDisplayingXfbIndex();
    }
};  // namespace

void MainLoopFramework::exchangeXfb_triple() {
    JUTXfb* pXfbMgr = JUTXfb::sManager;
    if (pXfbMgr->mDrawingXfbIndex >= 0) {
        callDirectDraw();
    }
    pXfbMgr->mDrawnXfbIndex = pXfbMgr->mDrawingXfbIndex;
    s16 nextIdx = pXfbMgr->mDrawingXfbIndex + 1;
    do {
        if (nextIdx >= 3 || nextIdx < 0) {
            nextIdx = 0;
        }
#ifdef TARGET_PC
        // The buffer to draw into next is still on display: the game drew
        // two frames within one retrace.  On the console the retrace
        // interrupt moves the display on while this spins; the port only
        // takes interrupts at safe points, which this loop had none of, so
        // the game hung here for good (a black cinematic after the first
        // Grand Star).
        // (GXV_TURN_ELASTIC: a turn that pays a lost refresh back begins in the same refresh as the one before it. These buffers
        //  only carry an index on the port, the renderer shows its own pictures: the wait would undo what the turn gains.)
        if (nextIdx == ::getDisplayingXfbIndex()) {
            if (port_frameskip_two_in_one()) break;
            port_host_sleep_ns(200000);
            port_irq_poll();
        }
#endif
    } while (nextIdx == ::getDisplayingXfbIndex());
    pXfbMgr->mDrawingXfbIndex = nextIdx;
}

void MainLoopFramework::copyXfb_triple() {
    JUTXfb* pXfbMgr = JUTXfb::sManager;
    if (pXfbMgr->mDrawingXfbIndex >= 0) {
        if (mPreRenderCallback) {
            mPreRenderCallback();
        }
        prepareCopyDisp();
        GXCopyDisp(pXfbMgr->getDrawingXfb(), GX_FALSE);
        GXPixModeSync();
    }
}

void MainLoopFramework::preGX() {
    GXInvalidateTexAll();
    GXInvalidateVtxCache();
    if (JUTVideo::getManager()->getRenderMode()->aa) {
        GXSetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
        GXSetDither(GX_TRUE);
    } else if (mUseAlpha) {
        GXSetPixelFmt(GX_PF_RGBA6_Z24, GX_ZC_LINEAR);
        GXSetDither(GX_TRUE);
    } else {
        GXSetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
        GXSetDither(GX_FALSE);
    }
}

void MainLoopFramework::endGX() {
    J2DOrthoGraph ortho(0.0f, 0.0f, JUTVideo::getManager()->getRenderMode()->fbWidth, JUTVideo::getManager()->getRenderMode()->efbHeight, -1.0f,
                        1.0f);
    if (JUTConsoleManager::sManager) {
        ortho.setPort();
        JUTConsoleManager::sManager->draw();
    }
    if (_C || JUTXfb::sManager->mBufferNum == 1) {
        JUTAssertion::flushMessage_dbPrint();
    }
    PORT_GAME_PROGRESS(PORT_GAME_PHASE_END_GX_FLUSH);
    GXFlush();
}

void MainLoopFramework::waitForRetrace() {
    ::waitForTick(mTickDuration, mRetraceCount);
    JUTVideo::getManager()->waitRetraceIfNeed();
}

void MainLoopFramework::beginRender() {
    OSTick currentTick = OSGetTick();
    mLastFrameTime = currentTick - mTick;
    mTick = currentTick;

    mLastVideoTickDelta = currentTick - JUTVideo::getVideoLastTick();

    if (mDoRenderFrame) {
        JUTXfb* xfb = JUTXfb::sManager;
        switch (xfb->mBufferNum) {
        case 1:
            if (xfb->mSDrawingFlag != 2) {
                xfb->mSDrawingFlag = 1;
                clearEfb(mClearColor);
            } else {
                xfb->mSDrawingFlag = 1;
            }
            xfb->mDrawingXfbIndex = mSingleBufferIndex;
            break;
        case 2:
            exchangeXfb_double();
            break;
        case 3:
            exchangeXfb_triple();
            break;
        }
    }

    if ((mDoRenderFrame = ++mRenderCounter >= mRenderInterval)) {
        mRenderCounter = 0;
    }
    if (mDoRenderFrame) {
        clearEfb(mClearColor);
        preGX();
    }
}

void MainLoopFramework::endRender() {
    endGX();
    if (mDoRenderFrame) {
        JUTXfb* xfb = JUTXfb::sManager;
        switch (xfb->mBufferNum) {
        case 1:
            drawendXfb_single();
            break;
        case 2:
            break;
        case 3:
            copyXfb_triple();
            break;
        }
    }
    calcCombinationRatio();
}

void MainLoopFramework::endFrame() {
    if (mDoRenderFrame) {
        JUTXfb* xfb = JUTXfb::sManager;
        switch (xfb->mBufferNum) {
        case 1:
            break;
        case 2:
            ::waitDrawDoneAndSetAlarm();
            PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_FLUSH);
            GXFlush();
            break;
        case 3:
            ::waitDrawDoneAndSetAlarm();
            PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_FLUSH);
            GXFlush();
            break;
        }
    }

    if (mDoRenderFrame) {
        PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_RETRACE_COUNT);
        static s8 lbl_806B6ED4;
        if (!lbl_806B6ED4) {
            VIGetRetraceCount();
            lbl_806B6ED4 = 1;
        }
        VIGetRetraceCount();
    }
}

void MainLoopFramework::waitBlanking(int tickCount) {
    while (tickCount-- > 0) {
        ::waitForTick(mTickDuration, mRetraceCount);
    }
}

void MainLoopFramework::setTickRateFromFrame(u16 frame) {
    mTickDuration = frameToTick(frame);
    mRetraceCount = 0;
}

void MainLoopFramework::clearEfb(GXColor color) {
    u16 fbWidth = JUTVideo::getManager()->getRenderMode()->fbWidth;
    u16 efbHeight = JUTVideo::getManager()->getRenderMode()->efbHeight;
    clearEfb(0, 0, fbWidth, efbHeight, color);
}

void MainLoopFramework::clearEfb(int param1, int param2, int param3, int param4, GXColor color) {
    u16 fbWidth = JUTVideo::getManager()->getRenderMode()->fbWidth;
    u16 efbHeight = JUTVideo::getManager()->getRenderMode()->efbHeight;
    Mtx44 proj;
    C_MTXOrtho(proj, 0.0f, efbHeight, 0.0f, fbWidth, 0.0f, 1.0f);
    GXSetProjection(proj, GX_ORTHOGRAPHIC);
    GXSetViewport(0.0f, 0.0f, fbWidth, efbHeight, 0.0f, 1.0f);
    GXSetScissor(0, 0, fbWidth, efbHeight);
    GXLoadPosMtxImm(e_mtx, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_U16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_POS_XYZ, GX_U8, 0);
    GXSetNumChans(0);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetChanCtrl(GX_COLOR1A1, GX_FALSE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    GXLoadTexObj(&clear_z_tobj, GX_TEXMAP0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, color);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetZTexture(GX_ZT_REPLACE, GX_TF_Z24X8, 0);
    GXSetZCompLoc(GX_FALSE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_NOOP);

    if (mUseAlpha) {
        GXSetAlphaUpdate(GX_TRUE);
        GXSetDstAlpha(GX_TRUE, color.a);
    }

    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXSetCullMode(GX_CULL_BACK);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    {
        GXPosition2u16(param1, param2);
        GXTexCoord2u8(0, 0);

        GXPosition2u16(param1 + param3, param2);
        GXTexCoord2u8(1, 0);

        GXPosition2u16(param1 + param3, param2 + param4);
        GXTexCoord2u8(1, 1);

        GXPosition2u16(param1, param2 + param4);
        GXTexCoord2u8(0, 1);
    }
    GXEnd();

    GXSetZTexture(GX_ZT_DISABLE, GX_TF_Z24X8, 0);
    GXSetZCompLoc(GX_TRUE);

    if (mUseAlpha) {
        GXSetDstAlpha(GX_FALSE, color.a);
    }
}

void MainLoopFramework::calcCombinationRatio() {
    s32 videoInterval = JUTVideo::getVideoInterval();
    PORT_GAME_PROGRESS(videoInterval>0 ? PORT_GAME_PHASE_COMBINATION_POSITIVE :
        videoInterval==0 ? PORT_GAME_PHASE_COMBINATION_ZERO : PORT_GAME_PHASE_COMBINATION_NEGATIVE);
    s32 var1 = videoInterval;
    while (var1 < 2 * mLastFrameTime) {
        var1 += videoInterval;
    }
    s32 var2 = var1 - 2 * mLastFrameTime - mLastVideoTickDelta;
    if (var2 < 0) {
        var2 += videoInterval;
    }

    mCombinationRatio = (f32)var2 / (u32)mLastFrameTime;
    if (mCombinationRatio > 1.0f) {
        mCombinationRatio = 1.0f;
    }
}

u32 MainLoopFramework::frameToTick(f32 frame) {
    s32 tick = (s32)((OS_BUS_CLOCK / 4) * frame / 59.94) - 100;
    return (tick < 0) ? 0 : tick;
}

void MainLoopFramework::setForOSResetSystem() {
    MR::BothDirPtrLink* pLink = MainLoopFrameworkAlarm::sList.mHead;
    while (pLink) {
        OSCancelAlarm((MainLoopFrameworkAlarm*)pLink->mValue);
        pLink = pLink->mNextLink;
    }
    JUTVideo::destroyManager();
    VISetBlack(TRUE);
    VIFlush();
    VIWaitForRetrace();
    if (sManager) {
        delete sManager;
        sManager = nullptr;
    }
}

namespace {
    void waitForTick(u32 tickDuration, u16 retraceCount) {
        if (tickDuration) {
            static s64 nextTime;
            static s8 timeInitialized;
            if (!timeInitialized) {
                nextTime = OSGetTime();
                timeInitialized = 1;
            }
            s64 currentTime = OSGetTime();
            while (currentTime < nextTime) {
                OSSleepTicks(nextTime - currentTime);
                currentTime = OSGetTime();
            }
            nextTime = currentTime + tickDuration;
        } else {
            static u32 nextCount;
            static s8 countInitialized;
            if (!countInitialized) {
                nextCount = VIGetRetraceCount();
                countInitialized = 1;
            }

            u32 count = retraceCount ? retraceCount : 1;
            u32 dummy = 0;

            u32 msg;
            do {
                OSMessage received;  // pointer-sized on the port; the value is a retrace count
                if (!OSReceiveMessage(JUTVideo::getManager()->getMessageQueue(), &received, OS_MESSAGE_BLOCK)) {
                    msg = dummy;
                } else {
                    msg = static_cast< u32 >(reinterpret_cast< uintptr_t >(received));
                }
            } while ((s32)(msg - nextCount) < 0);
            nextCount = msg + count;
        }
    }

    void waitDrawDoneAndSetAlarm() {
#if defined(TARGET_PC)
        if (port_gx_drawdone_defer_mode() != 0) {
            // The command is written and flushed; the wait for the front end's finish is made by port_gx_drawdone_settle at the start of
            // the next turn's update() or calcAnim() (or before the next GXSetDrawDone, which settles an older one itself). The abort
            // alarm below is an hour long on the port and is not used for the deferred wait.
            PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_DRAW_DONE);
            sDrawDoneOwner = OSGetCurrentThread();  // (GXV_DRAWDONE_OTHER: whose wait this is)
            GXSetDrawDone();
            port_gx_drawdone_armed();
            return;
        }
#endif
        PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_ALARM_CREATE);
        MainLoopFrameworkAlarm alarm;
        {
            MR::ProhibitSchedulerAndInterrupts prohibit(false);
            OSCreateAlarm(&alarm);
            MainLoopFrameworkAlarm::sList.append(&alarm.mLink);
        }
        OSTime tick = __cvt_dbl_usll(OS_BUS_CLOCK / 4 * 0.5);
#if defined(TARGET_PC)
        // The console aborts a frame whose drawing has not finished after half a second (a hung
        // graphics processor). The port's renderer cannot hang that way, but it can legitimately
        // take longer than that once in a while (the first use of a shader on the PS Vita
        // compiles it: up to a second), and the abort path then resets the draw-sync state of a
        // frame that was fine. One hour: the alarm is still created and cancelled as before.
        tick *= 7200;
#endif
        PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_ALARM_SET);
        OSSetAlarm(&alarm, tick, &handleGXAbortAlarm);
        PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_DRAW_DONE);
        GXDrawDone();
        PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_RESET_SYNC);
        DrawSyncManager::resetIfAborted();
        {
            PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_ALARM_CANCEL);
            MR::ProhibitSchedulerAndInterrupts prohibit(false);
            OSCancelAlarm(&alarm);
            MainLoopFrameworkAlarm::sList.remove(&alarm.mLink);
        }
    }

    void handleGXAbortAlarm(OSAlarm* alarm, OSContext* context) {
        u32 ras_busy2, clocks2, xf_wait_in2, xf_wait_out2;
        u32 ras_busy, clocks, xf_wait_in, xf_wait_out;
        GXReadXfRasMetric(&xf_wait_in, &xf_wait_out, &ras_busy, &clocks);
        GXReadXfRasMetric(&xf_wait_in2, &xf_wait_out2, &ras_busy2, &clocks2);
        GXBool brkpt, cmdIdle, readIdle, underlow, overhi;
        GXGetGPStatus(&overhi, &underlow, &readIdle, &cmdIdle, &brkpt);
        GXDisableBreakPt();
        GXAbortFrame();
        DrawSyncManager::sInstance->clearFifo();
        GX_WRITE_U8(0x61);
        GX_WRITE_U32(0x5800000f);
        GXSetDrawDone();
        DrawSyncManager::prepareReset();
    }
};  // namespace

#if defined(TARGET_PC)
// The deferred wait (GXV_DRAWDONE_DEFER). `point`: 0 before a GXSetDrawDone, 1 at the start of GameSystem::update, 2 at the start of
// GameSystem::calcAnim. Game thread only.
// GXV_DRAWDONE_DEFER 3 and 4: the drawn turn's flushes (the far models, the material lists and the view pass made just before its
// picture) write the half of each double buffer the front end is not reading; a view matrix or material list written anywhere else
// (an object that calls viewCalc in its own movement or calcAnim, NormalMapBase, ModelHolder, Unizo; EarthenPipe's lists) waits
// for the front end first, so it never overwrites what the last picture still reads. Counted for the log.
static int sFlushScope = 0;
static unsigned sOutsideWaits = 0;
extern "C" void port_gx_flush_scope(int on) { sFlushScope = on; }
extern "C" int port_gx_in_flush_scope(void) { return sFlushScope; }
extern "C" int port_gx_drawdone_defer_mode(void);
extern "C" int port_gx_drawdone_pending(void);
extern "C" int port_gx_drawdone_would_wait(int point);
extern "C" void port_gx_wait_finish_other(void);  // (GXMisc.c)
extern "C" void port_log_summary(const char* fmt, ...);
extern "C" void port_gx_view_write_from(void* from);
// GXV_DRAWDONE_OTHER (port/drawdone_other.h, default 1): the caller is a guest thread other than the one whose deferred wait is armed
// (the loading thread building a stage). Such a thread never takes the game thread's wait (Deferral::MustWait); it waits for the
// outstanding finish by itself (port_gx_wait_finish_other), which the game thread's next GXSetDrawDone cannot hide from it.
static int sDrawDoneOther = -1;
static bool DrawDoneOtherThread() {
    if (sDrawDoneOther < 0) sDrawDoneOther = port_drawdone_other_parse(getenv("GXV_DRAWDONE_OTHER"));  // (guest threads run one at a time)
    return sDrawDoneOther != 0 && sDrawDoneOwner != nullptr && OSGetCurrentThread() != sDrawDoneOwner;
}
static unsigned sOtherWaits = 0;
// (cook24, port/load_split.h) how long the loading thread (any thread but the game thread's) waited for the front end's finish, in all
static std::atomic< uint64_t > sOtherWaitNs{0}, sOtherWaitCount{0};
extern "C" void port_load_split_finish_waits(uint64_t* count, uint64_t* ns) {
    *count = sOtherWaitCount.load(std::memory_order_relaxed);
    *ns = sOtherWaitNs.load(std::memory_order_relaxed);
}
static void OtherThreadWait(void* from) {
    ++sOtherWaits;
    const int64_t lsT0 = port_host_time_ns();
    if (sOtherWaits <= 4 || (sOtherWaits & 0x3FF) == 0) {
        port_log_summary("drawdone-defer: another thread (%p, priority %d; the loading thread) waits for the front end's finish on its own: "
                         "%u such waits so far (from %p)", (void*)OSGetCurrentThread(), (int)OSGetThreadPriority(OSGetCurrentThread()),
                         sOtherWaits, from);
    }
    port_gx_wait_finish_other();
    sOtherWaitCount.fetch_add(1, std::memory_order_relaxed);
    sOtherWaitNs.fetch_add(static_cast< uint64_t >(port_host_time_ns() - lsT0), std::memory_order_relaxed);
}
// GXV_DRAWPIPE=4 (dpengine; SceneFunction.cpp): a view matrix or list written outside the flushes while the draw thread still
// draws the turn's picture: the draw is joined first (the draw thread reads the halves and lists the write would touch), and
// the next turns are serial. Nothing when no draw is out, and nothing on the draw thread itself.
extern "C" void port_drawpipe_game_enter(void);
extern "C" void port_gx_view_write(void) { port_gx_view_write_from(__builtin_return_address(0)); }
extern "C" void port_gx_view_write_from(void* from) {
    if (!sFlushScope) {
        port_drawpipe_game_enter();
    }
    if (sFlushScope || port_gx_drawdone_defer_mode() < 3 || !port_gx_drawdone_pending()) {
        return;
    }
    if (DrawDoneOtherThread()) {
        OtherThreadWait(from);
        return;
    }
    ++sOutsideWaits;
    // Who (the first ones, and every 1024th): the caller's address, with this function's own for the module's slide.
    if (sOutsideWaits <= 24 || (sOutsideWaits & 0x3FF) == 0) {
        port_log_summary("drawdone-defer: outside write from %p (port_gx_view_write_from at %p)", from, (void*)&port_gx_view_write_from);
    }
    port_gx_drawdone_settle(0);
    if ((sOutsideWaits & 0x3FF) == 1) {
        port_log_summary("drawdone-defer: %u waits for the front end by a view or list write outside the drawn turn's flush", sOutsideWaits);
    }
}
extern "C" void port_gx_drawdone_settle(int point) {
    if (port_gx_drawdone_would_wait(point) && DrawDoneOtherThread()) {
        OtherThreadWait(__builtin_return_address(0));  // (ModelManager::updateDL on the loading thread, modes 1-3)
        return;
    }
    if (!port_gx_drawdone_must_wait(point)) {
        return;
    }
    const int64_t begin = port_host_time_ns();
    const int64_t endWaitT0 = port_endwait_begin();  // (GXV_ENDWAIT_LOG: 0 when off; a deferred wait is reported with where = point + 1)
    GXWaitDrawDone();
    PORT_GAME_PROGRESS(PORT_GAME_PHASE_FRAME_RESET_SYNC);
    DrawSyncManager::resetIfAborted();
    port_gx_drawdone_waited(port_host_time_ns() - begin);
    if (endWaitT0) port_endwait_end(endWaitT0, point + 1);
}
#endif
