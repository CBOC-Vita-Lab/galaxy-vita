#include "JSystem/J3DGraphAnimator/J3DMtxBuffer.hpp"
#include "JSystem/J3DGraphAnimator/J3DJoint.hpp"
#include "JSystem/J3DGraphBase/J3DMaterial.hpp"
#include "JSystem/J3DGraphLoader/J3DModelLoader.hpp"
#include "JSystem/JKernel/JKRHeap.hpp"

Mtx J3DMtxBuffer::sNoUseDrawMtx;
Mtx33 J3DMtxBuffer::sNoUseNrmMtx;
Mtx* J3DMtxBuffer::sNoUseDrawMtxPtr = &J3DMtxBuffer::sNoUseDrawMtx;
Mtx33* J3DMtxBuffer::sNoUseNrmMtxPtr = &J3DMtxBuffer::sNoUseNrmMtx;

void J3DMtxBuffer::initialize() {
    mJointTree = NULL;
    mpScaleFlagArr = NULL;
    mpEvlpScaleFlagArr = NULL;
    mpAnmMtx = NULL;
    mpWeightEvlpMtx = NULL;
    mpDrawMtxArr[0] = NULL;
    mpDrawMtxArr[1] = NULL;
    mpNrmMtxArr[0] = NULL;
    mpNrmMtxArr[1] = NULL;
    mpBumpMtxArr[0] = NULL;
    mpBumpMtxArr[1] = NULL;
    mMtxNum = 1;
    mCurrentViewNo = 0;
    mpUserAnmMtx = NULL;
#ifdef TARGET_PC
    mPortSerial = 0;
#endif
}

enum {
    J3DMdlDataFlag_ConcatView = 0x10,
    J3DMdlDataFlag_NoAnimation = 0x100,
};

s32 J3DMtxBuffer::create(J3DModelData* pModelData, u32 mtxNum) {
    s32 ret = kJ3DError_Success;
    mMtxNum = mtxNum;
    mJointTree = &pModelData->getJointTree();

    ret = createAnmMtx(pModelData);
    if (ret != kJ3DError_Success)
        return ret;

    ret = createWeightEnvelopeMtx(pModelData);
    if (ret != kJ3DError_Success)
        return ret;

    if (pModelData->checkFlag(J3DMdlDataFlag_NoAnimation)) {
        setNoUseDrawMtx();
    } else {
        u32 loadType = getMdlDataFlag_MtxLoadType(pModelData->getFlag());
        switch (loadType) {
        case J3DMdlDataFlag_ConcatView:
            ret = setNoUseDrawMtx();
            break;
        case 0:
        default:
            ret = createDoubleDrawMtx(pModelData, mtxNum);
            break;
        }
    }

    if (ret != kJ3DError_Success)
        return ret;

    if (pModelData->getFlag() & J3DMdlDataFlag_ConcatView) {
        pModelData->setBumpFlag(0);
    } else {
        ret = createBumpMtxArray(pModelData, mtxNum);

        if (ret != kJ3DError_Success)
            return ret;
    }

    return ret;
}

J3DError J3DMtxBuffer::createAnmMtx(J3DModelData* pModelData) {
    if (pModelData->getJointNum() != 0) {
        mpScaleFlagArr = new u8[pModelData->getJointNum()];
        mpAnmMtx = new Mtx[pModelData->getJointNum()];
        mpUserAnmMtx = mpAnmMtx;
    }

    return kJ3DError_Success;
}

s32 J3DMtxBuffer::createWeightEnvelopeMtx(J3DModelData* pModelData) {
    if (pModelData->getWEvlpMtxNum() != 0) {
        mpEvlpScaleFlagArr = new u8[pModelData->getWEvlpMtxNum()];
        mpWeightEvlpMtx = new Mtx[pModelData->getWEvlpMtxNum()];
    }

    return kJ3DError_Success;
}

s32 J3DMtxBuffer::setNoUseDrawMtx() {
    mpDrawMtxArr[0] = mpDrawMtxArr[1] = &sNoUseDrawMtxPtr;
    mpNrmMtxArr[0] = mpNrmMtxArr[1] = &sNoUseNrmMtxPtr;
    mpBumpMtxArr[0] = mpBumpMtxArr[1] = NULL;
    return kJ3DError_Success;
}

