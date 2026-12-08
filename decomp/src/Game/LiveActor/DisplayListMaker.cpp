#include "Game/LiveActor/DisplayListMaker.hpp"
#include "Game/Animation/MaterialAnmBuffer.hpp"
#include "Game/LiveActor/MaterialCtrl.hpp"
#include "Game/System/ResourceHolder.hpp"
#include "Game/Util.hpp"
#include <JSystem/J3DGraphAnimator/J3DAnimation.hpp>
#include <JSystem/J3DGraphAnimator/J3DModel.hpp>
#include <JSystem/J3DGraphBase/J3DMaterial.hpp>
#include <JSystem/J3DGraphBase/J3DSys.hpp>
#include <algorithm>

#ifdef TARGET_PC
#include "port/diagnostics.h"
#if defined(__vita__) && PORT_LOGGING
extern "C" u32 port_workload_anim_material_diff_context(void);
extern "C" void port_workload_anim_material_diff_counts(u32 context, u32 scanned, u32 flagged, u32 calls);
#endif
#endif

void DisplayListMaker_FORCE_MATCH_INLINE(J3DTexture* pTexture, const ResTIMG& rTexture) {
    pTexture->setResTIMG(0, rTexture);
}

DisplayListMaker::DisplayListMaker(J3DModel* pModel, const ResourceHolder* pResHolder)
    : mModel(pModel), mFogCtrl(), mResHolder(pResHolder), mMaterialNum(pModel->getModelData()->getMaterialNum()) {
    mPrgFlag = new u32[mMaterialNum];
    mCurFlag = new u32[mMaterialNum];
    MR::zeroMemory(mPrgFlag, mMaterialNum * sizeof(u32));
    MR::zeroMemory(mCurFlag, mMaterialNum * sizeof(u32));
    mMaterialCtrl.init(mMaterialNum * 4);
}

static inline u16 safeMaterialNum(J3DModel* pModel, u16 allocatedNum) {
    if (pModel == nullptr || pModel->getModelData() == nullptr) {
        return 0;
    }
    const u16 modelNum = pModel->getModelData()->getMaterialNum();
    return modelNum < allocatedNum ? modelNum : allocatedNum;
}

void DisplayListMaker::update() {
    PortDlGameEnter();  // (GXV_PAR_DL: the material controls write the shared materials; J3DSys.hpp)
    std::for_each(mMaterialCtrl.begin(), mMaterialCtrl.end(), std::mem_fun(&MaterialCtrl::update));
}

void DisplayListMaker::diff() {
    PortDlGameEnter();  // (GXV_PAR_DL, J3DSys.hpp)
#if defined(TARGET_PC) && defined(__vita__) && PORT_LOGGING
    const u32 diffContext = gPortParDlRun ? 0u : port_workload_anim_material_diff_context();  // (GXV_PAR_DL: not on the worker)
    u32 scanned = 0, flagged = 0, calls = 0;
#endif
    const u16 matNum = safeMaterialNum(mModel, mMaterialNum);
    for (u16 i = 0; i < matNum; i++) {
#if defined(TARGET_PC) && defined(__vita__) && PORT_LOGGING
        if (diffContext) ++scanned;
#endif
        if (mCurFlag[i]) {
#if defined(TARGET_PC) && defined(__vita__) && PORT_LOGGING
            if (diffContext) ++flagged;
#endif
#ifdef TARGET_PC
            // (GXV_PAR_DL: during the overlap the game thread holds the guest's interrupts off for the whole flush, and the worker that
            // runs this is no guest thread: it must not touch the guest scheduler. Outside the overlap, as the original.)
            if (gPortParDlRun) {
                J3D_MSYS.setMatPacket(mModel->getMatPacket(i));
                mModel->getModelData()->getMaterialNodePointer(i)->diff(getDiffFlag(i));
                continue;
            }
#endif
            MR::ProhibitSchedulerAndInterrupts prohibit(false);
            J3D_MSYS.setMatPacket(mModel->getMatPacket(i));
#if defined(TARGET_PC) && defined(__vita__) && PORT_LOGGING
            if (diffContext) ++calls;
#endif
            mModel->getModelData()->getMaterialNodePointer(i)->diff(getDiffFlag(i));
        }
    }
#if defined(TARGET_PC) && defined(__vita__) && PORT_LOGGING
    if (!gPortParDlRun) {
        port_workload_anim_material_diff_counts(diffContext, scanned, flagged, calls);
    }
#endif
}

