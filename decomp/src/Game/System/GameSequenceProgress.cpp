#include "Game/System/GameSequenceProgress.hpp"
#include "Game/LiveActor/Nerve.hpp"
#include "Game/Screen/PlayerMissLeft.hpp"
#include "Game/System/FindingLuigiEventScheduler.hpp"
#include "Game/System/GalaxyCometScheduler.hpp"
#include "Game/System/GalaxyMoveArgument.hpp"
#include "Game/System/GalaxyStatusAccessor.hpp"
#include "Game/System/GameDataFunction.hpp"
#include "Game/System/GameEventFlagTable.hpp"
#include "Game/System/GameSequenceFunction.hpp"
#include "Game/System/GameSystem.hpp"
#include "Game/System/GameSystemFunction.hpp"
#include "Game/System/GameSystemSceneController.hpp"
#include "Game/System/LuigiLeftSupplier.hpp"
#include "Game/System/StarPointerOnOffController.hpp"
#include "Game/System/StorySequenceExecutor.hpp"
#include "Game/Util/EventUtil.hpp"
#include "Game/Util/LayoutUtil.hpp"
#include "Game/Util/NerveUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include "Game/Util/SequenceUtil.hpp"
#include "Game/Util/SingletonHolder.hpp"
#include "Game/Util/SoundUtil.hpp"
#include "Game/Util/StarPointerUtil.hpp"
#include "Game/Util/StringUtil.hpp"
#ifdef TARGET_PC
#include "Game/MP/MpFlow.hpp"  // MP3: galaxy moves follow the host in a multiplayer session
#endif

namespace {
    static const s32 sTimingPlayingTicoSE = 180;
};  // namespace

#ifdef TARGET_PC
// fastboot32 (13 Nov): PETARI_BOOT (GameScene.cpp, end of the file): when the logos end, load a save file as the file select's "Play This
// File" does and ask for a galaxy at once: no title, no file select, no hub. Test-only; unset = one cached test here, nothing else.
#include "Game/System/GameSequenceDirector.hpp"
#include "Game/System/SaveDataHandleSequence.hpp"
#include "Game/System/UserFile.hpp"
#include "Game/Util/MessageUtil.hpp"
extern "C" int port_boot_file(void);     // 0 = off, 1..6 = that save file, -1 = the first file that exists
extern "C" void port_boot_file_found(int file);
extern "C" int port_boot_request(void);  // asks for the galaxy; 0 = nothing asked
extern "C" void port_log_summary(const char* fmt, ...);

// true: a galaxy move was asked for in place of the title (MR::requestChangeSceneAfterBoot).
static bool portBootFromLogo(GameSequenceProgress* pProgress) {
    const int asked = port_boot_file();
    if (asked == 0) {
        return false;
    }
    SaveDataHandleSequence* pSave = SingletonHolder< GameSystem >::get()->mSequenceDirector->mSaveDataHandleSequence;
    UserFile* pFile = pSave != nullptr ? pSave->getCurrentUserFile() : nullptr;
    if (pFile == nullptr || pSave->isActive() || pProgress->mGalaxyCometScheduler == nullptr) {
        port_log_summary("boot: PETARI_BOOT: the save data is not ready at the end of the logos: the normal title");
        return false;
    }
    // What the file select shows for a file: its config and the game data of its last player (in memory, from the save the logo scene
    // read: LogoScene::exeMountGameData). The save has six files (FileSelector.cpp USER_FILE_NUM; "config1".."config6").
    int file = 0;
    char state[8];
    for (int i = 1; i <= 6; i++) {
        pSave->restoreUserFile(pFile, i);
        const bool ok = pFile->isCreated() && !pFile->mIsGameDataCorrupted && !pFile->mIsConfigDataCorrupted;
        state[i - 1] = ok ? 'y' : pFile->isCreated() ? 'x' : '-';
        if (ok && file == 0 && (asked < 0 || asked == i)) {
            file = i;
        }
    }
    state[6] = 0;
    if (file == 0) {
        port_log_summary("boot: PETARI_BOOT: no save file to load (asked: %s%d; files 1-6: %s, y = there, x = damaged, - = empty): the normal title",
                         asked < 0 ? "the first that exists, " : "", asked < 0 ? 0 : asked, state);
        return false;
    }
    pSave->restoreUserFile(pFile, file);  // (the loop left the last file in pFile: this file's last player again)
    port_boot_file_found(file);
    port_log_summary("boot: PETARI_BOOT: save file %d of files 1-6 %s (y = there, x = damaged, - = empty)", file, state);
    // FileSelector::exeDemo ("Play This File"): the load, the player's name, then the move
    const bool isMario = pFile->mIsPlayerMario;
    GameSequenceFunction::startGameDataLoadSequence(file, isMario);
    enum { cNameSize = 11 };  // (UserFile.cpp USER_NAME_SIZE = RFL_NAME_LEN + 1: setUserName copies that many)
    wchar_t name[cNameSize];
    for (u32 i = 0; i < cNameSize; i++) {
        name[i] = 0;
    }
    const char* pNameId = isMario ? "System_FileSelect_Icon000" : "System_FileSelect_Icon001";
    if (MR::isExistGameMessage(pNameId)) {
        MR::copyString(name, MR::getGameMessageDirect(pNameId), cNameSize);
    }
    GameSequenceFunction::reserveUserName(name);
    if (!port_boot_request()) {
        MR::requestChangeStageInGameAfterLoadingGameData();  // (the hub, exactly as the file select goes on)
        return true;
    }
    // what a move "after loading game data" (type 6) does on top of the move just asked for (resetGameDataAfterChangeScene, requestGalaxyMove)
    pProgress->mGalaxyCometScheduler->restoreStateFromGameData();
    pProgress->mLuigiLeftSupplier->syncWithFlags();
    return true;
}
#endif

