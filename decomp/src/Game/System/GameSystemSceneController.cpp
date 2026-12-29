#include "Game/System/GameSystemSceneController.hpp"
#include "Game/LiveActor/Nerve.hpp"
#include "Game/NameObj/NameObjHolder.hpp"
#include "Game/Scene/IntermissionScene.hpp"
#include "Game/Scene/PlayTimerScene.hpp"
#include "Game/Scene/ScenarioSelectScene.hpp"
#include "Game/Scene/SceneFactory.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Screen/CaptureScreenDirector.hpp"
#include "Game/System/AudSystemWrapper.hpp"
#include "Game/System/GameSystem.hpp"
#include "Game/System/GameSystemFunction.hpp"
#include "Game/System/GameSystemObjHolder.hpp"
#include "Game/System/HeapMemoryWatcher.hpp"
#include "Game/System/ScenarioDataParser.hpp"
#include "Game/System/WPadHolder.hpp"
#include "Game/Util/EventUtil.hpp"
#include "Game/Util/FileUtil.hpp"
#include "Game/Util/JMapIdInfo.hpp"
#include "Game/Util/MemoryUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include "Game/Util/SingletonHolder.hpp"
#include "Game/Util/StringUtil.hpp"
#include "Game/Util/SystemUtil.hpp"
#include <JSystem/JKernel/JKRSolidHeap.hpp>
#include <cstdio>
#ifdef TARGET_PC
#include "Game/MP/MpGame.hpp"  // MP3: scene start barrier
#include "Game/MP/MpStartHold.hpp"
#endif

#ifdef TARGET_PC
extern "C" void port_audio_load_hint(void);  // (platform/src/audio/ai_dsp.cpp)
#include <cstdlib>
#include "port/audio_load_scene.h"
#endif
#if defined(__vita__)
extern "C" void port_debug_dump_threads(void);
// (platform/src/port/perf.cpp) the stage being loaded, for the renderer's stage warm-up (GXV_STAGEWARM)
extern "C" void port_scene_load_begin(const char* stage);
extern "C" void port_scene_load_scenario(int scenario);  // (stagepreset25: the stage's scenario for the renderer's preset table)
extern "C" void port_scene_load_end(void);
extern "C" int port_stage_warm_hold(void) __attribute__((weak));
#endif

namespace {
    AudSystemWrapper* getAudioSystemWrapper() NO_INLINE {
        return SingletonHolder< GameSystem >::get()->mObjHolder->mAudioSystem;
    }
};  // namespace

namespace NrvGameSystemSceneController {
    NEW_NERVE(GameSystemSceneControllerNotInitialized, GameSystemSceneController, NotInitialized);
    NEW_NERVE(GameSystemSceneControllerNormal, GameSystemSceneController, Normal);
    NEW_NERVE(GameSystemSceneControllerChangeWaveBank, GameSystemSceneController, ChangeWaveBank);
    NEW_NERVE(GameSystemSceneControllerInitializeScene, GameSystemSceneController, InitializeScene);
    NEW_NERVE(GameSystemSceneControllerInvalidateSystemWipe, GameSystemSceneController, InvalidateSystemWipe);
    NEW_NERVE(GameSystemSceneControllerWaitDrawDoneScene, GameSystemSceneController, WaitDrawDoneScene);
    NEW_NERVE(GameSystemSceneControllerDestroyScene, GameSystemSceneController, DestroyScene);
    NEW_NERVE(GameSystemSceneControllerReadyToStartScene, GameSystemSceneController, ReadyToStartScene);
    NEW_NERVE(GameSystemSceneControllerWaitDrawDoneSceneForDestroy, GameSystemSceneController, WaitDrawDoneScene);
    NEW_NERVE(GameSystemSceneControllerDestroySceneForDestroy, GameSystemSceneController, DestroyScene);
    NEW_NERVE(GameSystemSceneControllerDestroyed, GameSystemSceneController, Destroyed);
};  // namespace NrvGameSystemSceneController

SceneControlInfo::SceneControlInfo() : mStartIdInfo() {
    mScene[0] = '\0';
    mStage[0] = '\0';
    mScenarioNo = 1;
    mSelectedScenarioNo = 1;
    mStartIdInfo = new JMapIdInfo(MR::getInitializeStartIdInfo());
}

