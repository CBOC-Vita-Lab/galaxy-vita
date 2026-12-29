#include "Game/Screen/FullScreenBlur.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/Color.hpp"
#include "Game/Util/DirectDraw.hpp"
#include "Game/Util/DrawUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include <JSystem/JUtility/JUTTexture.hpp>
#ifdef TARGET_PC
#include <cstdlib>
#endif

#ifdef TARGET_PC
namespace {
    // GXV_ZOOMBLUR_FIX (#56, the streaks at the switch to first person): the game shrinks the screen texture to 128x64 in rows 464-527 of the EFB, below the
    // picture (the offset 1584 wraps: 2048 - 464), and copies it from there for the next picture's second layer. The port's EFB ends with the picture (456 rows)
    // and its offsets do not wrap: the small picture was never drawn and the copy was the last row, stretched downwards, at up to 80/255 over the whole picture.
    // 1 (default): the second layer reads the screen texture itself, the same picture unshrunk and one picture newer; no copy in the middle of the scene.
    // 0: as 3.2.4.
    bool portZoomBlurFix() {
        static const bool on = [] {
            const char* e = std::getenv("GXV_ZOOMBLUR_FIX");
            return !(e != nullptr && *e == '0');
        }();
        return on;
    }
}  // namespace
#endif

namespace MR {
    void drawFullScreenBlur(f32 param1) {
        drawFullScreenBlur(param1, param1, param1 / 30.0f, (param1 / 30.0f) / 2.0f);
    }

    void drawFullScreenBlur(f32 param1, f32 param2, u8 param3, u8 param4) {
        f32 screenWidth = MR::getScreenWidth();

        TDDraw::setup(1, 1, 2);

        JUTTexture texture = JUTTexture(MR::getScreenResTIMG(), 0);

#ifdef TARGET_PC
        const bool tile = !portZoomBlurFix();
        if (tile)
#endif
        {
            GXSetScissorBoxOffset(0, 1584);
            TDDraw::drawTexture(TVec2f(0.0f, 0.0f), &texture, TVec2f((screenWidth / 640.0f) * 128.0f, 64.0f));
            GXSetScissorBoxOffset(0, 0);
        }
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

        GXColorS10 color1 = {0, 0, 0, param3};
        GXSetTevColorS10(GX_TEVREG0, color1);

        TDDraw::drawTexture(TVec2f(-param1, -param1), &texture, TVec2f(screenWidth + param1 * 2.0f, 456.0f + param1 * 2.0f));

#ifdef TARGET_PC
        if (!tile) {
            if (param4 != 0) {  // (alpha 0 changes no pixel. The first layer is drawn at 0 too: it is what tells GXV_INDCAP_SKIP to keep the captures the next picture reads)
                GXColorS10 second = {0, 0, 0, param4};
                GXSetTevColorS10(GX_TEVREG0, second);
                TDDraw::drawTexture(TVec2f(-param2, -param2), &texture, TVec2f(screenWidth + param2 * 2.0f, 456.0f + param2 * 2.0f));
            }
            MR::loadProjectionMtx();
            MR::loadViewMtx();
            return;
        }
#endif
        GXColorS10 color2 = {0, 0, 0, param4};
        GXSetTevColorS10(GX_TEVREG0, color2);
        TDDraw::drawTexture(TVec2f(-param2, -param2), MR::getFullScreenBlurTexture(), TVec2f(screenWidth + param2 * 2.0f, 456.0f + param2 * 2.0f));
        MR::nonFilteredCapture(MR::getFullScreenBlurTexture(), 0, 464);
        MR::loadProjectionMtx();
        MR::loadViewMtx();
    }
};  // namespace MR