void DisplayListMaker::newDifferedDisplayList() {
    checkMaterial();

    const u16 matNum = safeMaterialNum(mModel, mMaterialNum);
    for (u16 i = 0; i < matNum; i++) {
        u32 flag = getDiffFlag(i);
        if (flag) {
            mModel->getMatPacket(i)->getShapePacket()->newDifferedDisplayList(flag);
        }
    }
}

bool DisplayListMaker::isValidDiff() {
    return true;
}

void DisplayListMaker::onPrgFlag(u16 materialNo, u32 flag) {
    if (materialNo < mMaterialNum) {
        mPrgFlag[materialNo] |= flag;
    }
}

void DisplayListMaker::onCurFlag(u16 materialNo, u32 flag) {
    if (materialNo < mMaterialNum) {
        mCurFlag[materialNo] |= flag;
    }
}

u32 DisplayListMaker::getDiffFlag(s32 materialNo) const {
    if (materialNo < 0 || static_cast< u32 >(materialNo) >= mMaterialNum) {
        return 0;
    }
    u32 flag = mPrgFlag[materialNo];
    if (mResHolder->mMaterialBuf) {
        flag |= mResHolder->mMaterialBuf->getDiffFlag(materialNo);
    }

    return flag;
}

FogCtrl* DisplayListMaker::addFogCtrl(bool useAllMaterials) {
    FogCtrl* fog = new FogCtrl(mModel->mModelData, useAllMaterials);
    push(fog);
    mFogCtrl = fog;
    onBothFlagAll(0x10000000);
    return fog;
}

MatColorCtrl* DisplayListMaker::addMatColorCtrl(const char* pName, u32 color, const J3DGXColor* pColor) {
    MatColorCtrl* ctrl = new MatColorCtrl(mModel->mModelData, pName, color, pColor);
    push(ctrl);
    s16 materialNo = MR::getMaterialNo(mModel->mModelData, pName);
    if (materialNo >= 0) {
        onBothFlag(static_cast< u16 >(materialNo), 1);
    }
    return ctrl;
}

TexMtxCtrl* DisplayListMaker::addTexMtxCtrl(const char* pName) {
    TexMtxCtrl* ctrl = new TexMtxCtrl(mModel->mModelData, pName);
    push(ctrl);
    s16 materialNo = MR::getMaterialNo(mModel->mModelData, pName);
    if (materialNo >= 0) {
        onBothFlag(static_cast< u16 >(materialNo), 0x200);
    }
    return ctrl;
}

ProjmapEffectMtxSetter* DisplayListMaker::addProjmapEffectMtxSetter() {
    ProjmapEffectMtxSetter* setter = new ProjmapEffectMtxSetter(mModel, mResHolder);
    push(setter);
    return setter;
}

MirrorReflectionMtxSetter* DisplayListMaker::addMirrorReflectionMtxSetter() {
    MirrorReflectionMtxSetter* setter = new MirrorReflectionMtxSetter(mModel, mResHolder);
    push(setter);
    return setter;
}

void DisplayListMaker::offCurFlagBpk(const J3DAnmBase* pAnm) {
    MR::offDiffFlagBpk(mCurFlag, static_cast< const J3DAnmColorKey* >(pAnm), "");
}

void DisplayListMaker::onCurFlagBtp(const J3DAnmBase* pAnm) {
    MR::onDiffFlagBtp(mCurFlag, static_cast< const J3DAnmTexPattern* >(pAnm), "");
}

void DisplayListMaker::offCurFlagBtp(const J3DAnmBase* pAnm) {
    MR::offDiffFlagBtp(mCurFlag, static_cast< const J3DAnmTexPattern* >(pAnm), "");
}

void DisplayListMaker::onCurFlagBtk(const J3DAnmBase* pAnm) {
    MR::onDiffFlagBtk(mCurFlag, static_cast< const J3DAnmTextureSRTKey* >(pAnm), "");
}

void DisplayListMaker::offCurFlagBtk(const J3DAnmBase* pAnm) {
    MR::offDiffFlagBtk(mCurFlag, static_cast< const J3DAnmTextureSRTKey* >(pAnm), "");
}

void DisplayListMaker::onCurFlagBrk(const J3DAnmBase* pAnm) {
    MR::onDiffFlagBrk(mCurFlag, static_cast< const J3DAnmTevRegKey* >(pAnm), "");
}

