#include "Game/Scene/ScenarioSelectScene.hpp"
#include "Game/Camera/CameraContext.hpp"
#include "Game/Effect/EffectSystem.hpp"
#include "Game/Effect/EffectSystemUtil.hpp"
#include "Game/LiveActor/Nerve.hpp"
#include "Game/Screen/CinemaFrame.hpp"
#include "Game/Screen/ScenarioSelectLayout.hpp"
#include "Game/System/GalaxyStatusAccessor.hpp"
#include "Game/System/GameSequenceFunction.hpp"
#include "Game/System/GameSystemFunction.hpp"
#include "Game/Util/LayoutUtil.hpp"
#include "Game/Util/MutexHolder.hpp"
#include "Game/Util/NerveUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include "Game/Util/StarPointerUtil.hpp"
#include "Game/Util/SystemUtil.hpp"
#ifdef TARGET_PC
#include "Game/MP/MpFlow.hpp"  // MP3: the host's star choice goes to the guests
#endif
#include <revolution/gx/GXEnum.h>
#include <JSystem/J3DGraphBase/J3DDrawBuffer.hpp>
#include <JSystem/J3DGraphBase/J3DSys.hpp>
#ifdef TARGET_PC
extern "C" void port_hrw_menu_turn(void);   // (vgx_galaxy.cpp, 14 Nov: no re-projected in-between pictures on the star select)
#endif

namespace NrvScenarioSelectScene {
    NEW_NERVE(ScenarioSelectSceneNrvDeactive, ScenarioSelectScene, Deactive);
    NEW_NERVE(ScenarioSelectSceneNrvInvalidScenarioSelect, ScenarioSelectScene, InvalidScenarioSelect);
    NEW_NERVE(ScenarioSelectSceneNrvWaitStartScenarioSelect, ScenarioSelectScene, WaitStartScenarioSelect);
    NEW_NERVE(ScenarioSelectSceneNrvStartScenarioSelect, ScenarioSelectScene, StartScenarioSelect);
    NEW_NERVE(ScenarioSelectSceneNrvWaitScenarioSelect, ScenarioSelectScene, WaitScenarioSelect);
    NEW_NERVE(ScenarioSelectSceneNrvWaitResumeInitializeThread, ScenarioSelectScene, WaitResumeInitializeThread);
    NEW_NERVE(ScenarioSelectSceneNrvWaitInitializeEnd, ScenarioSelectScene, WaitInitializeEnd);
    NEW_NERVE(ScenarioSelectSceneNrvWaitDisappearLayout, ScenarioSelectScene, WaitDisappearLayout);
    NEW_NERVE(ScenarioSelectSceneNrvWaitResumeInitializeThreadIfRequestedReset, ScenarioSelectScene, WaitResumeInitializeThreadIfRequestedReset);
    NEW_NERVE(ScenarioSelectSceneNrvWaitResumeInitializeThreadIfCanceledSelect, ScenarioSelectScene, WaitResumeInitializeThreadIfCanceledSelect);
};  // namespace NrvScenarioSelectScene

void ScenarioSelectScene_FORCE_MATCH_SDATA2() {
    (void)1.0f;
    (void)0.0f;
}

namespace {
    J3DDrawBuffer* createDrawBuffer() {
        J3DDrawBuffer* buffer = new J3DDrawBuffer(1);
        buffer->mSortMode = 5;
        return buffer;
    }

    bool tryResumeInitializeThread() {
        const char* thread = "\x83\x56\x81\x5b\x83\x93\x8f\x89\x8a\xfa\x89\xbb";
        if (MR::isSuspendedAsyncExecuteThread(thread)) {
            MR::resumeAsyncExecuteThread(thread);
            return true;
        }

        return false;
    }
};  // namespace

ScenarioSelectScene::ScenarioSelectScene()
    : Scene("\x83\x56\x83\x69\x83\x8a\x83\x49\x91\x49\x91\xf0\x83\x56\x81\x5b\x83\x93"), _14(), _15(), _16(), mScenarioLayout(), mCinemaFrame(), _28(), mEffectSystem(), mCameraContext() {
}

