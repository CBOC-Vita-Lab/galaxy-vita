#include "Game/Map/FileSelector.hpp"
#include "Game/MP/MpFlow.hpp"
#include "Game/MP/MpHead3D.hpp"  // MP3 heads3d: the character select's 3D heads
#include "Game/MP/MpUi.hpp"
#include "Game/Screen/LayoutCoreUtil.hpp"  // MP3: the Multiplayer label
#include <nw4r/lyt/textBox.h>
#include "Game/LiveActor/Nerve.hpp"
#include "Game/Map/FileSelectCameraController.hpp"
#include "Game/Map/FileSelectEffect.hpp"
#include "Game/Map/FileSelectFunc.hpp"
#include "Game/Map/FileSelectItem.hpp"
#include "Game/Map/FileSelectItemDelegator.hpp"
#include "Game/Map/FileSelectSky.hpp"
#include "Game/MP/MpEntry.hpp"  // MP3 entry: Single Player / Multiplayer between the title and the files
#include "Game/MP/MpSaveGame.hpp"  // MP3 savefix: the file select's guard (its files must be the save image's)
#include "Game/Util/SequenceUtil.hpp"
#include "Game/NPC/MiiFacePartsHolder.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Scene/SceneObjHolder.hpp"
#include "Game/Screen/BackButton.hpp"
#include "Game/Screen/BrosButton.hpp"
#include "Game/Screen/FileSelectButton.hpp"
#include "Game/Screen/FileSelectInfo.hpp"
#include "Game/Screen/InformationMessage.hpp"
#include "Game/Screen/Manual2P.hpp"
#include "Game/Screen/MiiConfirmIcon.hpp"
#include "Game/Screen/MiiSelect.hpp"
#include "Game/Screen/SysInfoWindow.hpp"
#include "Game/Screen/TitleSequenceProduct.hpp"
#include "Game/System/GameSequenceFunction.hpp"
#include "Game/System/UserFile.hpp"
#include "Game/Util/ActorSensorUtil.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DemoUtil.hpp"
#include "Game/Util/FileUtil.hpp"
#include "Game/Util/GamePadUtil.hpp"
#include "Game/Util/LayoutUtil.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/MessageUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include "Game/Util/SequenceUtil.hpp"
#include "Game/Util/SoundUtil.hpp"
#include "Game/Util/StarPointerUtil.hpp"
#include "Game/Util/StringUtil.hpp"
#include <JSystem/JKernel/JKRMemArchive.hpp>
#include <nw4r/ut/ResFont.h>

#define USER_FILE_NUM 6

namespace {
    static const f32 sSlopeDegree = 20.0f;
    static const f32 sItemPosRadius = 5000.0f;
    static const f32 sSelectEffectOffset = 1000.0f;
    const char* cLuigiNameMessageID = "System_FileSelect_Icon001";
    const char* cMarioNameMessageID = "System_FileSelect_Icon000";
    static s32 sBgmFarState = 5;
    static u32 sBgmFarStateChangeFrames = 60;
    static s32 sBgmNearState = 6;
    static u32 sBgmNearStateChangeFrames = 60;
    // static _ sThetaOffset = _;
    // static _ sCreatorOffset = _;
    static const f32 sItemThetaOffset[USER_FILE_NUM] ATTRIBUTE_ALIGN(4) = {10.0f, -10.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    static const s32 sIndexOrder[USER_FILE_NUM] = {1, 2, 4, 6, 5, 3};
    // MP3: the 2P button opened the Multiplayer menu (MpUi) / the session's user file to load
    static bool sMpMenuOpen = false;
    static s32 sMpLaunchFile = 0;
    static const s32 sBackToEntryWipeFrames = 30;   // menuback32: the heads' Back: the game's fade, out and in
    static bool sMpHoldSelect = false;   // MP3 fix3: our window opened over the file list: back to it afterwards
    static s32 sMpLoadedFile = 1;        // MP3 entry: the multiplayer launch's file (its name when no file was pointed)
    // MP3 savefix (review finding 1): the save image generation the files were cached from; input held while the save layer
    // says the files are not the image's (switch back pending, image unverified) or the image changed (then the scene is rebuilt)
    static unsigned sMpImageGen = 0;
    static bool sMpGuardHeld = false;
    static bool sMpRebuildAsked = false;
};  // namespace

namespace {
    inline int getItemArrayIndex(s32 id) {
        const s32* pIndexOrder = sIndexOrder;

        for (int i = 0; i < ARRAY_SIZE(::sIndexOrder); i++) {
            if (id == pIndexOrder[i]) {
                return i;
            }
        }

        return -1;
    }

    MiiFacePartsHolder* getMiiFacePartsHolder() {
        return MR::getSceneObj< MiiFacePartsHolder >(SceneObj_MiiFacePartsHolder);
    }
};  // namespace

namespace NrvFileSelector {
    NEW_NERVE(FileSelectorNrvWaitBind, FileSelector, WaitBind);
    NEW_NERVE(FileSelectorNrvTitle, FileSelector, Title);
    NEW_NERVE(FileSelectorNrvTitleEnd, FileSelector, TitleEnd);
    NEW_NERVE(FileSelectorNrvRFLError, FileSelector, RFLError);
    NEW_NERVE(FileSelectorNrvRFLWait, FileSelector, RFLWait);
    NEW_NERVE(FileSelectorNrvRFLWaitEnd, FileSelector, RFLWaitEnd);
    NEW_NERVE(FileSelectorNrvFileSelectStart, FileSelector, FileSelectStart);
    NEW_NERVE(FileSelectorNrvFileSelect, FileSelector, FileSelect);
    NEW_NERVE(FileSelectorNrvBackToEntry, FileSelector, BackToEntry);   // menuback32
    NEW_NERVE(FileSelectorNrvFileConfirmStart, FileSelector, FileConfirmStart);
    NEW_NERVE(FileSelectorNrvFileConfirmMiiDeleteWarningStart, FileSelector, FileConfirmMiiDeleteWarningStart);
    NEW_NERVE(FileSelectorNrvFileConfirmMiiDeleteWarning, FileSelector, FileConfirmMiiDeleteWarning);
    NEW_NERVE(FileSelectorNrvFileConfirmMiiDeleteSave, FileSelector, FileConfirmMiiDeleteSave);
    NEW_NERVE(FileSelectorNrvFileConfirm, FileSelector, FileConfirm);
    NEW_NERVE(FileSelectorNrvDemoStartWait, FileSelector, DemoStartWait);
    NEW_NERVE(FileSelectorNrvDemo, FileSelector, Demo);
    NEW_NERVE(FileSelectorNrvCreateConfirmStart, FileSelector, CreateConfirmStart);
    NEW_NERVE(FileSelectorNrvCreateConfirm, FileSelector, CreateConfirm);
    NEW_NERVE(FileSelectorNrvCreate, FileSelector, Create);
    NEW_NERVE(FileSelectorNrvCopyWait, FileSelector, CopyWait);
    NEW_NERVE(FileSelectorNrvCopySelect, FileSelector, CopySelect);
    NEW_NERVE(FileSelectorNrvCopyConfirmStart, FileSelector, CopyConfirmStart);
    NEW_NERVE(FileSelectorNrvCopyConfirm, FileSelector, CopyConfirm);
    NEW_NERVE(FileSelectorNrvCopySave, FileSelector, CopySave);
    NEW_NERVE(FileSelectorNrvCopySaveMii, FileSelector, CopySaveMii);
    NEW_NERVE(FileSelectorNrvCopyDemo, FileSelector, CopyDemo);
    NEW_NERVE(FileSelectorNrvCopyRejectStart, FileSelector, CopyRejectStart);
    NEW_NERVE(FileSelectorNrvCopyReject, FileSelector, CopyReject);
    NEW_NERVE(FileSelectorNrvMiiWait, FileSelector, MiiWait);
    NEW_NERVE(FileSelectorNrvMiiTip, FileSelector, MiiTip);
    NEW_NERVE(FileSelectorNrvMiiSelectStartFirst, FileSelector, MiiSelectStart);
    NEW_NERVE(FileSelectorNrvMiiSelectStart, FileSelector, MiiSelectStart);
    NEW_NERVE(FileSelectorNrvMiiSelect, FileSelector, MiiSelect);
    NEW_NERVE(FileSelectorNrvMiiCancel, FileSelector, MiiCancel);
    NEW_NERVE(FileSelectorNrvMiiConfirmWait, FileSelector, MiiConfirmWait);
    NEW_NERVE(FileSelectorNrvMiiConfirm, FileSelector, MiiConfirm);
    NEW_NERVE(FileSelectorNrvMiiCreateWait, FileSelector, MiiCreateWait);
    NEW_NERVE(FileSelectorNrvMiiCreateDemo, FileSelector, MiiCreateDemo);
    NEW_NERVE(FileSelectorNrvMiiCaution, FileSelector, MiiCaution);
    NEW_NERVE(FileSelectorNrvMiiInfoStart, FileSelector, MiiInfoStart);
    NEW_NERVE(FileSelectorNrvMiiInfo, FileSelector, MiiInfo);
    NEW_NERVE(FileSelectorNrvDeleteConfirmStart, FileSelector, DeleteConfirmStart);
    NEW_NERVE(FileSelectorNrvDeleteConfirm, FileSelector, DeleteConfirm);
    NEW_NERVE(FileSelectorNrvDelete, FileSelector, Delete);
    NEW_NERVE(FileSelectorNrvDeleteDemo, FileSelector, DeleteDemo);
    NEW_NERVE(FileSelectorNrvFileBroken, FileSelector, FileBroken);
    NEW_NERVE(FileSelectorNrvManualStart, FileSelector, ManualStart);
    NEW_NERVE(FileSelectorNrvManual, FileSelector, Manual);
};  // namespace NrvFileSelector

void FileSelector_FORCE_MATCH_SDATA2() {
    (void)1.0f;
    (void)0.0f;
    (void)PI;
}

FileSelector::FileSelector(const char* pName)
    : LiveActor(pName), mCameraController(), mSky(), mItems(), mOperationButton(), mBackButton(), mBrosButton(), mInfoMessage(), mSysInfoWindow(),
      _B4(), _B8(), _BC(), _C0(), mUserFile(), _CC(), mTitle(), mMiiSelect(), mMiiId(new RFLCreateID()), mManual(), mIsMiiSelectStartFirst(),
      mBgmState(), mSelectEffect() {
}

#ifdef TARGET_PC
void portPostGuidanceKeep(LayoutActor* pActor);   // (Game/Screen/StarPointerDirector.cpp)
#endif

void FileSelector::init(const JMapInfoIter& rIter) {
    // MP3: back at the file select: no menu of ours is pending, and the save root is the single-player one again
    sMpMenuOpen = false;
    sMpLaunchFile = 0;
    sMpHoldSelect = false;
    MpUi::onFileSelect();
    MpEntry::createForFileSelect();   // MP3 entry: the entry screen's layouts (no-op with SMG_MP_MENU=0)
    MR::connectToScene(this, MR::MovementType_Environment, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_None);
    initHitSensor(1);
    MR::addHitSensorPriorBinder(this, "body", 8, 500.0f, TVec3f(0.0f, 0.0f, 0.0f));
    initUserFileArray();
    sMpImageGen = MpSaveGame::fileSelectOpened();   // MP3 savefix: the files just cached come from this image
    sMpGuardHeld = sMpRebuildAsked = false;
    MR::invalidateClipping(this);
    createCameraController();
    createSky();
    createFileItems();
    MpHead3D::createForFileSelect();  // MP3 heads3d: the Multiplayer menu's character heads (scene heap; no-op with SMG_MP_MENU=0)
    createOperationButton();
    createBackButton();
    createBrosButton();
    createInfoMessage();
    createSysInfoWindow();
    createFileInfo();
    createTitle();
    createMiiSelect();
    createMiiConfirmIcon();
    createManual();
    createSelectEffect();
    initNerve(GET_NERVE(FileSelector, FileSelectorNrvWaitBind));
    MR::tryRegisterDemoCast(this, rIter);
    createMiiFont();
    appear();
}

void FileSelector::appear() {
    LiveActor::appear();
    mCameraController->appear();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvWaitBind));
}