void SceneControlInfo::setScene(const char* pSceneName) {
    snprintf(mScene, sizeof(mScene), "%s", pSceneName);
}

void SceneControlInfo::setStage(const char* pStageName) {
    snprintf(mStage, sizeof(mStage), "%s", pStageName);
}

void SceneControlInfo::setStartIdInfo(const JMapIdInfo& rInfo) {
    *mStartIdInfo = rInfo;
}

GameSystemSceneController::GameSystemSceneController()
    : mSpine(), mNextNerve(), mIsResetProcessing(), mScenarioParser(), mObjHolder(), mScene(), mSceneInitializeState(), mIntermissionScene(),
      mPlayTimerScene(), mScenarioSelectScene() {
    mObjHolder = new NameObjHolder(0x1300);
    mSpine = new Spine(this, GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNotInitialized));
    mIntermissionScene = static_cast< IntermissionScene* >(MR::createScene("Intermission"));
    mPlayTimerScene = new PlayTimerScene();
    mScenarioSelectScene = new ScenarioSelectScene();
}

void GameSystemSceneController::initAfterStationedResourceLoaded() {
    mScenarioParser = new ScenarioDataParser("\x83\x56\x83\x69\x83\x8a\x83\x49\x83\x66\x81\x5b\x83\x5e\x89\xf0\x90\xcd");
    mScenarioParser->initWithoutIter();

    mPlayTimerScene->init();
    mScenarioSelectScene->init();
}

void GameSystemSceneController::requestChangeScene() {
    if (isExistRequest()) {
        return;
    }

    if (mIsResetProcessing) {
        return;
    }

    mSceneInitializeState = SceneInitializeState_NotInit;

    requestChangeNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene));
}

void GameSystemSceneController::checkRequestAndChangeScene() {
    if (mNextNerve != nullptr) {
        mSpine->setNerve(mNextNerve);
        mNextNerve = nullptr;
    }
#ifdef TARGET_PC
    // (jingle, #56: GXV_AUDIO_LOADQ_MS, platform/src/audio/ai_dsp.cpp) a scene is changing: audio may queue deeper. Not while the star
    // select waits for the player with the load suspended (GXV_AUDIO_LOADQ_SELECT, default 1): the menu's sounds would be late. The
    // loads before and after the choice are covered.
    static const bool selectFix = [] { const char* e = getenv("GXV_AUDIO_LOADQ_SELECT"); return !(e && e[0] == '0'); }();
    if (port::SceneLoadDeepQueue(!isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal)),
                                 mScenarioSelectScene->isScenarioSelecting(), mScenarioSelectScene->portIsHoldingForChoice(), selectFix)) {
        port_audio_load_hint();
    }
#endif

#if defined(__vita__)
    static unsigned reported = 0;
    // setNerve leaves step -1 until update enters the requested nerve at step 0.
    const bool trace = mSpine->mStep <= 0 && reported < 8;
    const char* phase = isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNotInitialized)) ? "not-initialized" :
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene)) ? "wait-draw" :
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerChangeWaveBank)) ? "wave-bank" :
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInitializeScene)) ? "initialize" :
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInvalidateSystemWipe)) ? "wipe" :
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerReadyToStartScene)) ? "ready" :
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal)) ? "normal" : "other";
    if (trace) {
        ++reported;
        port_log("native-scene phase=%s begin", phase);
    }
#endif
    mSpine->update();
#if defined(__vita__)
    if (trace) port_log("native-scene phase=%s complete", phase);
#endif
}

