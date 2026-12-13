#include "Game/Player/MarineSnow.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DirectDraw.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/MtxUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include <JSystem/JKernel/JKRHeap.hpp>
#include <JSystem/JUtility/JUTTexture.hpp>
#ifdef TARGET_PC
#include "port/lockstep.h"
#include "port/marine_clip.h"
#include "port/soft_limit.h"
#include <cstdlib>
#include <cstring>

namespace {
int marineCullMode() {
    static const int mode = [] {
        const char* v = std::getenv("GXV_MARINE_CULL");
        for (const char* name : {"GXV_OVERSCAN", "GXV_J3DNATIVE", "GXV_PIPE25", "GXV_DRAWPIPE"}) {
            const char* flag = std::getenv(name);
            if (flag && std::atoi(flag) != 0) return 0;
        }
        return v && !std::strcmp(v, "1") ? 1 : v && !std::strcmp(v, "2") ? 2 : 0;
    }();
    return mode;
}

// GXV_MARINE_BATCH (default 0): the quads of one cell that are sent are sent in one GX_QUADS primitive (or a few) instead of one
// primitive each. A GX_QUADS primitive of 4k vertices is k quads: the same vertices in the same order under the same matrix and
// colour, so the same triangles in the same order. A batch never has more vertices than the front end's CPU-transform limit
// (GXV_SOFTXFORM; the Vita's 32: 8 quads), so each batch is transformed, folded and merged vertex by vertex like the single quads
// were; with a limit under 8 vertices, a lockstep session or one of the fallback switches below, the single quads as before.
// Returns the most quads a primitive may hold (1: off).
unsigned marineBatchQuads() {
    static const unsigned quads = [] {
        const char* v = std::getenv("GXV_MARINE_BATCH");
        if (!v || std::strcmp(v, "1") != 0) return 1u;
        for (const char* name : {"GXV_OVERSCAN", "GXV_J3DNATIVE", "GXV_PIPE25", "GXV_DRAWPIPE"}) {
            const char* flag = std::getenv(name);
            if (flag && std::atoi(flag) != 0) return 1u;
        }
        const unsigned limit = port::FrontSoftLimit();
        return limit < 8 ? 1u : limit >= 64 ? 16u : limit / 4;
    }();
    return port::lockstep::On() ? 1u : quads;
}

// GXV_MARINE_FOLD (default 0): the snow is drawn with no colour channel. TDDraw::setup asks for one (GXSetNumChans(1)), but the
// snow's one TEV stage reads no rasterised colour (GX_COLOR_NULL: colour TEXC, alpha A0 * TEXA), so on the console's GPU the picture
// is the same with none. For the vgx front end it is the form its particle path wants: a material without a colour channel has its
// TEV register carried in the vertices (the fold JParticle's quads get), and the cells, which differ only in that register and in
// their matrix (already absorbed by the CPU transform), become one record instead of one each. The channel count is put back to 1
// after the snow, as setup left it. A different shader pair from the one the snow has used so far: off until a console comparison.
bool marineFold() {
    static const bool on = [] {
        const char* v = std::getenv("GXV_MARINE_FOLD");
        if (!v || std::strcmp(v, "1") != 0) return false;
        for (const char* name : {"GXV_OVERSCAN", "GXV_J3DNATIVE", "GXV_PIPE25", "GXV_DRAWPIPE"}) {
            const char* flag = std::getenv(name);
            if (flag && std::atoi(flag) != 0) return false;
        }
        return true;
    }();
    return on && !port::lockstep::On();
}

struct SnowClip {
    port::marine::Grid grid;
    port::marine::Grid::Corners corners;
    port::ptclcull::ClipNow clip;
    unsigned tested = 0, rejected = 0, cells = 0, bad = 0;
    bool pending = false;
    GXColor lastColor;
    Mtx lastMatrix;
    int mode = 0;

    void begin(const TVec3f* positions, const TVec3f& up, const TVec3f& down) {
        if (!marineCullMode()) return;
        f32 proj[7], vp[6];
        u32 sc[4];
        GXGetProjectionv(proj);
        GXGetViewportv(vp);
        GXGetScissor(&sc[0], &sc[1], &sc[2], &sc[3]);
        const uint32_t scis[4] = {sc[0], sc[1], sc[2], sc[3]};
        if (!port::ptclcull::ClipFromGx(clip, proj, vp, scis)) return;
        for (unsigned i = 0; i < 16; ++i) {
            const TVec3f& p = positions[i];
            const TVec3f quad[4] = {p-down, p+up, p+down, p-up};
            for (unsigned j = 0; j < 4; ++j) {
                corners[i][j][0] = quad[j].x;
                corners[i][j][1] = quad[j].y;
                corners[i][j][2] = quad[j].z;
            }
        }
        mode = marineCullMode();
    }

