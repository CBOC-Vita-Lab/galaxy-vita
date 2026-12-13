#pragma once

#include "Game/Util/Array.hpp"
#include <revolution/types.h>

class FogCtrl;
class J3DAnmBase;
class J3DGXColor;
class J3DModel;
class J3DModelData;
class MarioShadowProjmapMtxSetter;
class MatColorCtrl;
class MaterialCtrl;
class MirrorReflectionMtxSetter;
class ProjmapEffectMtxSetter;
class ResourceHolder;
class TexMtxCtrl;
class ViewProjmapEffectMtxSetter;

class DisplayListMaker {
public:
    DisplayListMaker(J3DModel*, const ResourceHolder*);

    void update();
    void diff();
    void newDifferedDisplayList();
    bool isValidDiff();
    void onPrgFlag(u16, u32);
    void onCurFlag(u16, u32);
    u32 getDiffFlag(s32) const;
    FogCtrl* addFogCtrl(bool);
    MatColorCtrl* addMatColorCtrl(const char*, u32, const J3DGXColor*);
    TexMtxCtrl* addTexMtxCtrl(const char*);
    ProjmapEffectMtxSetter* addProjmapEffectMtxSetter();
    MirrorReflectionMtxSetter* addMirrorReflectionMtxSetter();
    void onCurFlagBpk(const J3DAnmBase*);
    void offCurFlagBpk(const J3DAnmBase*);
    void onCurFlagBtp(const J3DAnmBase*);
    void offCurFlagBtp(const J3DAnmBase*);
    void onCurFlagBtk(const J3DAnmBase*);
    void offCurFlagBtk(const J3DAnmBase*);
    void onCurFlagBrk(const J3DAnmBase*);
    void offCurFlagBrk(const J3DAnmBase*);
    void push(MaterialCtrl*);
    void onBothFlag(u16, u32);
    void onBothFlagAll(u32);
    void checkMaterial();
    void checkViewProjmapEffectMtx();
    ViewProjmapEffectMtxSetter* addViewProjmapEffectMtxSetter();
    MarioShadowProjmapMtxSetter* addMarioShadowProjmapMtxSetter();
    void checkTexture();
    static bool isExistDiffMaterial(const J3DModelData*);
#ifdef TARGET_PC
    // Bee Mushroom crash (#31 #32 #38 #39, PR #40). One maker serves all the bodies of the player (MarioActor::changeDisplayMode points
    // mModel at the bee body, which has one material more than the normal one the flag arrays were made for). The flag arrays hold
    // mMaterialNum entries and grow (cold, once) to the largest model they are asked about; setModel / reserve are the places to do it
    // on the game thread, curMaterialNum is the safety net for any other way mModel was changed.
    void setModel(J3DModel*);
    void reserve(u16 materialNum);
    u16 curMaterialNum();
    void growFlags(u16 materialNum);
#endif

    /* 0x00 */ MR::Vector< MR::AssignableArray< MaterialCtrl* > > mMaterialCtrl;
    /* 0x0C */ u32* mPrgFlag;
    /* 0x10 */ u32* mCurFlag;
    /* 0x14 */ J3DModel* mModel;
    /* 0x18 */ FogCtrl* mFogCtrl;
    /* 0x1C */ const ResourceHolder* mResHolder;
    /* 0x20 */ u16 mMaterialNum;  // (TARGET_PC: the length of mPrgFlag / mCurFlag)
#ifdef TARGET_PC
    bool mFlagsHost;  // the arrays came from the host heap (grown inside the material overlap): never delete[]d
#endif
};