void GameSystemSceneController::initializeScene() {
#if defined(__vita__)
    port_log("native-scene initialize-body begin");
#endif
    mSceneInitializeState = SceneInitializeState_Init;

    if (SingletonHolder< HeapMemoryWatcher >::get()->mFileCacheHeap == nullptr || !isSameAtNextSceneAndStage()) {
        SingletonHolder< HeapMemoryWatcher >::get()->createFileCacheHeapOnGameHeap(0x1040400);
    }

    SingletonHolder< HeapMemoryWatcher >::get()->createSceneHeapOnGameHeap();
    SingletonHolder< HeapMemoryWatcher >::get()->setCurrentHeapToSceneHeap();
    updateSceneControlInfo();
#if defined(__vita__)
    port_scene_load_scenario(mCurrSceneControlInfo.mScenarioNo);
    port_scene_load_begin(mCurrSceneControlInfo.mStage);
#endif
    MR::setRandomSeedFromStageName();

    if (mScenarioSelectScene->isActive()) {
        mScenarioSelectScene->validateScenarioSelect();
    }

    MR::resetWPad();

    mScene = MR::createScene(mCurrSceneControlInfo.mScene);
    mScene->initNameObjListExecutor();
    mScene->initSceneObjHolder();
    mScene->init();

    SceneFunction::allocateDrawBufferActorList();
    MR::clearFileLoaderRequestFileInfo(mIsResetProcessing);
    SingletonHolder< HeapMemoryWatcher >::get()->checkRestMemory();
#if defined(__vita__)
    port_scene_load_end();
    port_log("native-scene initialize-body complete");
#endif
}

#ifdef TARGET_PC
extern "C" int port_drawpipe_join(void);  // (GXV_DRAWPIPE=4, dpengine: SceneFunction.cpp)
class LayoutActor;
void portPostGuidanceKeep(LayoutActor* pActor);   // (Game/Screen/StarPointerDirector.cpp)
#endif
void GameSystemSceneController::destroyScene() {
#ifdef TARGET_PC
    // (no draw of the scene may be out on the draw thread when its heaps go: the scene's nerves leave no drawn turn between the
    // request and this, so there is none; the join makes that a fact instead of an argument. Nothing to do when none is out.)
    port_drawpipe_join();
    portPostGuidanceKeep(nullptr);   // pillz32: the file select's Back pill lives in this scene: never drawn by the pointer director once it goes
#endif
    bool stopSound = isStopSound();

    Scene* pScene = mScene;
    mScene = nullptr;
    delete pScene;

    mObjHolder->clearArray();

    if (stopSound) {
        MR::stopAllSound(0);
    }

    GameSystemFunction::resetAllControllerRumble();
    MR::removeResourceAndFileHolderIfIsEqualHeap(MR::getSceneHeapNapa());

    if (tryDestroyFileCacheHeap(false)) {
        SingletonHolder< HeapMemoryWatcher >::get()->destroyGameHeap();
    } else {
        SingletonHolder< HeapMemoryWatcher >::get()->destroySceneHeap();
    }
}

bool GameSystemSceneController::isStopSound() const {
    if (MR::isEqualSceneName("Title")) {
        return false;
    }

    if (MR::isEqualStageName("AstroDome") && MR::isEqualString(mNextSceneControlInfo.mScene, "Game")) {
        return false;
    }

    if (MR::isEqualStageName("AstroGalaxy") && MR::isEqualString(mNextSceneControlInfo.mScene, "Game") &&
        MR::isEqualString(mNextSceneControlInfo.mStage, "AstroDome")) {
        return false;
    }

    if (MR::isEqualStageName("LibraryRoom") && MR::isEqualString(mNextSceneControlInfo.mScene, "Game")) {
        return false;
    }

    if (MR::isEqualStageName("AstroGalaxy") && MR::isEqualString(mNextSceneControlInfo.mScene, "Game") &&
        MR::isEqualString(mNextSceneControlInfo.mStage, "LibraryRoom")) {
        return false;
    }

    if (MR::isEqualStageName("HeavensDoorGalaxy") && MR::isEqualString(mNextSceneControlInfo.mScene, "Game")) {
        return false;
    }

    if (MR::isEqualStageName("AstroGalaxy") && MR::isEqualString(mNextSceneControlInfo.mScene, "Game") &&
        MR::isEqualString(mNextSceneControlInfo.mStage, "HeavensDoorGalaxy")) {
        return false;
    }

    return true;
}