s32 J3DMtxBuffer::createDoubleDrawMtx(J3DModelData* pModelData, u32 mtxNum) {
    if (mtxNum != 0) {
        for (s32 i = 0; i < 2; i++) {
            mpDrawMtxArr[i] = new Mtx*[mtxNum];
            mpNrmMtxArr[i] = new Mtx33*[mtxNum];
            mpBumpMtxArr[i] = NULL;
        }
    }

    for (s32 i = 0; i < 2; i++) {
        for (u32 j = 0; j < mtxNum; j++) {
            if (pModelData->getDrawMtxNum() != 0) {
                mpDrawMtxArr[i][j] = new (0x20) Mtx[pModelData->getDrawMtxNum()];
                mpNrmMtxArr[i][j] = new (0x20) Mtx33[pModelData->getDrawMtxNum()];
            }
        }
    }

    return kJ3DError_Success;
}

s32 J3DMtxBuffer::createBumpMtxArray(J3DModelData* i_modelData, u32 mtxNum) {
    if (i_modelData->getModelDataType() == 0) {
        u16 bumpMtxNum = 0;
        u16 materialCount = 0;
        u16 materialNum = i_modelData->getMaterialNum();
        for (u16 j = 0; j < materialNum; j++) {
            J3DMaterial* material = i_modelData->getMaterialNodePointer(j);
            if (material->getNBTScale()->mbHasScale == true) {
                bumpMtxNum += material->getShape()->countBumpMtxNum();
                materialCount++;
            }
        }

        if (bumpMtxNum != 0 && mtxNum != 0) {
            for (int i = 0; i < 2; i++) {
                mpBumpMtxArr[i] = new Mtx33**[(u16)materialCount];
            }
        }

        for (int i = 0; i < 2; i++) {
            u32 offset = 0;
            u16 materialNum = i_modelData->getMaterialNum();
            for (u16 j = 0; j < materialNum; j++) {
                J3DMaterial* material = i_modelData->getMaterialNodePointer(j);
                if (material->getNBTScale()->mbHasScale == true) {
                    mpBumpMtxArr[i][offset] = new Mtx33*[mtxNum];
                    material->getShape()->setBumpMtxOffset(offset);
                    offset++;
                }
            }
        }

        for (int i = 0; i < 2; i++) {
            u32 offset = 0;
            u16 materialNum = i_modelData->getMaterialNum();
            for (u16 j = 0; j < materialNum; j++) {
                J3DMaterial* material = i_modelData->getMaterialNodePointer((u16)j);
                if (material->getNBTScale()->mbHasScale == true) {
                    for (int k = 0; k < mtxNum; k++) {
                        mpBumpMtxArr[i][offset][k] = new (0x20) Mtx33[i_modelData->getDrawMtxNum()];
                    }
                    offset++;
                }
            }
        }

        if (materialCount != 0) {
            i_modelData->setBumpFlag(1);
        }
    }

    return kJ3DError_Success;
}

static f32 J3DUnit01[] = {0.0f, 1.0f};

#if defined(TARGET_PC) && defined(__ARM_NEON)
#include <arm_neon.h>
#include <stdlib.h>
// GXV_J3D_NEON (default 1; =0 in env.txt: the portable loop below). The weight envelopes of skinned models (Mario, the
// Lumas, every enemy with a skin), every turn: per joint of an envelope, PSMTXConcat (a call into platform/src/sdk/mtx.c)
// into a stack matrix, then twelve scalar multiply-adds into the accumulator. Here the concat stays in NEON registers and
// is accumulated with three vector multiply-accumulates, no call and no stack round trip.
// The arithmetic is that of the loop below, operation for operation: the concat is mtx.c's NEON C_MTXConcat (a multiply,
// two multiply-adds that are not fused, then a[r][3] added last), and acc + prod * w is VMLA, which rounds the product
// before the add, as the scalar `acc[r][c] += prod[r][c] * w` does (the Cortex-A9 has no fused multiply-add, VFPv3).
// The one difference: NEON flushes subnormal floats to zero; the concat was already NEON (mtx.c), and the envelope
// matrices are read only by the view pass and the draw (J3DMtxBuffer::calcDrawMtx, J3DShapeMtx*), never by the game's logic.
#include "port/hot_knob.h"
static bool J3DEnvelopeNeonOn() {
    return PORT_HOT_KNOB(bool, [] {  // (GXV_HOT_KNOBS: read without a barrier, port/hot_knob.h)
        const char* e = getenv("GXV_J3D_NEON");
        return !(e && *e == '0');
    }());
}

static bool J3DEnvelopeReuseOn() {
    return PORT_HOT_KNOB(bool, [] { const char* e = getenv("GXV_J3D_ENV_REUSE"); return !(e && *e == '0'); }());
}