void FileSelector::kill() {
    mBackButton->kill();
    LiveActor::kill();
}

void FileSelector::callbackStart() {
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvDemoStartWait));
}

void FileSelector::callbackCopy() {
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopyWait));
}

void FileSelector::callbackMii() {
    disappearAllLayout();
    invalidateSelectAll();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiWait));
}

void FileSelector::callbackDelete() {
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvDeleteConfirmStart));
}

void FileSelector::callbackManual() {
    MR::startSystemSE("SE_SY_FILE_SEL_TIPS_OPEN");
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvManualStart));
}

void FileSelector::notifyItem(FileSelectItem* pItem, s32 msg) {
    switch (msg) {
    case 0:
        onPoint(pItem);
        break;
    case 1:
        onSelect(pItem);
        break;
    case 2:
        if (isNerve(GET_NERVE(FileSelector, FileSelectorNrvCopySelect))) {
            onPoint(pItem);
        }

        break;
    default:
        break;
    }
}

void FileSelector::control() {
    _C0 = nullptr;
#ifdef TARGET_PC
    portPostGuidanceKeep(mBackButton);   // pillz32: alive this frame, so the pointer director draws the pill after the guidance band
#endif
    // MP3 savefix: no file select action on files that are not the save image's (single player: a few bool tests, always usable)
    const int mpGuard = MpSaveGame::fileSelectGuard(sMpImageGen);
    if (mpGuard != MpSaveGame::FS_USABLE) {
        if (isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect)) || isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm))) {
            invalidateSelectAll();
            sMpGuardHeld = true;
        }
        // flow (door run, 12 Nov): never while the Multiplayer menu is up: a gathering's room switch (Invite from Far Away with a
        // friend in) ends and restarts the session under the open menu, and the title scene this asks for took the entry screen's
        // wait for the menu with it: the START that followed launched nothing and both consoles landed on the title. When the menu
        // closes, a launch keeps the guard usable (mp_active) and anything else gets this rebuild then.
        if (mpGuard == MpSaveGame::FS_REBUILD && !sMpRebuildAsked && !MpUi::isMenuOpen()) {
            sMpRebuildAsked = true;
            MR::requestChangeSceneTitle();   // MpSaveGame.hpp: after a root switch the file select is rebuilt
        }
    } else if (sMpGuardHeld) {
        sMpGuardHeld = false;
        if (isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect))) validateSelectAll();
    }
    // MP3 fix2: a save root switch back to single-player that failed at init (busy save sequence) is retried here; a bool
    // test when nothing is pending. fix3: its warning opens only while a file is being chosen (or a file's buttons are up), and
    // the file select then waits in the Multiplayer menu's nerve (files and buttons hidden from input) until the window is
    // gone: the A press that closes it never also picks a file
    if (MpUi::fileSelectTick(isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect)) ||
                             isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm)))) {
        sMpHoldSelect = isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect));
        sMpMenuOpen = true;
        invalidateSelectAll();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvManualStart));
    }

    for (int i = 0; i < mItems->getObjNum(); i++) {
        LiveActor* pActor = mItems->getActor(i);
        TVec3f& rPosition = pActor->mPosition;
        rPosition = _98[i] * 0.05f + rPosition * 0.95f;
    }

    TVec3f* pEffectPosition;

    for (int i = 0; i < mItems->getObjNum(); i++) {
        LiveActor* pActor = mItems->getActor(i);
        pEffectPosition = &mSelectEffect[i].mPosition;
        pEffectPosition->set(pActor->mPosition + TVec3f(0.0f, ::sSelectEffectOffset, 0.0f));
    }

    updateBgm();
}

bool FileSelector::receiveOtherMsg(u32 msg, HitSensor* pSender, HitSensor* pReceiver) {
    if (MR::isMsgAutoRushBegin(msg) && isNerve(GET_NERVE(FileSelector, FileSelectorNrvWaitBind))) {
        MR::hidePlayer();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitle));

        return true;
    }

    if (MR::isMsgUpdateBaseMtx(msg)) {
        TMtx34f baseMtx;
        baseMtx.identity();

        MR::setPlayerBaseMtx(baseMtx.toMtxPtr());

        return true;
    }

    return false;
}

void FileSelector::initUserFileArray() {
    mUserFile = new UserFile[USER_FILE_NUM]();
    _CC = new bool[USER_FILE_NUM];

    initUserFile();
}

void FileSelector::createCameraController() {
    mCameraController = new FileSelectCameraController("\x83\x74\x83\x40\x83\x43\x83\x8b\x83\x5a\x83\x8c\x83\x4e\x83\x67\x83\x4a\x83\x81\x83\x89\x90\xa7\x8c\xe4");
    mCameraController->initWithoutIter();
}