    bool select(const Mtx m, GXColor color, unsigned stride, unsigned& skip) {
        if (!mode) return true;
        if (!tested && !grid.prepare(clip, m, corners)) {
            mode = 0;
            return true;
        }
        // The original distance rule uses precisely these four strides.
        const unsigned active = stride == 1 ? 0xffffu : stride == 2 ? 0x5555u : stride == 4 ? 0x1111u : 0x0101u;
        // Keep the first GXBegin even when the whole grid is invisible,
        // so GX drains pending state exactly where the game requested it.
        const unsigned hidden = grid.hidden(m, active) & (tested ? 0xffffu : 0xfffeu);
        tested += 16 / stride;
        rejected += __builtin_popcount(hidden);
        if (hidden == active) ++cells;
        if (mode == 2) {
            // Dry run: verify every proposed omission and send all quads.
            for (unsigned bits = hidden; bits; bits &= bits - 1)
                if (!port::ptclcull::QuadOutside(clip, m, corners[__builtin_ctz(bits)], 4)) ++bad;
            return true;
        }
        skip = hidden;
        pending = hidden == active;
        if (!pending) return true;
        lastColor = color;
        PSMTXCopy(m, lastMatrix);
        return false;
    }

    void finish() {
        // A later cell overwrites both registers. Only a hidden tail
        // needs to publish the final pair for the next draw.
        if (pending) {
            GXSetTevColor(GX_TEVREG0, lastColor);
            GXLoadPosMtxImm(lastMatrix, 0);
        }
        if (!tested) return;
        static unsigned frames, checked, outside, empty, differ;
        ++frames;
        checked += tested;
        outside += rejected;
        empty += cells;
        differ += bad;
        if (bad || frames == 1 || !(frames % 128))
            port_log_summary("marine-clip: mode %d frames %u quads %u outside %u empty cells %u differ %u",
                             mode, frames, checked, outside, empty, differ);
    }
};
}
#endif

void MarineSnow_FORCE_MATCH_SDATA2() {
    (void)1.0f;
    (void)0.0f;
    (void)0.5f;
    (void)3.0f;
}

MarineSnow::MarineSnow() : mParticleCount(16), mParticlePositions(new (32) TVec3f[mParticleCount]), mCellSize(1000.0f) {
    for (s32 idx = 0; idx < mParticleCount; idx++) {
        TVec3f randVec;
        randVec.set(MR::getRandom() * mCellSize, MR::getRandom() * mCellSize, MR::getRandom() * mCellSize);
        mParticlePositions[idx] = randVec;
    }

    mFadeStep = 0;

    mTexture = new JUTTexture(MR::loadTexFromArc("MarineSnow"), 0);
}

void MarineSnow::view() {
    if (mFadeStep < 60) {
        mFadeStep++;
    }
}

void MarineSnow::clear() {
    if (mFadeStep != 0) {
        mFadeStep--;
    }
}

