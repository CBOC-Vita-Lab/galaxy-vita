#include "Game/Map/RaceManager.hpp"
#include "Game/NPC/EventDirector.hpp"
#include "Game/Scene/SceneObjHolder.hpp"
#include "Game/Scene/ScenePlayingResult.hpp"
#include "Game/Screen/InformationObserver.hpp"
#include "Game/System/GalaxyStatusAccessor.hpp"
#include "Game/System/GameDataConst.hpp"
#include "Game/System/GameDataFunction.hpp"

#include "Game/System/GameDataGalaxyStorage.hpp"
#include "Game/System/GameEventFlag.hpp"
#include "Game/System/GameEventFlagTable.hpp"
#include "Game/System/GameSequenceFunction.hpp"
#include "Game/Util/EventUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include "Game/Util/StringUtil.hpp"
#include <cstdio>
#ifdef TARGET_PC
#include "Game/MP/MpFlow.hpp"  // MP3: no game over in a multiplayer session
#include "Game/MP/MpStarBits.hpp"  // MP3 costar: the team Star Bit count
#endif

void EventUtil_FORCE_MATCH_STRINGS() {
    MR::isEqualString("\x83\x6e\x83\x60\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x83\x6e\x83\x60\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x83\x65\x83\x8c\x83\x54\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x83\x65\x83\x8c\x83\x54\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x83\x7a\x83\x62\x83\x70\x81\x5b\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x83\x7a\x83\x62\x83\x70\x81\x5b\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x83\x74\x83\x40\x83\x43\x83\x41\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x83\x74\x83\x40\x83\x43\x83\x41\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x83\x41\x83\x43\x83\x58\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x83\x41\x83\x43\x83\x58\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x83\x74\x83\x89\x83\x43\x83\x93\x83\x4f\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x83\x74\x83\x89\x83\x43\x83\x93\x83\x4f\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x96\xb3\x93\x47\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67", "\x96\xb3\x93\x47\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    MR::isEqualString("\x83\x89\x83\x43\x83\x74\x83\x41\x83\x62\x83\x76\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0", "\x83\x89\x83\x43\x83\x74\x83\x41\x83\x62\x83\x76\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0");
    MR::isEqualString("\x82\x50\x82\x74\x82\x6f\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0", "\x82\x50\x82\x74\x82\x6f\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0");
    MR::isEqualString("\x83\x4e\x83\x62\x83\x70\x8f\x50\x97\x88\x8c\xe3", "\x83\x4e\x83\x62\x83\x70\x8f\x50\x97\x88\x8c\xe3");
    MR::isEqualString("\x83\x73\x81\x5b\x83\x60\x8f\xe9\x95\x82\x8f\xe3\x8c\xe3", "\x83\x73\x81\x5b\x83\x60\x8f\xe9\x95\x82\x8f\xe3\x8c\xe3");
    MR::isEqualString("\x83\x60\x83\x52\x83\x4b\x83\x43\x83\x68\x83\x66\x83\x82\x8f\x49\x97\xb9", "\x83\x60\x83\x52\x83\x4b\x83\x43\x83\x68\x83\x66\x83\x82\x8f\x49\x97\xb9");
    MR::isEqualString("\x83\x58\x83\x73\x83\x93\x8c\xa0\x97\x98", "\x83\x58\x83\x73\x83\x93\x8c\xa0\x97\x98");
    MR::isEqualString("\x93\x56\x8b\x85\x8b\x56\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b", "\x93\x56\x8b\x85\x8b\x56\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    MR::isEqualString("\x83\x4d\x83\x83\x83\x89\x83\x4e\x83\x56\x81\x5b\x88\xda\x93\xae\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b", "\x83\x4d\x83\x83\x83\x89\x83\x4e\x83\x56\x81\x5b\x88\xda\x93\xae\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    MR::isEqualString("\x83\x58\x83\x5e\x81\x5b\x83\x73\x81\x5b\x83\x58\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b", "\x83\x58\x83\x5e\x81\x5b\x83\x73\x81\x5b\x83\x58\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    MR::isEqualString("\x83\x54\x81\x5b\x83\x74\x83\x42\x83\x93\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b", "\x83\x54\x81\x5b\x83\x74\x83\x42\x83\x93\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b");
    MR::isEqualString("\x83\x5e\x83\x7d\x83\x52\x83\x8d\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b", "\x83\x5e\x83\x7d\x83\x52\x83\x8d\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b");
    MR::isEqualString("RosettaTalkAboutTico", "RosettaTalkAboutTico");
    MR::isEqualString("SpecialStarGrand7", "SpecialStarGrand7");
    MR::isEqualString("ViewCompleteEnding", "ViewCompleteEnding");
    MR::isEqualString("\x83\x6f\x83\x67\x83\x89\x81\x5b\x8f\xee\x95\xf1\x82\x60", "\x83\x6f\x83\x67\x83\x89\x81\x5b\x8f\xee\x95\xf1\x82\x60");
    MR::isEqualString("SpecialStarGreenAll", "SpecialStarGreenAll");
    MR::isEqualString("SpecialStarRed1", "SpecialStarRed1");
    MR::isEqualString("ViewNormalEnding", "ViewNormalEnding");
    MR::isEqualString("KoopaBattleVs3Galaxy", "KoopaBattleVs3Galaxy");
    MR::isEqualString("EventCometStarter", "EventCometStarter");
    MR::isEqualString("SpecialStarFindingLuigi3", "SpecialStarFindingLuigi3");
    MR::isEqualString("SpecialStarLuigiRescued", "SpecialStarLuigiRescued");
    MR::isEqualString("EventKinopioExplorerOrganize", "EventKinopioExplorerOrganize");
    MR::isEqualString("EventKinopioExplorerRescued", "EventKinopioExplorerRescued");
    MR::isEqualString("SpecialStarGrand5", "SpecialStarGrand5");
    MR::isEqualString("WarpPodSaveBits", "WarpPodSaveBits");
    MR::isEqualString("TicoGalaxyAlreadyTalk", "TicoGalaxyAlreadyTalk");
    MR::isEqualString("AstroDome", "AstroDome");
    MR::isEqualString("SpecialStarGrand%1d", "SpecialStarGrand%1d");
    MR::isEqualString("Dark", "Dark");
    MR::isEqualString("Ghost", "Ghost");
    MR::isEqualString("Quick", "Quick");
    MR::isEqualString("Purple", "Purple");
    MR::isEqualString("Black", "Black");
    MR::isEqualString("PowerStarComplete", "PowerStarComplete");
    MR::isEqualString("StarPieceCounterStop", "StarPieceCounterStop");
    MR::isEqualString("LuigiTalkAfterRescued", "LuigiTalkAfterRescued");
    MR::isEqualString("EggStarGalaxy", "EggStarGalaxy");
    MR::isEqualString("MessageAlreadyRead", "MessageAlreadyRead");
    MR::isEqualString("MsgLedPattern", "MsgLedPattern");
}

namespace {
    ScenePlayingResult* getScenePlayingResult() {
        return MR::getSceneObj< ScenePlayingResult >(SceneObj_ScenePlayingResult);
    }
};  // namespace

namespace MR {
    s32 getPlayerLeft() {
#ifdef TARGET_PC
        // MP3: lives never read below 1 in a multiplayer session (no game over: it would reset the session to the title)
        if (mp_active() && MpFlow::blockGameOver()) {
            const s32 left = GameDataFunction::getPlayerLeft();
            return left < 1 ? 1 : left;
        }
#endif
        return GameDataFunction::getPlayerLeft();
    }

    void incPlayerLeft() {
        GameDataFunction::addPlayerLeft(1);
    }

    void decPlayerLeft() {
#ifdef TARGET_PC
        // MP3: Play Together loses no lives (a fallen player restarts from the checkpoint)
        if (mp_active() && MpFlowHooks::keepLives()) {
            return;
        }
#endif
        GameDataFunction::addPlayerLeft(-1);
        GameDataFunction::addMissPoint(1);
        GameDataFunction::incPlayerMissNum();
    }

    bool isPlayerLeftSupply() {
        return GameDataFunction::isPlayerLeftSupply();
    }

    bool isLuigiLeftSupply() {
        return GameDataFunction::isLuigiLeftSupply();
    }

    void incPlayerGameOverNum() {
        GameDataFunction::addMissPoint(3);
        GameDataFunction::incPlayerMissNum();
    }

    bool isPlayerLeftSupplyByMissAndGameOver() {
        return GameDataFunction::isPointCollectForLetter();
    }

    bool isAnyPlayerLeftSupply() {
        return isPlayerLeftSupply() || isPlayerLeftSupplyByMissAndGameOver() || isLuigiLeftSupply();
    }

    void offAllPlayerLeftSupply() {
        if (GameDataFunction::isPlayerLeftSupply()) {
            GameDataFunction::offPlayerLeftSupply();
        }

        if (GameDataFunction::isPointCollectForLetter()) {
            GameDataFunction::resetMissPoint();
        }

        if (GameDataFunction::isLuigiLeftSupply()) {
            GameDataFunction::offLuigiLeftSupply();
        }
    }

    s32 getStarPieceNum() {
        if (MR::isStageAstroLocation()) {
            return GameDataFunction::getStockedStarPieceNum();
        }

        return ::getScenePlayingResult()->getStarPieceNum();
    }

    void addStarPiece(int num) {
        // MP3 costar: Play Together shares one Star Bit count (tells the team; true = a swept bit's arrival, not counted again)
        if (mp_active() && MpStarBits::onAdd(num)) {
            return;
        }

        if (MR::isStageAstroLocation()) {
            GameDataFunction::addStockedStarPiece(num);
        } else {
            ::getScenePlayingResult()->incStarPiece(num);
        }
    }

    s32 getStockedStarPieceNum() {
        return GameDataFunction::getStockedStarPieceNum();
    }

    void addStockedStarPiece(int num) {
        if (mp_active()) {
            MpStarBits::onStockedAdd(num);
        }
        GameDataFunction::addStockedStarPiece(num);
    }

    bool isPlayerLuigi() {
        return !GameDataFunction::isDataMario();
    }

    void explainEnableToSpin(LiveActor* pActor) {
        InformationObserverFunction::explainSpin(pActor);
    }

    void onGameEventFlagBeeMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x6e\x83\x60\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagTeresaMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x65\x83\x8c\x83\x54\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagHopperMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x7a\x83\x62\x83\x70\x81\x5b\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagFireMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x74\x83\x40\x83\x43\x83\x41\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagIceMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x41\x83\x43\x83\x58\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagFlyingMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x74\x83\x89\x83\x43\x83\x93\x83\x4f\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagInvincibleMarioAtFirst() {
        GameDataFunction::onGameEventFlag("\x96\xb3\x93\x47\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    void onGameEventFlagLifeUpAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x89\x83\x43\x83\x74\x83\x41\x83\x62\x83\x76\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0");
    }

    void onGameEventFlagOneUpAtFirst() {
        GameDataFunction::onGameEventFlag("\x82\x50\x82\x74\x82\x6f\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0");
    }

    bool isOnGameEventFlagPlayMoviePrologueA() {
        return GameDataFunction::isPassedStoryEvent("\x83\x4e\x83\x62\x83\x70\x8f\x50\x97\x88\x8c\xe3");
    }

    bool isOnGameEventFlagEndTicoGuideDemo() {
        return GameDataFunction::isPassedStoryEvent("\x83\x60\x83\x52\x83\x4b\x83\x43\x83\x68\x83\x66\x83\x82\x8f\x49\x97\xb9");
    }

    bool isOnGameEventFlagEndButlerDomeLecture() {
        return GameDataFunction::isPassedStoryEvent("\x93\x56\x8b\x85\x8b\x56\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    }

    bool isOnGameEventFlagEndButlerGalaxyMoveLecture() {
        return GameDataFunction::isPassedStoryEvent("\x83\x4d\x83\x83\x83\x89\x83\x4e\x83\x56\x81\x5b\x88\xda\x93\xae\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    }

    bool isOnGameEventFlagEndButlerStarPieceLecture() {
        return GameDataFunction::isPassedStoryEvent("\x83\x58\x83\x5e\x81\x5b\x83\x73\x81\x5b\x83\x58\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    }

    bool isOnGameEventFlagBeeMarioAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x6e\x83\x60\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    bool isOnGameEventFlagTeresaMarioAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x65\x83\x8c\x83\x54\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    bool isOnGameEventFlagHopperMarioAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x7a\x83\x62\x83\x70\x81\x5b\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    bool isOnGameEventFlagFireMarioAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x74\x83\x40\x83\x43\x83\x41\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    bool isOnGameEventFlagIceMarioAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x41\x83\x43\x83\x58\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    bool isOnGameEventFlagFlyingMarioAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x74\x83\x89\x83\x43\x83\x93\x83\x4f\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67");
    }

    bool isOnGameEventFlagSurfingTutorialAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x54\x81\x5b\x83\x74\x83\x42\x83\x93\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b");
    }

    bool isOnGameEventFlagTamakoroTutorialAtFirst() {
        return GameDataFunction::isOnGameEventFlag("\x83\x5e\x83\x7d\x83\x52\x83\x8d\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b");
    }

    bool isOnGameEventFlagViewCompleteEnding() {
        return GameDataFunction::isOnGameEventFlag("ViewCompleteEnding");
    }

    bool isOnGameEventFlagViewCompleteEndingMarioAndLuigi() {
        return GameDataFunction::isOnCompleteEndingMarioAndLuigi();
    }

    bool isOnGameEventFlagOffAstroDomeGuidance() {
        return GameDataFunction::hasGrandStar(2);
    }

    bool isOnGameEventFlagChildsRoom() {
        return MR::calcOpenedAstroDomeNum() >= 6;
    }

    bool isOnGameEventFlagLibraryRoom() {
        return GameDataFunction::getPictureBookChapterCanRead() > 0;
    }

    bool isOnGameEventFlagRosettaTalkAboutTicoInTower() {
        return GameDataFunction::isOnGameEventFlag("RosettaTalkAboutTico");
    }

    bool isRosettaTalkTorchProgress() {
        return GameDataFunction::hasGrandStar(6);
    }

    bool isRosettaTalkCountDownStart() {
        return GameDataFunction::hasGrandStar(5);
    }

    bool isRosettaTalkAstroDomeRecover() {
        return GameDataFunction::hasGrandStar(4);
    }

    bool isRosettaTalkKoopa() {
        return GameDataFunction::hasGrandStar(3);
    }

    bool isRosettaTalkTorchLecture() {
        return GameDataFunction::hasGrandStar(2);
    }

    bool isKinopioExplorerCompleteTrickComet() {
        return false;
    }

    bool isKinopioExplorerTalkGoFinalBattle() {
        return GameDataFunction::canOnGameEventFlag("KoopaBattleVs3Galaxy");
    }

    bool isKinopioExplorerTalkGetGrandStar6() {
        return GameDataFunction::hasGrandStar(6);
    }

    bool isKinopioExplorerTalkGetGrandStar5() {
        return GameDataFunction::hasGrandStar(5);
    }

    bool isKinopioExplorerTalkGetGrandStar4() {
        return GameDataFunction::hasGrandStar(4);
    }

    bool isKinopioExplorerTalkGetGrandStar3() {
        return GameDataFunction::hasGrandStar(3);
    }

    bool isKinopioExplorerTrickComet() {
        return GameDataFunction::isOnGameEventFlag("EventCometStarter");
    }

    bool isKinopioExplorerTalkGetGrandStar2() {
        return GameDataFunction::hasGrandStar(2);
    }

    bool isUFOKinokoBeforeConstruction() {
        return !GameDataFunction::isOnGameEventFlag("EventKinopioExplorerRescued");
    }

    bool isUFOKinokoUnderConstruction() {
        return !GameDataFunction::isOnGameEventFlag("EventKinopioExplorerOrganize");
    }

    bool isButlerMapAppear() {
        return GameDataFunction::hasGrandStar(2);
    }

    s32 setupAlreadyDoneFlag(const char* pParam1, const JMapInfoIter& rIter, u32* pParam3) {
        return GameDataFunction::setupAlreadyDoneFlag(pParam1, rIter, pParam3);
    }

    void updateAlreadyDoneFlag(int param1, u32 param2) {
        GameDataFunction::updateAlreadyDoneFlag(param1, param2);
    }

    bool isOnGameEventFlagGalaxyOpen(const char* pKey) {
        return GameDataFunction::isOnGameEventFlag(pKey);
    }

    bool isAlreadyVisitedCurrentStageAndScenario() {
        return GameDataFunction::isOnGalaxyScenarioFlagAlreadyVisited(MR::getCurrentStageName(), MR::getCurrentScenarioNo());
    }

    bool isAlreadyVisitedStage(const char* pGalaxyName) {
        GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(pGalaxyName);

        for (s32 i = 1; i <= accessor.getScenarioNum(); i++) {
            if (GameDataFunction::isOnGalaxyScenarioFlagAlreadyVisited(pGalaxyName, i)) {
                return true;
            }
        }

        return false;
    }

    bool canOpenGalaxy(const char* pGalaxyName) {
        return GameDataFunction::canOnGameEventFlag(pGalaxyName);
    }

    bool isAppearGalaxy(const char* pGalaxyName) {
        return GameDataFunction::isAppearGalaxy(pGalaxyName);
    }

    bool isGalaxyAppearGreenDriver(const char* pGalaxyName) {
        return GameDataConst::isGalaxyAppearGreenDriver(pGalaxyName);
    }

    void onGameEventFlagGalaxyOpen(const char* pKey) {
        GameDataFunction::onGameEventFlag(pKey);
    }

    bool hasPowerStarInCurrentStage(s32 starId) {
        return MR::makeCurrentGalaxyStatusAccessor().hasPowerStar(starId);
    }

    bool isPowerStarGreenInCurrentStage(s32 starId) {
        return GameDataConst::isPowerStarGreen(MR::getCurrentStageName(), starId);
    }

    bool isPowerStarRedInCurrentStage(s32 starId) {
        return GameDataConst::isPowerStarRed(MR::getCurrentStageName(), starId);
    }

    bool isGrandStarInCurrentStage(s32 starId) {
        return GameDataConst::isGrandStar(MR::getCurrentStageName(), starId);
    }

    bool hasPowerStarInCurrentStageWithDeclarer(const char* pParam1, s32 param2) {
        return MR::isSuccessEventPowerStar(pParam1, param2);
    }

    bool isPowerStarGreenInCurrentStageWithDeclarer(const char* pParam1, s32 param2) {
        return MR::isGreenEventPowerStar(pParam1, param2);
    }

    bool isPowerStarRedInCurrentStageWithDeclarer(const char* pParam1, s32 param2) {
        return MR::isRedEventPowerStar(pParam1, param2);
    }

    bool isGrandStarInCurrentStageWithDeclarer(const char* pParam1, s32 param2) {
        return MR::isGrandEventPowerStar(pParam1, param2);
    }

    bool hasPowerStarAtResultSequence() {
        return GameSequenceFunction::hasPowerStarYetAtResultSequence();
    }

    bool isPowerStarGreenAtResultSequence() {
        return GameSequenceFunction::isPowerStarGreenAtResultSequence();
    }

    bool isPowerStarRedAtResultSequence() {
        return GameSequenceFunction::isPowerStarRedAtResultSequence();
    }

    void sendStageResultSequenceParam(s32 scenarioNo) {
        GameSequenceFunction::sendStageResultSequenceParam(MR::getCurrentStageName(), scenarioNo, MR::getStarPieceNum(), MR::getCoinNum());
    }

    bool isOnGameEventFlagPowerStarSuccess(const char* pGalaxyName, s32 starId) {
        return GameDataFunction::hasPowerStar(pGalaxyName, starId);
    }

    bool hasGrandStar(int grandStarId) {
        return GameDataFunction::hasGrandStar(grandStarId);
    }

    s32 calcOpenedAstroDomeNum() {
        s32 openedAstroDomeNum;

        if (GameSequenceFunction::hasStageResultSequence()) {
            openedAstroDomeNum = GameDataFunction::calcGrandStarNum(GameDataFunction::getSceneStartGameDataHolder());
        } else {
            openedAstroDomeNum = GameDataFunction::calcGrandStarNum(GameDataFunction::getCurrentGameDataHolder());
        }

        if (GameDataFunction::hasGrandStar(7)) {
            openedAstroDomeNum -= 1;
        }

        return openedAstroDomeNum;
    }

    s32 calcCurrentGreenStarNum() {
        return GameDataFunction::calcGreenStarNum(GameDataFunction::getCurrentGameDataHolder());
    }

    s32 getPowerStarNumToOpenGalaxy(const char* pGalaxyName) {
        return GameDataConst::getPowerStarNumToOpenGalaxy(pGalaxyName);
    }

    s32 getPowerStarNumSucceed(const char* pGalaxyName) {
        return MR::makeGalaxyStatusAccessor(pGalaxyName).getPowerStarNumOwned();
    }

    bool isPowerStarGreen(const char* pGalaxyName, s32 starId) {
        return GameDataConst::isPowerStarGreen(pGalaxyName, starId);
    }

    s32 getPictureBookChapterCanRead() {
        return GameDataFunction::getPictureBookChapterCanRead();
    }

    s32 getPictureBookChapterAlreadyRead() {
        return GameDataFunction::getPictureBookChapterAlreadyRead();
    }

    void setPictureBookChapterAlreadyRead(int chapterAlreadyRead) {
        GameDataFunction::setPictureBookChapterAlreadyRead(chapterAlreadyRead);
    }

    void setRaceBestTime(int id, u32 bestTime) {
        const char* pRaceName = RaceManagerFunction::getRaceName(id);

        GameDataFunction::setRaceBestTime(pRaceName, bestTime);
    }

    u32 getRaceBestTime(int id) {
        const char* pRaceName = RaceManagerFunction::getRaceName(id);

        return GameDataFunction::getRaceBestTime(pRaceName);
    }

    u32 getRaceCurrentTime() {
        return RaceManagerFunction::getRaceTime();
    }

    void setWarpPodPathFlag(int bit, bool isOn) {
        GameDataFunction::setGameEventValueForBit("WarpPodSaveBits", bit, isOn);
    }

    s32 registerStorageSpinDriverPathDrawRange(const NameObj* pParam1, const JMapInfoIter& rIter, int param3, f32* pParam4) {
        const char* pStageName = MR::getCurrentStageName();
        int scenarioNo = MR::getCurrentScenarioNo();
        int zoneId = MR::getPlacedZoneId(rIter);

        if (param3 <= 0) {
            return -1;
        }

        return GameDataFunction::registerStorageSpinDriverPathDrawRange(pStageName, scenarioNo, zoneId, param3, pParam4);
    }

    void updateStorageSpinDriverPathDrawRange(int param1, f32 param2) {
        const char* pStageName = MR::getCurrentStageName();
        s32 scenarioNo = MR::getCurrentScenarioNo();

        GameDataFunction::updateStorageSpinDriverPathDrawRange(pStageName, scenarioNo, param1, param2);
    }

    s32 getStarPieceNumGivingToTicoSeed(int index) {
        return GameDataFunction::getStarPieceNumGivingToTicoSeed(index);
    }

    void addStarPieceGivingToTicoSeed(int index, int num) {
        GameDataFunction::addStarPieceGivingToTicoSeed(index, num);
    }

    s32 getStarPieceNumGivingToTicoGalaxy(int index) {
        return GameDataFunction::getStarPieceNumGivingToTicoSeed(index + 8);
    }

    s32 getStarPieceNumMaxGivingToTicoGalaxy(int index) {
        return GameDataFunction::getStarPieceNumMaxGivingToTicoSeed(index + 8);
    }

    void addStarPieceGivingToTicoGalaxy(int index, int num) {
        GameDataFunction::addStarPieceGivingToTicoSeed(index + 8, num);
    }

    void setTicoGalaxyAlreadyTalk(int bit, bool isTalk) {
        GameDataFunction::setGameEventValueForBit("TicoGalaxyAlreadyTalk", bit, isTalk);
    }

    bool isGalaxyAnyCometAppearInCurrentStage() {
        return ((((isGalaxyRedCometAppearInCurrentStage() || isGalaxyDarkCometAppearInCurrentStage()) || isGalaxyGhostCometAppearInCurrentStage()) ||
                 isGalaxyQuickCometAppearInCurrentStage()) ||
                EventFunction::isStartCometEvent("Purple")) ||
               EventFunction::isStartCometEvent("Black");
    }

    void startGalaxyCometEvent() {
        EventFunction::startCometEvent();
    }

    void endGalaxyCometEvent() {
        EventFunction::endCometEvent();
    }

    s32 getGalaxyCometStateIndexInCurrentStage() {
        return GameSequenceFunction::getGalaxyCometState(MR::getCurrentStageName());
    }

    void forceToNextStateGalaxyCometScheduler() {
        GameSequenceFunction::forceToNextStateGalaxyCometScheduler();
    }

    bool isGalaxyCometLandInStage(const char* pParam1) {
        return GameSequenceFunction::isGalaxyCometLand(pParam1);
    }

    s32 getEncounterGalaxyCometPowerStarId(const char* pParam1) {
        return GameSequenceFunction::getEncounterGalaxyCometPowerStarId(pParam1);
    }

    bool isGalaxyPurpleCometLaunch() {
        return MR::isOnGameEventFlagGalaxyOpen("ViewNormalEnding");
    }

    bool canAppearNormalComet(const char* pGalaxyName) {
        GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(pGalaxyName);
        bool isOnComet = GameDataFunction::isOnGameEventFlagNormalComet(pGalaxyName);
        bool hasPowerStar = GameDataFunction::hasPowerStar(pGalaxyName, accessor.getNormalCometScenarioNo());

        return isOnComet && !hasPowerStar;
    }

    bool canAppearCoin100Comet(const char* pGalaxyName) {
        GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(pGalaxyName);
        bool isOnComet = GameDataFunction::isOnGameEventFlagCoin100Comet(pGalaxyName);
        bool hasPowerStar = GameDataFunction::hasPowerStar(pGalaxyName, accessor.getCoin100CometScenarioNo());

        return isOnComet && !hasPowerStar;
    }

    int getEncounterGalaxyCometNameId(const char* pGalaxyName) {
        return MR::getCometNameIdFromString(GameSequenceFunction::getEncounterGalaxyCometName(pGalaxyName));
    }

    int getCometNameIdFromString(const char* pCometName) {
        if (MR::isEqualString(pCometName, "Red")) {
            return 0;
        }

        if (MR::isEqualString(pCometName, "Dark")) {
            return 2;
        }

        if (MR::isEqualString(pCometName, "Ghost")) {
            return 1;
        }

        if (MR::isEqualString(pCometName, "Quick")) {
            return 3;
        }

        if (MR::isEqualString(pCometName, "Purple")) {
            return 4;
        }

        if (MR::isEqualString(pCometName, "Black")) {
            return 4;
        }

        return 0;
    }

    const char* getCometNameFromId(int cometId) {
        switch (cometId) {
        case 0:
            return "Red";
        case 2:
            return "Dark";
        case 1:
            return "Ghost";
        case 3:
            return "Quick";
        case 4:
            return "Purple";
        default:
            return nullptr;
        }
    }

    bool isStarComplete(const char* pGalaxyName) {
        GalaxyStatusAccessor aAccessor = MR::makeGalaxyStatusAccessor(pGalaxyName);
        GalaxyStatusAccessor bAccessor = MR::makeGalaxyStatusAccessor(pGalaxyName);
        s32 powerStarNumOwned = bAccessor.getPowerStarNumOwned();
        s32 powerStarNum = aAccessor.getPowerStarNum();

        return powerStarNumOwned == powerStarNum;
    }

    bool isStarCompleteNormalScenario(const char* pGalaxyName) {
        GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(pGalaxyName);

        for (s32 i = 1; i <= accessor.getNormalScenarioNum(); i++) {
            if (!GameDataFunction::hasPowerStar(pGalaxyName, i)) {
                return false;
            }
        }

        return true;
    }

    s32 getCoinBestScore(const char* pGalaxyName, s32 scenarioNo) {
        GameDataSomeScenarioAccessor accessor = GameDataFunction::makeGalaxyScenarioAccessor(pGalaxyName, scenarioNo);

        return accessor.getMaxCoinNum();
    }

    s32 getCoinBestScore(const char* pGalaxyName) {
        GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(pGalaxyName);
        s32 coinBestScore = 0;

        for (s32 i = 1; i <= accessor.getPowerStarNum(); i++) {
            if (!MR::isPlacedCoin(pGalaxyName, i)) {
                continue;
            }

            s32 coinBestScoreScenario = MR::getCoinBestScore(pGalaxyName, i);

            if (coinBestScore < coinBestScoreScenario) {
                coinBestScore = coinBestScoreScenario;
            }
        }

        return coinBestScore;
    }

    bool isPlacedCoin(const char* pGalaxyName, s32 scenarioNo) {
        GalaxyStatusAccessor accessor = MR::makeGalaxyStatusAccessor(pGalaxyName);
        const char* pCometName = accessor.getCometName(scenarioNo);

        return pCometName == nullptr || !MR::isEqualString(pCometName, "Dark");
    }

    bool isActiveLuigiHideAndSeekEvent() {
        return GameSequenceFunction::isActiveLuigiHideAndSeekEvent();
    }

    bool isEndLuigiHideAndSeekEvent() {
        return GameSequenceFunction::isEndLuigiHideAndSeekEvent();
    }

    bool isLuigiDisappearFromAstroGalaxy() {
        return GameSequenceFunction::isLuigiDisappearFromAstroGalaxy();
    }

    bool isOnGameEventFlagLuigiRescued() {
        return MR::isOnGameEventFlagGalaxyOpen("SpecialStarLuigiRescued");
    }

    void onGameEventFlagTalkedToLuigiAfterRescued() {
        MR::onGameEventFlagGalaxyOpen("LuigiTalkAfterRescued");
    }

    void onGameEventFlagGetLuigiLetter() {
        GameSequenceFunction::onGameEventFlagGetLuigiLetter();
    }

    bool isOnLuigiHiding() {
        s32 scenarioNo = MR::getCurrentSelectedScenarioNo();
        bool v1 = scenarioNo != -1 && GameDataConst::isPowerStarLuigiHas(MR::getCurrentStageName(), scenarioNo);

        if (v1) {
            return true;
        }

        return GameSequenceFunction::isLuigiHidingAnyGalaxy();
    }

    bool isOnLuigiHidingCurrentStage() {
        if (!MR::isOnLuigiHiding()) {
            return false;
        }

        s32 scenarioNo = MR::getCurrentSelectedScenarioNo();
        bool v1 = scenarioNo != -1 && GameDataConst::isPowerStarLuigiHas(MR::getCurrentStageName(), scenarioNo);

        if (v1) {
            return true;
        }

        s32 starId;
        const char* pHidingGalaxyName = nullptr;

        GameSequenceFunction::getLuigiHidingGalaxyNameAndStarId(&pHidingGalaxyName, &starId);

        const char* pGalaxyName = pHidingGalaxyName;
        return MR::isEqualString(pGalaxyName, MR::getCurrentStageName());
    }

    bool isLuigiDisappearFromAstroGalaxyOrHiding() {
        bool result = GameSequenceFunction::isLuigiDisappearFromAstroGalaxy();
        if (!result) {
            result = MR::isOnLuigiHiding();
        }

        return result;
    }

    bool isLuigiLetterArrivalAtMessenger() {
        bool isLuigiDisappearFromAstroGalaxy = GameSequenceFunction::isLuigiDisappearFromAstroGalaxy();

        if (isLuigiDisappearFromAstroGalaxy) {
            return !MR::isOnLuigiHiding();
        } else {
            return isLuigiDisappearFromAstroGalaxy;
        }
    }

    bool isLuigiHidingGalaxyAndScenario(const char* pGalaxyName, s32 scenarioNo) {
        if (!GameDataFunction::isOnGameEventFlag("SpecialStarLuigiRescued")) {
            return false;
        }

        const char* pHidingGalaxyName = nullptr;
        s32 starId;
        GameSequenceFunction::getLuigiHidingGalaxyNameAndStarId(&pHidingGalaxyName, &starId);
        if (pHidingGalaxyName == nullptr) {
            return false;
        }

        return (GameSequenceFunction::isLuigiHidingAnyGalaxy() && isEqualString(pHidingGalaxyName, pGalaxyName) && starId == scenarioNo) ? true :
                                                                                                                                           false;
    }

    bool isPowerStarGetDemoWithLuigiCurrentGalaxy() {
        if (MR::isOnLuigiHidingCurrentStage()) {
            return true;
        }

        return GameDataConst::isGalaxyLuigiArrested(MR::getCurrentStageName(), -1);
    }

    bool isPowerStarGetDemoWithLuigiCurrentGalaxyAndScenario(s32 starId) {
        if (GameSequenceFunction::isLuigiHidingAnyGalaxy()) {
            const char* pGalaxyName = nullptr;
            s32 hidingStarId = -1;
            GameSequenceFunction::getLuigiHidingGalaxyNameAndStarId(&pGalaxyName, &hidingStarId);
            if (isEqualString(getCurrentStageName(), pGalaxyName) && hidingStarId == starId) {
                return true;
            }
        }

        if (GameDataConst::isGalaxyLuigiArrested(getCurrentStageName(), starId)) {
            return true;
        }

        s32 scenarioNo = getCurrentSelectedScenarioNo();
        bool hasStar = scenarioNo != -1 && GameDataConst::isPowerStarLuigiHas(getCurrentStageName(), scenarioNo);
        if (hasStar) {
            return GameDataConst::isPowerStarLuigiHas(getCurrentStageName(), starId);
        }

        return false;
    }

    const char* getLuigiLetterGalaxyName() {
        s32 scenarioNo = getCurrentSelectedScenarioNo();
        bool hasStar = scenarioNo != -1 && GameDataConst::isPowerStarLuigiHas(getCurrentStageName(), scenarioNo);
        if (hasStar) {
            return getCurrentStageName();
        }

        if (GameSequenceFunction::isLuigiDisappearFromAstroGalaxy() || GameSequenceFunction::isLuigiHidingAnyGalaxy()) {
            s32 starId;
            const char* pGalaxyName = nullptr;
            GameSequenceFunction::getLuigiHidingGalaxyNameAndStarId(&pGalaxyName, &starId);
            return pGalaxyName;
        }

        return nullptr;
    }

    const char* getLuigiLetterGalaxyNameForNPC() {
        s32 starId;
        const char* pGalaxyName;

        if (GameSequenceFunction::isLuigiDisappearFromAstroGalaxy() || MR::isOnLuigiHiding()) {
            pGalaxyName = nullptr;

            GameSequenceFunction::getLuigiHidingGalaxyNameAndStarId(&pGalaxyName, &starId);

            return pGalaxyName;
        }

        return nullptr;
    }

    void onMessageAlreadyRead(s8 bit) {
        s32 value = GameDataFunction::getGameEventValue("MessageAlreadyRead");
        s32 mask = 1 << bit;

        GameDataFunction::setGameEventValue("MessageAlreadyRead", value | mask);
    }

    void offMsgLedPattern() {
        GameDataFunction::setGameEventValue("MsgLedPattern", 0);
    }

    bool isMsgLedPattern() {
        return static_cast< u16 >(GameDataFunction::getGameEventValue("MsgLedPattern")) != 0;
    }

    void explainBeeMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x6e\x83\x60\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainBee();
        }
    }

    void explainTeresaMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x65\x83\x8c\x83\x54\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainTeresa();
        }
    }

    void explainHopperMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x7a\x83\x62\x83\x70\x81\x5b\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainHopper();
        }
    }

    void explainFireMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x74\x83\x40\x83\x43\x83\x41\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainFire();
        }
    }

    void explainIceMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x41\x83\x43\x83\x58\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainIce();
        }
    }

    void explainFlyingMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x74\x83\x89\x83\x43\x83\x93\x83\x4f\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainFlying();
        }
    }

    void explainInvincibleMarioIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x96\xb3\x93\x47\x83\x7d\x83\x8a\x83\x49\x8f\x89\x95\xcf\x90\x67")) {
            InformationObserverFunction::explainInvincible();
        }
    }

    void explainLifeUpIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x83\x89\x83\x43\x83\x74\x83\x41\x83\x62\x83\x76\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0")) {
            InformationObserverFunction::explainLifeUp();
        }
    }

    void explainOneUpIfAtFirst() {
        if (!GameDataFunction::isOnGameEventFlag("\x82\x50\x82\x74\x82\x6f\x83\x4c\x83\x6d\x83\x52\x89\xf0\x90\xe0")) {
            InformationObserverFunction::explainOneUp();
        }
    }

    void onGameEventFlagPlayMoviePrologueA() {
        GameDataFunction::followStoryEventByName("\x83\x4e\x83\x62\x83\x70\x8f\x50\x97\x88\x8c\xe3");
    }

    void onGameEventFlagPlayMoviePrologueB() {
        GameDataFunction::followStoryEventByName("\x83\x73\x81\x5b\x83\x60\x8f\xe9\x95\x82\x8f\xe3\x8c\xe3");
    }

    void onGameEventFlagEndTicoGuideDemo() {
        GameDataFunction::followStoryEventByName("\x83\x60\x83\x52\x83\x4b\x83\x43\x83\x68\x83\x66\x83\x82\x8f\x49\x97\xb9");
    }

    void onGameEventFlagEnableToSpinAndStarPointer() {
        GameDataFunction::followStoryEventByName("\x83\x58\x83\x73\x83\x93\x8c\xa0\x97\x98");
        MR::setPlayerSwingPermission(true);
    }

    void onGameEventFlagEndButlerDomeLecture() {
        GameDataFunction::followStoryEventByName("\x93\x56\x8b\x85\x8b\x56\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    }

    void onGameEventFlagEndButlerGalaxyMoveLecture() {
        GameDataFunction::followStoryEventByName("\x83\x4d\x83\x83\x83\x89\x83\x4e\x83\x56\x81\x5b\x88\xda\x93\xae\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    }

    void onGameEventFlagEndButlerStarPieceLecture() {
        GameDataFunction::followStoryEventByName("\x83\x58\x83\x5e\x81\x5b\x83\x73\x81\x5b\x83\x58\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b");
    }

    void onGameEventFlagSurfingTutorialAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x54\x81\x5b\x83\x74\x83\x42\x83\x93\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b");
    }

    void onGameEventFlagTamakoroTutorialAtFirst() {
        GameDataFunction::onGameEventFlag("\x83\x5e\x83\x7d\x83\x52\x83\x8d\x83\x60\x83\x85\x81\x5b\x83\x67\x83\x8a\x83\x41\x83\x8b");
    }

    void onGameEventFlagRosettaTalkAboutTicoInTower() {
        GameDataFunction::onGameEventFlag("RosettaTalkAboutTico");
    }

    void onGameEventFlagViewNormalEnding() {
        GameEventFlagAccessor accessor = GameEventFlagTable::makeAccessor("SpecialStarGrand7");

        GameDataFunction::setGameFlagPowerStarSuccess(accessor.getGalaxyName(), accessor.getStarId(), true);
    }

    void onGameEventFlagViewCompleteEnding() {
        GameDataFunction::onGameEventFlag("ViewCompleteEnding");
        GameDataFunction::onCompleteEndingCurrentPlayer();
    }

    bool isOnGameEventFlagUseAstroDome() {
        return GameDataFunction::isPassedStoryEvent("\x83\x6f\x83\x67\x83\x89\x81\x5b\x8f\xee\x95\xf1\x82\x60");
    }

    bool isOnGameEventFlagGreenDriver() {
        return GameDataFunction::isOnGameEventFlag("SpecialStarGreenAll");
    }

    bool isOnGameEventFlagRedDriver() {
        return GameDataFunction::isOnGameEventFlag("SpecialStarRed1");
    }

    bool isOnGameEventFlagViewNormalEnding() {
        return GameDataFunction::isOnGameEventFlag("ViewNormalEnding");
    }

    bool isRosettaTalkTrickComet() {
        return GameDataFunction::isOnGameEventFlag("EventCometStarter");
    }

    bool isKinopioExplorerStartMessenger() {
        return GameDataFunction::isOnGameEventFlag("SpecialStarLuigiRescued");
    }

    bool isKinopioExplorerOrganize() {
        return GameDataFunction::isOnGameEventFlag("EventKinopioExplorerOrganize");
    }

    bool isKinopioExplorerRescued() {
        return GameDataFunction::isOnGameEventFlag("EventKinopioExplorerRescued");
    }

    s32 getPowerStarLeftToDisplayCountDownPlate() {
        s32 powerStarNumTarget = MR::isOnGameEventFlagGalaxyOpen("ViewNormalEnding") ?
                                     GameDataFunction::getPowerStarNumMax() - 1 :
                                     GameDataConst::getPowerStarNumToOpenGalaxy("KoopaBattleVs3Galaxy");
        s32 powerStarLeft = powerStarNumTarget - GameDataFunction::calcCurrentPowerStarNum();

        if (powerStarLeft < 0) {
            powerStarLeft = 0;
        } else if (powerStarLeft > powerStarNumTarget) {
            powerStarLeft = powerStarNumTarget;
        }

        if (GameDataFunction::isEqualJustPowerStarNum(powerStarNumTarget) ||
            GameDataFunction::isOnJustGameEventFlag("SpecialStarGrand5") && powerStarLeft == 0) {
            powerStarLeft += 1;
        }

        return powerStarLeft;
    }

    bool isOnWarpPodPathFlag(int bit) {
        return GameDataFunction::isOnGameEventValueForBit("WarpPodSaveBits", bit);
    }

    bool isOnTicoGalaxyAlreadyTalk(int bit) {
        return GameDataFunction::isOnGameEventValueForBit("TicoGalaxyAlreadyTalk", bit);
    }

    bool isKoopaFortressAppearInGalaxy() {
        char key[32];

        if (!MR::isEqualStageName("AstroDome")) {
            return false;
        }

        s32 scenarioNo = MR::getCurrentScenarioNo();

        if (scenarioNo == 6) {
            return false;
        }

        snprintf(key, sizeof(key), "SpecialStarGrand%1d", scenarioNo + 1);

        GameEventFlagAccessor accessor = GameEventFlagTable::makeAccessor(key);

        return MR::isOnGameEventFlagGalaxyOpen(accessor.getGalaxyName()) && !MR::isOnGameEventFlagGalaxyOpen(key);
    }

    bool isGalaxyRedCometAppearInCurrentStage() {
        return EventFunction::isStartCometEvent("Red");
    }

    bool isGalaxyDarkCometAppearInCurrentStage() {
        return EventFunction::isStartCometEvent("Dark");
    }

    bool isGalaxyGhostCometAppearInCurrentStage() {
        return EventFunction::isStartCometEvent("Ghost");
    }

    bool isGalaxyQuickCometAppearInCurrentStage() {
        return EventFunction::isStartCometEvent("Quick");
    }

    bool isGalaxyBlackCometAppearInCurrentStage() {
        return EventFunction::isStartCometEvent("Black");
    }

    bool isStarCompleteAllGalaxy() {
        return GameDataFunction::isOnGameEventFlag("PowerStarComplete");
    }

    bool isStarPieceCounterStop() {
        return GameDataFunction::isOnGameEventFlag("StarPieceCounterStop");
    }

    bool isOnGameEventFlagAstroGalaxyBgmBright() {
        return GameDataFunction::hasPowerStar("EggStarGalaxy", 1);
    }

    bool isOnMessageAlreadyRead(s8 bit) {
        u16 value = GameDataFunction::getGameEventValue("MessageAlreadyRead");
        s32 mask = 1 << bit;

        return (mask & value) != 0;
    }

    void onMsgLedPattern() {
        GameDataFunction::setGameEventValue("MsgLedPattern", 1);
    }
}  // namespace MR
