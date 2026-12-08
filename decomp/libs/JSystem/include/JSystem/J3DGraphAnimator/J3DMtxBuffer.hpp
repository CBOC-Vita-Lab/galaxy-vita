#pragma once

#include "JSystem/J3DGraphAnimator/J3DModelData.hpp"
#include "JSystem/J3DGraphBase/J3DSys.hpp"
#include "JSystem/J3DGraphBase/J3DTransform.hpp"
#include <revolution.h>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

class J3DJointTree;

class J3DMtxBuffer {
public:
    J3DMtxBuffer() {
        initialize();
    }

    void initialize();
    s32 create(J3DModelData*, u32);
    J3DError createAnmMtx(J3DModelData*);
    s32 createWeightEnvelopeMtx(J3DModelData*);
    s32 setNoUseDrawMtx();
    s32 createDoubleDrawMtx(J3DModelData*, u32);
    s32 createBumpMtxArray(J3DModelData*, u32);
    void calcWeightEnvelopeMtx();
    void calcDrawMtx(u32, Vec const&, f32 const (&)[3][4]);
    void calcNrmMtx();
    void calcBBoardMtx();

    MtxPtr getAnmMtx(int idx) {
        return mpAnmMtx[idx];
    }
    void setAnmMtx(int i, Mtx m) {
        PSMTXCopy(m, (MtxPtr)mpAnmMtx[i]);
    }
    MtxPtr getWeightAnmMtx(int idx) {
        return mpWeightEvlpMtx[idx];
    }
    void setWeightAnmMtx(int i, Mtx m) {
        PSMTXCopy(m, (MtxPtr)mpWeightEvlpMtx[i]);
    }
    MtxPtr getUserAnmMtx(int idx) {
        return mpUserAnmMtx[idx];
    }

    void setScaleFlag(int idx, u8 flag) {
        mpScaleFlagArr[idx] = flag;
    }
    u32* getCurrentViewNoPtr() {
        return &mCurrentViewNo;
    }
    u8* getScaleFlagArray() const {
        return mpScaleFlagArr;
    }
    u8 getScaleFlag(int idx) const {
        return mpScaleFlagArr[idx];
    }
    u8 getEnvScaleFlag(int idx) const {
        return mpEvlpScaleFlagArr[idx];
    }
    Mtx** getDrawMtxPtrPtr() {
        return mpDrawMtxArr[1];
    }
    Mtx* getDrawMtxPtr() {
        return mpDrawMtxArr[1][mCurrentViewNo];
    }
    Mtx* getDrawMtx(int idx) {
        return &mpDrawMtxArr[1][mCurrentViewNo][idx];
    }
    Mtx33** getNrmMtxPtrPtr() {
        return mpNrmMtxArr[1];
    }
    Mtx33* getNrmMtxPtr() {
        return mpNrmMtxArr[1][mCurrentViewNo];
    }
    Mtx33* getNrmMtx(int idx) {
        return &mpNrmMtxArr[1][mCurrentViewNo][idx];
    }
    Mtx33*** getBumpMtxPtrPtr() const {
        return mpBumpMtxArr[1];
    }
    Mtx33* getBumpMtxPtr(int idx) {
        return mpBumpMtxArr[1][idx][mCurrentViewNo];
    }
    J3DJointTree* getJointTree() const {
        return mJointTree;
    }

    void setNrmMtx(int idx, Mtx mtx) {
#ifdef __MWERKS__
        __REGISTER const void* source = mtx;
        __REGISTER void* destination = mpNrmMtxArr[1][mCurrentViewNo][idx];
        __REGISTER f32 v, u, w, z, y, x;
        asm {
            psq_l x, 0(source), 0, 0
            lfs y, 8(source)
            psq_l z, 16(source), 0, 0
            lfs w, 24(source)
            psq_l u, 32(source), 0, 0
            lfs v, 40(source)
            psq_st x, 0(destination), 0, 0
            stfs y, 8(destination)
            psq_st z, 12(destination), 0, 0
            stfs w, 20(destination)
            psq_st u, 24(destination), 0, 0
            stfs v, 32(destination)
        }
#else
        Mtx33& dst = mpNrmMtxArr[1][mCurrentViewNo][idx];
        for (int r = 0; r < 3; r++) {
            dst[r][0] = mtx[r][0];
            dst[r][1] = mtx[r][1];
            dst[r][2] = mtx[r][2];
        }
#endif
    }