#ifdef TARGET_PC
// MP3: isReadyToStartScene in a session: the renderer's closed-screen warm-up hold (Vita) and the start barrier (MpFlow::holdSceneStart)
// share the closed screen. The decision is MpStartHold::decide (tests/mp/starthold_test.cpp); this gathers its inputs and acts on it.
static bool isReadyToStartSceneInSession(bool ready) {
    static s64 sWarmSinceMs = -1;
    if (!ready) {
        sWarmSinceMs = -1;
        return false;
    }
    bool warm = false;
#if defined(__vita__)
    // (polled on every ready frame, also while the barrier holds the screen: the queue then runs in whole slices)
    warm = port_stage_warm_hold && port_stage_warm_hold();
#endif
    const s64 nowMs = OSTicksToMilliseconds(OSGetTime());
    if (warm && sWarmSinceMs < 0) {
        sWarmSinceMs = nowMs;
    }
    MpStartHold::In in = {true, true, warm, 0, false};
    if (sWarmSinceMs >= 0) {
        const s64 held = nowMs - sWarmSinceMs;
        in.heldMs = held < 0 ? 0 : held > 1000000 ? 1000000 : static_cast< int >(held);
    }
    const MpStartHold::Out plan = MpStartHold::decide(in);
    if (plan.pump) {
        in.barrierHolding = MpFlow::holdSceneStart(plan.sendLoaded);
    }
    return MpStartHold::decide(in).ready;
}
#endif

#ifdef TARGET_PC
// MP3: in a session the warm-up hold and the scene start barrier are handled together (the session is pumped on every frame, LOADED
// goes out when this console is ready to open its screen, the warm-up hold counts for 5 s at most). No session: isReadyToStartScene, c181's code below.
// (merge of 3.0 on c181: a wrapper that GameSequenceFunction asks, so that isReadyToStartScene keeps c181's text, control flow and PGO profile)
bool GameSystemSceneController::isReadyToStartSceneMp() const {
    if (mp_active()) {
        const bool ready = isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerReadyToStartScene)) &&
                           !mScenarioSelectScene->isScenarioSelecting();
        return isReadyToStartSceneInSession(ready);
    }
    return isReadyToStartScene();
}
#endif

bool GameSystemSceneController::isReadyToStartScene() const {
    const bool ready = isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerReadyToStartScene)) &&
                       !mScenarioSelectScene->isScenarioSelecting();
#if defined(__vita__)
    // (GXV_STAGEWARM_HOLD_MS, platform/vgx/src/vgx_backend_gl.cpp) the closed screen opens only after this: the renderer asks to wait
    // while the stage's program queue is not finished (capped), so the first frames of play link nothing
    if (ready && port_stage_warm_hold && port_stage_warm_hold()) return false;
#endif
    return ready;
}

bool GameSystemSceneController::isFirstUpdateSceneNerveNormal() const {
    return isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal)) && mSpine->mStep == 1;
}

void GameSystemSceneController::startScene() {
    mScene->start();
    GameSystemFunction::restartControllerLeaveWatcher();
    requestChangeNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal));
}

void GameSystemSceneController::updateScene() {
    if (mIsResetProcessing) {
        return;
    }

    Scene* pScene = getCurrentSceneForExecute();

    if (pScene != nullptr) {
        pScene->update();
        mPlayTimerScene->update();
        mScenarioSelectScene->update();
    }
}

void GameSystemSceneController::updateSceneDuringResetProcessing() {
    if (mIsResetProcessing) {
        mScenarioSelectScene->update();
    }
}

void GameSystemSceneController::calcAnimScene() {
    Scene* pScene = getCurrentSceneForExecute();

    if (pScene != nullptr) {
        pScene->calcAnim();
        mPlayTimerScene->calcAnim();
        mScenarioSelectScene->calcAnim();
    }
}

void GameSystemSceneController::drawScene() {
    Scene* pScene = getCurrentSceneForExecute();

    if (pScene != nullptr) {
        pScene->draw();
        mPlayTimerScene->draw();
        mScenarioSelectScene->draw();
    }
}

NameObjListExecutor* GameSystemSceneController::getNameObjListExecutor() const {
    return mScene->mListExecutor;
}

SceneObjHolder* GameSystemSceneController::getSceneObjHolder() const {
    return mScene->mSceneObjHolder;
}

bool GameSystemSceneController::isExistSceneObjHolder() const {
    return mScene != nullptr && mScene->mSceneObjHolder != nullptr;
}

s32 GameSystemSceneController::getCurrentScenarioNo() const {
    return mCurrSceneControlInfo.mScenarioNo;
}

s32 GameSystemSceneController::getCurrentSelectedScenarioNo() const {
    return mCurrSceneControlInfo.mSelectedScenarioNo;
}