void FileSelector::createSky() {
    mSky = new FileSelectSky("\x83\x74\x83\x40\x83\x43\x83\x8b\x83\x5a\x83\x8c\x83\x4e\x83\x67\x89\xe6\x96\xca\x82\xcc\x8b\xf3");
    mSky->initWithoutIter();
    mSky->appear();
}

namespace {
    inline FileSelectItem* createFileItem(s32 id) {
        FileSelectIconID iconId = FileSelectIconID();

        return new FileSelectItem(id, true, iconId, "\x83\x74\x83\x40\x83\x43\x83\x8b\x83\x5a\x83\x8c\x83\x4e\x83\x67\x83\x41\x83\x43\x83\x65\x83\x80");
    }
};  // namespace

void FileSelector::createFileItems() {
    mItems = new DeriveActorGroup< FileSelectItem >("\x91\x53\x83\x74\x83\x40\x83\x43\x83\x8b\x83\x41\x83\x43\x83\x65\x83\x80\x95\xdb\x8e\x9d", USER_FILE_NUM);
    _98 = new TVec3f[USER_FILE_NUM]();

    calcBasePos(0.0f);
    MR::createSceneObj(SceneObj_MiiFacePartsHolder);

    FileSelectItemDelegator< FileSelector >* pDelegator = new FileSelectItemDelegator< FileSelector >(this, &FileSelector::notifyItem);

    for (int i = 0; i < USER_FILE_NUM; i++) {
        FileSelectItem* pItem = ::createFileItem(::sIndexOrder[i]);

        pItem->initWithoutIter();
        pItem->setSelectDelegator(pDelegator);
        pItem->mPosition.set(_98[i]);
        mItems->registerActor(pItem);
    }
}

void FileSelector::createOperationButton() {
    mOperationButton = new FileSelectButton("FileSelectButton");
    mOperationButton->initWithoutIter();
    // MP3 entry: Multiplayer is chosen on the entry screen now: the round 2P button goes (hidden, and its pointing box has no
    // size, so it can neither be seen nor pointed). SMG_MP_MENU=0: the game's 2P manual button as before.
    if (MpUi::featureEnabled()) {
        MR::hidePane(mOperationButton, "P2Button");
        if (nw4r::lyt::Pane* pPane = MR::getPane(mOperationButton, "BoxP2")) {
            pPane->mSize.width = 0.0f;
            pPane->mSize.height = 0.0f;
        }
    }
    mOperationButton->setCallbackFunctor(MR::Functor(this, &FileSelector::callbackStart), MR::Functor(this, &FileSelector::callbackCopy),
                                         MR::Functor(this, &FileSelector::callbackMii), MR::Functor(this, &FileSelector::callbackDelete),
                                         MR::Functor(this, &FileSelector::callbackManual));
}

void FileSelector::createBackButton() {
    mBackButton = new BackButton("\x96\xdf\x82\xe9\x83\x7b\x83\x5e\x83\x93", false);
    mBackButton->initWithoutIter();

#ifdef TARGET_PC
    // pillz32: the "Please choose a file." band is the star pointer's guidance layout, drawn by GameSystem after the whole scene
    // (after every scene draw list), so nothing in the scene could sit above it. The Back pill is drawn by the pointer director
    // right after the band instead (portPostGuidanceKeep in control()), not in the scene's decoration list.
    MR::connectToScene(mBackButton, MR::MovementType_Layout, MR::CalcAnimType_Layout, MR::DrawBufferType_None, MR::DrawType_None);
#else
    MR::connectToScene(mBackButton, MR::MovementType_Layout, MR::CalcAnimType_Layout, MR::DrawBufferType_None, MR::DrawType_LayoutDecoration);
#endif
}

void FileSelector::createBrosButton() {
    mBrosButton = new BrosButton("\x83\x8b\x83\x43\x81\x5b\x83\x57\x90\xd8\x82\xe8\x91\xd6\x82\xa6\x83\x7b\x83\x5e\x83\x93");
    mBrosButton->initWithoutIter();
}

void FileSelector::createInfoMessage() {
    mInfoMessage = new InformationMessage();
    mInfoMessage->initWithoutIter();
}

void FileSelector::createSysInfoWindow() {
    mSysInfoWindow = MR::createSysInfoWindow();
    MR::connectToSceneLayout(mSysInfoWindow);

    mSysInfoWindowMini = MR::createSysInfoWindowMiniExecuteWithChildren();
    MR::connectToSceneLayout(mSysInfoWindowMini);
}

void FileSelector::createFileInfo() {
    mFileInfo = new FileSelectInfo(RFL_NAME_LEN + 1, "\x83\x74\x83\x40\x83\x43\x83\x8b\x8f\xee\x95\xf1");
    mFileInfo->initWithoutIter();
}

void FileSelector::createTitle() {
    mTitle = new TitleSequenceProduct();
    mTitle->kill();
}

void FileSelector::createMiiSelect() {
    mMiiSelect = new MiiSelect("MiiSelect");
    mMiiSelect->initWithoutIter();
}

void FileSelector::createMiiConfirmIcon() {
    mMiiConfirmIcon = new MiiConfirmIcon("Mii\x8a\x6d\x94\x46\x97\x70\x83\x41\x83\x43\x83\x52\x83\x93");
    mMiiConfirmIcon->initWithoutIter();
    MR::connectToScene(mMiiConfirmIcon, MR::MovementType_Layout, MR::CalcAnimType_Layout, MR::DrawBufferType_None, MR::DrawType_LayoutDecoration);
}

void FileSelector::createMiiFont() {
    JKRMemArchive* pArchive = MR::receiveArchive("/LayoutData/MiiFont.arc");
#ifdef TARGET_PC
    // Only the Korean release ships a Mii name font; the other regions keep
    // the layouts' own fonts.
    if (pArchive == nullptr) {
        mFont = nullptr;
        return;
    }
#endif
    mFont = new nw4r::ut::ResFont();
    mFont->SetResource(pArchive->getResource("/MiiFont26.brfnt"));
    mFont->SetAlternateChar('?');
    MR::setTextBoxFontRecursive(mFileInfo, "FileName", mFont);
    MR::setTextBoxFontRecursive(mMiiSelect, "TxtName", mFont);
    MR::setTextBoxFontRecursive(mMiiConfirmIcon, "MiiName", mFont);
}

void FileSelector::createManual() {
    mManual = new Manual2P("\x82\x51\x82\x6f\x83\x7d\x83\x6a\x83\x85\x83\x41\x83\x8b");
    mManual->initWithoutIter();
}

void FileSelector::createSelectEffect() {
    mSelectEffect = new FileSelectEffect[USER_FILE_NUM]();

    for (int i = 0; i < USER_FILE_NUM; i++) {
        mSelectEffect[i].initWithoutIter();
        mSelectEffect[i].mPosition.set(_98[i]);
        mSelectEffect[i].mScale.set(0.4f);
    }
}

void FileSelector::appearAllItems() {
    for (int i = 0; i < mItems->getObjNum(); i++) {
        mItems->getActor(i)->appear();
    }
}

void FileSelector::disappearAllLayout() {
    if (!MR::isDead(mOperationButton)) {
        mOperationButton->disappear();

        if (!MR::isDead(mFileInfo)) {
            mFileInfo->slideBack();
        }
    }

    if (!MR::isDead(mFileInfo)) {
        mFileInfo->disappear();
    }

    if (!mBackButton->isHidden() && mBackButton->_24 == 0) {
        mBackButton->disappear();
    }

    if (!MR::isDead(mBrosButton)) {
        mBrosButton->disappear();
    }
}

bool FileSelector::isHiddenAllLayout() const {
    return MR::isDead(mOperationButton) && MR::isDead(mFileInfo) && mBackButton->isHidden() && MR::isDead(mBrosButton);
}

void FileSelector::updateFileInfo() {
    if (_C0 != nullptr) {
        if (_BC != _C0) {
            if (_BC != nullptr) {
                clearPointing();
                mFileInfo->disappear();
            }

            if (_C0->isExist()) {
                setFileInfo(_C0->_140);
                mFileInfo->appear();
                mFileInfo->forceChange();
            }

            _BC = _C0;
            _BC->onPointing();
        }
    } else if (_BC != nullptr) {
        clearPointing();
        mFileInfo->disappear();
    }
}

