#include "Game/System/StorySequenceExecutor.hpp"
#ifdef TARGET_PC
#include <cstdlib>
using std::atoi;
using std::getenv;
#endif
#include "Game/Scene/SceneObjHolder.hpp"  // MP3 integ
#include "Game/Demo/PrologueDirector.hpp"
#include "Game/LiveActor/Nerve.hpp"
#include "Game/Scene/GameSceneFunction.hpp"
#include "Game/Screen/MoviePlayingSequence.hpp"
#include "Game/Screen/StaffRoll.hpp"
#include "Game/System/GalaxyMoveArgument.hpp"
#include "Game/System/GameDataConst.hpp"
#include "Game/System/GameDataFunction.hpp"
#include "Game/System/GameSequenceFunction.hpp"
#include "Game/System/GameSystemFunction.hpp"
#include "Game/System/StageResultSequenceChecker.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DemoUtil.hpp"
#include "Game/Util/EventUtil.hpp"
#include "Game/Util/NerveUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include "Game/Util/SequenceUtil.hpp"
#include "Game/Util/StarPointerUtil.hpp"
#include "Game/Util/StringUtil.hpp"
#include <cstdio>

namespace {
    enum {
        EVENT_BUTLER_REPORT_FORTRESS = 5,
        EVENT_BUTLER_REPORT_KOOPA_FORTRESS = 6,
    };

