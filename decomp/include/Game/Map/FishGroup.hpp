#pragma once

#include "Game/LiveActor/LiveActor.hpp"
#ifdef TARGET_PC
#include "JSystem/JGeometry/TMatrix.hpp"
#endif

class FishGroup;

class Fish : public LiveActor {
public:
    Fish(const char*, FishGroup*, int, bool);

    virtual ~Fish();

    virtual void init(const JMapInfoIter& rIter);
    virtual void control();
    virtual void calcAndSetBaseMtx();
#ifdef TARGET_PC
    virtual void calcAnim();  // (GXV_FISH_POSE: port/fish_pose.h)
#endif

    void exeWander();
    void exeApproach();
    void exeEscape();

    bool tryEscapeFromPlayer();
    void updateFollowPointPos();

    /* 0x8C */ FishGroup* mGroup;
    /* 0x90 */ int mFishType;
    /* 0x94 */ bool mCanEscape;
    /* 0x98 */ TVec3f mFollowPos;
    /* 0xA4 */ TVec3f mFollowPosOffset;
    /* 0xB0 */ TVec3f mFront;
    /* 0xBC */ f32 mDistanceToApproach;
    /* 0xC0 */ s32 mTimeToSearchPlayer;
    /* 0xC4 */ s32 mStepToMove;
    /* 0xC8 */ TVec3f* mEscapePos;
#ifdef TARGET_PC
private:
    bool mHaveBasis = false;
    TVec3f mBasisFront;
    TVec3f mBasisUp;
    TPos3f mBasisMtx;
    bool holdPose();
    TVec3f mShownPos;        // where the joints' matrices stand
    u8 mPoseAge = 0;         // turns since the joints were made
    bool mPoseMade = false;
#endif
};

class FishGroup : public LiveActor {
public:
    FishGroup(const char*);

    virtual ~FishGroup();

    virtual void init(const JMapInfoIter& rIter);
    virtual void startClipped();
    virtual void endClipped();
    virtual void control();

    /* 0x8C */ TVec3f mUp;
    /* 0x98 */ s32 mFishNum;
    /* 0x9C */ Fish** mFish;
    /* 0xA0 */ f32 mSpeed;
    /* 0xA4 */ TVec3f mClippingCenter;
};