namespace {
    NEW_NERVE(GameSequenceProgressBooting, GameSequenceProgress, Booting);
    NEW_NERVE(GameSequenceProgressLogo, GameSequenceProgress, Logo);
    NEW_NERVE(GameSequenceProgressWaitGoToFirstScene, GameSequenceProgress, WaitGoToFirstScene);
    NEW_NERVE(GameSequenceProgressNormal, GameSequenceProgress, Normal);
    NEW_NERVE(GameSequenceProgressGalaxyMove, GameSequenceProgress, GalaxyMove);
    NEW_NERVE(GameSequenceProgressResetProcessing, GameSequenceProgress, ResetProcessing);
};  // namespace

GameSequenceProgress::GameSequenceProgress()
    : NerveExecutor("\x83\x56\x81\x5b\x83\x50\x83\x93\x83\x58\x90\x69\x8d\x73"), mStarPointerOnOffController(), mStorySequenceExecutor(), mFindingLuigiEventScheduler(),
      mGalaxyCometScheduler(), mLuigiLeftSupplier(), mPlayerMissLeft(), mMinFrame(), mIsPlayTicoSound(), mIsCancelScenarioSelect(),
      mIsForceWipe(true) {
    initNerve(GET_NERVE_ANON(GameSequenceProgressBooting));

    mStarPointerOnOffController = new StarPointerOnOffController();
    mStorySequenceExecutor = new StorySequenceExecutor();
    mFindingLuigiEventScheduler = new FindingLuigiEventScheduler();
    mLuigiLeftSupplier = new LuigiLeftSupplier();
}

void GameSequenceProgress::initAfterResourceLoaded() {
    mGalaxyCometScheduler = new GalaxyCometScheduler();

    mPlayerMissLeft = new PlayerMissLeft("\x83\x7e\x83\x58\x8e\x9e\x82\xcc\x83\x76\x83\x8c\x83\x43\x83\x84\x81\x5b\x8e\x63\x8b\x40\x95\x5c\x8e\xa6");
    mPlayerMissLeft->initWithoutIter();

    mFindingLuigiEventScheduler->initAfterResourceLoaded();
}

void GameSequenceProgress::update() {
    updateNerve();
    mStarPointerOnOffController->update();
    mStorySequenceExecutor->update();

    if (mGalaxyCometScheduler != nullptr) {
        mGalaxyCometScheduler->update();
    }

    if (!isNerve(GET_NERVE_ANON(GameSequenceProgressResetProcessing)) && GameSystemFunction::isResetProcessing()) {
        setNerve(GET_NERVE_ANON(GameSequenceProgressResetProcessing));
    }

    if (mPlayerMissLeft != nullptr) {
        mPlayerMissLeft->movement();
        mPlayerMissLeft->calcAnim();
    }
}

void GameSequenceProgress::draw() {
    if (mPlayerMissLeft != nullptr) {
        mPlayerMissLeft->draw();
    }
}