template <bool Reuse>
static void J3DEnvelopeLoop(J3DJointTree* pTree, Mtx* pAnmMtx, Mtx* pOut, const u8* pScaleFlag, u8* pEnvScaleFlag) {
    const u16* pIdx = pTree->getWEvlpMixMtxIndex();
    const f32* pWeight = pTree->getWEvlpMixWeight();
    const int envNum = pTree->getWEvlpMtxNum();
    const float32x4_t zero = vdupq_n_f32(0.0f);
    // A joint's animation * inverse-bind product is constant for this invocation, not for the next pose.
    unsigned tags[16] = {};
    struct Product { float32x4_t r0, r1, r2; };
    Product products[16];
    for (int e = 0; e < envNum; e++) {
        u8 envScale = 1;
        float32x4_t acc0 = zero, acc1 = zero, acc2 = zero;
        const int envMixNum = pTree->getWEvlpMixMtxNum(e);
        int k = 0;
        do {
            const u16 jointIdx = *pIdx++;
            const f32 w = *pWeight++;
            const unsigned slot = jointIdx & 15;
            const unsigned tag = unsigned(jointIdx) + 1;
            Product p;
            if (Reuse && tags[slot] == tag) {
                p = products[slot];
            } else {
                const f32(*a)[4] = pAnmMtx[jointIdx];
                const f32(*b)[4] = pTree->getInvJointMtx(jointIdx);
                // C_MTXConcat(a, b) (platform/src/sdk/mtx.c, the NEON form), kept in registers.
                const float32x4_t b0 = vld1q_f32(b[0]), b1 = vld1q_f32(b[1]), b2 = vld1q_f32(b[2]);
                const float32x4_t a0 = vld1q_f32(a[0]), a1 = vld1q_f32(a[1]), a2 = vld1q_f32(a[2]);
                float32x4_t r0 = vmulq_lane_f32(b0, vget_low_f32(a0), 0);
                float32x4_t r1 = vmulq_lane_f32(b0, vget_low_f32(a1), 0);
                float32x4_t r2 = vmulq_lane_f32(b0, vget_low_f32(a2), 0);
                r0 = vmlaq_lane_f32(r0, b1, vget_low_f32(a0), 1);
                r1 = vmlaq_lane_f32(r1, b1, vget_low_f32(a1), 1);
                r2 = vmlaq_lane_f32(r2, b1, vget_low_f32(a2), 1);
                r0 = vmlaq_lane_f32(r0, b2, vget_high_f32(a0), 0);
                r1 = vmlaq_lane_f32(r1, b2, vget_high_f32(a1), 0);
                r2 = vmlaq_lane_f32(r2, b2, vget_high_f32(a2), 0);
                const uint32x4_t mask = {0u, 0u, 0u, ~0u};
                const float32x4_t negZero = vdupq_n_f32(-0.0f);
                r0 = vaddq_f32(r0, vbslq_f32(mask, a0, negZero));
                r1 = vaddq_f32(r1, vbslq_f32(mask, a1, negZero));
                r2 = vaddq_f32(r2, vbslq_f32(mask, a2, negZero));
                p = {r0, r1, r2};
                if (Reuse) {
                    tags[slot] = tag;
                    products[slot] = p;
                }
            }
            // acc[r][c] += prod[r][c] * w
            acc0 = vmlaq_n_f32(acc0, p.r0, w);
            acc1 = vmlaq_n_f32(acc1, p.r1, w);
            acc2 = vmlaq_n_f32(acc2, p.r2, w);
            envScale &= pScaleFlag[jointIdx];
        } while (++k < envMixNum);
        vst1q_f32(pOut[e][0], acc0);
        vst1q_f32(pOut[e][1], acc1);
        vst1q_f32(pOut[e][2], acc2);
        pEnvScaleFlag[e] = envScale;
    }
}

static void J3DCalcWeightEnvelopeNeon(J3DJointTree* pTree, Mtx* pAnmMtx, Mtx* pOut, const u8* pScaleFlag, u8* pEnvScaleFlag) {
    if (pTree->getWEvlpMtxNum() >= 4 && J3DEnvelopeReuseOn()) {
        J3DEnvelopeLoop<true>(pTree, pAnmMtx, pOut, pScaleFlag, pEnvScaleFlag);
    } else {
        J3DEnvelopeLoop<false>(pTree, pAnmMtx, pOut, pScaleFlag, pEnvScaleFlag);
    }
}
#endif