void GameSystemSceneController::setSceneInitializeState(SceneInitializeState state) {
    mSceneInitializeState = state;
}

bool GameSystemSceneController::isSceneInitializeState(SceneInitializeState state) const {
    return mSceneInitializeState == state;
}

void GameSystemSceneController::startScenarioSelectScene() {
    mScenarioSelectScene->start();
}

void GameSystemSceneController::startScenarioSelectSceneBackground() {
    mScenarioSelectScene->startBackground();
}

void GameSystemSceneController::setCurrentScenarioNo(s32 scenarioNo, s32 selectedScenarioNo) {
    mCurrSceneControlInfo.mScenarioNo = scenarioNo;
    mCurrSceneControlInfo.mSelectedScenarioNo = selectedScenarioNo;
}

void GameSystemSceneController::resetCurrentScenarioNo() {
    mCurrSceneControlInfo.mScenarioNo = -1;
}

bool GameSystemSceneController::isScenarioDecided() const {
    return mCurrSceneControlInfo.mScenarioNo > 0;
}

void GameSystemSceneController::loadScenarioWaveData() {
    ::getAudioSystemWrapper()->loadScenarioWaveData(mCurrSceneControlInfo.mScene, mCurrSceneControlInfo.mStage, mCurrSceneControlInfo.mScenarioNo);
}

bool GameSystemSceneController::isLoadDoneScenarioWaveData() const {
    return ::getAudioSystemWrapper()->isLoadDoneScenarioWaveData();
}

void GameSystemSceneController::exeNotInitialized() {
    if (mSpine->mStep == 0) {
        mIntermissionScene->setCurrentSceneControllerState("[system setup]");
    }
}

void GameSystemSceneController::exeNormal() {
}

void GameSystemSceneController::exeWaitDrawDoneScene() {
    const Nerve* pNerve;

    if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene))) {
        if (mScene != nullptr) {
            pNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyScene);
        } else {
            pNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerChangeWaveBank);
        }
    } else if (mScene != nullptr) {
        pNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroySceneForDestroy);
    } else {
        pNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyed);
    }

    requestChangeNerve(pNerve);
}