void FileSelector::appearAllIndex() {
    for (int i = 0; i < mItems->getObjNum(); i++) {
        static_cast< FileSelectItem* >(mItems->getActor(i))->appearIndex();
    }
}

void FileSelector::disappearAllIndex() {
    for (int i = 0; i < mItems->getObjNum(); i++) {
        static_cast< FileSelectItem* >(mItems->getActor(i))->disappearIndex();
    }
}

void FileSelector::invalidateSelectAll() {
    for (int i = 0; i < mItems->getObjNum(); i++) {
        static_cast< FileSelectItem* >(mItems->getActor(i))->invalidateSelect();
    }
}

void FileSelector::validateSelectAll() {
    for (int i = 0; i < mItems->getObjNum(); i++) {
        static_cast< FileSelectItem* >(mItems->getActor(i))->validateSelect();
    }
}

void FileSelector::initUserFile() {
    for (int i = 0; i < USER_FILE_NUM; i++) {
        GameSequenceFunction::restoreUserFile(&mUserFile[i], i + 1);
    }

    checkAllComplete();
}

void FileSelector::restoreUserFile() {
    for (int i = 0; i < USER_FILE_NUM; i++) {
        GameSequenceFunction::restoreUserFile(&mUserFile[i], i + 1, mUserFile[i].mIsPlayerMario);
    }

    checkAllComplete();
}

void FileSelector::checkAllComplete() {
    bool isPlayerMario;

    for (int i = 0; i < USER_FILE_NUM; i++) {
        isPlayerMario = mUserFile[i].mIsPlayerMario;
        _CC[i] = false;

        if (!isPlayerMario) {
            GameSequenceFunction::restoreUserFile(&mUserFile[i], i + 1, true);
        }

        if (mUserFile[i].isPowerStarGetFinalChallengeGalaxy()) {
            GameSequenceFunction::restoreUserFile(&mUserFile[i], i + 1, false);

            if (mUserFile[i].isPowerStarGetFinalChallengeGalaxy()) {
                _CC[i] = true;
            }
        }

        if (isPlayerMario != mUserFile[i].mIsPlayerMario) {
            GameSequenceFunction::restoreUserFile(&mUserFile[i], i + 1, isPlayerMario);
        }
    }
}

void FileSelector::onPoint(FileSelectItem* pItem) {
    if (!mBackButton->isHidden() && mBackButton->isPointing()) {
        return;
    }

    if (_C0 != nullptr) {
        if (_C0->_140 > pItem->_140) {
            _C0 = pItem;
        }
    } else {
        _C0 = pItem;
    }
}

void FileSelector::onSelect(FileSelectItem* pItem) {
    if (isNerve(GET_NERVE(FileSelector, FileSelectorNrvCopySelect))) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopyConfirmStart));
    } else if (isNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect))) {
        if (!mBackButton->isHidden() && !mBackButton->_24) {   // menuback32: (the heads' Back prompt goes while the file's own buttons come)
            mBackButton->disappear();
        }

        if (pItem->isNew()) {
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvCreateConfirmStart));
        } else {
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirmStart));
        }
    } else {
        return;
    }

    _B4 = pItem;

    MR::startSystemSE("SE_SY_GALAXY_SELECTED");
    playSelectedME();
}

void FileSelector::clearPointing() {
    if (_BC == nullptr) {
        return;
    }

    _BC->offPointing();
    _BC = nullptr;
}

namespace {
    inline OSTime getUserFileLastModified(const FileSelector* pSelector, s32 id) {
        return pSelector->mUserFile[id - 1].getLastModified();
    }

    inline bool isUserFileViewCompleteEnding(const FileSelector* pSelector, s32 id) {
        return pSelector->mUserFile[id - 1].isViewCompleteEnding();
    }

    inline bool isUserFileViewNormalEnding(const FileSelector* pSelector, s32 id) {
        return pSelector->mUserFile[id - 1].isViewNormalEnding();
    }

    inline s32 getUserFileStarPieceNum(const FileSelector* pSelector, s32 id) {
        return pSelector->mUserFile[id - 1].getStarPieceNum();
    }

    inline s32 getUserFilePowerStarNum(const FileSelector* pSelector, s32 id) {
        return pSelector->mUserFile[id - 1].getPowerStarNum();
    }

    inline void copyIconMiiName(const FileSelector* pSelector, u16* pName, s32 id) {
        FileSelectIconID iconId = FileSelectIconID();

        pSelector->getIconId(&iconId, id);
        FileSelectFunc::copyMiiName(pName, iconId);
    }
};  // namespace

void FileSelector::setFileInfo(s32 id) {
    OSCalendarTime td;
    u16 nameBuffer[RFL_NAME_LEN + 1];
    wchar_t dateBuffer[32];
    wchar_t timeBuffer[32];

    if (static_cast< FileSelectItem* >(mItems->getActor(::getItemArrayIndex(id)))->_146) {
        FileSelectFunc::copyMiiName(nameBuffer, FileSelectIconID());
    } else {
        ::copyIconMiiName(this, nameBuffer, id);
    }

    OSTicksToCalendarTime(::getUserFileLastModified(this, id), &td);

    MR::makeDateString(dateBuffer, ARRAY_SIZE(dateBuffer), td.year, td.mon + 1, td.mday);
    MR::makeTimeString(timeBuffer, ARRAY_SIZE(timeBuffer), td.hour, td.min);

    bool isViewCompleteEnding = ::isUserFileViewCompleteEnding(this, id);
    bool isViewNormalEnding = ::isUserFileViewNormalEnding(this, id);
    s32 starPieceNum = ::getUserFileStarPieceNum(this, id);
    s32 powerStarNum = ::getUserFilePowerStarNum(this, id);
    s32 missCount = getMissCount(id);
    bool isUserFileMario = !isUserFileLuigi(id);

    mFileInfo->setInfo(nameBuffer, id, powerStarNum, starPieceNum, isUserFileMario, isViewNormalEnding, isViewCompleteEnding, dateBuffer, timeBuffer,
                       missCount);
}

bool FileSelector::checkSelectedBackButton() {
    if (mBackButton->isHidden()) {
        return false;
    }

    if (mBackButton->_24) {
        return true;
    }

    if (MR::testSystemTriggerB()) {
        MR::startSystemSE("SE_SY_GALAXY_DECIDE_CANCEL");
        mBackButton->disappear();

        return true;
    }

    return false;
}

void FileSelector::goToNearPoint() {
    calcBasePos(-16000.0f);
    mCameraController->goToNearPoint(_98[::getItemArrayIndex(_B4->_140)]);
}

namespace {
    inline f32 calcSin(f32 angle) {
        f32 r = sin(angle);
        return r;
    }

    inline f32 calcCos(f32 angle) {
        f32 r = cos(angle);
        return r;
    }

    class RotateMtx : public TPos3f {
    public:
        f32& ref(int x, int y) {
            return mMtx[x][y];
        }

        void makeRotate(const TVec3f& rAxis, f32 angle) {
            zeroTrans();
            setRotate(rAxis, angle);
        }

        void setRotate(const TVec3f& rAxis, f32 angle) {
            TVec3f vec;
            vec.normalize(rAxis);

            f32 s = calcSin(angle);
            f32 c = calcCos(angle);

            f32 negc = 1.0f - c;

            f32 x, y, z;

            x = vec.x;
            y = vec.y;
            z = vec.z;

            f32 xx, yy, zz;
            xx = x * x;
            yy = y * y;
            zz = z * z;

            ref(0, 0) = c + negc * xx;
            ref(0, 1) = negc * x * y - s * z;
            ref(0, 2) = negc * x * z + s * y;
            ref(1, 0) = negc * x * y + s * z;
            ref(1, 1) = c + negc * yy;
            ref(1, 2) = negc * y * z - s * x;
            ref(2, 0) = negc * x * z - s * y;
            ref(2, 1) = negc * y * z + s * x;
            ref(2, 2) = c + negc * zz;
        }
    };
}