#ifdef TARGET_PC
// flow23 (PETARI_FLOW_LOG, decomp/src/Game/Scene/GameScene.cpp port_flow_beat): the star select's state for the "flow:" lines. The scene
// object is made once at boot and lives for the whole run; it is read on the game thread only.
static const ScenarioSelectScene* sPortSelectScene = nullptr;
#endif

void ScenarioSelectScene::init() {
#ifdef TARGET_PC
    sPortSelectScene = this;
#endif
    _20 = ::createDrawBuffer();
    _24 = ::createDrawBuffer();
    mEffectSystem = new EffectSystem("\x83\x47\x83\x74\x83\x46\x83\x4e\x83\x67\x83\x56\x83\x58\x83\x65\x83\x80", false);
    mEffectSystem->initWithoutIter();
    mEffectSystem->entry(MR::getParticleResourceHolder(), 0x300, 0x20);
    mCameraContext = new CameraContext();

    TPos3f view;
    view.setPositionFromLookAt(TVec3f(0.0f, 0.0f, 1000.0f), TVec3f(0.0f, 1.0f, 0.0f), TVec3f(0.0f, 0.0f, 0.0f));
    mCameraContext->setViewMtx(view, false, false, TVec3f(0.0f, 0.0f, 0.0f));

    mScenarioLayout = new ScenarioSelectLayout(mEffectSystem, mCameraContext);
    mScenarioLayout->initWithoutIter();
    mCinemaFrame = new CinemaFrame(false);
    mCinemaFrame->initWithoutIter();
    initNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
    _14 = 1;
}

void ScenarioSelectScene::start() {
    _15 = 0;
    _16 = 0;
    setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvInvalidScenarioSelect));
}

void ScenarioSelectScene::startBackground() {
    start();
    _15 = 1;
}

void ScenarioSelectScene::update() {
    if (!_14) {
        return;
    }

    updateNerve();

    bool res = isExecForeground() && _28 == 0;

    if (res) {
#ifdef TARGET_PC
        port_hrw_menu_turn();
#endif
        mScenarioLayout->movement();
        mCinemaFrame->movement();
        MR::Effect::checkEffectSceneUpdate(mEffectSystem);
    }
}

void ScenarioSelectScene::calcAnim() {
    bool res = isExecForeground() && _28 == 0;

    if (res) {
        mScenarioLayout->calcAnim();
        mCinemaFrame->calcAnim();
        MR::Effect::movementEffectNormal(mEffectSystem);
        calcViewAndEntry();
    }
}

void ScenarioSelectScene::calcViewAndEntry() {
    bool res = isExecForeground() && _28 == 0;

    if (res) {
        OSLockMutex(&MR::MutexHolder< 0 >::sMutex);
        setupCameraMtx();
        j3dSys.mDrawBuffer[0] = _20;
        j3dSys.mDrawBuffer[1] = _24;
        mScenarioLayout->calcViewAndEntryStarModel();
        OSUnlockMutex(&MR::MutexHolder< 0 >::sMutex);
    }
}

#if defined(__vita__)
extern "C" void port_menu_layer_mark(void);  // platform/src/port/perf.cpp
#endif

void ScenarioSelectScene::draw() const {
    bool res = isExecForeground() && _28 == 0;

    if (res) {
#if defined(__vita__)
        port_menu_layer_mark();  // (GXV_STAGEWARM_MENU) the renderer records what is drawn now under the menu list
#endif
        OSLockMutex(&MR::MutexHolder< 0 >::sMutex);
        setupCameraMtx();
        j3dSys.drawInit();
        j3dSys.mDrawMode = 3;
        _20->draw();
        _20->frameInit();
        j3dSys.mDrawMode = 4;
        _24->draw();
        _24->frameInit();
        OSUnlockMutex(&MR::MutexHolder< 0 >::sMutex);
        MR::Effect::drawEffect3D(mEffectSystem, mCameraContext->getViewMtx());
#ifdef TARGET_PC
        port_gx_marker(PORT_GX_MARK_HUDN_BEGIN);  // (GXV_HUD_NATIVE: the layouts from here are 2D drawn at the display's resolution)
#endif
        mScenarioLayout->draw();
        MR::Effect::drawEffect2D(mEffectSystem);
        mCinemaFrame->draw();
#ifdef TARGET_PC
        port_gx_marker(PORT_GX_MARK_HUDN_END);
#endif
    }
}

