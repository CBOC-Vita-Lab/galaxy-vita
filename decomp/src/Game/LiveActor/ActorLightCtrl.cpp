#include "Game/LiveActor/ActorLightCtrl.hpp"
#include "Game/Map/LightFunction.hpp"
#include "Game/NameObj/NameObjExecuteHolder.hpp"
#include "Game/System/DrawBuffer.hpp"
#include "Game/Util.hpp"
#ifdef TARGET_PC
#include "Game/Map/LightDirector.hpp"
#include "Game/Scene/SceneObjHolder.hpp"
#include "port/diagnostics.h"
// "player-light:" (rosa325, #56, log only): when the player comes under another area light, from which to which, and the turns the game's own data gives the change; and when
// it is done. The first 48 of a run.
static s32 sPortLightLines = 0, sPortLightTurns = 0;
static bool portPlayerLight(const ActorLightCtrl* pCtrl) {
    return sPortLightLines < 48 && MR::isExistSceneObj(SceneObj_LightDirector) && MR::getSceneObj< LightDirector >(SceneObj_LightDirector)->_1C == pCtrl;
}
#endif

ActorLightCtrl::ActorLightCtrl(const LiveActor* pActor) : mActor(pActor), _4(-1), _8(), _C(), mAreaLightInf(), mLightID() {
    _1C = 0;
    mInterpolate = -1;
    _54 = -1;
}

void ActorLightCtrl::init(int interpolate, bool /* unused */) {
    if (interpolate >= 0) {
        _4 = interpolate;
        _C = 1;
    }

    initActorLightInfo();
    tryFindNewAreaLight(false);
    mAreaLightInf = LightFunction::getAreaLightInfo(mLightID);
    mLightInfo = *getTargetActorLight(mAreaLightInf);
}

void ActorLightCtrl::update(bool direct) {
    if (!MR::isHiddenModel(mActor)) {
        tryFindNewAreaLight(direct);
        updateLightBlend();
    }
}

void ActorLightCtrl::loadLight() const {
    if (mAreaLightInf) {
        if (_1C) {
            LightFunction::loadActorLightInfo(&mLightInfo);
        } else {
            LightFunction::loadActorLightInfo(getTargetActorLight(mAreaLightInf));
        }
    }
}

void ActorLightCtrl::reset() {
    mLightID.clear();

    if (LightFunction::tryFindNewAreaLightID(mActor->mPosition, &mLightID)) {
        resetCurrentLightInfo();
        _1C = nullptr;
        mLightInfo = *getTargetActorLight(mAreaLightInf);
    }

    mAreaLightInf = LightFunction::getAreaLightInfo(mLightID);

    if (!_C) {
        _8->resetLightSort(this);
    }
}

void ActorLightCtrl::copy(const ActorLightCtrl* pCtrl) {
    mAreaLightInf = pCtrl->mAreaLightInf;
    mLightID = pCtrl->mLightID;
    _1C = pCtrl->_1C;
    mLightInfo = pCtrl->mLightInfo;
    mInterpolate = pCtrl->mInterpolate;
    _54 = pCtrl->_54;
}

bool ActorLightCtrl::isSameLight(const ActorLightCtrl* pLight) const {
    if (_1C) {
        return false;
    }

    return mAreaLightInf == pLight->mAreaLightInf;
}

const ActorLightInfo* ActorLightCtrl::getActorLight() const {
    if (_1C) {
        return &mLightInfo;
    }

    return getTargetActorLight(mAreaLightInf);
}

void ActorLightCtrl::initActorLightInfo() {
    if (_C) {
        return;
    }

    MR::findActorLightInfo(mActor);
    return;
}

void ActorLightCtrl::tryFindNewAreaLight(bool a2) {
#ifdef TARGET_PC
    const ZoneLightID portFrom = mLightID;
#endif
    if (LightFunction::tryFindNewAreaLightID(mActor->mPosition, &mLightID)) {
        if (mAreaLightInf != nullptr) {
            const ActorLightInfo* inf = getTargetActorLight(mAreaLightInf);
            _1C = inf;
            mLightInfo = *inf;
        }

        resetCurrentLightInfo();

        if (!mInterpolate || a2) {
            mInterpolate = 0;
            _1C = nullptr;
            mLightInfo = *getTargetActorLight(mAreaLightInf);
        }

        if (mInterpolate < 0) {
            mInterpolate = LightFunction::getDefaultStepInterpolate();
        }

#ifdef TARGET_PC
        if (portPlayerLight(this)) {
            ++sPortLightLines;
            sPortLightTurns = 0;
            port_log_summary("player-light: from light %d (zone %d) to light %d (zone %d), %d turns", static_cast< int >(portFrom.mLightID), static_cast< int >(portFrom._0),
                             static_cast< int >(mLightID.mLightID), static_cast< int >(mLightID._0), _1C ? static_cast< int >(mInterpolate) : 0);
        }
#endif
        if (!_C) {
            _8->resetLightSort(this);
        }
    }
}

void ActorLightCtrl::updateLightBlend() {
    if (_1C) {
        s32 v = _54;
        _54++;
#ifdef TARGET_PC
        const bool portIsPlayer = portPlayerLight(this);
        if (portIsPlayer) {
            ++sPortLightTurns;
        }
#endif

        if (v + 1 >= mInterpolate) {
            mLightInfo = *getTargetActorLight(mAreaLightInf);
            _1C = nullptr;
            _54 = -1;
#ifdef TARGET_PC
            if (portIsPlayer) {
                port_log_summary("player-light: light %d reached after %d turns", static_cast< int >(mLightID.mLightID), static_cast< int >(sPortLightTurns));
            }
#endif

            if (!_C) {
                _8->resetLightSort(this);
            }

        } else {
            f32 v = (f32)_54 / mInterpolate;
            const ActorLightInfo* info = getTargetActorLight(mAreaLightInf);
            LightFunction::blendActorLightInfo(&mLightInfo, *_1C, *info, v);
        }
    }
}

void ActorLightCtrl::resetCurrentLightInfo() {
    mAreaLightInf = LightFunction::getAreaLightInfo(mLightID);
    mInterpolate = mAreaLightInf->mInterpolate;
    mLightInfo.mInfo0.mIsFollowCamera = getTargetActorLight(mAreaLightInf)->mInfo0.mIsFollowCamera;
    mLightInfo.mInfo1.mIsFollowCamera = getTargetActorLight(mAreaLightInf)->mInfo1.mIsFollowCamera;
    _54 = 0;
}

const ActorLightInfo* ActorLightCtrl::getTargetActorLight(const AreaLightInfo* pInfo) const {
    s32 type = _4;

    if (type == 0) {
        return &pInfo->mPlayerLight;
    } else if (type == 1) {
        return &pInfo->mStrongLight;
    } else if (type == 2) {
        return &pInfo->mWeakLight;
    } else if (type == 3) {
        return &pInfo->mPlanetLight;
    }

    return 0;
}