#pragma push
#pragma opt_prelinearize off
void FileSelector::calcBasePos(f32 offset) {
    f32 thetaStep = 2.0f * PI / USER_FILE_NUM;
    TPos3f translationMtx;
    TPos3f& translation = translationMtx;
    translation.makeTrans(0.0f, offset, 0.0f);

    RotateMtx rotation;
    rotation.makeRotate(TVec3f(1.0f, 0.0f, 0.0f), ::sSlopeDegree * PI / 180.0f);

    TPos3f transform;
    transform.concat(translation, rotation);

    for (int i = 0; i < USER_FILE_NUM; i++) {
        if (_B4 != nullptr && _B4 == mItems->getActor(i)) {
            continue;
        }

        f32 theta = static_cast< f32 >(-(i + 4)) * thetaStep - ::sItemThetaOffset[i] * MR::pi() / 180.0f;
        f32 cosTheta = MR::cos(theta);
        f32 sinTheta = MR::sin(theta);
        _98[i].set(::sItemPosRadius * cosTheta, 0.0f, ::sItemPosRadius * sinTheta);
        transform.mult(_98[i], _98[i]);
    }
}
#pragma pop

namespace {
    inline void initFileItem(FileSelector* pSelector, FileSelectItem* pItem) {
        s32 id = pItem->_140;

        if (!pSelector->mUserFile[id - 1].isCreated()) {
            return;
        }

        u32 tempIconId;
        RFLCreateID tempMiiId;
        FileSelectIconID iconId = FileSelectIconID();

        if (pSelector->mUserFile[id - 1].getIconId(&tempIconId)) {
            iconId.setFellowID(pSelector->getUserFileFellowID(id));
        } else if (pSelector->mUserFile[id - 1].getMiiId(&tempMiiId)) {
            if (::getMiiFacePartsHolder()->isError()) {
                pItem->_146 = true;
            } else if (pSelector->isUserFileMiiIdValid(id)) {
                u32 miiIndex = pSelector->getUserFileMiiIndex(id);

                iconId.setMiiIndex(miiIndex);
            } else {
                pItem->_146 = true;
            }
        }

        pItem->forceChange(iconId, pSelector->_CC[id - 1]);
    }
};  // namespace

void FileSelector::initAllItems() {
    for (int i = 0; i < USER_FILE_NUM; i++) {
        ::initFileItem(this, static_cast< FileSelectItem* >(mItems->getActor(i)));
    }
}

void FileSelector::validateRotateAllItems() {
    for (int i = 0; i < mItems->getObjNum(); i++) {
        static_cast< FileSelectItem* >(mItems->getActor(i))->validateRotate();
    }
}

FileSelectIconID::EFellowID FileSelector::getUserFileFellowID(s32 id) const {
    u32 iconId;

    if (mUserFile[id - 1].getIconId(&iconId)) {
        FileSelectIconID::EFellowID fellowId = FileSelectIconID::Mario;

        if (iconId <= 5) {
            fellowId = static_cast< FileSelectIconID::EFellowID >(iconId - 1);
        }

        return fellowId;
    }

    return FileSelectIconID::Mario;
}

bool FileSelector::isUserFileMiiIdValid(s32 id) const {
    RFLCreateID createId;
    u16 index;

    if (mUserFile[id - 1].getMiiId(&createId)) {
        if (RFLSearchOfficialData(&createId, &index) == TRUE) {
            return RFLIsAvailableOfficialData(index) == TRUE;
        }
    }

    return false;
}

u16 FileSelector::getUserFileMiiIndex(s32 id) const {
    RFLCreateID createId;
    u16 index;

    if (mUserFile[id - 1].getMiiId(&createId)) {
        if (RFLSearchOfficialData(&createId, &index)) {
            return index;
        }
    }

    return 0;
}

bool FileSelector::isUserFileCorrupted(s32 id) const {
    id--;

    bool corrupted = false;

    if (mUserFile[id].mIsGameDataCorrupted || mUserFile[id].mIsConfigDataCorrupted) {
        corrupted = true;
    }

    return corrupted;
}

bool FileSelector::isUserFileAppearLuigi(s32 id) const {
#ifdef TARGET_PC
    // Luigi can be chosen for every file, new ones included, without first
    // finishing the game with Mario: the Mario/Luigi switch shows on each
    // file's start screen, and the Luigi icon in the icon choice.
    return true;
#else
    id--;

    return !mUserFile[id].mIsPlayerMario || mUserFile[id].isViewCompleteEnding();
#endif
}

bool FileSelector::isUserFileLuigi(s32 id) const {
    id--;

    return !mUserFile[id].mIsPlayerMario;
}

void FileSelector::setUserFileMario(s32 id, bool isMario) NO_INLINE {
    id--;

    mUserFile[id].mIsPlayerMario = isMario;
}

void FileSelector::storeSetMiiIdUserFile(s32 id, const FileSelectIconID& rIconId) {
    if (rIconId.isFellow()) {
        u32 fellowId = rIconId.getFellowID() + 1;

        GameSequenceFunction::storeMiiOrIconIdUserFileSequence(id, nullptr, &fellowId);
    } else {
        getMiiId(mMiiId, rIconId);
        GameSequenceFunction::storeMiiOrIconIdUserFileSequence(id, mMiiId, nullptr);
    }

    GameSequenceFunction::startSaveAllUserFileSequence();
}

void FileSelector::getMiiId(RFLCreateID* pCreateId, const FileSelectIconID& rIconId) const {
    RFLAdditionalInfo additionalInfo;
    u16 index = rIconId.getMiiIndex();

    if (RFLGetAdditionalInfo(&additionalInfo, RFLDataSource_Official, nullptr, index) == RFLErrcode_Success) {
        *pCreateId = additionalInfo.createID;
    }
}

void FileSelector::getIconId(FileSelectIconID* pIconId, s32 id) const {
    u32 iconId;
    RFLCreateID miiId;

    if (mUserFile[id - 1].getIconId(&iconId)) {
        FileSelectIconID::EFellowID fellowId = getUserFileFellowID(id);

        pIconId->setFellowID(fellowId);
    } else if (mUserFile[id - 1].getMiiId(&miiId) && isUserFileMiiIdValid(id)) {
        u16 miiIndex = getUserFileMiiIndex(id);

        pIconId->setMiiIndex(miiIndex);
    } else {
        pIconId->setFellowID(FileSelectIconID::Mario);
    }
}

s32 FileSelector::getMissCount(s32 id) const {
    if (!_CC[id - 1]) {
        return -1;
    }

    return mUserFile[id - 1].getPlayerMissNum();
}

void FileSelector::playSelectedME() {
    switch (MR::getRandom(0, 4)) {
    case 0:
        MR::startSystemME("ME_ASTRO_DOME_SELECT1");
        break;
    case 1:
        MR::startSystemME("ME_ASTRO_DOME_SELECT2");
        break;
    case 2:
        MR::startSystemME("ME_ASTRO_DOME_SELECT3");
        break;
    case 3:
        MR::startSystemME("ME_ASTRO_DOME_SELECT4");
        break;
    default:
        break;
    }
}

void FileSelector_FORCE_MATCH() {
    MR::startSystemME("ME_ASTRO_DOME_CALCEL1");
    MR::startSystemME("ME_ASTRO_DOME_CALCEL2");
    MR::startSystemME("ME_ASTRO_DOME_CALCEL3");
    MR::startSystemME("ME_ASTRO_DOME_CALCEL4");
    MR::startSystemME("ME_ASTRO_DOME_CALCEL5");
}

void FileSelector::updateBgm() {
    if (mCameraController == nullptr) {
        return;
    }

    s32 state = 0;
    u32 stateChangeFrames = 0;

    if (mCameraController->isToOrAtFarPoint()) {
        state = ::sBgmFarState;
        stateChangeFrames = ::sBgmFarStateChangeFrames;
    } else if (mCameraController->isToOrAtNearPoint()) {
        state = ::sBgmNearState;
        stateChangeFrames = ::sBgmNearStateChangeFrames;
    }

    if (mBgmState == state) {
        return;
    }

    MR::setStageBGMState(state, stateChangeFrames);

    mBgmState = state;
}

void FileSelector::exeWaitBind() {
    mPosition.set(*MR::getPlayerPos());
}

#ifdef TARGET_PC
extern "C" int port_test_reload_file(void);  // (GameScene.cpp: PETARI_RELOAD, test only; 0 = off)
extern "C" void port_test_reload_done(void);
extern "C" void port_log_summary(const char* fmt, ...);
#endif