void GameSequenceProgress::startScene() {
    mMinFrame = 0;
    mIsPlayTicoSound = false;

    if (MR::isEqualSceneName("Logo")) {
        mStarPointerOnOffController->setStateToBase(this);
    } else if (MR::isEqualSceneName("Title")) {
        mStarPointerOnOffController->setStateToBase(this);
    } else if (MR::isEqualSceneName("ThankYou")) {
        mStarPointerOnOffController->setStateToBase(this);
    } else if (MR::isStageFileSelect()) {
        mStarPointerOnOffController->setStateToBase(this);
    } else {
        mStarPointerOnOffController->setStateToBase(this);
        MR::startStarPointerModeGame(this);
    }

    GameSystemFunction::setPermissionToCheckWiiRemoteConnectAndScreenDimming(isScenePermittedIsUpdateWiiRemoteStatus());
    GameSystemFunction::setAutoSleepTimeWiiRemote(isSceneLongAutoSleepWiiRemote());

    if (MR::isEqualSceneName("Game")) {
        mStorySequenceExecutor->setNerveSceneStart();
        MR::startGlobalTimer();

        if (MR::isStageFileSelect()) {
            MR::forceOpenWipeFade();
        }

        if (mIsForceWipe) {
            MR::forceOpenSystemWipeFade();
        }

        if (!GameDataFunction::isPassedStoryEvent("\x83\x58\x83\x73\x83\x93\x8c\xa0\x97\x98")) {
            MR::setPlayerSwingPermission(false);
        }
    }

    if (mPlayerMissLeft != nullptr) {
        mPlayerMissLeft->kill();
    }
}

void GameSequenceProgress::endScene() {
    if (isNerve(GET_NERVE_ANON(GameSequenceProgressLogo))) {
#ifdef TARGET_PC
        if (!portBootFromLogo(this)) {  // (fastboot32: PETARI_BOOT; unset = the title, as ever)
            MR::requestChangeSceneAfterBoot();
        }
#else
        MR::requestChangeSceneAfterBoot();
#endif

        GameSystemFunction::setResetOperationApplicationReset();

        setNerve(GET_NERVE_ANON(GameSequenceProgressWaitGoToFirstScene));
    } else if (!isNerve(GET_NERVE_ANON(GameSequenceProgressWaitGoToFirstScene))) {
        MR::requestChangeSceneTitle();
    }
}

void GameSequenceProgress::requestChangeScene(const char* pName) {
    updateGameDataBeforeChangeScene();

    GameSystemSceneController* pSceneController = SingletonHolder< GameSystem >::get()->mSceneController;
    pSceneController->mNextSceneControlInfo.setScene(pName);
    pSceneController->requestChangeScene();

    mStarPointerOnOffController->setStateToBase(this);
    mStorySequenceExecutor->forceStop();
}