void J3DMtxBuffer::calcWeightEnvelopeMtx() {
    __REGISTER MtxPtr weightAnmMtx;
    __REGISTER MtxPtr worldMtx;
    __REGISTER MtxPtr invMtx;
    __REGISTER f32 weight;
    int idx;
    int j;
    int mixNum;
    int i;
    int max;
    u16* indices;
    __REGISTER f32* weights;
    u8* pScale;

    __REGISTER f32 var_f1;
    __REGISTER f32 var_f2;
    __REGISTER f32 var_f3;
    __REGISTER f32 var_f4;
    __REGISTER f32 var_f5;
    __REGISTER f32 var_f6;
    __REGISTER f32 var_f7;
    __REGISTER f32 var_f8;
    __REGISTER f32 var_f9;
    __REGISTER f32 var_f9b;
    __REGISTER f32 var_f10;
    __REGISTER f32 var_f11;
    __REGISTER f32 var_f12;
    __REGISTER f32 var_f13;
    __REGISTER f32 var_f31;
    __REGISTER f32 var_f30;
    __REGISTER f32 var_f29;
    __REGISTER f32 var_f28;
    __REGISTER f32 var_f27;
    __REGISTER f32 var_f26;
    __REGISTER f32 var_f25;
    __REGISTER f32 var_f24;
    __REGISTER f32* var_r7 = J3DUnit01;

#ifndef __MWERKS__
#if defined(TARGET_PC) && defined(__ARM_NEON)
    if (J3DEnvelopeNeonOn()) {
        J3DCalcWeightEnvelopeNeon(mJointTree, mpAnmMtx, mpWeightEvlpMtx, mpScaleFlagArr, mpEvlpScaleFlagArr);
        return;
    }
#endif
    // weightAnmMtx[e] = sum over the envelope's joints of weight * (anmMtx[joint] * invJointMtx[joint]).
    {
        const u16* pIdx = mJointTree->getWEvlpMixMtxIndex();
        const f32* pWeight = mJointTree->getWEvlpMixWeight();
        int envNum = mJointTree->getWEvlpMtxNum();
        for (int e = 0; e < envNum; e++) {
            u8* pEnvScale = &mpEvlpScaleFlagArr[e];
            *pEnvScale = 1;
            Mtx acc;
            for (int r = 0; r < 3; r++) {
                acc[r][0] = acc[r][1] = acc[r][2] = acc[r][3] = 0.0f;
            }
            int envMixNum = mJointTree->getWEvlpMixMtxNum(e);
            int k = 0;
            do {
                u16 jointIdx = *pIdx++;
                f32 w = *pWeight++;
                Mtx prod;
                PSMTXConcat(mpAnmMtx[jointIdx], mJointTree->getInvJointMtx(jointIdx), prod);
                for (int r = 0; r < 3; r++) {
                    for (int c = 0; c < 4; c++) {
                        acc[r][c] += prod[r][c] * w;
                    }
                }
                *pEnvScale &= mpScaleFlagArr[jointIdx];
            } while (++k < envMixNum);
            PSMTXCopy(acc, mpWeightEvlpMtx[e]);
        }
    }
#else

    i = -1;
    max = mJointTree->getWEvlpMtxNum();
    indices = mJointTree->getWEvlpMixMtxIndex() - 1;
    weights = mJointTree->getWEvlpMixWeight() - 1;

    asm {
        psq_l var_f24, 0(var_r7), 0, 0
        ps_merge00 var_f11, var_f24, var_f24
        ps_merge00 var_f13, var_f24, var_f24
        ps_merge00 var_f30, var_f24, var_f24
    }

    while (++i < max) {
        pScale = &mpEvlpScaleFlagArr[i];
        *pScale = 1;
        weightAnmMtx = mpWeightEvlpMtx[i];

        asm {
            ps_merge00 var_f10, var_f24, var_f24
            ps_merge00 var_f12, var_f24, var_f24
            ps_merge00 var_f31, var_f24, var_f24
        }

        j = 0;
        mixNum = mJointTree->getWEvlpMixMtxNum(i);
        do {
            idx = *++indices;
            invMtx = mJointTree->getInvJointMtx((u16)idx);
            worldMtx = mpAnmMtx[idx];

            asm {
                lfsu weight, 0x4(weights)
                psq_l var_f2, 0x0(invMtx), 0, 0
                psq_l var_f1, 0x0(worldMtx), 0, 0
                psq_l var_f3, 0x10(worldMtx), 0, 0
                ps_muls0 var_f29, var_f2, var_f1
                psq_l var_f8, 0x10(invMtx), 0, 0
                ps_muls0 var_f27, var_f2, var_f3
                psq_l var_f5, 0x20(worldMtx), 0, 0
                psq_l var_f7, 0x8(invMtx), 0, 0
                ps_muls0 var_f25, var_f2, var_f5
                ps_madds1 var_f29, var_f8, var_f1, var_f29
                psq_l var_f9, 0x20(invMtx), 0, 0
                psq_l var_f2, 0x8(worldMtx), 0, 0
                ps_madds1 var_f27, var_f8, var_f3, var_f27
                psq_l var_f4, 0x18(worldMtx), 0, 0
                ps_madds0 var_f29, var_f9, var_f2, var_f29
                ps_madds1 var_f25, var_f8, var_f5, var_f25
                psq_l var_f6, 0x28(worldMtx), 0, 0
                ps_madds0 var_f27, var_f9, var_f4, var_f27
                psq_l var_f8, 0x18(invMtx), 0, 0
                ps_muls0 var_f28, var_f7, var_f1
                ps_muls0 var_f26, var_f7, var_f3
                ps_madds0 var_f25, var_f9, var_f6, var_f25
                psq_l var_f9b, 0x28(invMtx), 0, 0
                ps_madds0 var_f10, var_f29, weight, var_f10
                ps_muls0 var_f7, var_f7, var_f5
                ps_madds1 var_f28, var_f8, var_f1, var_f28
                ps_madds1 var_f26, var_f8, var_f3, var_f26
                psq_st var_f10, 0x0(weightAnmMtx), 0, 0
                ps_madds0 var_f12, var_f27, weight, var_f12
                ps_madds1 var_f7, var_f8, var_f5, var_f7
                ps_madds0 var_f28, var_f9b, var_f2, var_f28
                ps_madds0 var_f26, var_f9b, var_f4, var_f26
                psq_st var_f12, 0x10(weightAnmMtx), 0, 0
                ps_madds0 var_f31, var_f25, weight, var_f31
                ps_madds0 var_f7, var_f9b, var_f6, var_f7
                ps_madd var_f28, var_f24, var_f2, var_f28
                psq_st var_f31, 0x20(weightAnmMtx), 0, 0
                ps_madd var_f26, var_f24, var_f4, var_f26
                ps_madd var_f7, var_f24, var_f6, var_f7
                ps_madds0 var_f11, var_f28, weight, var_f11
                ps_madds0 var_f13, var_f26, weight, var_f13
                ps_madds0 var_f30, var_f7, weight, var_f30
            }

            *pScale &= mpScaleFlagArr[idx];
        } while (++j < mixNum);
        asm {
            psq_st var_f11, 8(weightAnmMtx), 0, 0
            ps_merge00 var_f11, var_f24, var_f24
            psq_st var_f13, 24(weightAnmMtx), 0, 0
            ps_merge00 var_f13, var_f24, var_f24
            psq_st var_f30, 40(weightAnmMtx), 0, 0
            ps_merge00 var_f30, var_f24, var_f24
        }
    }
#endif
}