void FileSelector::exeTitle() {
    if (MR::isFirstStep(this)) {
        // MP3 entry: back from a multiplayer session started on the entry screen: that screen at once (no title)
        bool skipTitle = MpEntry::skipTitle();
#ifdef TARGET_PC
        skipTitle = skipTitle || port_test_reload_file() != 0;  // (PETARI_RELOAD: no hands to press A + B)
#endif
        if (!skipTitle) mTitle->appear();
        MR::deactivateDefaultGameLayout();
        MR::startStarPointerModeTitle(this);
        MR::resetCameraMan();
    }

    mTitle->updateNerve();

    if (mTitle->isActive()) {
        return;
    }

#ifdef TARGET_PC
    if (port_test_reload_file() != 0) {  // (PETARI_RELOAD: straight to the file planets)
        if (::getMiiFacePartsHolder()->isInitEnd()) {
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitleEnd));
        }
        return;
    }
#endif

    // MP3 entry: Single Player / Multiplayer before the heads (SMG_MP_MENU=0: STEP_SINGLE at once, as before)
    s32 mpFile = 0;
    switch (MpEntry::fileSelectStep(mManual, &mpFile)) {
    case MpEntry::STEP_WAIT:
        return;
    case MpEntry::STEP_TITLE:
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitle));
        return;
    case MpEntry::STEP_LAUNCH:   // the Multiplayer menu's session: load its file the way "Play This File" does
        sMpLaunchFile = mpFile;
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvDemoStartWait));
        return;
    default:
        break;
    }

    if (::getMiiFacePartsHolder()->isInitEnd()) {
        if (::getMiiFacePartsHolder()->isError()) {
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvRFLError));
        } else {
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitleEnd));
        }
    } else {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvRFLWait));
    }
}

void FileSelector::exeTitleEnd() {
    if (MR::isFirstStep(this)) {
        mCameraController->goToFarPoint();
        calcBasePos(0.0f);
        appearAllItems();
        initAllItems();
        mMiiSelect->collectValidMiiIndex();
        invalidateSelectAll();
        MR::startStarPointerModeFileSelect(this);
        if (!MpEntry::bgmStarted()) {   // MP3 entry: (the entry screen started it already)
            MR::startStageBGM("MBGM_FILE_SELECT", false);
        }
    }

    if (mCameraController->isAtFarPoint()) {
        validateRotateAllItems();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect));
    }
}

void FileSelector::exeRFLError() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindow->appear("RFL_02", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
    }

    if (MR::isDead(mSysInfoWindow)) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitleEnd));
    }
}

void FileSelector::exeRFLWait() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindowMini->appear("RFL_01", SysInfoWindow::Type_Blocking, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
    }

    if (!::getMiiFacePartsHolder()->isInitEnd()) {
        return;
    }

    if (!mSysInfoWindowMini->isWait()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvRFLWaitEnd));
}

void FileSelector::exeRFLWaitEnd() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindowMini->disappear();
    }

    if (MR::isDead(mSysInfoWindowMini)) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitleEnd));
    }
}

void FileSelector::exeFileSelectStart() {
    if (MR::isFirstStep(this)) {
        mCameraController->goToFarPoint();
        calcBasePos(0.0f);
    }

    if (mCameraController->isAtFarPoint()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect));
    }
}

void FileSelector::exeFileSelect() {
#ifdef TARGET_PC
    // PETARI_RELOAD: two seconds on the planets, then the chosen file as "Play This File" (FileConfirm's yes) goes on.
    if (const int want = port_test_reload_file()) {
        if (MR::isGreaterStep(this, 120)) {
            port_test_reload_done();
            for (int i = 0; i < mItems->getObjNum(); i++) {
                FileSelectItem* pItem = static_cast< FileSelectItem* >(mItems->getActor(i));
                if (pItem->_140 == want && pItem->isExist()) {
                    _B4 = pItem;
                    port_log_summary("test: PETARI_RELOAD: playing file %d", want);
                    setNerve(GET_NERVE(FileSelector, FileSelectorNrvDemoStartWait));
                    return;
                }
            }
            port_log_summary("test: PETARI_RELOAD: there is no file %d in the save: staying on the file select", want);
        }
    }
#endif
    if (MR::isFirstStep(this)) {
        MpEntry::flushChoice();   // MP3 entry: a remembered Single Player choice is written to mp.cfg now that the file list is up (a bool test when nothing waits)
        validateSelectAll();
        appearAllIndex();
        MR::activeStarPointerGuidance();
        // menuback32: the heads have a Back now (the entry screen is before them): the game's round Back button is the prompt
        if (MpEntry::headsBackAllowed()) {
            mBackButton->appear();
        }
    } else {
        updateFileInfo();
    }

    MR::requestFileSelectGuidance();

    // menuback32: B, or the round Back button (touch / pointer): back to the entry screen (checkSelectedBackButton: the cancel sound is the game's)
    if (!MR::isFirstStep(this) && MpEntry::headsBackAllowed() && checkSelectedBackButton()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvBackToEntry));
    }
}

void FileSelector::exeBackToEntry() {
    if (MR::isFirstStep(this)) {
        // nothing is picked and nothing written: the heads go quiet and the game's fade closes over them
        clearPointing();
        invalidateSelectAll();
        disappearAllIndex();
        disappearAllLayout();
        MR::deactiveStarPointerGuidance();
        MR::closeWipeFade(::sBackToEntryWipeFrames);
    }

    if (!MR::isWipeBlank()) {
        return;
    }

#ifdef TARGET_PC
    // rev32 F1: nothing is picked now: the next session must not take the name and icon of a file pointed before this Back
    _B4 = nullptr;
    _B8 = nullptr;
#endif
    // under the closed wipe: the title's camera and the title nerve (its first step shows the entry screen, not the title text), and the wipe opens
    mCameraController->goToTitle();
    MpEntry::headsBack();
    MR::openWipeFade(::sBackToEntryWipeFrames);
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvTitle));
}

void FileSelector::exeFileConfirmStart() {
    if (MR::isFirstStep(this)) {
        goToNearPoint();
        invalidateSelectAll();
        disappearAllIndex();
        _B4->turnToFront(40);
    }

    if (!mCameraController->isAtNearPoint()) {
        return;
    }

    if (isUserFileCorrupted(_B4->_140)) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileBroken));
    } else if (_B4->_146 != 0) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirmMiiDeleteWarningStart));
    } else {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
    }
}

void FileSelector::exeFileConfirmMiiDeleteWarningStart() {
    if (MR::isFirstStep(this)) {
        disappearAllLayout();
    }

    if (isHiddenAllLayout()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirmMiiDeleteWarning));
    }
}

void FileSelector::exeFileConfirmMiiDeleteWarning() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindowMini->appear("System_FileSelect009", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
    }

    if (MR::isDead(mSysInfoWindowMini)) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirmMiiDeleteSave));
    }
}

void FileSelector::exeFileConfirmMiiDeleteSave() {
    if (MR::isFirstStep(this)) {
        u32 tempIconId = 1;

        GameSequenceFunction::startSetMiiOrIconIdUserFileSequence(_B4->_140, nullptr, &tempIconId);
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    _B4->_146 = 0;

    restoreUserFile();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
}

void FileSelector::exeFileConfirm() {
    if (MR::isFirstStep(this)) {
        mOperationButton->appear();
        mBackButton->appear();

        if (isUserFileAppearLuigi(_B4->_140)) {
            bool isAppear = !isUserFileLuigi(_B4->_140);

            mBrosButton->appear(isAppear);
        }

        if (MR::isDead(mFileInfo)) {
            setFileInfo(_B4->_140);
            mFileInfo->appear();
            mFileInfo->forceChange();
        }

        mFileInfo->slide();
    }

    if (!MR::isDead(mBrosButton) && mBrosButton->isSelected()) {
        s32 id = _B4->_140;

        if (mBrosButton->isSelectedMario()) {
            setUserFileMario(id, true);
        } else {
            setUserFileMario(id, false);
        }

        restoreUserFile();
        setFileInfo(id);
        mFileInfo->change();
        mBrosButton->resume();
    }

    if (!checkSelectedBackButton()) {
        return;
    }

    disappearAllLayout();
    clearPointing();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelectStart));
}

void FileSelector::exeDemoStartWait() {
    if (MR::isFirstStep(this)) {
        MR::startSystemSE("SE_SY_FILE_SELECTED");
        MR::stopStageBGM(90);
        disappearAllLayout();
        MR::closeWipeFade(60);
    }

    if (!MR::isWipeBlank()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvDemo));
}