#ifdef TARGET_PC
extern "C" void port_view_flush(int drop);
extern "C" void port_hrw_scene_drop(void);  // (crash1114, GameScene.cpp: the fresh player's partial draw never reaches a scene that is going)
extern "C" void port_gx_drawdone_settle(int point);
extern "C" void port_dl_flush_stale(int drop);
extern "C" void port_shapecull_reset(void);  // (GXV_SHAPECULL: DrawBuffer.cpp)
extern "C" void port_live_set_forget(void);  // (GXV_UPD_PREFETCH2 / GXV_UPD_LIVESET: decomp/src/Game/LiveActor/LiveActor.cpp)
// (polish23, GXV_COPY_DROP: platform/src/gx/vgx_galaxy.cpp) the scene heaps about to go: the renderer's EFB-copy textures made into them
extern "C" void port_vgx_scene_heaps_gone(const void* lo0, const void* hi0, const void* lo1, const void* hi1) __attribute__((weak));
extern "C" void port_anim_flush_stale(int drop);
extern "C" void port_anim_memo_drop(void);  // (GXV_ANIM_MEMO: decomp/src/Game/LiveActor/ModelManager.cpp)
extern "C" void port_anim_prof_drop(void);  // (GXV_ANIM_PROF: platform/src/port/perf.cpp)
extern "C" void port_raster_image_drop(void);  // (MarioActorSpecialDraw.cpp: its scene copy of the picture)
extern "C" void port_heap_guard_check(const char* when);  // (GXV_HEAP_GUARD: platform/src/os/os_thread.cpp)
extern "C" unsigned port_jpa_par_drop(int (*dies)(const void* manager));  // (GXV_PAR_PTCL: JPAEmitterManager.cpp)
// (heap23: platform/src/os/os_thread.cpp) the C heap and the blocks outside it once the scene is gone, with the change since the last
// scene destroyed; arms GXV_HEAP_BIG=1
extern "C" void port_heap_scene_destroyed(const char* scene, const char* stage) __attribute__((weak));
extern "C" void port_log_summary(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
namespace {
// (alodfix23) true when p lies in one of the scene heaps about to be destroyed
int PortInSceneHeap(const void* p) {
    const JKRHeap* heaps[2] = {MR::getSceneHeapNapa(), MR::getSceneHeapGDDR3()};
    for (const JKRHeap* h : heaps) {
        if (h != nullptr && p >= h->getStartAddr() && p < h->getEndAddr()) {
            return 1;
        }
    }
    return 0;
}
// How near the scene came to filling its heaps. A scene heap only grows until the scene is gone, so what is free now is the least that was.
void portLogSceneHeaps(const char* scene, const char* stage) {
    JKRHeap* first = MR::getSceneHeapNapa();
    JKRHeap* second = MR::getSceneHeapGDDR3();
    if (first == nullptr || second == nullptr) return;
    port_log_summary("scene-heap: %s %s: %d and %d KiB were left at the least", scene, stage, (int)(first->getTotalFreeSize() / 1024), (int)(second->getTotalFreeSize() / 1024));
}
}  // namespace
#endif

void GameSystemSceneController::exeDestroyScene() {
    if (mSpine->mStep == 0) {
#ifdef TARGET_PC
        portLogSceneHeaps(mCurrSceneControlInfo.mScene, mCurrSceneControlInfo.mStage);
#endif
        mIntermissionScene->setCurrentSceneControllerState("[destroy Scene: %s]", mCurrSceneControlInfo.mScene);
#ifdef TARGET_PC
        // (GXV_DRAWDONE_DEFER: the front end may still be on the scene's last picture, and its draw-sync callbacks reach scene
        // objects (TalkPeekZ: a crash at a stage entry with mode 4 on 3 Nov): it finishes before anything of the scene goes)
        port_gx_drawdone_settle(0);
        portPostGuidanceKeep(nullptr);  // rev32 F2: on the game thread too, before the scene goes (destroyScene's call runs on the async thread)
        if (GameSystemObjHolder* pObjHolder = SingletonHolder< GameSystem >::get()->mObjHolder) {
            if (pObjHolder->mCaptureScreenDirector != nullptr) {
                pObjHolder->mCaptureScreenDirector->portSceneGone();  // (GXV_CAPTURE_FRESH: the screen-capture timing the scene leaves behind)
            }
        }
        port_hrw_scene_drop();  // (crash1114: GXV_HRW's late partial draw follows the update this destroy runs in; it must find no scene, not this one)
        port_anim_flush_stale(1);  // (GXV_ANIM_LOD, GXV_DL_LAZY) the scene's actors and models go with its heap: forget them
        port_dl_flush_stale(1);
        port_shapecull_reset();  // (GXV_SHAPECULL: the boxes of the scene's shapes go with them)
        port_live_set_forget();  // (GXV_UPD_PREFETCH2 / GXV_UPD_LIVESET: the table of the scene's actors goes with them)
        if (port_vgx_scene_heaps_gone) {
            // (polish23: after the settle above the front end has drawn the scene's last picture; the textures of the copies made into
            // the scene heaps are counted - and with GXV_COPY_DROP=1 freed - before the next scene publishes anything)
            const JKRHeap* napa = MR::getSceneHeapNapa();
            const JKRHeap* gddr = MR::getSceneHeapGDDR3();
            port_vgx_scene_heaps_gone(napa ? napa->getStartAddr() : nullptr, napa ? napa->getEndAddr() : nullptr, gddr ? gddr->getStartAddr() : nullptr,
                                      gddr ? gddr->getEndAddr() : nullptr);
        }
        port_view_flush(1);
        port_anim_memo_drop();  // (the scene's models go: their joint copies with them)
        port_anim_prof_drop();
        port_raster_image_drop();  // (its buffer is in the scene's heap)
        port_jpa_par_drop(&PortInSceneHeap);  // (alodfix23: GXV_PAR_PTCL's host storage of the scene's particle manager goes with it)
        port_heap_guard_check("scene destroy");  // (GXV_HEAP_GUARD: port-side storage that would outlive the heap about to go)
#endif
        MR::startFunctionAsyncExecute(MR::Functor(this, &GameSystemSceneController::destroyScene), 17, "\x83\x56\x81\x5b\x83\x93\x94\x6a\x8a\xfc");
    }

    if (MR::tryEndFunctionAsyncExecute("\x83\x56\x81\x5b\x83\x93\x94\x6a\x8a\xfc")) {
#ifdef TARGET_PC
        if (port_heap_scene_destroyed) {
            port_heap_scene_destroyed(mCurrSceneControlInfo.mScene, mCurrSceneControlInfo.mStage);
        }
#endif
        const Nerve* pNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerChangeWaveBank);

        if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroySceneForDestroy))) {
            pNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyed);
        }

        requestChangeNerve(pNerve);
    }
}