    void swapDrawMtx() {
#ifdef TARGET_PC
        ++mPortSerial;
#endif
        Mtx* tmp = mpDrawMtxArr[0][mCurrentViewNo];
        mpDrawMtxArr[0][mCurrentViewNo] = mpDrawMtxArr[1][mCurrentViewNo];
        mpDrawMtxArr[1][mCurrentViewNo] = tmp;
    }

    void swapNrmMtx() {
#ifdef TARGET_PC
        ++mPortSerial;
#endif
        Mtx33* tmp = mpNrmMtxArr[0][mCurrentViewNo];
        mpNrmMtxArr[0][mCurrentViewNo] = mpNrmMtxArr[1][mCurrentViewNo];
        mpNrmMtxArr[1][mCurrentViewNo] = tmp;
    }

    static Mtx sNoUseDrawMtx;
    static Mtx33 sNoUseNrmMtx;
    static Mtx* sNoUseDrawMtxPtr;
    static Mtx33* sNoUseNrmMtxPtr;

    /* 0x00 */ J3DJointTree* mJointTree;
    /* 0x04 */ u8* mpScaleFlagArr;
    /* 0x08 */ u8* mpEvlpScaleFlagArr;
    /* 0x0C */ Mtx* mpAnmMtx;
    /* 0x10 */ Mtx* mpWeightEvlpMtx;
    /* 0x14 */ Mtx** mpDrawMtxArr[2];
    /* 0x1C */ Mtx33** mpNrmMtxArr[2];
    /* 0x24 */ Mtx33*** mpBumpMtxArr[2];
    /* 0x2C */ u32 mMtxNum;
    /* 0x30 */ u32 mCurrentViewNo;
    /* 0x34 */ Mtx* mpUserAnmMtx;
#ifdef TARGET_PC
    // (draw7, GXV_VIEW_KEEP: decomp/src/Game/LiveActor/ModelManager.cpp) moved by every swap of, write into or new pointer for the
    // draw / normal matrices (the swaps above; calcDrawMtx, calcNrmMtx, calcBBoardMtx; J3DModelX's own view passes): a view pass may
    // be left out only if nothing moved it since its model's last one.
    u32 mPortSerial;
    void portTouch() {
        ++mPortSerial;
    }
    // (par13, GXV_PAR_VIEW: J3DMtxBuffer.cpp) calcDrawMtx / calcNrmMtx / calcBBoardMtx with every input and output named; they read
    // nothing global and write only `draw` / `nrm`, so a view pass can be computed on another thread. The members call them.
    static void portCalcDrawMtxCore(J3DJointTree* tree, u32 mdlFlag, Vec const& scale, Mtx const& base, MtxPtr view, Mtx* anm, Mtx* wevlp,
                                    Mtx* draw);
    static void portCalcNrmMtxCore(J3DJointTree* tree, const u8* scaleFlag, const u8* envScaleFlag, Mtx* draw, Mtx33* nrm);
    static void portCalcBBoardMtxCore(J3DJointTree* tree, Mtx* draw, Mtx33* nrm);
    static void portSetNrmMtx(Mtx33& dst, const Mtx mtx) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        const float32x4_t r0 = vld1q_f32(&mtx[0][0]);
        const float32x4_t r1 = vld1q_f32(&mtx[1][0]);
        const float32x4_t r2 = vld1q_f32(&mtx[2][0]);
        vst1_f32(&dst[0][0], vget_low_f32(r0));
        vst1q_lane_f32(&dst[0][2], r0, 2);
        vst1_f32(&dst[1][0], vget_low_f32(r1));
        vst1q_lane_f32(&dst[1][2], r1, 2);
        vst1_f32(&dst[2][0], vget_low_f32(r2));
        vst1q_lane_f32(&dst[2][2], r2, 2);
#else
        for (int r = 0; r < 3; r++) {
            dst[r][0] = mtx[r][0];
            dst[r][1] = mtx[r][1];
            dst[r][2] = mtx[r][2];
        }
#endif
    }
#endif

    virtual ~J3DMtxBuffer() {
    }
};

void J3DCalcViewBaseMtx(f32 (*param_0)[4], Vec const& param_1, f32 const (&param_2)[3][4], f32 (*param_3)[4]);