void GameSequenceProgress::requestGalaxyMove(const GalaxyMoveArgument& rMoveArg) {
#ifdef TARGET_PC
    // MP3: a guest runs only the moves the host commands (its own reload after a miss and the title excepted)
    if (mp_active() && MpFlowHooks::refuseGalaxyMove(rMoveArg)) {
        return;
    }
#endif
    updateGameDataGalaxyVisitedFlag();
    GameSequenceFunction::storeSceneStartGameDataHolder();

    if (rMoveArg.mMoveType == 4) {
        GameSequenceFunction::updateGameDataAndSequenceAfterStageResultSequence();
        mFindingLuigiEventScheduler->updateOnStageResult(GameSequenceFunction::getClearedStageName(), GameSequenceFunction::getClearedPowerStarId());

        countDownGameEventValueFromNewPowerStar();
    }

    mFindingLuigiEventScheduler->update(rMoveArg);

    GalaxyMoveArgument moveArg(rMoveArg);
    mStorySequenceExecutor->moveGalaxy(&moveArg, isNerve(GET_NERVE_ANON(GameSequenceProgressResetProcessing)) || mIsCancelScenarioSelect);
    updateGameDataBeforeChangeScene();
#ifdef TARGET_PC
    // MP3: the destination is final here: the host sends MOVE; a guest running a host command takes the host's destination
    if (mp_active()) {
        MpFlow::onGalaxyMove(&moveArg);
    }
#endif

    mGalaxyCometScheduler->syncWithFlags();

    setMinFrameBeforeStartNextStage(moveArg);

    GameSystemSceneController* pController = SingletonHolder< GameSystem >::get()->mSceneController;
    pController->mNextSceneControlInfo.setScene("Game");
    pController->mNextSceneControlInfo.setStage(moveArg.mStageName);
    pController->mNextSceneControlInfo.mScenarioNo = moveArg.mScenarioNo;
    pController->mNextSceneControlInfo.mSelectedScenarioNo = moveArg._C;
    pController->mNextSceneControlInfo.setStartIdInfo(moveArg.mIDInfo);
    pController->requestChangeScene();

    resetGameDataAfterChangeScene(moveArg);

    switch (moveArg.mMoveType) {
    case 2:
        SingletonHolder< GameSystem >::get()->mSceneController->startScenarioSelectScene();
        MR::setStarPointerModeBase();

        break;
    case 7:
        SingletonHolder< GameSystem >::get()->mSceneController->startScenarioSelectSceneBackground();
        mStarPointerOnOffController->setStateToTitle(this);
        break;
    case 5:
        if (mPlayerMissLeft != nullptr && !isCometStar(moveArg)) {
            mPlayerMissLeft->appear();
        }
    case 0:
    case 1:
    case 3:
    case 4:
    case 6:
        SingletonHolder< GameSystem >::get()->mSceneController->startScenarioSelectSceneBackground();
        mStarPointerOnOffController->setStateToBase(this);

        if (moveArg.mMoveType == 6) {
            mLuigiLeftSupplier->syncWithFlags();
        }

        break;
    }

    mIsForceWipe = true;

    if (moveArg.mMoveType == 2 || MR::isEqualString(moveArg.mStageName, "EpilogueDemoStage")) {
        mIsForceWipe = false;
    }

    setNerve(GET_NERVE_ANON(GameSequenceProgressGalaxyMove));
}

void GameSequenceProgress::requestCancelScenarioSelect() {
    mIsCancelScenarioSelect = true;
}

GalaxyCometScheduler* GameSequenceProgress::getGalaxyCometScheduler() {
    return mGalaxyCometScheduler;
}

void GameSequenceProgress::exeBooting() {
    if (MR::isFirstStep(this)) {
    }

    if (GameSequenceFunction::isReadyToStartScene()) {
        setNerve(GET_NERVE_ANON(GameSequenceProgressLogo));
    }
}

void GameSequenceProgress::exeLogo() {
    if (MR::isFirstStep(this)) {
        startScene();
        GameSequenceFunction::startScene();

        GameSystemFunction::tryToLoadSystemArchive();
    }
}

void GameSequenceProgress::exeWaitGoToFirstScene() {
    if (GameSequenceFunction::isReadyToStartScene()) {
        setNerve(GET_NERVE_ANON(GameSequenceProgressNormal));
    }
}

void GameSequenceProgress::exeNormal() {
    if (MR::isFirstStep(this)) {
        if (mIsCancelScenarioSelect) {
            requestGalaxyMove(GalaxyMoveArgument(3, nullptr, 1, nullptr));
            mIsCancelScenarioSelect = false;
        } else {
            startScene();
            GameSequenceFunction::startScene();
        }
    } else if (GameSequenceFunction::isReadyToStartScene()) {
        setNerve(GET_NERVE_ANON(GameSequenceProgressNormal));
    }
}

void GameSequenceProgress::exeGalaxyMove() {
    if (mIsPlayTicoSound) {
        if (MR::isStep(this, ::sTimingPlayingTicoSE)) {
            MR::startSystemSE("SE_SY_TICO_WAKE_PLAYER");
        }
    }

    if (MR::isGreaterStep(this, mMinFrame) && GameSequenceFunction::isReadyToStartScene() && MR::isDead(mPlayerMissLeft)) {
        setNerve(GET_NERVE_ANON(GameSequenceProgressNormal));
    }
}

void GameSequenceProgress::exeResetProcessing() {
    if (MR::isFirstStep(this)) {
        mIsCancelScenarioSelect = false;
        mMinFrame = 0;
        mIsPlayTicoSound = false;

        mStorySequenceExecutor->forceStop();

        if (mPlayerMissLeft != nullptr) {
            mPlayerMissLeft->kill();
        }

        mFindingLuigiEventScheduler->clearLostAndFoundCount();
    }

    if (!GameSystemFunction::isResetProcessing()) {
        MR::requestChangeSceneTitle();
        setNerve(GET_NERVE_ANON(GameSequenceProgressWaitGoToFirstScene));
    }
}