#ifdef TARGET_PC
// GXV_PAR_VIEW (par13, 5 Nov; decomp/src/Game/LiveActor/ModelManager.cpp, platform/src/port/par_exec.h): the arithmetic of
// calcDrawMtx, calcNrmMtx and calcBBoardMtx with every input and output named, so that a view pass's matrices can be computed on
// another thread from what the game thread captured for it (the view matrix by value, the buffer's arrays as they were). These
// functions read nothing global and write only `draw` and `nrm`. The member functions below call them with their own arrays and
// j3dSys's view matrix: the serial and the parallel view pass run the same code. The text between the PORT_PAR_CORE markers is
// compiled by the host test as it stands (tools/test_par_exec_view.sh).
// PORT_PAR_CORE_BEGIN
// (cpu31) PSMTXConcat(a, anm[index(i)], draw[i]) for i < n with a's rows and translation column loaded once: the per-call code
// reloads them every matrix because draw[] may alias a for the compiler. The arithmetic is C_MTXConcat's, operation for operation.
static inline void portConcatGathered(const Mtx a, Mtx* anm, J3DJointTree* tree, u16 n, Mtx* draw) {
#ifdef __ARM_NEON
    if (n == 0) return;
    const float32x4_t a0 = vld1q_f32(a[0]), a1 = vld1q_f32(a[1]), a2 = vld1q_f32(a[2]);
    const float32x2_t a0l = vget_low_f32(a0), a0h = vget_high_f32(a0);
    const float32x2_t a1l = vget_low_f32(a1), a1h = vget_high_f32(a1);
    const float32x2_t a2l = vget_low_f32(a2), a2h = vget_high_f32(a2);
    const uint32x4_t mask = {0u, 0u, 0u, ~0u};
    const float32x4_t negZero = vdupq_n_f32(-0.0f);
    const float32x4_t t0 = vbslq_f32(mask, a0, negZero), t1 = vbslq_f32(mask, a1, negZero), t2 = vbslq_f32(mask, a2, negZero);
    for (u16 i = 0; i < n; i++) {
        const float* b = anm[tree->getDrawMtxIndex(i)][0];
        const float32x4_t b0 = vld1q_f32(b), b1 = vld1q_f32(b + 4), b2 = vld1q_f32(b + 8);
        float32x4_t r0 = vmulq_lane_f32(b0, a0l, 0);
        float32x4_t r1 = vmulq_lane_f32(b0, a1l, 0);
        float32x4_t r2 = vmulq_lane_f32(b0, a2l, 0);
        r0 = vmlaq_lane_f32(r0, b1, a0l, 1);
        r1 = vmlaq_lane_f32(r1, b1, a1l, 1);
        r2 = vmlaq_lane_f32(r2, b1, a2l, 1);
        r0 = vmlaq_lane_f32(r0, b2, a0h, 0);
        r1 = vmlaq_lane_f32(r1, b2, a1h, 0);
        r2 = vmlaq_lane_f32(r2, b2, a2h, 0);
        r0 = vaddq_f32(r0, t0);
        r1 = vaddq_f32(r1, t1);
        r2 = vaddq_f32(r2, t2);
        vst1q_f32(draw[i][0], r0);
        vst1q_f32(draw[i][1], r1);
        vst1q_f32(draw[i][2], r2);
    }
#else
    for (u16 i = 0; i < n; i++) PSMTXConcat(a, anm[tree->getDrawMtxIndex(i)], draw[i]);
#endif
}
void J3DMtxBuffer::portCalcDrawMtxCore(J3DJointTree* tree, u32 mdlFlag, Vec const& param_1, Mtx const& param_2, MtxPtr view, Mtx* anm,
                                       Mtx* wevlp, Mtx* draw) {
    MtxPtr viewMtx;
    Mtx viewBaseMtx;
    u16 fullWgtNum;

    switch (mdlFlag) {
    case 0:
        viewMtx = view;
        fullWgtNum = tree->getDrawFullWgtMtxNum();
        portConcatGathered(viewMtx, anm, tree, fullWgtNum, draw);
        if (tree->getDrawMtxNum() > fullWgtNum) {
            J3DPSMtxArrayConcat(viewMtx, *wevlp, draw[fullWgtNum], tree->getWEvlpMtxNum());
        }
        return;
    case 1:
        fullWgtNum = tree->getDrawFullWgtMtxNum();
        for (u16 i = 0; i < fullWgtNum; i++) {
            PSMTXCopy(anm[tree->getDrawMtxIndex(i)], draw[i]);
        }
        fullWgtNum = tree->getDrawFullWgtMtxNum();
        for (u16 i = 0; i < fullWgtNum; i++) {
            PSMTXCopy(wevlp[i], draw[tree->getDrawFullWgtMtxNum() + i]);  // (sic: the count of the original)
        }
        break;
    case 2:
        J3DCalcViewBaseMtx(view, param_1, param_2, viewBaseMtx);
        fullWgtNum = tree->getDrawFullWgtMtxNum();
        portConcatGathered(viewBaseMtx, anm, tree, fullWgtNum, draw);
        if (tree->getDrawMtxNum() > tree->getDrawFullWgtMtxNum()) {
            J3DPSMtxArrayConcat(viewBaseMtx, *wevlp, draw[tree->getDrawFullWgtMtxNum()], tree->getWEvlpMtxNum());
        }
        return;
    default:
        break;
    }
}