bool ScenarioSelectScene::isActive() const {
    return _14 && !isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
}

bool ScenarioSelectScene::isExecForeground() const {
    return _14 && !isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive)) && _15 == 0;
}

bool ScenarioSelectScene::isScenarioSelecting() const {
    bool ret = false;

    if (isExecForeground()) {
        if (!isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitDisappearLayout))) {
            ret = true;
        }
    }

    return ret;
}

#ifdef TARGET_PC
bool ScenarioSelectScene::portIsHoldingForChoice() const {
    if (!isExecForeground() || !(isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvInvalidScenarioSelect)) ||
                                 isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitStartScenarioSelect)) ||
                                 isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvStartScenarioSelect)) ||
                                 isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitScenarioSelect)))) {
        return false;
    }
    return MR::isSuspendedAsyncExecuteThread("\x83\x56\x81\x5b\x83\x93\x8f\x89\x8a\xfa\x89\xbb");
}
#endif

void ScenarioSelectScene::validateScenarioSelect() {
    if (!_28) {
        if (_15) {
            setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThread));
            return;
        }

        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitStartScenarioSelect));
    } else {
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThreadIfRequestedReset));
    }
}

void ScenarioSelectScene::requestReset(bool waitForInitialize) {
    if (!_14) {
        _28 = 0;
        return;
    }

    _28 = 1;
    suspend();
    if (isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive)) ||
        isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitDisappearLayout)) ||
        isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitInitializeEnd))) {
        _28 = 0;
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
    } else if (isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvInvalidScenarioSelect))) {
        if (!waitForInitialize) {
            _28 = 0;
            setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
        }
    } else {
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThreadIfRequestedReset));
    }
}

bool ScenarioSelectScene::isResetEnd() const {
    return _28 == 0;
}

void ScenarioSelectScene::setupCameraMtx() const {
    PSMTXCopy(mCameraContext->getViewMtx(), j3dSys.mViewMtx);
    GXSetProjection(mCameraContext->mProjection, GX_PERSPECTIVE);
}

bool ScenarioSelectScene::trySetCurrentScenarioNo() const {
    if (mScenarioLayout->_28) {
        if (!MR::isScenarioDecided()) {
            s32 scenarioNo = mScenarioLayout->getSelectedScenarioNo();
            s32 placedNo = scenarioNo;
            GalaxyStatusAccessor accessor = MR::makeCurrentGalaxyStatusAccessor();
            if (accessor.isHiddenStar(scenarioNo)) {
                placedNo = MR::getPlacedHiddenStarScenarioNo(MR::getCurrentStageName(), scenarioNo);
            }

            MR::setCurrentScenarioNo(placedNo, scenarioNo);
#ifdef TARGET_PC
            // MP3: host: send the choice (Play Together: WHERE to the guests in their star select; Star Race: the direct MOVE)
            if (mp_active()) {
                MpFlowHooks::onScenarioChosen(placedNo, scenarioNo);
            }
#endif
        }

        return true;
    }

    return false;
}

void ScenarioSelectScene::suspend() {
    _16 = 0;

    if (!MR::isDead(mScenarioLayout)) {
        mScenarioLayout->kill();
    }

    if (!MR::isDead(mCinemaFrame)) {
        mCinemaFrame->kill();
    }

    _20->frameInit();
    _24->frameInit();
    MR::Effect::forceDeleteAllEmitters(mEffectSystem);
}

void ScenarioSelectScene::tryStartScreenToFrame() {
    if (!_15 && mScenarioLayout->isEndAnimStartStep()) {
        mCinemaFrame->tryScreenToFrame();
    }
}

void ScenarioSelectScene::exeDeactive() {
    if (MR::isFirstStep(this)) {
        if (!MR::isDead(mCinemaFrame)) {
            mCinemaFrame->kill();
        }
    }
}

void ScenarioSelectScene::exeInvalidScenarioSelect() {
}