void FileSelector::exeDemo() {
    if (MR::isFirstStep(this)) {
        MpSaveGame::fileSelectClosed();   // MP3 savefix: a game starts: the file select's cache no longer matters
        s32 id = _B4 != nullptr ? _B4->_140 : 0;   // MP3 entry: (from the entry screen no file was pointed)
        // MP3: a multiplayer session loads its own user file (the save module has switched the save root); entry: its cached copy
        // here is re-read from the save image now (a co-op file, or the host's own file), so its character is the file's own
        if (sMpLaunchFile > 0) {
            id = sMpLaunchFile;
            sMpLaunchFile = 0;
            sMpLoadedFile = id;
            GameSequenceFunction::restoreUserFile(&mUserFile[id - 1], id);
        }
        bool isStartLoadSequence = !isUserFileLuigi(id);

        GameSequenceFunction::startGameDataLoadSequence(id, isStartLoadSequence);
        MR::stopStageBGM(90);
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    wchar_t name[RFL_NAME_LEN + 1];
    FileSelectIconID iconId = FileSelectIconID();
    const s32 nameId = _B4 != nullptr ? _B4->_140 : sMpLoadedFile;   // MP3 entry: the loaded file's name (no file was pointed)

    getIconId(&iconId, nameId);

    if (iconId.isMii()) {
        FileSelectFunc::copyMiiName(reinterpret_cast< u16* >(name), iconId);
    } else if (isUserFileLuigi(nameId)) {
        const wchar_t* pMessage = MR::getGameMessageDirect(::cLuigiNameMessageID);

        MR::copyString(name, pMessage, ARRAY_SIZE(name));
    } else {
        const wchar_t* pMessage = MR::getGameMessageDirect(::cMarioNameMessageID);

        MR::copyString(name, pMessage, ARRAY_SIZE(name));
    }

    GameSequenceFunction::reserveUserName(name);
#ifdef TARGET_PC
    if (mp_active() && !MpFlowHooks::fileSelectMayAsk()) return;   // touches: a guest waits for the host's move without asking every frame
#endif
    MR::requestChangeStageInGameAfterLoadingGameData();
}

void FileSelector::exeCreateConfirmStart() {
    if (MR::isFirstStep(this)) {
        goToNearPoint();
        invalidateSelectAll();
        disappearAllIndex();
    }

    if (!mCameraController->isAtNearPoint()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCreateConfirm));
}

void FileSelector::exeCreateConfirm() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindow->appear("System_FileSelect001", SysInfoWindow::Type_YesNo, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
        mSysInfoWindow->setYesNoSelectorSE("SE_SY_BUTTON_CURSOR_ON", "SE_SY_FILE_SEL_NEW_FILE", "SE_SY_TALK_SELECT_NO");
    }

    if (!MR::isDead(mSysInfoWindow)) {
        return;
    }

    mSysInfoWindow->resetYesNoSelectorSE();

    if (mSysInfoWindow->isSelectedYes()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvCreate));
    } else {
        clearPointing();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelectStart));
    }
}

void FileSelector::exeCreate() {
    if (MR::isFirstStep(this)) {
        GameSequenceFunction::startCreateUserFileSequence(_B4->_140);
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    if (GameSequenceFunction::isSuccessSaveDataHandleSequence()) {
        restoreUserFile();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStartFirst));
    } else {
        clearPointing();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelectStart));
    }
}

void FileSelector::exeCopyWait() {
    if (MR::isFirstStep(this)) {
        MR::startSystemSE("SE_SY_FILE_SEL_UPPER_DECIDE");

        _B8 = _B4;

        disappearAllLayout();
        clearPointing();
        mCameraController->goToFarPoint();
        calcBasePos(0.0f);
    }

    if (!mCameraController->isAtFarPoint()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopySelect));
}

void FileSelector::exeCopySelect() {
    if (MR::isFirstStep(this)) {
        validateSelectAll();
        _B8->invalidateSelect();
        mBackButton->appear();
        appearAllIndex();
        MR::activeStarPointerGuidance();
        mSelectEffect[::getItemArrayIndex(_B8->_140)].appear();
    }

    MR::requestFileSelectCopyGuidance();
    updateFileInfo();

    if (mBackButton->isPointing()) {
        clearPointing();
        mFileInfo->disappear();
    }

    if (!checkSelectedBackButton()) {
        return;
    }

    invalidateSelectAll();
    mSelectEffect[::getItemArrayIndex(_B8->_140)].disappear();
    mInfoMessage->disappear();
    MR::deactiveStarPointerGuidance();
    setFileInfo(_B4->_140);
    mFileInfo->appear();
    mFileInfo->forceChange();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirmStart));
}

void FileSelector::exeCopyConfirmStart() {
    if (MR::isFirstStep(this)) {
        disappearAllLayout();
        invalidateSelectAll();
        mSelectEffect[::getItemArrayIndex(_B8->_140)].disappear();
    }

    if (!isHiddenAllLayout()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopyConfirm));
}

void FileSelector::exeCopyConfirm() {
    if (MR::isFirstStep(this)) {
        clearPointing();

        if (_B4->isNew()) {
            mSysInfoWindow->appear("System_FileSelect016", SysInfoWindow::Type_YesNo, SysInfoWindow::TextPos_Center,
                                   SysInfoWindow::MessageType_System);
        } else {
            mSysInfoWindow->appear("System_FileSelect014", SysInfoWindow::Type_YesNo, SysInfoWindow::TextPos_Center,
                                   SysInfoWindow::MessageType_System);
        }

        mSysInfoWindow->setTextBoxArgNumber(_B8->_140, 0);
        mSysInfoWindow->setTextBoxArgNumber(_B4->_140, 1);
    }

    if (!MR::isDead(mSysInfoWindow)) {
        return;
    }

    if (mSysInfoWindow->isSelectedYes()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopySave));
    } else {
        _B4 = _B8;

        setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopySelect));
    }
}

void FileSelector::exeCopySave() {
    if (MR::isFirstStep(this)) {
        if (isUserFileLuigi(_B8->_140)) {
            setUserFileMario(_B4->_140, false);
        } else {
            setUserFileMario(_B4->_140, true);
        }

        if (_B4->isNew()) {
            GameSequenceFunction::startCopyUserFileSequence(_B4->_140, _B8->_140);
        } else {
            GameSequenceFunction::storeCopyUserFileSequence(_B4->_140, _B8->_140);
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopySaveMii));
            return;
        }
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopyDemo));
}

void FileSelector::exeCopySaveMii() {
    if (MR::isFirstStep(this)) {
        RFLCreateID createId;

        if (_B4->_146 && mUserFile[_B4->_140 - 1].getMiiId(&createId)) {
            GameSequenceFunction::storeMiiOrIconIdUserFileSequence(_B4->_140, &createId, nullptr);
            GameSequenceFunction::startSaveAllUserFileSequence();
        } else {
            FileSelectIconID iconId = FileSelectIconID();

            _B4->copyIconID(&iconId);
            storeSetMiiIdUserFile(_B4->_140, iconId);
        }
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopyDemo));
}

void FileSelector::exeCopyDemo() {
    if (MR::isFirstStep(this)) {
        MR::startSystemSE("SE_SY_FILE_SEL_COPY");
        restoreUserFile();

        FileSelectIconID iconId = FileSelectIconID();

        getIconId(&iconId, _B4->_140);
        _B4->change(iconId, _CC[_B4->_140 - 1]);
        mBackButton->disappear();
        mInfoMessage->disappear();
        invalidateSelectAll();
    }

    if (!_B4->isExist()) {
        return;
    }

    clearPointing();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelect));
}

void FileSelector::exeCopyRejectStart() {
    if (MR::isFirstStep(this)) {
        disappearAllLayout();
    }

    if (!isHiddenAllLayout()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvCopyReject));
}

void FileSelector::exeCopyReject() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindowMini->appear("System_FileSelect003", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
        MR::startSystemSE("SE_SY_FILE_SEL_NG");
    }

    if (!MR::isDead(mSysInfoWindowMini)) {
        return;
    }

    mOperationButton->shiftSelect();
    setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
}

void FileSelector::exeMiiWait() {
    if (MR::isFirstStep(this)) {
        MR::startSystemSE("SE_SY_FILE_SEL_UPPER_DECIDE");
    }

    if (!mBackButton->isHidden()) {
        return;
    }

    if (!MR::isDead(mFileInfo)) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStart));
}

void FileSelector::exeMiiTip() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindow->appear("System_FileSelect004", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
        clearPointing();
        mFileInfo->disappear();
    }

    if (!MR::isDead(mSysInfoWindow)) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStart));
}