void GameSystemSceneController::exeChangeWaveBank() {
    if (mSpine->mStep == 0) {
        mIntermissionScene->setCurrentSceneControllerState("[change Wave Data]");

        bool isPlayerLuigi = GameSystemFunction::isCreatedGameDataHolder() ? MR::isPlayerLuigi() : false;

        ::getAudioSystemWrapper()->loadStageWaveData(mNextSceneControlInfo.mScene, mNextSceneControlInfo.mStage, isPlayerLuigi);
    }

    if (::getAudioSystemWrapper()->isLoadDoneStageWaveData()) {
        requestChangeNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInitializeScene));
    }
}

void GameSystemSceneController::exeInitializeScene() {
    if (mSpine->mStep == 0) {
        mIntermissionScene->setCurrentSceneControllerState("[initialize Scene: %s]", mNextSceneControlInfo.mScene);
        MR::startFunctionAsyncExecute(MR::Functor(this, &GameSystemSceneController::initializeScene), 17, "\x83\x56\x81\x5b\x83\x93\x8f\x89\x8a\xfa\x89\xbb");
    }

    if (MR::tryEndFunctionAsyncExecute("\x83\x56\x81\x5b\x83\x93\x8f\x89\x8a\xfa\x89\xbb")) {
        mSceneInitializeState = SceneInitializeState_End;

        requestChangeNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInvalidateSystemWipe));
    }
#if defined(__vita__)
    else if (mSpine->mStep == 180) {
        port_log("native-scene initialize-pending scheduler snapshot");
        port_debug_dump_threads();
    }
#endif
}

void GameSystemSceneController::exeInvalidateSystemWipe() {
    bool isValidChangeNerve = false;

    if (!GameSystemFunction::isCreatedSystemWipe()) {
        isValidChangeNerve = true;
    } else if (mScenarioSelectScene->isExecForeground() || mScenarioSelectScene->_16) {
        isValidChangeNerve = true;
    } else if (!MR::isSystemWipeActive()) {
        isValidChangeNerve = true;
    }

    if (isValidChangeNerve) {
        requestChangeNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerReadyToStartScene));
    }
}

void GameSystemSceneController::exeDestroyed() {
    if (mSpine->mStep == 0) {
        mIntermissionScene->setCurrentSceneControllerState("[empty scene]");
    }
}

void GameSystemSceneController::exeReadyToStartScene() {
    if (mIsResetProcessing) {
        const Nerve* pNerve = getNextNerveOnResetProcessing();

        if (pNerve != nullptr) {
            requestChangeNerve(pNerve);
        }
    }
}

void GameSystemSceneController::prepareReset() {
    mIsResetProcessing = true;

    mPlayTimerScene->stop();

    bool b = isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInitializeScene)) ||
             isNextNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInitializeScene));

    mScenarioSelectScene->requestReset(b);

    if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal))) {
        const Nerve* nextNerve = getNextNerveOnResetProcessing();

        if (nextNerve != nullptr) {
            requestChangeNerve(nextNerve);
        }
    }
}

bool GameSystemSceneController::isPreparedReset() {
    return isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyed)) && mScenarioSelectScene->isResetEnd();
}

void GameSystemSceneController::restartGameAfterResetting() {
    tryDestroyFileCacheHeap(true);
    SingletonHolder< HeapMemoryWatcher >::get()->destroyGameHeap();

    mIsResetProcessing = false;
}

bool GameSystemSceneController::isExistRequest() const {
    return isNextNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene)) ||
           isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene));
}

#ifdef TARGET_PC
bool GameSystemSceneController::isChangingScene() const {
    return mNextNerve != nullptr || !isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal));
}
#endif