void MarineSnow::draw(const TVec3f& rPosition, const TVec3f& rUp, f32 surfaceDistance) const {
    if (mFadeStep == 0) {
        return;
    }

    f32 fadeRate = static_cast< f32 >(mFadeStep) / 60.0f;

    s32 cellX = static_cast< s32 >((rPosition.x + mCellSize / 2.0f) / mCellSize);
    s32 originX = cellX * mCellSize;
    s32 cellY = static_cast< s32 >((rPosition.y + mCellSize / 2.0f) / mCellSize);
    s32 originY = cellY * mCellSize;
    s32 cellZ = static_cast< s32 >((rPosition.z + mCellSize / 2.0f) / mCellSize);
    s32 originZ = cellZ * mCellSize;

    TDDraw::setup(0, 1, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    GXSetPointSize(27, GX_TO_ZERO);

    static u8 phase = 0;
    phase = (phase + 1) & 3;
    u32 pointCount;
    u32 start = (mParticleCount / 2) * phase;
    u32 end = start + mParticleCount / 2;
    pointCount = mParticleCount;

    TVec3f cameraForward = -MR::getCamZdir();
    TVec3f cameraUp = MR::getCamYdir();

    TVec3f billboardRight;
    billboardRight.cross(cameraForward, cameraUp);
    MR::normalizeOrZero(&billboardRight);

    TVec3f billboardUp;
    billboardUp.cross(billboardRight, cameraForward);
    MR::normalizeOrZero(&billboardUp);

    TVec3f diagonalUp = (billboardRight + billboardUp) * 10.0f;
    TVec3f diagonalDown = (billboardRight - billboardUp) * 10.0f;

    TDDraw::setup(1, 1, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);

    mTexture->load(GX_TEXMAP0);

    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ONE, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

#ifdef TARGET_PC
    const bool fold = marineFold();
    if (fold) GXSetNumChans(0);
    SnowClip snow;
    if (pointCount == 16) snow.begin(mParticlePositions, diagonalUp, diagonalDown);
    const unsigned batchQuads = pointCount <= 16 ? marineBatchQuads() : 1u;
    unsigned batchedQuads = 0, batches = 0;
#endif
    for (s32 i = -4; i < 4; i++) {
        for (s32 j = -4; j < 4; j++) {
            for (s32 k = -4; k < 4; k++) {
                TVec3f cellOrigin;
                cellOrigin.x = originX + i * mCellSize;
                cellOrigin.y = originY + j * mCellSize;
                cellOrigin.z = originZ + k * mCellSize;
                TVec3f surfaceOffset = cellOrigin + rUp * mCellSize - rPosition;

                if (surfaceOffset.dot(rUp) > surfaceDistance) {
                    continue;
                }

                f32 cellDistance = (i >= 0 ? i : -i) + (j >= 0 ? j : -j) + (k >= 0 ? k : -k);

                s32 particleStride = 1;
                if (cellDistance > 3.0f) {
                    particleStride = 2;
                }

                if (cellDistance > 5.0f) {
                    particleStride = 4;
                }

                if (cellDistance > 8.0f) {
                    particleStride = 8;
                }

                f32 opacity = 1.0f - cellDistance / 12.0f;
                if (opacity < 0.0f) {
                    opacity = 0.0f;
                }

                opacity *= opacity * opacity;
                u32 alpha = 242.0f * opacity * fadeRate;

                if (alpha == 0) {
                    continue;
                }

                GXColor color = {0, 0, 0, alpha};
#ifndef TARGET_PC
                GXSetTevColor(GX_TEVREG0, color);
#endif
                TMtx34f mtx;
                MtxPtr pTranslationMtx = MR::tmpMtxTrans(cellOrigin);
                MR::multMtx(mtx, pTranslationMtx, MR::getCameraViewMtx());
#ifdef TARGET_PC
                unsigned skip = 0;
                if (!snow.select(mtx, color, particleStride, skip)) continue;
                GXSetTevColor(GX_TEVREG0, color);
#endif
                GXLoadPosMtxImm(mtx, 0);

                u16 lastParticle;
                u16 firstParticle;

                if (opacity > 3.0f) {
                    firstParticle = start;
                    lastParticle = end;
                } else {
                    firstParticle = 0;
                    lastParticle = pointCount;
                }

#ifdef TARGET_PC
                if (batchQuads > 1) {
                    // (the quads the loop below would send, in its order)
                    u8 list[16];
                    unsigned n = 0;
                    for (u16 point = firstParticle; point < lastParticle; point += particleStride) {
                        if (skip && (skip & (1u << point))) continue;
                        list[n++] = static_cast<u8>(point);
                    }
                    for (unsigned at = 0; at < n; at += batchQuads) {
                        const unsigned k = n - at < batchQuads ? n - at : batchQuads;
                        GXBegin(GX_QUADS, GX_VTXFMT0, static_cast<u16>(4 * k));
                        for (unsigned q = at; q < at + k; ++q) {
                            const TVec3f& position = mParticlePositions[list[q]];
                            TDDraw::sendPoint(position - diagonalDown);
                            GXTexCoord2f32(0.0f, 0.0f);

                            TDDraw::sendPoint(position + diagonalUp);
                            GXTexCoord2f32(1.0f, 0.0f);

                            TDDraw::sendPoint(position + diagonalDown);
                            GXTexCoord2f32(1.0f, 1.0f);

                            TDDraw::sendPoint(position - diagonalUp);
                            GXTexCoord2f32(0.0f, 1.0f);
                        }
                        GXEnd();
                        ++batches;
                    }
                    batchedQuads += n;
                    continue;
                }
#endif
                for (u16 point = firstParticle; point < lastParticle; point += particleStride) {
#ifdef TARGET_PC
                    if (skip && (skip & (1u << point))) continue;
#endif
                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                    {
                        TDDraw::sendPoint(mParticlePositions[point] - diagonalDown);
                        GXTexCoord2f32(0.0f, 0.0f);

                        TDDraw::sendPoint(mParticlePositions[point] + diagonalUp);
                        GXTexCoord2f32(1.0f, 0.0f);

                        TDDraw::sendPoint(mParticlePositions[point] + diagonalDown);
                        GXTexCoord2f32(1.0f, 1.0f);

                        TDDraw::sendPoint(mParticlePositions[point] - diagonalUp);
                        GXTexCoord2f32(0.0f, 1.0f);
                    }

                    GXEnd();
                }
            }
        }
    }
#ifdef TARGET_PC
    snow.finish();
    if (fold) GXSetNumChans(1);
#if PORT_LOGGING
    if (batchQuads > 1) {
        static unsigned frames, quads, prims;
        quads += batchedQuads;
        prims += batches;
        if (++frames == 1 || !(frames % 128))
            port_log_summary("marine-batch: GXV_MARINE_BATCH=1 (up to %u quads a primitive) frames %u quads %u primitives %u", batchQuads, frames, quads, prims);
    }
#endif
#endif
}

MarineSnow* MarineSnow_FORCE_MATCH() {
    return new MarineSnow();
}