bool GameSequenceProgress::isScenePermittedIsUpdateWiiRemoteStatus() {
    return !MR::isEqualSceneName("Logo");
}

bool GameSequenceProgress::isSceneLongAutoSleepWiiRemote() {
    if (MR::isEqualSceneName("Game") && MR::isEqualStageName("EpilogueDemoStage")) {
        return true;
    }

    return false;
}

bool GameSequenceProgress::isCometStar(GalaxyMoveArgument moveArg) {
    GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(moveArg.mStageName);
    return accessor.isCometStar(moveArg.mScenarioNo);
}

void GameSequenceProgress::updateGameDataBeforeChangeScene() {
    if (GameSequenceFunction::hasStageResultSequence() && GameSequenceFunction::isPowerStarAtResultSequence("KoopaBattleVs3Galaxy", 1)) {
        GameSequenceFunction::reflectStageResultSequenceCoin();

        MR::addStockedStarPiece(GameSequenceFunction::getClearedStarPieceNum());

        GameSequenceFunction::resetStageResultSequenceParam();
    }
}

void GameSequenceProgress::resetGameDataAfterChangeScene(const GalaxyMoveArgument& rMoveArg) {
    s32 starPieceNum = GameDataFunction::getStarPieceNum();
    s32 last1upStarPieceNum = GameDataFunction::getLast1upStarPieceNum();

    switch (rMoveArg.mMoveType) {
    case 6:
        mGalaxyCometScheduler->restoreStateFromGameData();

    case 0:
    case 1:
    case 2:
    case 3:
    case 7:
        GameDataFunction::resetGameDataGoToGalaxyFirst();

        break;
    case 5:
        GameDataFunction::resetGameDataGoToGalaxyRetry();

        break;
    }

    if (rMoveArg.isEqualStageScenario("HeavensDoorGalaxy", 1) && mStorySequenceExecutor->isEqualStageScenarioBefore("PeachCastleGardenGalaxy", 1) &&
        rMoveArg.mMoveType == 0) {
        GameDataFunction::addStarPiece(starPieceNum);
        GameDataFunction::setLast1upStarPieceNum(last1upStarPieceNum);
    }
}

void GameSequenceProgress::updateGameDataGalaxyVisitedFlag() {
    if (MR::isEqualSceneName("Game") && !mIsCancelScenarioSelect && !isNerve(GET_NERVE_ANON(GameSequenceProgressResetProcessing))) {
        const char* pStageName = MR::getCurrentStageName();
        s32 scenarioNo = MR::getCurrentScenarioNo();
        GameDataFunction::onGalaxyScenarioFlagAlreadyVisited(pStageName, scenarioNo);
    }
}

void GameSequenceProgress::setMinFrameBeforeStartNextStage(const GalaxyMoveArgument& rMoveArg) {
    if (MR::isEqualSceneName("Game") && MR::isEqualStageName("PeachCastleGardenGalaxy") &&
        MR::isEqualString(rMoveArg.mStageName, "HeavensDoorGalaxy") && rMoveArg.mScenarioNo == 1) {
        mMinFrame = 300;
        mIsPlayTicoSound = true;
    }
}

bool GameSequenceProgress::isLuigiLeftSupply() {
    return mLuigiLeftSupplier->_0;
}

void GameSequenceProgress::offLuigiLeftSupply() {
    mLuigiLeftSupplier->_0 = false;
}

void GameSequenceProgress::countDownGameEventValueFromNewPowerStar() {
    if (!GameSequenceFunction::hasStageResultSequence()) {
        return;
    }

    if (GameSequenceFunction::hasPowerStarYetAtResultSequence()) {
        return;
    }

    for (GameEventFlagIter iter = GameEventFlagTable::getBeginIter(); !iter.isEnd(); iter.goNext()) {
        GameEventFlagAccessor accessor(iter.getFlag());

        if (!accessor.isTypeEventValueIsZero()) {
            continue;
        }

        if (GameDataFunction::canOnGameEventFlag(accessor.getName())) {
            continue;
        }

        if (!GameDataFunction::isOnGameEventFlag(accessor.getRequirement())) {
            continue;
        }

        if (GameDataFunction::isOnJustGameEventFlag(accessor.getRequirement())) {
            continue;
        }

        u32 eventValue = GameDataFunction::getGameEventValue(accessor.getEventValueName());
        GameDataFunction::setGameEventValue(accessor.getEventValueName(), eventValue - 1);
    }
}