void J3DMtxBuffer::portCalcNrmMtxCore(J3DJointTree* tree, const u8* scaleFlag, const u8* envScaleFlag, Mtx* draw, Mtx33* nrm) {
    u16 drawMtxNum = tree->getDrawMtxNum();
    for (u16 i = 0; i < drawMtxNum; i++) {
        if (tree->getDrawMtxFlag(i) == 0) {
            if (scaleFlag[tree->getDrawMtxIndex(i)] == 1) {
                portSetNrmMtx(nrm[i], draw[i]);
            } else {
                J3DPSCalcInverseTranspose(draw[i], nrm[i]);
            }
        } else {
            if (envScaleFlag[tree->getDrawMtxIndex(i)] == 1) {
                portSetNrmMtx(nrm[i], draw[i]);
            } else {
                J3DPSCalcInverseTranspose(draw[i], nrm[i]);
            }
        }
    }
}

void J3DMtxBuffer::portCalcBBoardMtxCore(J3DJointTree* tree, Mtx* draw, Mtx33* nrm) {
    u16 drawMtxNum = tree->getDrawMtxNum();
    for (u16 i = 0; i < drawMtxNum; i++) {
        if (tree->getDrawMtxFlag(i) == 0) {
            u16 index = tree->getDrawMtxIndex(i);
            if (tree->getJointNodePointer(index)->getMtxType() == 1) {
                MtxPtr drawMtx = draw[i];
                J3DCalcBBoardMtx(drawMtx);

                Mtx33* nrmMtx = &nrm[i];
                (*nrmMtx)[0][0] = 1.0f / drawMtx[0][0];
                (*nrmMtx)[0][1] = 0.0f;
                (*nrmMtx)[0][2] = 0.0f;
                (*nrmMtx)[1][0] = 0.0f;
                (*nrmMtx)[1][1] = 1.0f / drawMtx[1][1];
                (*nrmMtx)[1][2] = 0.0f;
                (*nrmMtx)[2][0] = 0.0f;
                (*nrmMtx)[2][1] = 0.0f;
                (*nrmMtx)[2][2] = 1.0f / drawMtx[2][2];
            } else if (tree->getJointNodePointer(index)->getMtxType() == 2) {
                MtxPtr drawMtx = draw[i];
                J3DCalcYBBoardMtx(drawMtx);
                Mtx33* nrmMtx = &nrm[i];
                J3DPSCalcInverseTranspose(drawMtx, *nrmMtx);
            }
        }
    }
}
// PORT_PAR_CORE_END