void ScenarioSelectScene::exeStartScenarioSelect() {
    if (MR::isFirstStep(this)) {
        bool isSpecificStage = MR::isStageKoopaVs3() || MR::isEqualStageName("HeavensDoorGalaxy");

        if (isSpecificStage) {
            MR::openSystemWipeFade();
        } else {
            MR::openSystemWipeWhiteFade();
        }

        mCinemaFrame->forceToFrame();
        mScenarioLayout->appear();
    }

    if (mScenarioLayout->isAppearStarEnd()) {
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitScenarioSelect));
    }
}

void ScenarioSelectScene::exeWaitStartScenarioSelect() {
    if (!MR::isSystemWipeActive()) {
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvStartScenarioSelect));
    }
}

void ScenarioSelectScene::exeWaitScenarioSelect() {
    if (MR::isFirstStep(this)) {
        mCinemaFrame->tryFrameToScreen();
        MR::startStarPointerModeScenarioSelectScene(this);
    }

    if (trySetCurrentScenarioNo()) {
        MR::endStarPointerMode(this);
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThread));
    } else if (mScenarioLayout->isCanceled()) {
        MR::endStarPointerMode(this);
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThreadIfCanceledSelect));
    }
}

void ScenarioSelectScene::exeWaitResumeInitializeThread() {
    tryStartScreenToFrame();

    if (::tryResumeInitializeThread()) {
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitInitializeEnd));
    }
}

void ScenarioSelectScene::exeWaitInitializeEnd() {
    tryStartScreenToFrame();

    if (MR::isInitializeStateEnd()) {
        if (MR::isDead(mScenarioLayout)) {
            MR::Effect::forceDeleteAllEmitters(mEffectSystem);
            setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
        } else if (mScenarioLayout->isReadyToDisappear()) {
            setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitDisappearLayout));
        }
    }
}

void ScenarioSelectScene::exeWaitDisappearLayout() {
    if (MR::isFirstStep(this)) {
        mCinemaFrame->forceToScreen();
        mScenarioLayout->disappear();
    }

    if (MR::isDead(mScenarioLayout)) {
        MR::Effect::forceDeleteAllEmitters(mEffectSystem);
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
    }
}

void ScenarioSelectScene::exeWaitResumeInitializeThreadIfRequestedReset() {
    if (MR::isFirstStep(this)) {
        GameSystemFunction::resetCurrentScenarioNo();
    }

    if (::tryResumeInitializeThread()) {
        _28 = 0;
        setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
    }
}

void ScenarioSelectScene::exeWaitResumeInitializeThreadIfCanceledSelect() {
    if (MR::isDead(mScenarioLayout)) {
        if (::tryResumeInitializeThread()) {
            GameSystemFunction::resetCurrentScenarioNo();
            GameSequenceFunction::requestCancelScenarioSelect();
            suspend();
            _16 = 1;
            MR::Effect::forceDeleteAllEmitters(mEffectSystem);
            setNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive));
        }
    }
}

#ifdef TARGET_PC
extern "C" const char* port_star_select_state(void) {
    const ScenarioSelectScene* p = sPortSelectScene;
    if (p == nullptr || !p->_14) {
        return "not made";
    }
    if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvDeactive))) return "off";
    const char* name = "?";
    if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvInvalidScenarioSelect))) name = "shown, stage not loading yet";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitStartScenarioSelect))) name = "waiting for the wipe";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvStartScenarioSelect))) name = "stars appearing";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitScenarioSelect))) name = "waiting for a choice";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThread))) name = "chosen, resuming the stage load";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitInitializeEnd))) name = "chosen, stage loading";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitDisappearLayout))) name = "leaving (white fade-in)";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThreadIfRequestedReset))) name = "reset";
    else if (p->isNerve(GET_NERVE(ScenarioSelectScene, ScenarioSelectSceneNrvWaitResumeInitializeThreadIfCanceledSelect))) name = "cancelled (Back)";
    // (in the background: the scene's state machine runs without being shown, a galaxy move that skips the select)
    return p->_15 ? "in the background" : name;
}
#endif