void FileSelector::exeMiiSelectStart() {
    if (MR::isFirstStep(this)) {
        if (isNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStart))) {
            FileSelectIconID iconId = FileSelectIconID();

            _B4->copyIconID(&iconId);
            mMiiSelect->prohibitIcon(iconId);
        } else {
            mIsMiiSelectStartFirst = true;

            mMiiSelect->admitIcon();
        }

        if (isUserFileAppearLuigi(_B4->_140)) {
            mMiiSelect->validateAllSpecialMii();
        } else {
            mMiiSelect->invalidateSpecialMii(FileSelectIconID::Luigi);
        }

        mMiiSelect->appear();
    }

    if (mMiiSelect->isAppearing()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelect));
}

void FileSelector::exeMiiSelect() {
    if (MR::isFirstStep(this)) {
        if (!mIsMiiSelectStartFirst) {
            mBackButton->appear();
        }
    }

    if (mMiiSelect->isDummySelected()) {
        MR::startSystemSE("SE_SY_FILE_SEL_MII_SELECTED");
        mMiiSelect->disappear();

        if (!mBackButton->isHidden()) {
            mBackButton->disappear();
        }

        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiInfoStart));
    } else if (mMiiSelect->isSelected()) {
        MR::startSystemSE("SE_SY_FILE_SEL_MII_SELECTED");
        mMiiSelect->disappear();

        if (!mBackButton->isHidden()) {
            mBackButton->disappear();
        }

        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiConfirmWait));
    } else if (checkSelectedBackButton()) {
        mMiiSelect->disappear();
        mBackButton->disappear();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiCancel));
    }
}

void FileSelector::exeMiiCancel() {
    if (!MR::isDead(mMiiSelect)) {
        return;
    }

    if (!mBackButton->isHidden()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
}

void FileSelector::exeMiiConfirmWait() {
    if (!MR::isDead(mMiiSelect)) {
        return;
    }

    if (!mBackButton->isHidden()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiConfirm));
}

void FileSelector::exeMiiConfirm() {
    if (MR::isFirstStep(this)) {
        if (mIsMiiSelectStartFirst) {
            mSysInfoWindow->appear("System_FileSelect013", SysInfoWindow::Type_YesNo, SysInfoWindow::TextPos_Bottom,
                                   SysInfoWindow::MessageType_System);
        } else {
            mSysInfoWindow->appear("System_FileSelect005", SysInfoWindow::Type_YesNo, SysInfoWindow::TextPos_Bottom,
                                   SysInfoWindow::MessageType_System);
        }

        u16 name[RFL_NAME_LEN + 1];
        FileSelectIconID iconId = FileSelectIconID();

        mMiiSelect->getSelectedID(&iconId);
        FileSelectFunc::copyMiiName(name, iconId);
        mMiiConfirmIcon->appear(mMiiSelect->getSelectedMiiTexMap(), reinterpret_cast< wchar_t* >(name));
        mSysInfoWindow->setYesNoSelectorSE("SE_SY_BUTTON_CURSOR_ON", "SE_SY_FILE_SEL_MII_CHANGE", "SE_SY_TALK_SELECT_NO");
    }

    if (!mMiiConfirmIcon->isDisappear() && mSysInfoWindow->isDisappear()) {
        mMiiConfirmIcon->disappear();
    }

    if (!MR::isDead(mSysInfoWindow)) {
        return;
    }

    mSysInfoWindow->resetYesNoSelectorSE();

    if (mSysInfoWindow->isSelectedYes()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiCreateWait));
    } else if (mIsMiiSelectStartFirst) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStartFirst));
    } else {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStart));
    }
}

void FileSelector::exeMiiCreateWait() {
    if (MR::isFirstStep(this)) {
        FileSelectIconID iconId = FileSelectIconID();

        mMiiSelect->getSelectedID(&iconId);
        storeSetMiiIdUserFile(_B4->_140, iconId);

        mIsMiiSelectStartFirst = false;
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiCreateDemo));
}

void FileSelector::exeMiiCreateDemo() {
    if (MR::isFirstStep(this)) {
        restoreUserFile();

        s32 id = _B4->_140;
        FileSelectIconID iconId = FileSelectIconID();

        mMiiSelect->getSelectedID(&iconId);
        _B4->change(iconId, _CC[id - 1]);
        setFileInfo(id);
    }

    if (!_B4->isExist()) {
        return;
    }

    FileSelectIconID iconId = FileSelectIconID();

    mMiiSelect->getSelectedID(&iconId);

    if (iconId.isMii()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiCaution));
    } else {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
    }
}

void FileSelector::exeMiiCaution() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindowMini->appear("System_FileSelect006", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
    }

    if (MR::isDead(mSysInfoWindowMini)) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
    }
}

void FileSelector::exeMiiInfoStart() {
    if (!MR::isDead(mMiiSelect)) {
        return;
    }

    if (!mBackButton->isHidden()) {
        return;
    }

    setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiInfo));
}

void FileSelector::exeMiiInfo() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindowMini->appear("System_FileSelect015", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
    }

    if (!MR::isDead(mSysInfoWindowMini)) {
        return;
    }

    if (mIsMiiSelectStartFirst) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStartFirst));
    } else {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvMiiSelectStart));
    }
}

void FileSelector::exeDeleteConfirmStart() {
    if (MR::isFirstStep(this)) {
        MR::startSystemSE("SE_SY_FILE_SEL_UPPER_DECIDE");
        disappearAllLayout();
    }

    if (isHiddenAllLayout()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvDeleteConfirm));
    }
}

void FileSelector::exeDeleteConfirm() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindow->setYesNoSelectorSE("SE_SY_BUTTON_CURSOR_ON", "SE_SY_FILE_SEL_DELETE", "SE_SY_TALK_SELECT_NO");
        mSysInfoWindow->appear("System_FileSelect007", SysInfoWindow::Type_YesNo, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
    }

    if (!MR::isDead(mSysInfoWindow)) {
        return;
    }

    mSysInfoWindow->resetYesNoSelectorSE();

    if (mSysInfoWindow->isSelectedYes()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvDelete));
    } else {
        mOperationButton->shiftSelect();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
    }
}

void FileSelector::exeDelete() {
    if (MR::isFirstStep(this)) {
        setUserFileMario(_B4->_140, true);
        GameSequenceFunction::startDeleteUserFileSequence(_B4->_140);
    }

    if (GameSequenceFunction::isActiveSaveDataHandleSequence()) {
        return;
    }

    if (GameSequenceFunction::isSuccessSaveDataHandleSequence()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvDeleteDemo));
    } else {
        clearPointing();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelectStart));
    }
}

void FileSelector::exeDeleteDemo() {
    if (MR::isFirstStep(this)) {
        _B4->format();
    }

    if (_B4->isNew()) {
        initUserFile();
        clearPointing();
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelectStart));
    }
}

void FileSelector::exeFileBroken() {
    if (MR::isFirstStep(this)) {
        mSysInfoWindow->appear("System_FileSelect012", SysInfoWindow::Type_Key, SysInfoWindow::TextPos_Center, SysInfoWindow::MessageType_System);
        MR::startSystemSE("SE_SY_FILE_SEL_NG");
    }

    if (MR::isDead(mSysInfoWindow)) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
    }
}

void FileSelector::exeManualStart() {
    if (MR::isFirstStep(this)) {
        disappearAllLayout();
    }

    if (isHiddenAllLayout()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvManual));
    }
}

void FileSelector::exeManual() {
    // MP3: the Multiplayer menu is up: wait for it, then load the session's file, or open the 2P manual ("How to Play"), or go
    // back to the file
    if (sMpMenuOpen) {
        if (MpUi::isMenuOpen()) {
            return;
        }
        sMpMenuOpen = false;
        s32 file = 0;
        if (MpUi::takeLaunchRequest(&file)) {
            sMpLaunchFile = file;
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvDemoStartWait));
            return;
        }
        if (MpUi::takeManualRequest()) {
            mManual->appear();
            return;
        }
        if (sMpHoldSelect) {   // fix3: the warning came up over the file list: back to choosing a file (as the Back button does)
            sMpHoldSelect = false;
            clearPointing();
            setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileSelectStart));
            return;
        }
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
        return;
    }
    if (MR::isFirstStep(this)) {
        mManual->appear();
    }

    if (mManual->isClosed()) {
        setNerve(GET_NERVE(FileSelector, FileSelectorNrvFileConfirm));
    }
}

FileSelector::~FileSelector() {
}