void J3DMtxBuffer::calcDrawMtx(u32 mdlFlag, Vec const& param_1, Mtx const& param_2) {
    portTouch();  // (GXV_VIEW_KEEP)
    portCalcDrawMtxCore(mJointTree, mdlFlag, param_1, param_2, j3dSys.getViewMtx(), mpAnmMtx, mpWeightEvlpMtx, mpDrawMtxArr[1][mCurrentViewNo]);
}

void J3DMtxBuffer::calcNrmMtx() {
    portTouch();  // (GXV_VIEW_KEEP)
    portCalcNrmMtxCore(mJointTree, mpScaleFlagArr, mpEvlpScaleFlagArr, mpDrawMtxArr[1][mCurrentViewNo], mpNrmMtxArr[1][mCurrentViewNo]);
}

void J3DMtxBuffer::calcBBoardMtx() {
    portTouch();  // (GXV_VIEW_KEEP)
    portCalcBBoardMtxCore(mJointTree, mpDrawMtxArr[1][mCurrentViewNo], mpNrmMtxArr[1][mCurrentViewNo]);
}
#else
void J3DMtxBuffer::calcDrawMtx(u32 mdlFlag, Vec const& param_1, Mtx const& param_2) {
    Mtx *sp24, *sp20;
    int sp1C = 0;
    sp20 = mpAnmMtx;
    sp24 = mpWeightEvlpMtx;

    MtxPtr viewMtx;
    Mtx viewBaseMtx;
    u16 fullWgtNum;

    switch (mdlFlag) {
    case 0:
        viewMtx = j3dSys.getViewMtx();
        fullWgtNum = mJointTree->getDrawFullWgtMtxNum();
        for (u16 i = 0; i < fullWgtNum; i++) {
            PSMTXConcat(viewMtx, getAnmMtx(mJointTree->getDrawMtxIndex(i)), *getDrawMtx(i));
        }
        if (mJointTree->getDrawMtxNum() > fullWgtNum) {
            J3DPSMtxArrayConcat(viewMtx, *mpWeightEvlpMtx, *getDrawMtx(fullWgtNum), mJointTree->getWEvlpMtxNum());
        }
        return;
    case 1:
        fullWgtNum = mJointTree->getDrawFullWgtMtxNum();
        for (u16 i = 0; i < fullWgtNum; i++) {
            PSMTXCopy(getAnmMtx(mJointTree->getDrawMtxIndex(i)), *getDrawMtx(i));
        }
        fullWgtNum = mJointTree->getDrawFullWgtMtxNum();
        for (u16 i = 0; i < fullWgtNum; i++) {
            PSMTXCopy(getWeightAnmMtx(i), *getDrawMtx(mJointTree->getDrawFullWgtMtxNum() + i));
        }
        break;
    case 2:
        J3DCalcViewBaseMtx(j3dSys.getViewMtx(), param_1, param_2, viewBaseMtx);
        fullWgtNum = mJointTree->getDrawFullWgtMtxNum();
        for (u16 i = 0; i < fullWgtNum; i++) {
            PSMTXConcat(viewBaseMtx, getAnmMtx(mJointTree->getDrawMtxIndex(i)), *getDrawMtx(i));
        }
        if (mJointTree->getDrawMtxNum() > mJointTree->getDrawFullWgtMtxNum()) {
            J3DPSMtxArrayConcat(viewBaseMtx, *mpWeightEvlpMtx, *getDrawMtx(mJointTree->getDrawFullWgtMtxNum()), mJointTree->getWEvlpMtxNum());
        }
        return;
    default:
        break;
    }
}