    const StorySequenceExecutorType::DemoSequenceInfo cDemoPowerStarResultAstroDome[] = {
        {
            0,
            1,
            "\x93\x56\x95\xb6\x83\x68\x81\x5b\x83\x80\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoPowerStarResultAstroDomeWithSave[] = {
        {
            0,
            1,
            "\x93\x56\x95\xb6\x83\x68\x81\x5b\x83\x80\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            5,
            0,
            "Save",
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoPowerStarResultAstroGalaxy[] = {
        {
            0,
            1,
            "\x83\x70\x83\x8f\x81\x5b\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoGrandStarResult[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2[\x82\x51\x89\xf1\x96\xda\x88\xc8\x8d\x7e]",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoPrologue[] = {
        {
            8,
            1,
            "Prologue",
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoGrandStar1ResultFirst[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x82\x50\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x8f\xf3\x8b\xb5\x90\xe0\x96\xbe\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoKinopioRescued[] = {
        {
            0,
            1,
            "\x83\x70\x83\x8f\x81\x5b\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x4c\x83\x6d\x83\x73\x83\x49\x92\x54\x8c\x9f\x91\xe0\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoTorchLecture[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x82\x51\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x67\x81\x5b\x83\x60\x82\xcc\x89\x8a\x90\xe0\x96\xbe\x83\x66\x83\x82",
        },
        {
            0,
            1,
            "\x83\x6f\x83\x67\x83\x89\x81\x5b\x83\x7d\x83\x62\x83\x76\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoTrickCometLecture[] = {
        {
            0,
            1,
            "\x83\x70\x83\x8f\x81\x5b\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x52\x83\x81\x83\x62\x83\x67\x90\xe0\x96\xbe\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaTalkAboutKoopa[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x82\x52\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x8b\xe2\x89\xcd\x82\xcc\x92\x86\x90\x53\x90\xe0\x96\xbe\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoLuigiRescued[] = {
        {
            0,
            1,
            "\x83\x70\x83\x8f\x81\x5b\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x8b\x83\x43\x81\x5b\x83\x57\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaTalkAstroDomeRecover[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x82\x53\x8b\x41\x8a\xd2",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x93\x56\x95\xb6\x91\xe4\x8b\x40\x94\x5c\x89\xf1\x95\x9c\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoGrandStarReturn5[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x82\x54\x8b\x41\x8a\xd2",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaTalkCountDownStart[] = {
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x4a\x83\x45\x83\x93\x83\x67\x83\x5f\x83\x45\x83\x93\x8a\x4a\x8e\x6e\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoGrandStarReturn6[] = {
        {
            0,
            1,
            "\x83\x4f\x83\x89\x83\x93\x83\x68\x83\x58\x83\x5e\x81\x5b\x82\x55\x8b\x41\x8a\xd2",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaTalkTorchProgress[] = {
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x67\x81\x5b\x83\x60\x82\xcc\x89\x8a\x90\x69\x92\xbb\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaTalkKoopaBattleVs3GalaxyAppear[] = {
        {
            5,
            0,
            "Save",
        },
        {
            0,
            1,
            "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x8d\xc5\x8f\x49\x8c\x88\x90\xed\x83\x66\x83\x82",
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoStarPieceLectureRetry[] = {
        {
            0,
            3,
            "\x83\x58\x83\x5e\x81\x5b\x83\x73\x81\x5b\x83\x58\x89\xf0\x90\xe0\x91\x4f\x94\xbc",
        },
        {
            1,
            1,
            "Fadein",
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoNewGalaxyDiscover[] = {
        {
            0,
            1,
            "\x93\x56\x95\xb6\x83\x68\x81\x5b\x83\x80\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            0,
            4,
            "\x83\x6f\x83\x67\x83\x89\x81\x5b\x95\xf1\x8d\x90",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoGreenStarGetFirst[] = {
        {
            0,
            1,
            "\x83\x70\x83\x8f\x81\x5b\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            0,
            7,
            "\x83\x6f\x83\x67\x83\x89\x81\x5b\x83\x4f\x83\x8a\x81\x5b\x83\x93\x83\x68\x83\x89\x83\x43\x83\x6f\x90\xe0\x96\xbe",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoGreenStarRelease[] = {
        {
            0,
            1,
            "\x83\x70\x83\x8f\x81\x5b\x83\x58\x83\x5e\x81\x5b\x8b\x41\x8a\xd2",
        },
        {
            0,
            8,
            "\x83\x6f\x83\x67\x83\x89\x81\x5b\x83\x4f\x83\x8a\x81\x5b\x83\x93\x83\x68\x83\x89\x83\x43\x83\x6f\x90\xe0\x96\xbe",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoAstroDomeLecture[] = {
        {
            0,
            2,
            "\x83\x68\x81\x5b\x83\x80\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b\x82\x50",
        },
        {
            7,
            0,
            "\x83\x6f\x83\x67\x83\x89\x81\x5b\x8f\xee\x95\xf1\x82\x60",
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoLuigiMissing[] = {
        {
            0,
            1,
            "\x83\x8b\x83\x43\x81\x5b\x83\x57\x8e\xb8\xe7\x48\x83\x66\x83\x82",
        },
        {
            13,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoEpilogueNormal[] = {
        {
            10,
            14,
        },
        {
            2,
            9,
            "MovieEpilogueA",
        },
        {
            0,
            1,
            "\x83\x47\x83\x73\x83\x8d\x81\x5b\x83\x4f\x83\x66\x83\x82",
        },
        {
            11,
            15,
        },
        {
            2,
            10,
            "MovieEndingA",
        },
        {
            9,
            12,
        },
        {
            11,
            16,
        },
        {
            9,
            13,
        },
        {
            4,
            1,
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoEpilogueComplete[] = {
        {
            10,
            14,
        },
        {
            2,
            9,
            "MovieEpilogueA",
        },
        {
            0,
            1,
            "\x83\x47\x83\x73\x83\x8d\x81\x5b\x83\x4f\x83\x66\x83\x82",
        },
        {
            11,
            15,
        },
        {
            2,
            10,
            "MovieEndingA",
        },
        {
            9,
            12,
        },
        {
            2,
            11,
            "MovieEndingB",
        },
        {
            11,
            16,
        },
        {
            9,
            13,
        },
        {
            4,
            1,
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaPicureBookTalk[] = {
        {0, 1, "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x98\x4e\x93\xc7"},
        {
            1,
            1,
            "Fadein",
        },
        {
            12,
        },
    };
    const StorySequenceExecutorType::DemoSequenceInfo cDemoRosettaTalkAfterNormalEnding[] = {
        {0, 1, "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x83\x6d\x81\x5b\x83\x7d\x83\x8b\x83\x47\x83\x93\x83\x66\x83\x42\x83\x93\x83\x4f\x8c\xe3\x83\x66\x83\x82"},
        {
            6,
            1,
            "RosettaTalkAfterNormalEnding",
        },
        {
            1,
            1,
            "Fadein",
        },
        {
            12,
        },
    };
    const DemoFortressDiscoverCheckList cDemoFortressDiscoverCheckListTable[] = {
        {
            "TriLegLv1Galaxy",
            "\x83\x4e\x83\x62\x83\x70\x82\x69\x82\x92\x83\x8d\x83\x7b\x83\x76\x83\x89\x83\x93\x83\x67\x94\xad\x8c\xa9",
            false,
        },
        {
            "KoopaBattleVs1Galaxy",
            "\x83\x4e\x83\x62\x83\x70\x83\x58\x83\x5e\x81\x5b\x83\x76\x83\x89\x83\x93\x83\x67\x94\xad\x8c\xa9",
            true,
        },
        {
            "KoopaJrShipLv1Galaxy",
            "\x83\x4e\x83\x62\x83\x70\x82\x69\x82\x92\x83\x56\x83\x62\x83\x76\x83\x76\x83\x89\x83\x93\x83\x67\x94\xad\x8c\xa9",
            false,
        },
        {
            "KoopaBattleVs2Galaxy",
            "\x83\x4e\x83\x62\x83\x70\x83\x5f\x81\x5b\x83\x4e\x83\x7d\x83\x5e\x81\x5b\x83\x76\x83\x89\x83\x93\x83\x67\x94\xad\x8c\xa9",
            true,
        },
        {
            "FloaterOtaKingGalaxy",
            "\x83\x4e\x83\x62\x83\x70\x82\x69\x82\x92\x83\x4e\x83\x8a\x81\x5b\x83\x60\x83\x83\x81\x5b\x83\x76\x83\x89\x83\x93\x83\x67\x94\xad\x8c\xa9",
            false,
        },
    };
};  // namespace

namespace {
    NEW_NERVE(StorySequenceExecutorIdle, StorySequenceExecutor, Idle);
    NEW_NERVE(StorySequenceExecutorWaitToSceneStart, StorySequenceExecutor, WaitToSceneStart);
    NEW_NERVE(StorySequenceExecutorPlayDemoSequence, StorySequenceExecutor, PlayDemoSequence);
    NEW_NERVE(StorySequenceExecutorWaitTimeKeepDemoEnd, StorySequenceExecutor, WaitTimeKeepDemoEnd);
    NEW_NERVE(StorySequenceExecutorWaitSaveEnd, StorySequenceExecutor, WaitSaveEnd);
    NEW_NERVE(StorySequenceExecutorStartSaveAfterSequence, StorySequenceExecutor, StartSaveAfterSequence);
    NEW_NERVE(StorySequenceExecutorWaitSaveEndAfterSequence, StorySequenceExecutor, WaitSaveEndAfterSequence);
    NEW_NERVE(StorySequenceExecutorFadeinAfterSequence, StorySequenceExecutor, FadeinAfterSequence);
    NEW_NERVE(StorySequenceExecutorStaffRollSequence, StorySequenceExecutor, StaffRollSequence);
};  // namespace

StorySequenceExecutor::StorySequenceExecutor() : NerveExecutor("StorySequenceExecutor"), mNextNerve(), mDemoObj(), mSaveObj(), _48(), _6C(), _B0() {
    mDemoObj = new NameObj("StorySequenceExecutor");
    mSaveObj = new NameObj("Save");
    mStageName[0] = '\0';
    mScenarioNo = -1;

    initNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
}

void StorySequenceExecutor::update() {
    updateNerve();
}

namespace {
    inline bool isDemoSequenceEnd(const StorySequenceExecutorType::DemoSequenceInfo* pInfo) {
        return pInfo->_0 == 12 || pInfo->_0 == 13;
    }
}  // namespace

namespace {
#ifdef TARGET_PC
    // MP3: the nerves below use the scene's demo director / wipe / camera / staff roll; after a multiplayer session sent the game
    // back to the title the executor can still run with no scene
    inline bool isSceneAliveForSequence() {
        return MR::isExistSceneObj(SceneObj_DemoDirector);
    }
#else
    inline bool isSceneAliveForSequence() {
        return true;
    }
#endif
}  // namespace

bool StorySequenceExecutor::isNeedMoviePlayerExecutingEventEnum() const {
    for (s32 i = 0; i < _48.size(); i++) {
        const StorySequenceExecutorType::DemoSequenceInfo* pInfo = _48[i];
        while (!isDemoSequenceEnd(pInfo)) {
            if (pInfo->_0 == 2) {
                return true;
            }

            pInfo++;
        }
    }

    return false;
}

bool StorySequenceExecutor::hasNextDemo() const {
    for (s32 i = 0; i < _48.size(); i++) {
        const StorySequenceExecutorType::DemoSequenceInfo* pInfo = _48[i];
        if (i == 0) {
            pInfo++;
        }

        while (!isDemoSequenceEnd(pInfo)) {
            if (pInfo->_0 == 0) {
                return true;
            }

            pInfo++;
        }
    }

    return false;
}

s32 StorySequenceExecutor::getExecutingEventEnum() const {
    if (getCurrentDemoInfo() == nullptr) {
        return 0;
    }

    return getCurrentDemoInfo()->_2;
}

bool StorySequenceExecutor::isEqualStageScenarioBefore(const char* pStageName, int scenarioNo) const {
    return MR::isEqualString(pStageName, mStageName) && scenarioNo == mScenarioNo;
}

void StorySequenceExecutor::moveGalaxy(GalaxyMoveArgument* pMoveArgument, bool param2) {
    setBeforeStageScenario(*pMoveArgument, param2);

    if (pMoveArgument->isEqualStage("AstroGalaxy") && pMoveArgument->mScenarioNo != 4) {
        pMoveArgument->mScenarioNo = calcAproposScenarioNoOnAstroGalaxy();
    }

    if (pMoveArgument->isEqualStageScenario("AstroDome", -1)) {
        pMoveArgument->mScenarioNo = calcAproposScenarioNoOnAstroDome();
    }

#ifdef TARGET_PC
    // MP3 (B5b, the cause): a multiplayer session that ends (leader ended it, kicked, connection lost) or leaves (Return to the
    // Observatory, Leave Race) sends the game away through this function while a story sequence is mid-flight (waiting for a demo end,
    // playing a step, a save or the staff roll). The list below is emptied but the nerve stayed, so the next exe* read an empty list
    // (getCurrentDemoInfo() == nullptr). The original game never moves in that state (forceStop() runs first). Cancel the sequence here:
    // only a nerve that reads the list is touched, so every single-player path that worked is unchanged.
    if (isNerve(GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence)) || isNerve(GET_NERVE_ANON(StorySequenceExecutorWaitTimeKeepDemoEnd)) ||
        isNerve(GET_NERVE_ANON(StorySequenceExecutorWaitSaveEnd)) || isNerve(GET_NERVE_ANON(StorySequenceExecutorStaffRollSequence))) {
        mNextNerve = nullptr;
        setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
    }
#endif

    _6C.clear();
    _48.clear();

    _B0 = false;

    switch (pMoveArgument->mMoveType) {
    case 0:
        decideNextEventForMoveGalaxy(pMoveArgument);
#ifdef TARGET_PC
        {   // PETARI_PROLOGUE (test only, default unset): the first direct entry into the castle garden scenario 1 plays the opening
            // (picture book, Peach's letter, the walk into the festival), as a new file does. =2: the picture book is left out.
            static bool sPlayed = false;
            const char* e = getenv("PETARI_PROLOGUE");
            if (!sPlayed && e != nullptr && atoi(e) > 0 && pMoveArgument->isEqualStageScenario("PeachCastleGardenGalaxy", 1)) {
                sPlayed = true;
                prepareDemoSequence(::cDemoPrologue);
            }
        }
#endif
        break;
    case 1:
        if (pMoveArgument->isEqualStageScenario("PeachCastleGardenGalaxy", 1)) {
            prepareDemoSequence(::cDemoPrologue);
        }

        break;
    case 3:
        decideNextStageForGalaxyOut(pMoveArgument);
        break;
    case 4:
        decideNextEventForClearGalaxy(pMoveArgument);
        decideNextEventForMoveGalaxy(pMoveArgument);
        break;
    case 6:
        overwriteGalaxyNameAfterLoading(pMoveArgument);
        decideNextEventForAfterLoading(pMoveArgument);
        break;
    case 7:
        pMoveArgument->mStageName = "FileSelect";
        pMoveArgument->mScenarioNo = 1;
        break;
    default:
        break;
    }

    if (isEqualStageStopCometScheduler(pMoveArgument->mStageName)) {
        GameSequenceFunction::deactivateGalaxyCometScheduler();
    }
}

void StorySequenceExecutor::setNerveSceneStart() {
    if (!isEqualStageStopCometScheduler(MR::getCurrentStageName())) {
        GameSequenceFunction::activateGalaxyCometScheduler();
    }

    if (mNextNerve != nullptr) {
        setNerve(mNextNerve);

        mNextNerve = nullptr;
    }
}

void StorySequenceExecutor::forceStop() {
    _48.clear();

    _B0 = false;
    mNextNerve = nullptr;

    setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
}

void StorySequenceExecutor::exeIdle() {
}

void StorySequenceExecutor::exeWaitToSceneStart() {
}

void StorySequenceExecutor::exePlayDemoSequence() {
    const StorySequenceExecutorType::DemoSequenceInfo* pDemoInfo = getCurrentDemoInfo();

#ifdef TARGET_PC
    // MP3: no scene (session ended, back at the title) or an emptied list (sequence cancelled): nothing to play
    if (pDemoInfo == nullptr) {
        setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
        return;
    }

    if (!isSceneAliveForSequence()) {
        return;
    }
#endif

    if (MR::isFirstStep(this)) {
    }

    switch (pDemoInfo->_0) {
    case 0:
        if (tryStartDemo(pDemoInfo->_4)) {
            setNerve(GET_NERVE_ANON(StorySequenceExecutorWaitTimeKeepDemoEnd));
        }

        break;
    case 1:
        if (tryStartFadein()) {
            _48[0]++;

            setNerve(GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence));
        }

        break;
    case 2:
        if (tryStartMovieAndWaitEnd(pDemoInfo->_2)) {
            _48[0]++;

            setNerve(GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence));
        }

        break;
    case 3:
        MR::requestChangeScene(pDemoInfo->_4);
        break;
    case 4:
        MR::requestChangeSceneTitle();
        forceStop();
        break;
    case 5:
        if (tryStartSave()) {
            setNerve(GET_NERVE_ANON(StorySequenceExecutorWaitSaveEnd));
        }

        break;
    case 6:
        GameDataFunction::onGameEventFlag(pDemoInfo->_4);
        _48[0]++;
        exePlayDemoSequence();
        break;
    case 7:
        GameDataFunction::followStoryEventByName(pDemoInfo->_4);
        _48[0]++;
        exePlayDemoSequence();
        break;
    case 8:
        MR::forceOpenWipeFade();
        MR::startPrologue();
        _48[0]++;
        exePlayDemoSequence();
        break;
    case 9:
        GameSceneFunction::requestStaffRoll();
        setNerve(GET_NERVE_ANON(StorySequenceExecutorStaffRollSequence));
        break;
    case 10:
        if (pDemoInfo->_2 == 14) {
            MR::startStarPointerModeEnding(this);
        }

        _48[0]++;
        exePlayDemoSequence();
        break;
    case 11:
        if (pDemoInfo->_2 == 15) {
            GameSystemFunction::setPermissionToCheckWiiRemoteConnectAndScreenDimming(false);
        } else if (pDemoInfo->_2 == 16) {
            GameSystemFunction::setPermissionToCheckWiiRemoteConnectAndScreenDimming(true);
        }

        _48[0]++;
        exePlayDemoSequence();
        break;
    case 12:
        if (tryNextDemoInfo() != 0) {
            exePlayDemoSequence();
        } else {
            _48.clear();

            _B0 = false;

            setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
        }

        break;
    case 13:
        if (tryNextDemoInfo() != 0) {
            exePlayDemoSequence();
        } else {
            const Nerve* pNerve;

            if (_B0) {
                pNerve = GET_NERVE_ANON(StorySequenceExecutorFadeinAfterSequence);
            } else {
                pNerve = GET_NERVE_ANON(StorySequenceExecutorStartSaveAfterSequence);
            }

            setNerve(pNerve);
        }

        break;
    default:
        break;
    }
}

void StorySequenceExecutor::exeWaitTimeKeepDemoEnd() {
    // MP3 integ: a session that ends while a story demo runs sends the game back to the title: the scene is gone (no scene object
    // holder) but this sequence still executes: isDemoActive() dereferenced the missing scene (found: qa_sp_untouched_whole_session, host,
    // 'flow back to title after the session'). With no scene there is no demo to wait for: keep waiting for the next scene.
    if (!MR::isExistSceneObj(SceneObj_DemoDirector)) {
        return;
    }

    if (MR::isDemoActive()) {
        return;
    }

    // MP3 (B5b): the list is empty when the sequence was cancelled by the return to the title: nothing to finish
    const StorySequenceExecutorType::DemoSequenceInfo* pCurrentInfo = getCurrentDemoInfo();

    if (pCurrentInfo == nullptr) {
        setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
        return;
    }

    if (MR::isEqualString(pCurrentInfo->_4, "\x83\x47\x83\x73\x83\x8d\x81\x5b\x83\x4f\x83\x66\x83\x82")) {
        MR::offPlayerControl();
    }

    _48[0]++;

    setNerve(GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence));
}

void StorySequenceExecutor::exeWaitSaveEnd() {
    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

#ifdef TARGET_PC
    // MP3: no scene (no demo director to end the save demo in) or a cancelled sequence (empty list)
    if (!isSceneAliveForSequence()) {
        return;
    }
#endif

    MR::endDemo(mSaveObj, "\x83\x5a\x81\x5b\x83\x75");

#ifdef TARGET_PC
    if (_48.size() == 0) {
        setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
        return;
    }
#endif

    _48[0]++;

    setNerve(GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence));
}

void StorySequenceExecutor::exeStartSaveAfterSequence() {
    // MP3: tryStartSave() starts a demo in the scene's demo director
    if (!isSceneAliveForSequence()) {
        return;
    }

    if (tryStartSave()) {
        setNerve(GET_NERVE_ANON(StorySequenceExecutorWaitSaveEndAfterSequence));
    }
}

void StorySequenceExecutor::exeWaitSaveEndAfterSequence() {
    // MP3: tryWaitSaveEnd() ends a demo in the scene's demo director
    if (!isSceneAliveForSequence()) {
        return;
    }

    if (tryWaitSaveEnd()) {
        setNerve(GET_NERVE_ANON(StorySequenceExecutorFadeinAfterSequence));
    }
}

void StorySequenceExecutor::exeFadeinAfterSequence() {
    // MP3: the wipe holder and the camera director belong to the scene
    if (!isSceneAliveForSequence()) {
        return;
    }

    if (!MR::isFirstStep(this) || !MR::isWipeOpen()) {
        if (!tryStartFadein()) {
            return;
        }
    }

    _48.clear();
    _B0 = false;

    MR::endStartPosCamera();
    setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
}

void StorySequenceExecutor::exeStaffRollSequence() {
    // MP3: the staff roll, the layouts and the player belong to the scene
    if (!isSceneAliveForSequence()) {
        return;
    }

    StaffRoll* pStaffRoll = MR::getStaffRoll();

    if (MR::isFirstStep(this)) {
        MR::deactivateDefaultGameLayout();
        MR::offPlayerControl();
        MR::openWipeFade();

        const StorySequenceExecutorType::DemoSequenceInfo* pDemoInfo = getCurrentDemoInfo();

        // MP3: a cancelled sequence has no entry (and no staff roll to start)
        if (pDemoInfo == nullptr || pStaffRoll == nullptr) {
            setNerve(GET_NERVE_ANON(StorySequenceExecutorIdle));
            return;
        }

        if (pDemoInfo->_2 == 12) {
            pStaffRoll->appear();
        } else if (pDemoInfo->_2 == 13) {
            pStaffRoll->startInfo();
        }
    }

    if (!pStaffRoll->isPauseOrEnd()) {
        return;
    }

    MR::closeWipeFade();

    _48[0]++;

    setNerve(GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence));
}

#pragma push
#pragma opt_rebuildlogicals off
void StorySequenceExecutor::decideNextEventForClearGalaxy(GalaxyMoveArgument* pMoveArgument) {
    pMoveArgument->mStageName = nullptr;
    pMoveArgument->mScenarioNo = -1;

    if (GameSequenceFunction::hasStageResultSequence()) {
        if (isEqualStageScenarioBefore("KoopaBattleVs3Galaxy", 1)) {
            if (MR::isStarCompleteAllGalaxy()) {
                prepareDemoSequence(::cDemoEpilogueComplete);
            } else {
                prepareDemoSequence(::cDemoEpilogueNormal);
            }

            pMoveArgument->mStageName = "EpilogueDemoStage";
            pMoveArgument->mScenarioNo = 1;
        } else {
            StageResultSequenceChecker stageResultSequenceChecker = StageResultSequenceChecker();
            stageResultSequenceChecker.check();

            calcAproposScenarioNoOnAstroDome();

            if (!GameSequenceFunction::hasPowerStarYetAtResultSequence()) {
                if (isEqualStageScenarioBefore("HeavensDoorGalaxy", 1)) {
                    setNextStageToAstroGalaxy(pMoveArgument);
                    prepareDemoSequence(::cDemoGrandStar1ResultFirst);
                }

                if (isEqualStageScenarioBefore("EggStarGalaxy", 1)) {
                    prepareDemoSequence(::cDemoPowerStarResultAstroDomeWithSave);
                    setNextStageToAstroDome(pMoveArgument);
                }

                if (isEqualStageScenarioBefore("EggStarGalaxy", 2)) {
                    prepareDemoSequence(::cDemoNewGalaxyDiscover);
                    setNextStageToAstroDome(pMoveArgument);
                }

                if (GameDataFunction::isOnJustGameEventFlag("EventKinopioExplorerRescued")) {
                    prepareDemoSequence(::cDemoKinopioRescued);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (isEqualStageScenarioBefore("TriLegLv1Galaxy", 1)) {
                    prepareDemoSequence(::cDemoTorchLecture);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (GameDataFunction::isOnJustGameEventFlag("EventCometStarter")) {
                    prepareDemoSequence(::cDemoTrickCometLecture);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (isEqualStageScenarioBefore("KoopaBattleVs1Galaxy", 1)) {
                    prepareDemoSequence(::cDemoRosettaTalkAboutKoopa);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (GameDataFunction::isOnJustGameEventFlag("SpecialStarLuigiRescued")) {
                    prepareDemoSequence(::cDemoLuigiRescued);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (isEqualStageScenarioBefore("KoopaJrShipLv1Galaxy", 1)) {
                    prepareDemoSequence(::cDemoRosettaTalkAstroDomeRecover);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (isEqualStageScenarioBefore("KoopaBattleVs2Galaxy", 1)) {
                    prepareDemoSequence(::cDemoGrandStarReturn5);
                    setNextStageToAstroGalaxy(pMoveArgument);
                    prepareDemoSequence(::cDemoRosettaTalkCountDownStart);
                }

                if (isEqualStageScenarioBefore("FloaterOtaKingGalaxy", 1)) {
                    prepareDemoSequence(::cDemoGrandStarReturn6);
                    setNextStageToAstroGalaxy(pMoveArgument);

                    if (!GameDataFunction::canOnGameEventFlag("KoopaBattleVs3Galaxy")) {
                        prepareDemoSequence(::cDemoRosettaTalkTorchProgress);
                    }
                }

                if (stageResultSequenceChecker.isJustGetGreenStarFirst()) {
                    prepareDemoSequence(::cDemoGreenStarGetFirst);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (GameDataFunction::isOnJustGameEventFlag("SpecialStarGreenAll")) {
                    prepareDemoSequence(::cDemoGreenStarRelease);
                    setNextStageToAstroGalaxy(pMoveArgument);
                }

                if (_48.size() > 0) {
                    MR::Vector< MR::FixedArray< const StorySequenceExecutorType::DemoSequenceInfo*, 8 > > arr =
                        MR::Vector< MR::FixedArray< const StorySequenceExecutorType::DemoSequenceInfo*, 8 > >();

                    getOptionalDemoForClearGalaxy(&arr, pMoveArgument);
                    prepareDemoSequence(arr);
                    return;
                }
            }

            MR::Vector< MR::FixedArray< const StorySequenceExecutorType::DemoSequenceInfo*, 8 > > arr =
                MR::Vector< MR::FixedArray< const StorySequenceExecutorType::DemoSequenceInfo*, 8 > >();

            getOptionalDemoForClearGalaxy(&arr, pMoveArgument);

            if (GameDataConst::isGrandStar(mStageName, mScenarioNo)) {
                prepareDemoSequence(::cDemoGrandStarResult);
                setNextStageToAstroGalaxy(pMoveArgument);
            } else {
                if (arr.size() > 0) {
                    setNextStageToAstroGalaxy(pMoveArgument);
                } else {
                    setNextStageToAstroGalaxyOrDome(pMoveArgument);
                }

                if (pMoveArgument->isEqualStage("AstroDome")) {
                    prepareDemoSequence(::cDemoPowerStarResultAstroDome);
                } else {
                    prepareDemoSequence(::cDemoPowerStarResultAstroGalaxy);
                }
            }

            prepareDemoSequence(arr);
        }
    } else {
        mNextNerve = GET_NERVE_ANON(StorySequenceExecutorIdle);

        setNerve(GET_NERVE_ANON(StorySequenceExecutorWaitToSceneStart));
    }
}
#pragma pop

void StorySequenceExecutor::decideNextEventForMoveGalaxy(GalaxyMoveArgument* pMoveArgument) {
    if (pMoveArgument->isEqualStage("AstroDome")) {
        if (!GameDataFunction::isPassedStoryEvent("\x83\x6f\x83\x67\x83\x89\x81\x5b\x8f\xee\x95\xf1\x82\x60")) {
            prepareDemoSequence(::cDemoAstroDomeLecture);
            return;
        }

        if (GameDataFunction::hasPowerStar("EggStarGalaxy", 1) && !GameDataFunction::isPassedStoryEvent("\x83\x58\x83\x5e\x81\x5b\x83\x73\x81\x5b\x83\x58\x83\x8c\x83\x4e\x83\x60\x83\x83\x81\x5b")) {
            prepareDemoSequence(::cDemoStarPieceLectureRetry);
            return;
        }

        for (u32 i = 0; i < ARRAY_SIZE(::cDemoFortressDiscoverCheckListTable); i++) {
            const DemoFortressDiscoverCheckList& rCheckList = ::cDemoFortressDiscoverCheckListTable[i];
            s32 grandGalaxyId = GameDataConst::getIncludedGrandGalaxyId(rCheckList.mStageName);

            if (!GameDataFunction::canOnAndIsOffGameEventFlag(rCheckList.mStageName)) {
                continue;
            }

            if (GameDataFunction::isPassedStoryEvent(rCheckList.mStoryEventName)) {
                continue;
            }

            if (pMoveArgument->mScenarioNo != grandGalaxyId) {
                continue;
            }

            prepareDemoSequenceButlerFortressDiscover(pMoveArgument, rCheckList);
        }
    }

    if (pMoveArgument->isEqualStage("LibraryRoom") && GameDataFunction::getPictureBookChapterCanRead() != 0) {
        if (static_cast< s32 >(GameDataFunction::getPictureBookChapterCanRead()) !=
            static_cast< s32 >(GameDataFunction::getPictureBookChapterAlreadyRead())) {
            prepareDemoSequence(::cDemoRosettaPicureBookTalk);
        }
    }
}

void StorySequenceExecutor::decideNextEventForAfterLoading(GalaxyMoveArgument* pMoveArgument) {
    if (GameDataFunction::isOnGameEventFlag("RosettaTalkAfterNormalEnding")) {
        return;
    }

    if (GameDataFunction::canOnGameEventFlag("RosettaTalkAfterNormalEnding")) {
        prepareDemoSequence(::cDemoRosettaTalkAfterNormalEnding);
    }
}

void StorySequenceExecutor::decideNextStageForGalaxyOut(GalaxyMoveArgument* pMoveArgument) {
    if (MR::isEqualString("HeavensDoorGalaxy", mStageName)) {
        setNextStageToAstroGalaxy(pMoveArgument);

        pMoveArgument->mIDInfo = JMapIdInfo(100, 0);
    } else {
        setNextStageToAstroGalaxyOrDome(pMoveArgument);
    }
}

void StorySequenceExecutor::overwriteGalaxyNameAfterLoading(GalaxyMoveArgument* pMoveArgument) {
    if (GameDataFunction::hasGrandStar(1)) {
        setNextStageToAstroGalaxy(pMoveArgument);
    } else if (GameDataFunction::isPassedStoryEvent("\x83\x73\x81\x5b\x83\x60\x8f\xe9\x95\x82\x8f\xe3\x8c\xe3") || !GameDataFunction::isDataMario()) {
        pMoveArgument->mStageName = "HeavensDoorGalaxy";
        pMoveArgument->mScenarioNo = 1;
    } else if (GameDataFunction::isPassedStoryEvent("\x83\x4e\x83\x62\x83\x70\x8f\x50\x97\x88\x8c\xe3")) {
        pMoveArgument->mStageName = "PeachCastleGardenGalaxy";
        pMoveArgument->mScenarioNo = 1;
        pMoveArgument->mIDInfo = JMapIdInfo(1, 0);
    } else {
        prepareDemoSequence(::cDemoPrologue);

        pMoveArgument->mStageName = "PeachCastleGardenGalaxy";
        pMoveArgument->mScenarioNo = 1;
    }
}

void StorySequenceExecutor::setNextStageToAstroGalaxyOrDome(GalaxyMoveArgument* pMoveArgument) {
    s32 scenarioNo = calcAproposScenarioNoOnAstroDome();

    if (scenarioNo >= 1 && scenarioNo <= 6) {
        setNextStageToAstroDome(pMoveArgument);
    } else if (scenarioNo == 0) {
        setNextStageToAstroGalaxy(pMoveArgument);
    }
}

void StorySequenceExecutor::setNextStageToAstroGalaxy(GalaxyMoveArgument* pMoveArgument) {
    pMoveArgument->mStageName = "AstroGalaxy";
    pMoveArgument->mScenarioNo = calcAproposScenarioNoOnAstroGalaxy();
}

void StorySequenceExecutor::setNextStageToAstroDome(GalaxyMoveArgument* pMoveArgument) {
    pMoveArgument->mStageName = "AstroDome";
    pMoveArgument->mScenarioNo = calcAproposScenarioNoOnAstroDome();
}

const StorySequenceExecutorType::DemoSequenceInfo* StorySequenceExecutor::isExecuteDemoLuigiMissing(const GalaxyMoveArgument*) const {
    if (GameSequenceFunction::isLuigiDisappearFromAstroGalaxy() && !GameDataFunction::isOnGameEventFlag("SpecialStarFindingLuigi1")) {
        return ::cDemoLuigiMissing;
    }

    return nullptr;
}

void StorySequenceExecutor::getOptionalDemoForClearGalaxy(
    MR::Vector< MR::FixedArray< const StorySequenceExecutorType::DemoSequenceInfo*, 8 > >* pParam1, const GalaxyMoveArgument* pMoveArgument) const {
    const StorySequenceExecutorType::DemoSequenceInfo* pDemoInfo = isExecuteDemoLuigiMissing(pMoveArgument);

    if (pDemoInfo != nullptr) {
        pParam1->push_back(pDemoInfo);
    }

    if (GameDataFunction::canOnJustGameEventFlag("KoopaBattleVs3Galaxy") || GameDataFunction::isOnJustGameEventFlag("PowerStarComplete")) {
        pParam1->push_back(::cDemoRosettaTalkKoopaBattleVs3GalaxyAppear);
    }
}

bool StorySequenceExecutor::isEqualStageStopCometScheduler(const char* pStageName) {
    if (MR::isEqualString(pStageName, "AstroDome")) {
        return true;
    }

    if (MR::isEqualString(pStageName, "AstroGalaxy")) {
        return true;
    }

    if (MR::isEqualString(pStageName, "LibraryRoom")) {
        return true;
    }

    return false;
}

void StorySequenceExecutor::prepareDemoSequence(const StorySequenceExecutorType::DemoSequenceInfo* pDemoInfo) {
    _48.push_back(pDemoInfo);

    mNextNerve = GET_NERVE_ANON(StorySequenceExecutorPlayDemoSequence);

    setNerve(GET_NERVE_ANON(StorySequenceExecutorWaitToSceneStart));
}

void StorySequenceExecutor::prepareDemoSequence(
    const MR::Vector< MR::FixedArray< const StorySequenceExecutorType::DemoSequenceInfo*, 8 > >& rParam1) {
    for (const StorySequenceExecutorType::DemoSequenceInfo* const* ppDemoInfo = rParam1.begin(); ppDemoInfo < rParam1.end(); ppDemoInfo++) {
        prepareDemoSequence(*ppDemoInfo);
    }
}

void StorySequenceExecutor::prepareDemoSequenceButlerFortressDiscover(const GalaxyMoveArgument* pMoveArgument,
                                                                      const DemoFortressDiscoverCheckList& rCheckList) {
    const StorySequenceExecutorType::DemoSequenceInfo* pDemoInfo =
        addDynamicDemoSequenceInfo(0, rCheckList._8 ? ::EVENT_BUTLER_REPORT_KOOPA_FORTRESS : ::EVENT_BUTLER_REPORT_FORTRESS, "\x83\x6f\x83\x67\x83\x89\x81\x5b\x95\xf1\x8d\x90");

    addDynamicDemoSequenceInfo(7, 0, rCheckList.mStoryEventName);

    if (pMoveArgument->mMoveType == 4) {
        addDynamicDemoSequenceInfo(13, 0, "");
    } else {
        addDynamicDemoSequenceInfo(1, 1, "Fadein");
        addDynamicDemoSequenceInfo(12, 0, "");
    }

    prepareDemoSequence(pDemoInfo);
}

bool StorySequenceExecutor::tryStartDemo(const char* pParam1) {
    return MR::tryStartTimeKeepDemoMarioPuppetable(mDemoObj, pParam1, nullptr);
}

bool StorySequenceExecutor::tryStartSave() {
    if (MR::tryStartDemoWithoutCinemaFrameValidHandPointerFinger(mSaveObj, "\x83\x5a\x81\x5b\x83\x75")) {
        GameSequenceFunction::startGameDataSaveSequence(false, false);

        _B0 = true;

        return true;
    }

    return false;
}

bool StorySequenceExecutor::tryWaitSaveEnd() {
    if (!GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        MR::endDemo(mSaveObj, "\x83\x5a\x81\x5b\x83\x75");

        return true;
    }

    return false;
}

bool StorySequenceExecutor::tryStartFadein() {
    if (MR::isFirstStep(this)) {
        MR::openWipeFade();
    } else if (!MR::isWipeActive()) {
        return true;
    }

    return false;
}

bool StorySequenceExecutor::tryStartMovieAndWaitEnd(u32 param1) {
    if (MR::isFirstStep(this)) {
        switch (param1) {
        case 9:
            MR::startMovieEpilogueA();
            break;
        case 10:
            MR::startMovieEndingA();
            break;
        case 11:
            MR::startMovieEndingB();
            break;
        default:
            break;
        }
    } else {
        bool isEndMovie = false;

        switch (param1) {
        case 9:
            isEndMovie = MR::isEndMovieEpilogueA();
            break;
        case 10:
            isEndMovie = MR::isEndMovieEndingA();
            break;
        case 11:
            isEndMovie = MR::isEndMovieEndingB();
            break;
        default:
            break;
        }

        return isEndMovie;
    }

    return false;
}

const StorySequenceExecutorType::DemoSequenceInfo* StorySequenceExecutor::getCurrentDemoInfo() const {
    if (_48.size() == 0) {
        return nullptr;
    }

    return *_48.begin();
}

bool StorySequenceExecutor::tryNextDemoInfo() {
    if (_48.size() == 1) {
        return false;
    }

    _48.erase(_48.begin());

    return true;
}

const StorySequenceExecutorType::DemoSequenceInfo* StorySequenceExecutor::addDynamicDemoSequenceInfo(u16 type, u16 event, const char* pName) {
    StorySequenceExecutorType::DemoSequenceInfo& rInfo = _6C[_6C.mCount++];
    rInfo._0 = type;
    rInfo._2 = event;
    rInfo._4 = pName;
    return &_6C[_6C.size() - 1];
}

void StorySequenceExecutor::setBeforeStageScenario(const GalaxyMoveArgument& rMoveArgument, bool param2) {
    const char* pStageName = nullptr;
    s32 scenarioNo = -1;

    if (MR::isEqualSceneName("Game")) {
        if (rMoveArgument.mMoveType == 4) {
            pStageName = GameSequenceFunction::getClearedStageName();
            scenarioNo = GameSequenceFunction::getClearedPowerStarId();
        } else {
            pStageName = MR::getCurrentStageName();

            if (!param2) {
                scenarioNo = MR::getCurrentScenarioNo();
            }
        }
    }

    snprintf(mStageName, sizeof(mStageName), "%s", pStageName);

    mScenarioNo = scenarioNo;
}

s32 StorySequenceExecutor::calcAproposScenarioNoOnAstroGalaxy() const {
    if (GameDataFunction::canOnGameEventFlag("KoopaBattleVs3Galaxy")) {
        return 5;
    }

    if (GameDataFunction::hasGrandStar(5)) {
        return 3;
    }

    if (GameDataFunction::hasGrandStar(3)) {
        return 2;
    }

    if (GameDataFunction::isOnJustGameEventFlag("SpecialStarGrand1")) {
        return 4;
    }

    return 1;
}

s32 StorySequenceExecutor::calcAproposScenarioNoOnAstroDome() const {
    return GameDataConst::getIncludedGrandGalaxyId(mStageName);
}