void DisplayListMaker::offCurFlagBrk(const J3DAnmBase* pAnm) {
    MR::offDiffFlagBrk(mCurFlag, static_cast< const J3DAnmTevRegKey* >(pAnm), "");
}

void DisplayListMaker::push(MaterialCtrl* pCtrl) {
    mMaterialCtrl.push_back(pCtrl);
}

void DisplayListMaker::onBothFlag(u16 materialNo, u32 flag) {
    onPrgFlag(materialNo, flag);
    onCurFlag(materialNo, flag);
}

void DisplayListMaker::onBothFlagAll(u32 flag) {
    const u16 matNum = safeMaterialNum(mModel, mMaterialNum);
    for (u16 i = 0; i < matNum; i++) {
        onBothFlag(i, flag);
    }
}

void DisplayListMaker::checkMaterial() {
    checkTexture();

    const u16 matNum = safeMaterialNum(mModel, mMaterialNum);
    for (u16 i = 0; i < matNum; i++) {
        if (!MR::isNormalTexMtx(mModel->getModelData()->getMaterialNodePointer(i))) {
            onBothFlag(i, 0x200);
        }
    }

    checkViewProjmapEffectMtx();
}

void DisplayListMaker::checkViewProjmapEffectMtx() {
    J3DMaterial* material;
    const u16 matNum = safeMaterialNum(mModel, mMaterialNum);
    for (u16 i = 0; i < matNum; i++) {
        material = mModel->getModelData()->getMaterialNodePointer(i);
        for (u32 j = 0; j < 8; j++) {
            J3DTexMtx* texMtx = material->getTexMtx(j);
            if (texMtx && (texMtx->getTexMtxInfo().mInfo & 0x3FU) == J3DTexMtxMode_ViewProjmap && MR::isUseTexMtx(material, j)) {
                addViewProjmapEffectMtxSetter();
                return;
            }
        }
    }
}

ViewProjmapEffectMtxSetter* DisplayListMaker::addViewProjmapEffectMtxSetter() {
    ViewProjmapEffectMtxSetter* setter = new ViewProjmapEffectMtxSetter(mModel->getModelData());
    push(setter);
    return setter;
}

MarioShadowProjmapMtxSetter* DisplayListMaker::addMarioShadowProjmapMtxSetter() {
    MarioShadowProjmapMtxSetter* setter = new MarioShadowProjmapMtxSetter(mModel, mResHolder);
    push(setter);
    return setter;
}

void DisplayListMaker::onCurFlagBpk(const J3DAnmBase* pAnm) {
    MR::onDiffFlagBpk(mCurFlag, static_cast< const J3DAnmColorKey* >(pAnm), "");
}

void DisplayListMaker::checkTexture() {
    bool hasShadowSetter = false;
    const u16 matNum = safeMaterialNum(mModel, mMaterialNum);
    for (u16 i = 0; i < mModel->getModelData()->getTexture()->getNum(); i++) {
        const char* name = mModel->getModelData()->getTextureName()->getName(i);
        if (MR::isEqualString(name, "IndDummy")) {
            for (u16 j = 0; j < matNum; j++) {
                if (MR::isUseTex(mModel->getModelData()->getMaterialNodePointer(j), i)) {
                    onBothFlag(j, 0x4020000);
                }
            }

            mModel->getModelData()->getTexture()->setResTIMG(i, *MR::getScreenResTIMG());
        }

        if (MR::isEqualString(name, "ShadowProjDummy")) {
            for (u16 j = 0; j < matNum; j++) {
                if (MR::isUseTex(mModel->getModelData()->getMaterialNodePointer(j), i)) {
                    onBothFlag(j, 0x4020000);
                }
            }

            const JUTTexture* texture = MR::getMarioShadowTex();
            mModel->getModelData()->getTexture()->setResTIMG(i, *texture->getTexInfo());

            if (!hasShadowSetter) {
                addMarioShadowProjmapMtxSetter();
                hasShadowSetter = true;
            }
        }
    }
}

bool DisplayListMaker::isExistDiffMaterial(const J3DModelData* pModelData) {
    if (pModelData->getTextureName()->getIndex("IndDummy") != -1) {
        return true;
    }

    if (pModelData->getTextureName()->getIndex("ShadowDummy") != -1) {
        return true;
    }

    for (u16 i = 0; i < pModelData->getMaterialNum(); i++) {
        if (!MR::isNormalTexMtx(pModelData->getMaterialNodePointer(i))) {
            return true;
        }
    }

    return false;
}