void J3DMtxBuffer::calcNrmMtx() {
    u16 drawMtxNum = mJointTree->getDrawMtxNum();
    for (u16 i = 0; i < drawMtxNum; i++) {
        if (mJointTree->getDrawMtxFlag(i) == 0) {
            if (getScaleFlag(mJointTree->getDrawMtxIndex(i)) == 1) {
                setNrmMtx(i, *getDrawMtx(i));
            } else {
                J3DPSCalcInverseTranspose(*getDrawMtx(i), *getNrmMtx(i));
            }
        } else {
            if (getEnvScaleFlag(mJointTree->getDrawMtxIndex(i)) == 1) {
                setNrmMtx(i, *getDrawMtx(i));
            } else {
                J3DPSCalcInverseTranspose(*getDrawMtx(i), *getNrmMtx(i));
            }
        }
    }
}

void J3DMtxBuffer::calcBBoardMtx() {
    u16 drawMtxNum = mJointTree->getDrawMtxNum();
    for (u16 i = 0; i < drawMtxNum; i++) {
        if (mJointTree->getDrawMtxFlag(i) == 0) {
            u16 index = mJointTree->getDrawMtxIndex(i);
            if (mJointTree->getJointNodePointer(index)->getMtxType() == 1) {
                MtxPtr drawMtx = *getDrawMtx(i);
                J3DCalcBBoardMtx(drawMtx);

                Mtx33* nrmMtx = getNrmMtx(i);
                (*nrmMtx)[0][0] = 1.0f / drawMtx[0][0];
                (*nrmMtx)[0][1] = 0.0f;
                (*nrmMtx)[0][2] = 0.0f;
                (*nrmMtx)[1][0] = 0.0f;
                (*nrmMtx)[1][1] = 1.0f / drawMtx[1][1];
                (*nrmMtx)[1][2] = 0.0f;
                (*nrmMtx)[2][0] = 0.0f;
                (*nrmMtx)[2][1] = 0.0f;
                (*nrmMtx)[2][2] = 1.0f / drawMtx[2][2];
            } else if (mJointTree->getJointNodePointer(index)->getMtxType() == 2) {
                MtxPtr drawMtx = *getDrawMtx(i);
                J3DCalcYBBoardMtx(drawMtx);
                Mtx33* nrmMtx = getNrmMtx(i);
                J3DPSCalcInverseTranspose(drawMtx, *nrmMtx);
            }
        }
    }
}

#endif

void J3DCalcViewBaseMtx(Mtx view, Vec const& scale, const Mtx& base, Mtx dst) {
    Mtx m;

    m[0][0] = base[0][0] * scale.x;
    m[0][1] = base[0][1] * scale.y;
    m[0][2] = base[0][2] * scale.z;
    m[0][3] = base[0][3];

    m[1][0] = base[1][0] * scale.x;
    m[1][1] = base[1][1] * scale.y;
    m[1][2] = base[1][2] * scale.z;
    m[1][3] = base[1][3];

    m[2][0] = base[2][0] * scale.x;
    m[2][1] = base[2][1] * scale.y;
    m[2][2] = base[2][2] * scale.z;
    m[2][3] = base[2][3];

    PSMTXConcat(view, m, dst);
}