#ifdef TARGET_PC
// flow23 (PETARI_FLOW_LOG, decomp/src/Game/Scene/GameScene.cpp port_flow_beat): the controller's phase for the "flow:" lines (game thread).
extern "C" const char* port_scene_ctrl_phase(void) {
    GameSystem* pSystem = SingletonHolder< GameSystem >::get();
    const GameSystemSceneController* c = pSystem != nullptr ? pSystem->mSceneController : nullptr;
    if (c == nullptr || c->mSpine == nullptr) {
        return "none";
    }
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal))) return "normal";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNotInitialized))) return "not initialized";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene))) return "wait draw";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyScene))) return "destroy";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerChangeWaveBank))) return "wave bank";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInitializeScene))) return "initialize";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInvalidateSystemWipe))) return "wipe";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerReadyToStartScene))) return "ready";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneSceneForDestroy))) return "wait draw (destroy)";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroySceneForDestroy))) return "destroy (reset)";
    if (c->isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyed))) return "destroyed";
    return "?";
}
#endif

bool GameSystemSceneController::isSameAtNextSceneAndStage() const {
    return MR::isEqualString(mCurrSceneControlInfo.mScene, mNextSceneControlInfo.mScene) &&
           MR::isEqualString(mCurrSceneControlInfo.mStage, mNextSceneControlInfo.mStage) &&
           mCurrSceneControlInfo.mScenarioNo == mNextSceneControlInfo.mScenarioNo;
}

void GameSystemSceneController::updateSceneControlInfo() {
    mCurrSceneControlInfo.setScene(mNextSceneControlInfo.mScene);
    mCurrSceneControlInfo.setStage(mNextSceneControlInfo.mStage);
    mCurrSceneControlInfo.mScenarioNo = mNextSceneControlInfo.mScenarioNo;
    mCurrSceneControlInfo.mSelectedScenarioNo = mNextSceneControlInfo.mSelectedScenarioNo;
    mCurrSceneControlInfo.setStartIdInfo(*mNextSceneControlInfo.mStartIdInfo);

    mNextSceneControlInfo.mScene[0] = '\0';
    mNextSceneControlInfo.mStage[0] = '\0';
    mNextSceneControlInfo.mScenarioNo = -1;
    mNextSceneControlInfo.mSelectedScenarioNo = -1;
}

Scene* GameSystemSceneController::getCurrentSceneForExecute() const {
    if (mScene != nullptr) {
        if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal))) {
            return mScene;
        }
    }

    return mIntermissionScene;
}

const Nerve* GameSystemSceneController::getNextNerveOnResetProcessing() const {
    const Nerve* nextNerve = nullptr;

    if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneSceneForDestroy)) ||
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroySceneForDestroy)) ||
        isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyed))) {
    } else if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyScene)) ||
               isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerChangeWaveBank)) ||
               isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNotInitialized))) {
        nextNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerDestroyed);
    } else if (isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneScene)) ||
               isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerNormal)) ||
               isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInitializeScene)) ||
               isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerInvalidateSystemWipe)) ||
               isCurrentNerve(GET_NERVE(GameSystemSceneController, GameSystemSceneControllerReadyToStartScene))) {
        nextNerve = GET_NERVE(GameSystemSceneController, GameSystemSceneControllerWaitDrawDoneSceneForDestroy);
    }

    return nextNerve;
}

bool GameSystemSceneController::tryDestroyFileCacheHeap(bool param1) {
    if (!param1 && SingletonHolder< HeapMemoryWatcher >::get()->mFileCacheHeap != nullptr && isSameAtNextSceneAndStage()) {
        return false;
    }

    MR::removeResourceAndFileHolderIfIsEqualHeap(SingletonHolder< HeapMemoryWatcher >::get()->mFileCacheHeap);

    return true;
}

void GameSystemSceneController::requestChangeNerve(const Nerve* pNerve) {
    const Nerve* pNextNerve;

    if (mIsResetProcessing) {
        pNextNerve = getNextNerveOnResetProcessing();
    } else {
        pNextNerve = nullptr;
    }

    if (pNextNerve == nullptr) {
        pNextNerve = pNerve;
    }

    mNextNerve = pNextNerve;
}

bool GameSystemSceneController::isCurrentNerve(const Nerve* pNerve) const {
    return pNerve == mSpine->getCurrentNerve();
}

bool GameSystemSceneController::isNextNerve(const Nerve* pNerve) const {
    return mNextNerve == pNerve;
}
