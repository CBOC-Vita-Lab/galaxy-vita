#include "Game/LiveActor/DisplayListMaker.hpp"
#include "port/offset32.h"
#include "port/player_assets.h"
#ifdef TARGET_PC
#include "port/mirror25.h"
#endif
#include "Game/LiveActor/ModelManager.hpp"
#include "Game/MP/MpSelfPuppet.hpp"
#include "Game/MapObj/CollectCounter.hpp"
#include "Game/MapObj/IceStep.hpp"
#include "Game/Player/DLchanger.hpp"
#include "Game/Player/DrawAdaptor.hpp"
#include "Game/Player/J3DModelX.hpp"
#include "Game/Player/MarioActor.hpp"
#include "Game/Player/MarioAnimator.hpp"
#include "Game/Player/MarioParts.hpp"
#include "Game/Player/MarioState.hpp"
#include "Game/Player/ModelHolder.hpp"
#include "Game/Player/TornadoMario.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Util/ActorShadowUtil.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DemoUtil.hpp"
#include "Game/Util/FileUtil.hpp"
#include "Game/Util/FixedPosition.hpp"
#include "Game/Util/FootPrint.hpp"
#include "Game/Util/FurMulti.hpp"
#include "Game/Util/JointUtil.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/MemoryUtil.hpp"
#include "Game/Util/ModelUtil.hpp"
#include "Game/Util/MtxUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include "Game/Util/SchedulerUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include <JSystem/J3DGraphAnimator/J3DJoint.hpp>
#include <JSystem/J3DGraphAnimator/J3DModelData.hpp>
#include <JSystem/J3DGraphBase/J3DMaterial.hpp>
#include <JSystem/J3DGraphBase/J3DTexture.hpp>
#include <JSystem/JKernel/JKRSolidHeap.hpp>
#include <JSystem/JUtility/JUTNameTab.hpp>
#include <JSystem/JUtility/JUTTexture.hpp>
#include <cstdlib>
#include <cstring>
extern "C" void port_log_summary(const char* fmt, ...);
#include <revolution/gd/GDBase.h>

namespace MR {
    void showMaterial(J3DModel*, const char*);
};  // namespace MR

extern "C" {
void GDSetTexImgPtr(GXTexMapID, void*);
}

class JetTurtleShadow : public LiveActor {
public:
    void drawType0() const;
};

void MarioActorDraw_FORCE_MATCH_SDATA2() {
    (void)1.0f;
    (void)0.0f;
}

namespace {
    inline void initExtraMtxBuffer(J3DModelX* pModel) {
        for (u32 i = 0; i < pModel->_DD; i++) {
            pModel->mExtraMtxBuffer[i] = new (0x20) Mtx[0xC00 / sizeof(Mtx)];
        }
    }
    static bool sMpSelfHidFur = false;
}  // namespace

void MarioActor::initDrawAndModel() {
    sMpSelfHidFur = false;
    _218 = new DrawAdaptor(MR::Functor(this, &MarioActor::drawShadow), MR::DrawType_AlphaShadow);
#ifdef TARGET_PC
    _21C = new DrawAdaptor(MR::Functor(this, &MarioActor::drawSilhouetteMp), MR::DrawType_0x28);   // (MP3: the self puppet's hide flag is tested in the wrapper)
#else
    _21C = new DrawAdaptor(MR::Functor(this, &MarioActor::drawSilhouette), MR::DrawType_0x28);
#endif
    _220 = new DrawAdaptor(MR::Functor(this, &MarioActor::drawPreWipe), MR::DrawType_CometScreenFilter);
    _228 = new DrawAdaptor(MR::Functor(this, &MarioActor::drawScreenBlend), MR::DrawType_CenterScreenBlur);
    _22C = new DrawAdaptor(MR::Functor(this, &MarioActor::drawIndirect), MR::DrawType_0x24);

    if (gIsLuigi) {
        initModelManagerWithAnm("Luigi", "MarioAnime", true);
    } else {
        initModelManagerWithAnm("Mario", "MarioAnime", true);
    }

    J3DModelX* baseModel = static_cast< J3DModelX* >(MR::getJ3DModel(this));
    baseModel->_DD = 8;

    ::initExtraMtxBuffer(baseModel);

    MR::initDLMakerFog(this, true);
    MR::newDifferedDLBuffer(this);

    mModels[0] = baseModel;
    _9E4 = nullptr;
    _9C0 = nullptr;
    _B4C = nullptr;
    _9C8 = nullptr;
    _A00 = nullptr;
    _A04 = nullptr;
    mTornadoMario = nullptr;
    initFireBall();

    _3D2 |= 0x4;

    initBeeMario();
    initIceMario();
    initInvincibleMario();
    initHopperMario();
    initTeresaMario();
    _3D2 |= 0x80;
    initBoneMario();
    initTornadoMario();
    initBlur();

#ifdef TARGET_PC
    // (Bee Mushroom crash: the maker was made for the normal body; its flag arrays are sized for the most materials of any of the bodies
    // made above, here on the game thread and the actor's heap. A body made later (the late retry) grows them through setModel.)
    for (u32 i = 1; i < 6; ++i) {
        if (mModels[i] != nullptr && mModels[i]->mModelData != nullptr && mModelManager->mDisplayListMaker != nullptr) {
            mModelManager->mDisplayListMaker->reserve(mModels[i]->mModelData->getMaterialNum());
        }
    }
#endif
    mCurrModel = 0;
    _A0B = 0;
    initShadow();
    initHand();

    initFace();

    mDL[0] = new (0x20) u8[0x100];
    mDL[1] = new (0x20) u8[0x100];
    mCurrDL = 0;

    mDLchanger = new DLchanger(2, 0x100);
    _1A4 = 0.0f;

    swapTextureInit();
    createRainbowDL();

    {
        MR::CurrentHeapRestorer restorer(static_cast< JKRHeap* >(MR::getSceneHeapGDDR3()));
        _B7C = new JUTTexture(0x80, 0x40, GX_TF_RGB565);

        for (u32 i = 0; i < 2; i++) {
            mMaskTextures[i] = new JUTTexture(8, 8, GX_TF_IA4);
            mMaskTextures[i]->mWrapS = 1;
            mMaskTextures[i]->mWrapT = 1;
            mMaskTextures[i]->mMinType = 0;
            mMaskTextures[i]->mMagType = 0;
            mMaskTextures[i]->init();
        }

        _B88 = 0;
        updateRandomTexture(1000.0f);
        updateRandomTexture(1000.0f);
    }

    initScreenBox();
    MR::startBtp(this, "ElementEnd");
}

void MarioActor::initBeeMario() {
#ifdef TARGET_PC
    // after community PR #34 by Arfatnaik0 (CBOC-Vita-Lab/galaxy-vita): a second call must not build a second body/wings pair over an existing
    // one (the late retry, GXV_POWERUP_RETRY, calls this after the stage start).
    if (_9E4 != nullptr || _9E8 != nullptr) {
        return;
    }
#endif
    J3DModelX* model;
    const char* modelName;
    const char* archiveName;
    if (gIsLuigi) {
        modelName = "BeeLuigi";
        archiveName = "BeeLuigi.arc";
    } else {
        modelName = "BeeMario";
        archiveName = "BeeMario.arc";
    }

    if (!MR::isLoadedObjectOrLayoutArchive(modelName)) {
        return;
    }

    if (!MR::isLoadedObjectOrLayoutArchive("BeeMarioWing")) {
        return;
    }

    MR::createAndAddResourceHolder(archiveName);

    _9E4 = new ModelHolder(modelName, true);
    _9E4->initWithoutIter();

    model = static_cast< J3DModelX* >(MR::getJ3DModel(_9E4));
    model->copyExtraMtxBuffer(mModels[0]);

    MR::initDLMakerFog(_9E4, true);
    MR::newDifferedDLBuffer(_9E4);

    mModels[2] = model;
    _9E4->kill();
    MR::hideModel(_9E4);
    _9EC = MR::initFurPlayer(_9E4);
    MR::hideJoint(_9E4, "Face0");

    _9E8 = new MarioParts(this, "B-WING", "BeeMarioWing", false, nullptr, nullptr);
    _9E8->initWithoutIter();

    _9E8->initFixedPosition(_DDC.toMtxPtr(), TVec3f(0.0f, 0.0f, 0.0f), TVec3f(0.0f, 0.0f, 0.0f));
    _9E8->makeActorDead();

    _9F0 = 0;
    _3D2 |= 0x10;

#ifdef TARGET_PC
    // beefix25: made after swapTextureInit and initHand (the late retry of GXV_POWERUP_RETRY: they ran at the stage start with no Bee, so the Bee
    // eyelid slots _B6C[4..7] were never made and the Bee body's hand joints were not hidden). At the stage start _B64 / _B6C do not exist yet:
    // swapTextureInit and initHand do both after this. After community PR #34 by Arfatnaik0 (initBeeTextureSwap), plus the hands.
    if (_B64 != nullptr && _B6C != nullptr) {
        initBeeTextureSwap();
        MR::hideJoint(mModels[2], "HandR0");
        MR::hideJoint(mModels[2], "HandL0");
    }
#endif
}

void MarioActor::initHopperMario() {
    J3DModelX* model;
    const char* modelName;
    const char* archiveName;
    if (gIsLuigi) {
        modelName = "HopperLuigi";
        archiveName = "HopperLuigi.arc";
    } else {
        modelName = "HopperMario";
        archiveName = "HopperMario.arc";
    }

    if (!MR::isLoadedObjectOrLayoutArchive(modelName)) {
        return;
    }

    MR::createAndAddResourceHolder(archiveName);

    _A00 = new ModelHolder(modelName, true);
    _A00->initWithoutIter();

    model = static_cast< J3DModelX* >(MR::getJ3DModel(_A00));
    model->copyExtraMtxBuffer(mModels[0]);

    MR::initDLMakerFog(_A00, true);
    MR::newDifferedDLBuffer(_A00);

    mModels[5] = model;
    _A00->kill();
    MR::hideModel(_A00);
    MR::hideJoint(_A00, "Face0");
    _3D2 |= 0x20;
}

void MarioActor::initIceMario() {
    J3DModelX* model;
    const char* modelName;
    const char* archiveName;
    if (gIsLuigi) {
        modelName = "IceLuigi";
        archiveName = "IceLuigi.arc";
    } else {
        modelName = "IceMario";
        archiveName = "IceMario.arc";
    }

    if (!MR::isLoadedObjectOrLayoutArchive(modelName)) {
        return;
    }

#ifdef TARGET_PC
    // luigi24: initHand makes the ice hands (their own archives) whenever _9C0 exists; with one of them not loaded the ModelHolder cannot be made.
    // The item's makeArchiveList asks for all three together, so this only acts when the converted data or a load went wrong: no ice mode then.
    if (!MR::isLoadedObjectOrLayoutArchive("IceMarioHandL") || !MR::isLoadedObjectOrLayoutArchive("IceMarioHandR")) {
        port_log_summary("player-assets: %s loaded but IceMarioHandL/R not: no ice mode", modelName);
        return;
    }
#endif

    MR::createAndAddResourceHolder(archiveName);

    _9C0 = new ModelHolder(modelName, true);
    _9C0->initWithoutIter();

    model = static_cast< J3DModelX* >(MR::getJ3DModel(_9C0));
    model->copyExtraMtxBuffer(mModels[0]);
    model->copyAnmMtxBuffer(mModels[0]);

    MR::initDLMakerFog(_9C0, true);
    MR::newDifferedDLBuffer(_9C0);

    mModels[3] = model;
    _9C0->kill();
    MR::hideModel(_9C0);

    _B4C = new IceStep*[20];
    for (u32 i = 0; i < 20; i++) {
        _B4C[i] = new IceStep("\x83\x41\x83\x43\x83\x58\x8f\xb0");
        _B4C[i]->initWithoutIter();
        _B4C[i]->kill();
    }

    _B50 = 0;
    _3D2 |= 0x8;
}

void MarioActor::initInvincibleMario() {
    J3DModelX* model;
    const char* modelName;
    const char* archiveName;
    if (gIsLuigi) {
        modelName = "InvincibleLuigi";
        archiveName = "InvincibleLuigi.arc";
    } else {
        modelName = "InvincibleMario";
        archiveName = "InvincibleMario.arc";
    }

    if (!MR::isLoadedObjectOrLayoutArchive(modelName)) {
        return;
    }

#ifdef TARGET_PC
    // luigi24: as for ice: initHand makes InvincibleMarioHandL/R whenever _9C8 exists.
    if (!MR::isLoadedObjectOrLayoutArchive("InvincibleMarioHandL") || !MR::isLoadedObjectOrLayoutArchive("InvincibleMarioHandR")) {
        port_log_summary("player-assets: %s loaded but InvincibleMarioHandL/R not: no rainbow mode", modelName);
        return;
    }
#endif

    MR::createAndAddResourceHolder(archiveName);

    _9C8 = new ModelHolder(modelName, true);
    _9C8->initWithoutIter();

    model = static_cast< J3DModelX* >(MR::getJ3DModel(_9C8));
    model->copyExtraMtxBuffer(mModels[0]);
    model->copyAnmMtxBuffer(mModels[0]);

    MR::initDLMakerFog(_9C8, true);
    MR::newDifferedDLBuffer(_9C8);

    mModels[4] = model;
    _9C8->kill();
    MR::hideModel(_9C8);
    MR::startBrk(_9C8, "InvincibleMario");
    _3D2 |= 0x2;
}

void MarioActor::initTeresaMario() {
    const char* modelName = gIsLuigi ? "TeresaLuigi" : "TeresaMario";
    if (!MR::isLoadedObjectOrLayoutArchive(modelName)) {
        return;
    }

    _9A4 = new MarioParts(this, "\x83\x65\x83\x8c\x83\x54\x82\xcc\x94\xe7", modelName, nullptr);
    if (gIsLuigi) {
        _9A4->_9C = "TeresaMario";
    }

    _9A4->initWithoutIter();
    _9A4->kill();

    _9A4->initFixedPosition(TVec3f(0.0f, 0.0f, 0.0f), TVec3f(0.0f, 0.0f, 0.0f), nullptr);

    _9A8 = 0.0f;
    _9AC = 0.0f;
    _9B4 = 0;

    MR::initShadowVolumeSphere(_9A4, 90.0f);
    _3D2 |= 0x40;
    initTeresaMarioAnimation();
}

void MarioActor::initTornadoMario() {
    const char* modelName = gIsLuigi ? "LuigiTornado" : "MarioTornado";
    if (!MR::isLoadedObjectOrLayoutArchive(modelName)) {
        return;
    }

    mTornadoMario = new TornadoMario(modelName);
    mTornadoMario->initWithoutIter();
    _990 = 0;
    _3D2 |= 0x200;
}

void MarioActor::initBoneMario() {
    const char* modelName = gIsLuigi ? "BoneLuigi" : "BoneMario";

    _A04 = new ModelHolder(modelName, true);
    _A04->initWithoutIter();

    J3DModelX* model = static_cast< J3DModelX* >(MR::getJ3DModel(_A04));
    model->copyExtraMtxBuffer(mModels[0]);

    MR::initDLMakerFog(_A04, true);
    MR::newDifferedDLBuffer(_A04);

    mModels[1] = model;
    _A04->kill();
    MR::hideModel(_A04);
    _3D2 |= 0x100;
}

#ifdef TARGET_PC
extern "C" void port_drawpipe_note(int what);  // (GXV_DRAWPIPE, dpengine: SceneFunction.cpp)
#endif
void MarioActor::changeDisplayMode(u8 mode) {
#ifdef TARGET_PC
    if (mCurrModel != mode) port_log_summary("mario: body %u -> %u", (unsigned)mCurrModel, (unsigned)mode); // (2.3: power-up tests; one line a switch)
    if (mCurrModel != mode) port_drawpipe_note(0);  // (a form switch retargets the draw lists: the pipelined draw stays serial for the turns around it)
#endif
    mCurrModel = mode;
    mMarioAnim->mXanimePlayer->setModel(mModels[mCurrModel]);
    mMarioAnim->mXanimePlayerUpper->setModel(mModels[mCurrModel]);

#ifdef TARGET_PC
    mModelManager->mDisplayListMaker->setModel(mModels[mCurrModel]);  // (the flag arrays grow to the body's material count: Bee Mushroom crash)
#else
    mModelManager->mDisplayListMaker->mModel = mModels[mCurrModel];
#endif

    if (_494 != nullptr) {
        MtxPtr handMtx = MR::getJointMtx(this, "HandR");
        _494->setBaseMtx(handMtx);
    }

    MtxPtr handMtx = MR::getJointMtx(this, "HandR");
    mSearchLightThrowPos->setBaseMtx(handMtx);
}

#ifdef TARGET_PC
// prewarm24 (GXV_PREWARM_LOG=1, log only): once per stage, the player's body models the stage loaded (mModels: 0 normal, 1 .., 2 bee,
// 3 .., 4 .., 5 spring; the form models are made at the player's set-up and kept hidden) with their material counts and which is drawn.
// The warm-up scope does not draw the hidden form models: their materials' display lists, fog and lights are built by the player's own
// view calculation only for the current body (calcViewAndEntry), so a draw of another body outside it would not give the keys its first
// real draw gives. Their programs come from the player list (GXV_PLAYERWARM, recorded at the first form change after a pad input and
// queued in every stage), its built-in seed and the shader pack's power-up tour (pack24 job PU); this line tells the console run which
// forms a stage can show, so that their absence from the lists can be checked against the "first-use:" lines.
extern "C" uint32_t port_scene_key(void) __attribute__((weak));
static void PortPrewarmFormCensus(const MarioActor* actor, J3DModelX* const* models, u32 cur) {
    static int on = -1;
    static uint32_t lastKey = 0;
    if (on < 0) {
        const char* e = getenv("GXV_PREWARM_LOG");
        on = e != nullptr && atoi(e) != 0 ? 1 : 0;
    }
    if (!on || !port_scene_key) return;
    const uint32_t key = port_scene_key();
    if (key == 0 || key == lastKey) return;
    lastKey = key;
    char line[400];
    int w = snprintf(line, sizeof line, "prewarm: stage %08x: the player's body models loaded:", key);
    for (u32 i = 0; i < 6 && w > 0 && w < static_cast< int >(sizeof line) - 48; ++i) {
        if (models[i] == nullptr) continue;
        w += snprintf(line + w, sizeof line - static_cast< size_t >(w), " %u (%u materials%s)", static_cast< unsigned >(i),
                      static_cast< unsigned >(models[i]->mModelData->getMaterialNum()), i == cur ? ", drawn now" : ", hidden: player list / pack only");
    }
    port_log_summary("%s", line);
    (void)actor;
}
// ---- mario24: the "player-look:" line (agents/mario24/REPORT.txt). A few seconds into a scene the player's own numbers are handed to the renderer's
// log line (platform/src/gx/vgx_galaxy.cpp), which adds what it knows: his textures, the filters and bias they get, the passes over the picture.
// Here: the zoom, the camera distance, how tall he stands on the picture, his depth as the game's depth-of-field ramp sees it (8 bits). Nothing of it
// changes a pixel or the game: the values are read, once a picture; the weak functions are absent from builds without the vgx front end.
extern "C" void port_player_look(float heightFrac, float camDist, float zoom, int z8, int isLuigi, int body) __attribute__((weak));
extern "C" void port_player_look_z8(int z8) __attribute__((weak));
extern "C" float port_camera_zoom(void);
extern "C" int port_safe_cam_exists(void);
namespace {
const MarioActor* sPlayerLookActor = nullptr;
unsigned sPlayerLookTurns = 0;
bool sPlayerLookDone = false;
// Mario's height in the game's units for the on-screen estimate (feet to the top of the cap, about; the line says it is an estimate)
constexpr f32 kPlayerLookHeight = 160.0f;
}  // namespace
void MarioActor::portPlayerLook() const {
    if (port_player_look == nullptr || !port_safe_cam_exists()) {
        return;
    }
    if (sPlayerLookActor != this) {  // (a new scene's player)
        sPlayerLookActor = this;
        sPlayerLookTurns = 0;
        sPlayerLookDone = false;
    }
    const TVec3f feet = mPosition;
    const f32 z = MR::calcCameraDistanceZ(feet);
    const f32 n = MR::getNearZ(), f = MR::getFarZ();
    if (port_player_look_z8 != nullptr && z > n) {
        // the game's depth at his distance, GX's 24-bit depth z' = f / (f - n) x (1 - n / z), whose top 8 bits the depth-of-field's ramp reads
        const f32 zp = (f / (f - n)) * (1.0f - n / z);
        port_player_look_z8(static_cast< int >(zp * 255.0f));
    }
    if (sPlayerLookDone || ++sPlayerLookTurns < 240) {
        return;
    }
    sPlayerLookDone = true;
    const TVec3f& g = getGravityVec();
    TVec3f head;
    head.x = feet.x - g.x * kPlayerLookHeight;
    head.y = feet.y - g.y * kPlayerLookHeight;
    head.z = feet.z - g.z * kPlayerLookHeight;
    TVec2f a, b;
    MR::calcScreenPosition(&a, feet);
    MR::calcScreenPosition(&b, head);
    const f32 sh = static_cast< f32 >(MR::getScreenHeight());
    const f32 dy = a.y > b.y ? a.y - b.y : b.y - a.y;
    const f32 dx = a.x > b.x ? a.x - b.x : b.x - a.x;
    const f32 frac = sh > 0.0f ? __builtin_sqrtf(dx * dx + dy * dy) / sh : 0.0f;
    int zi = 0;
    if (z > n) {
        zi = static_cast< int >((f / (f - n)) * (1.0f - n / z) * 255.0f);
    }
    port_player_look(frac, z, port_camera_zoom(), zi, gIsLuigi ? 1 : 0, static_cast< int >(mCurrModel));
}
#endif

void MarioActor::calcViewAndEntry() {
#ifdef TARGET_PC
    PortPrewarmFormCensus(this, mModels, mCurrModel);
    portPlayerLook();
#endif
    // MP3: self-puppet hides local Mario's body, so suppress DrawBuffer-drawn Boo (_9A4) and Bee (_9E8 wings / _9EC fur) too.
    // Use hideModelAndOnCalcAnim so Boo/Bee BCK state machines keep advancing while hidden; restore live hidden models
    // unconditionally when !hideSelf (vanilla MarioActor never calls MR::hideModel on _9A4/_9E8, only appear/kill).
    const bool hideSelf = MpSelfPuppet::hideLocalBody();
    if (hideSelf) {
        if (_9A4 != nullptr && !MR::isDead(_9A4) && !MR::isHiddenModel(_9A4)) {
            MR::hideModelAndOnCalcAnim(_9A4);
        }
        if (_9E8 != nullptr && !MR::isDead(_9E8) && !MR::isHiddenModel(_9E8)) {
            MR::hideModelAndOnCalcAnim(_9E8);
        }
        if (_9EC != nullptr && mMario->isPlayerModeBee()) {
            _9EC->offDraw(-1);
            sMpSelfHidFur = true;
        }
    } else {
        if (_9A4 != nullptr && !MR::isDead(_9A4) && !_482 && MR::isHiddenModel(_9A4)) {
            MR::showModel(_9A4);
        }
        if (_9E8 != nullptr && !MR::isDead(_9E8) && !_482 && !_1A1 && MR::isHiddenModel(_9E8)) {
            MR::showModel(_9E8);
            if (_9EC != nullptr) {
                _9EC->onDraw(-1);
            }
            sMpSelfHidFur = false;
        } else if (sMpSelfHidFur) {
            if (_9EC != nullptr && !_482 && !_1A1) {
                _9EC->onDraw(-1);
            }
            sMpSelfHidFur = false;
        }
    }
    decideShadowMode();

    J3DModelX* model = getJ3DModel();
    model->mFlags._1C = false;
    model->swapDrawBuffer(4);
    getSimpleModel()->swapDrawBuffer(4);

    calcViewMainModel();
    calcViewSilhouetteModel();
    calcViewWallShadowModel();
    model->setDrawView(0);
    calcViewBlurModel();

    if (_B48 != nullptr) {
        calcViewFootPrint();
    }

    if (mMario->isStatusActive(MarioStatus_FpView)) {
        calc1stPersonView();
    } else {
        calcFogLighting();
    }

    switch (mCurrModel) {
    case 0:
        swapTexture("EyeLid_v", static_cast< u8 >(_B6A));
        break;
    case 2:
        swapTexture("EyeLid_v", static_cast< u8 >(_B6A + 4));
        break;
    case 5:
        swapTexture("EyeLid_v", static_cast< u8 >(_B6A + 8));
        break;
    default:
        break;
    }

    if (_A08 > 1) {
        calcViewReflectionModel();
    } else {
        _A24 = 0;
        _A25 = 0;
#ifdef TARGET_PC
        mPortReflSkip = 0;
#endif
    }

    calcViewSearchLight();

    if (_A40 != nullptr) {
        _A40->updateMtx(_C8C.toMtxPtr());
    }

    if (_A44 != nullptr) {
        _A44->updateMtx(_CBC.toMtxPtr());
    }

    _A48->updateMtx(_C8C.toMtxPtr());

    _A4C->updateMtx(_CBC.toMtxPtr());

    if (_A50 != nullptr) {
        _A50->updateMtx(_C8C.toMtxPtr());
    }

    if (_A54 != nullptr) {
        _A54->updateMtx(_CBC.toMtxPtr());
    }

    _A5C->updateMtx(_CEC.toMtxPtr());

    updateDarkMask(0x96);
    updateDarkMask(0x96);

    if (MR::isDemoActive()) {
        _1B8->kill();
    }
}

#ifdef TARGET_PC
// eyes324 (GXV_FP_EYES, default 1; 0 = the original draw): the see-through player of the first-person transition. updateAlphaDL puts ONE list over every
// material (one TEV stage: colour = TEXMAP0, alpha = the fade; alpha test ALWAYS). "EyeLid_v" lies over the eyeball and its open pictures are cut out by
// the alpha test alone, so under that list the whole lid is painted and covers the eyeball with the colour of its cut-out texels: blank white eyes. The
// game's own reflection pass has the same kind of list and leaves "EyeLid_v" out (drawReflectModel); the same is done here while the lid's picture is
// one with an opening (0 open, 1 half). A closed lid (2, 3) has no opening and is still painted. No new state: one draw less, the others as before.
static J3DShapePacket* PortFpHideLid(J3DModelX* model, u32 body, u32 lidPicture) {
    static const bool on = [] {
        const char* e = getenv("GXV_FP_EYES");
        return e == nullptr || *e != '0';
    }();
    if (!on || body == 1) {  // (body 1, the bone form, has no EyeLid_v: as in drawReflectModel)
        return nullptr;
    }
    // (swapTexture chooses the lid's picture on the bodies 0, 2 and 5 only)
    if ((body == 0 || body == 2 || body == 5) && lidPicture >= 2) {
        return nullptr;
    }
    const u16 lid = MR::getMaterialNo(model, "EyeLid_v");
    if (lid >= model->getModelData()->getMaterialNum()) {
        return nullptr;
    }
    J3DShapePacket* packet = model->getMatPacket(lid)->getShapePacket();
    if (packet == nullptr || (packet->mFlags & 0x10)) {
        return nullptr;
    }
    static u32 sSaidBodies = 0;  // (one line a body: what the list leaves of the face's eye materials)
    if (!(sSaidBodies & (1u << body))) {
        sSaidBodies |= 1u << body;
        J3DModelData* data = model->getModelData();
        for (u16 i = 0; i < data->getMaterialNum(); i++) {
            const char* name = data->getMaterialName()->getName(i);
            if (name == nullptr || strstr(name, "ye") == nullptr) {
                continue;
            }
            J3DTevBlock* tev = data->getMaterialNodePointer(i)->getTevBlock();
            const u16 tex = tev->getTexNo(0);
            const char* texName = tex < data->getTexture()->getNum() ? data->getTextureName()->getName(tex) : nullptr;
            port_log_summary("fp-eyes: body %u material %u %s: %u TEV stages, TEXMAP0 %s%s", (unsigned)body, (unsigned)i, name,
                             (unsigned)tev->getTevStageNum(), texName != nullptr ? texName : "-", i == lid ? ", left out of the fade" : "");
        }
    }
    packet->mFlags |= 0x10;
    return packet;
}
static void PortFpShowLid(J3DShapePacket* packet) {
    if (packet != nullptr) {
        packet->mFlags &= ~0x10;
    }
}
#endif

void MarioActor::drawMarioModel() const {
    if (isAllHidden()) {
        return;
    }

    if (mTornadoMario != nullptr) {
        if (mMario->mMovementStates._F) {
            if (mMario->_544 > 2) {
                return;
            }
        }

        if (!MR::isDead(mTornadoMario) &&
            (MR::isBckPlaying(mTornadoMario, "MarioTornadoEnd") || MR::isBckPlaying(mTornadoMario, "MarioTornadoLoop"))) {
            return;
        }
    }

    switch (mCurrModel) {
    case 3:
        return;
    default:
        break;
    }

    drawSpinInhibit();
    drawSphereMask();
    bool res = drawDarkMask();

    // MP3: the local player's character is drawn by a self puppet (MpPuppets): no body, face or hands here
    if (MpSelfPuppet::hideLocalBody()) {
        return;
    }

    J3DModelX* model = mModels[mCurrModel];

    if (res) {
        model->mFlags._10 = true;
    }

    if (!mFlag.mIsHiddenModel) {
        model->mFlags._1C = false;
        if (mMario->isStatusActive(MarioStatus_FpView)) {
            if (_1A1) {
                return;
            }

            mDLchanger->addDL(model);

            MR::showJoint(model, "HandR0");
            MR::showJoint(model, "HandL0");
            MR::showJoint(model, "Face0");
        } else {
            if (mCurrModel == 4) {
                model->setDynamicDL(nullptr, 0);
            } else {
                model->setDynamicDL(mDL[mCurrDL], mDLSize);
            }
        }

        if (mBeeWallWalk != 0) {
            GXSetAlphaUpdate(GX_TRUE);
            GXSetDstAlpha(GX_TRUE, 0);
        }

        model->setDrawView(0);
#ifdef TARGET_PC
        J3DShapePacket* const fpLid = mMario->isStatusActive(MarioStatus_FpView) ? PortFpHideLid(model, mCurrModel, _B6A) : nullptr;
#endif
        model->directDraw(nullptr);
#ifdef TARGET_PC
        PortFpShowLid(fpLid);
#endif
        model->mFlags.clear();
    }

    if (mMario->isStatusActive(MarioStatus_FpView)) {
        MR::hideJoint(model, "HandR0");
        MR::hideJoint(model, "HandL0");
        MR::hideJoint(model, "Face0");
    }

    drawHand();

    if (!MR::isHiddenModel(_A5C)) {
        J3DModelX* cool = static_cast< J3DModelX* >(MR::getJ3DModel(_A5C));
        cool->setDynamicDL(mDL[mCurrDL], mDLSize);
        cool->directDraw(nullptr);
    }

    if (mBeeWallWalk != 0) {
        GXSetAlphaUpdate(GX_FALSE);
        GXSetDstAlpha(GX_FALSE, 0);
    }
}

bool MarioActor::isAllHidden() const {
    bool hidden = false;
    if (_482 || _483 || _481) {
        hidden = true;
    }

    return hidden;
}

// The four Bee eyelid texture slots _B6C[4..7], from the Bee model's "mario_eyeLid.0" on. Called by swapTextureInit (the Bee made with the
// player) and by initBeeMario when it runs late. Moved out of swapTextureInit and made after community PR #34 by Arfatnaik0
// (CBOC-Vita-Lab/galaxy-vita), with what the review of that PR asked for: _B64 (the scratch table of texture pointers) was allocated from the
// NORMAL body's texture count (_B60) and the Bee's count was used to fill it; here only min(Bee count, _B60) entries are stored (the luigi24
// cap), a missing "mario_eyeLid.0" uses the normal body's index like the original code (the community version fell back to 0), and the four
// textures must lie inside both the Bee's table and _B64, otherwise the slots stay empty (swapTexture then leaves the eyes alone) and one line
// is logged, instead of reading past the table.
void MarioActor::initBeeTextureSwap() {
    if (_9E4 == nullptr || _B64 == nullptr || _B6C == nullptr || _B60 == 0) {
        return;
    }

    J3DModelData* beeData = MR::getJ3DModelData(_9E4);
    const u32 textureNum = beeData->mMaterialTable.mTexture->getNum();

    int found = -1;
    for (u16 i = 0; i < textureNum; i++) {
        const char* texName = beeData->mMaterialTable.mTextureName->getName(i);
        if (strcmp(texName, "mario_eyeLid.0") == 0) {
            found = i;
            break;
        }
    }
    const unsigned first = portBeeEyelidFirst(found, _B70);

    for (u32 i = 0; i < textureNum && i < _B60; i++) {
        _B64[i] = MR::getResTIMG(_9E4, i);
    }

    if (!portBeeEyelidFits(first, textureNum, _B60)) {
        for (u32 i = 4; i < 8; i++) {
            _B6C[i].mDL = nullptr;
            _B6C[i].mSize = 0;
        }
        port_log_summary("player-assets: Bee eyelid textures not made (first %u, Bee textures %u, table %u)", first, (unsigned)textureNum,
                         (unsigned)_B60);
        return;
    }

    createTextureDL(&_B6C[4], 0, first);
    createTextureDL(&_B6C[5], 0, first + 1);
    createTextureDL(&_B6C[6], 0, first + 2);
    createTextureDL(&_B6C[7], 0, first + 3);
}

void MarioActor::swapTextureInit() {
    J3DModelData* actorData = MR::getJ3DModelData(this);
    const u32 textureCount = actorData->mMaterialTable.mTexture->getNum();
    _B60 = textureCount;
    _B64 = new ResTIMG*[textureCount];
    _B6A = 0;

    for (u32 i = 0; i < textureCount; i++) {
        _B64[i] = MR::getResTIMG(this, i);
    }

    _B6C = new DLholder[12];
#ifdef TARGET_PC
    // beefix25: slots 4..11 (Bee, spring) stay unmade for a stage without that form (or until a late initialisation); swapTexture reads them
    // in those modes and the new[] memory is not zeroed.
    for (u32 i = 0; i < 12; i++) {
        _B6C[i].mDL = nullptr;
        _B6C[i].mSize = 0;
        _B6C[i]._6 = 0;
    }
#endif

    u16 texNo = 0;
    for (u16 i = 0; i < textureCount; i++) {
        J3DModelData* modelData = MR::getJ3DModelData(this);
        const char* texName = modelData->mMaterialTable.mTextureName->getName(i);
        if (strcmp(texName, "mario_eyeLid.0") == 0) {
            texNo = i;
            break;
        }
    }

    _B70 = texNo;
    createTextureDL(&_B6C[0], 0, texNo);
    createTextureDL(&_B6C[1], 0, texNo + 1);
    createTextureDL(&_B6C[2], 0, texNo + 2);
    createTextureDL(&_B6C[3], 0, texNo + 3);

    if (_9E4 != nullptr) {
        initBeeTextureSwap();
    }

    if (_A00 != nullptr) {
        J3DModelData* hopperData = MR::getJ3DModelData(_A00);
        const u32 textureNum = hopperData->mMaterialTable.mTexture->getNum();

        for (u16 i = 0; i < textureNum; i++) {
            J3DModelData* modelData = MR::getJ3DModelData(_A00);
            const char* texName = modelData->mMaterialTable.mTextureName->getName(i);
            if (strcmp(texName, "mario_eyeLid.0") == 0) {
                texNo = i;
                break;
            }
        }

#ifdef TARGET_PC
        // luigi24: _B64 holds the normal body's textures (new ResTIMG*[_B60]); a form with more textures than that wrote past it. Same result
        // whenever the form has no more textures than the body (every case that ran before); otherwise the extra ones are not stored.
        for (u32 i = 0; i < textureNum && i < _B60; i++) {
#else
        for (u32 i = 0; i < textureNum; i++) {
#endif
            _B64[i] = MR::getResTIMG(_A00, i);
        }

        createTextureDL(&_B6C[8], 0, texNo);
        createTextureDL(&_B6C[9], 0, texNo + 1);
        createTextureDL(&_B6C[10], 0, texNo + 2);
        createTextureDL(&_B6C[11], 0, texNo + 3);
    }

    initBlink();
}

void MarioActor::initFace() {
    _A5B = 8;
    MR::hideJoint(mModels[0], "Face0");
    _A60 = 0;

    if (gIsLuigi) {
        _A5C = new ModelHolder("LuigiFace", true);
    } else {
        _A5C = new ModelHolder("MarioFace", true);
    }

    MR::initDLMakerFog(_A5C, true);
    MR::newDifferedDLBuffer(_A5C);

    MR::getJ3DModelData(_A5C)->mMaterialTable.mTexture = MR::getJ3DModelData(this)->mMaterialTable.mTexture;
    MR::getJ3DModelData(_A5C)->mMaterialTable.mTextureName = MR::getJ3DModelData(this)->mMaterialTable.mTextureName;

    for (u32 i = 0; i < _A5B; i++) {
        copyMaterial(MR::getJ3DModel(_A5C), MR::getJointIndex(this, "Face0"), i);
    }
}

void MarioActorDraw_FORCE_MATCH_SDATA2_2() {
    (void)0.00001f;
}

void MarioActor::updateFace() {
    switch (mCurrModel) {
    case 1:
    case 3:
    case 4:
        MR::hideModel(_A5C);
        return;
    }

    if (mMario->isStatusActive(MarioStatus_FpView)) {
        MR::hideModel(_A5C);
        return;
    }

    if (MR::isHiddenModel(this) || is481or482On() || mMario->mMovementStates._F || _1C3) {
        MR::hideModel(_A5C);
        return;
    }

    MR::showModel(_A5C);

    TVec3f partsControl;
    if (mMarioAnim->_6C) {
        XanimePlayer* player = mMarioAnim->mXanimePlayerUpper;
        const s32 partsControlJoint = MR::getJointIndex(this, "PartsControl");
        player->getMainAnimationTrans(static_cast< u32 >(partsControlJoint), &partsControl);
    } else {
        XanimePlayer* player = mMarioAnim->mXanimePlayer;
        const s32 partsControlJoint = MR::getJointIndex(this, "PartsControl");
        player->getMainAnimationTrans(static_cast< u32 >(partsControlJoint), &partsControl);
    }

    _A60 = MR::clamp(static_cast< s32 >(0.49f + partsControl.x / 10.0f), 0, _A5B - 1);

    for (u16 i = 0; i < _A5B; i++) {
        J3DJoint* eyeJoint = MR::getJoint(_A5C, i + 1);
        if (_A60 == i) {
            MR::showJoint(eyeJoint);
        } else {
            MR::hideJoint(eyeJoint);
        }
    }
}

void MarioActor::initBlur() {
    _B14 = 0;
    for (u32 i = 0; i < 6; i++) {
        if (mModels[i] != nullptr) {
            const u16 jointNum = mModels[i]->mModelData->getDrawMtxNum();
            if (jointNum > _B14) {
                _B14 = jointNum;
            }
        }
    }

    for (u32 i = 0; i < 2; i++) {
        for (u32 j = 0; j < 8; j++) {
            mBlurMatrices[i][j] = new (0x20) Mtx[_B14];

            for (u32 k = 0; k < _B14; k++) {
                PSMTXIdentity(mBlurMatrices[i][j][k]);
            }
        }
    }

    _A6E = false;
    _B12 = 0;
    _B10 = 0;
}

J3DModelX* MarioActor::getJ3DModel() const {
    return mModels[mCurrModel];
}

J3DModelData* MarioActor::getModelData() const {
    return getJ3DModel()->mModelData;
}

J3DModelX* MarioActor::getSimpleModel() const {
    return _A14;
}

void MarioActor::calcViewMainModel() {
    J3DModelX* model = mModels[mCurrModel];
    if (mFlag.mIsNoCalcView) {
        return;
    }

    model->viewCalc3(0, nullptr);

    Mtx invView;
    Mtx invBase;
    PSMTXInverse(_BF8, invView);
    PSMTXInverse(mModels[mCurrModel]->mBaseTransformMtx, invBase);
    MR::multMtx(_BC8, invBase, invView);
}

void MarioActor::draw() const {
    if (_B48 != nullptr) {
        _B48->draw();
    }

    if (!is481or482On() && !_A61 && !_1C3) {
        if (_A0C) {
            drawWallShade(_1F0, _1FC, _208);
        }

#ifdef TARGET_PC
        // For the VR renderer's motion vectors: Mario moves on his own,
        // not with the world around him.
        port_gx_marker(PORT_GX_MARK_PLAYER_BEGIN);
        drawMarioModel();
        port_gx_marker(PORT_GX_MARK_PLAYER_END);
#else
        drawMarioModel();
#endif
        mMario->draw();
    }
}

void MarioActor::drawIndirect() const {
    drawModelBlur();
    drawIndirectModel();

    if (mMario->_1C._3) {
        drawColdWaterDamage();
    }

    if (_1E4 != 0.0f) {
        drawRasterScroll(_1E4, static_cast< s16 >(_1E8), _1EC);
    }

    if (_390) {
        drawMosaic();
    }

    if (_3DA) {
        drawLifeUp();
    }

    drawSpinEffect();
}

void MarioActor::drawIndirectModel() const {
    // MP3: self puppet (MpPuppets): no reflection or Ice body of the MarioActor.
    // (merge of 3.0 on c181: folded into c181's own test with a non-short-circuit OR, so the function has c181's control flow and PGO profile; the flag is a plain global bool)
    if (isAllHidden() | MpSelfPuppet::hideLocalBody()) {
        return;
    }

    drawReflectModel();

    if (mTornadoMario != nullptr) {
        if (mMario->mMovementStates._F) {
            if (mMario->_544 > 2) {
                return;
            }
        }

        if (!MR::isDead(mTornadoMario) &&
            (MR::isBckPlaying(mTornadoMario, "MarioTornadoEnd") || MR::isBckPlaying(mTornadoMario, "MarioTornadoLoop"))) {
            return;
        }
    }

    switch (mCurrModel) {
    case 3:
        break;
    default:
        return;
    }

    drawSpinInhibit();

    J3DModelX* model = getJ3DModel();
    if (!mFlag.mIsHiddenModel) {
        model->mFlags._1C = false;
        if (mMario->isStatusActive(MarioStatus_FpView)) {
            if (_1A1) {
                return;
            }

            mDLchanger->addDL(model);
        } else {
            model->setDynamicDL(mDL[mCurrDL], mDLSize);
        }

        MR::showJoint(model, "Face0");
        model->setDrawView(0);
#ifdef TARGET_PC
        J3DShapePacket* const fpLid = mMario->isStatusActive(MarioStatus_FpView) ? PortFpHideLid(model, mCurrModel, _B6A) : nullptr;
#endif
        model->directDraw(nullptr);
#ifdef TARGET_PC
        PortFpShowLid(fpLid);
#endif
        model->mFlags.clear();
    }

    drawIndirectHand();
}

void MarioActor::drawReflectModel() const {
    if (isAllHidden()) {
        return;
    }

    if (_A08 >= 6 && _A24 < 2) {
        return;
    }

    if (_A08 == 3 && _A25 < 2) {
        return;
    }

    if (!(_A08 & 2)) {
        return;
    }

#ifdef TARGET_PC
    if (mPortReflSkip) {
        return;  // (reflfur25, GXV_MIRROR25 >= 1: the mirrored model is outside the frustum; its matrices were not calculated either)
    }
#endif

    if (isUseScreenBox()) {
        captureScreenBox();
    }

    J3DModelX* model = getJ3DModel();

    MR::showJoint(model, "HandR0");
    MR::showJoint(model, "HandL0");
    MR::showJoint(model, "Face0");

    if (static_cast< s8 >(mCurrModel) != 1U) {
        MR::hideMaterial(model, "EyeLid_v");
    }

    if ((_468 == 0 ? nullptr : _428[0]) != nullptr) {
        if (isUseScreenBox()) {
            mDLchanger->addDL(static_cast< J3DModelX* >(MR::getJ3DModel(_9A0)));
        }

        _9A0->drawType0();
    }

    model->mFlags.clear();

    if (_A08 == 2) {
#ifdef TARGET_PC
        if (port::mirror25::Level() >= 2) {
            // GXV_MIRROR25 = 2 (reflfur25): ONE pass. The additive pass (flag 1D: ZMode LEQUAL + write) with ZMode ALWAYS + write called after it: it punches
            // the floor's depth itself, so the depth-only pass (display list 5, ZScaleOffset 1e-5) is left out: half of the reflection's draws and vertices.
            model->mFlags._1D = true;
            model->mPortZAlwaysOn = true;
            mDLchanger->addDL(model);
        } else
#endif
        {
        GXSetZScaleOffset(1.0f, 0.00001f);
        model->mFlags._1A = true;
        model->setDrawView(3);
        model->directDraw(nullptr);
        model->mFlags._1A = false;
        model->mFlags._1D = true;
        mDLchanger->addDL(model);
        }
    } else {
        if (isUseScreenBox()) {
            mDLchanger->addDL(model);
        }

        model->mFlags._14 = true;
    }

    GXSetZScaleOffset(1.0f, 0.0f);
    model->setDrawView(3);
    model->directDraw(nullptr);
    model->mFlags.clear();
#ifdef TARGET_PC
    model->mPortZAlwaysOn = false;
#endif

    MR::hideJoint(model, "HandR0");
    MR::hideJoint(model, "HandL0");

    if (static_cast< s8 >(mCurrModel) != 4U) {
        MR::hideJoint(model, "Face0");
    }

    if (static_cast< s8 >(mCurrModel) != 1U) {
        MR::showMaterial(model, "EyeLid_v");
    }

    if (isUseScreenBox()) {
        writeBackScreenBox();
    }
}

void MarioActor::drawModelBlur() const {
    if (isAllHidden()) {
        return;
    }

    J3DModelX* model = getJ3DModel();
    if (!model->_1E4) {
        model->_1E5 = true;
        return;
    }

    model->_1E4 = false;
    // MP3: self puppet (MpPuppets): no motion-blur copies of the MarioActor's body (folded into c181's test, see drawIndirectModel)
    if ((!_A6E) | MpSelfPuppet::hideLocalBody()) {
        return;
    }

    const u32 jointNum = getModelData()->getDrawMtxNum();
    if (jointNum > _B14) {
        return;
    }

    model->mFlags._13 = true;

    Mtx inv;
    PSMTXInverse(const_cast< TMtx34f& >(_AB0).toMtxPtr(), inv);
    MR::multMtx(inv, inv, MR::getCameraViewMtx());
    const u32 count = jointNum <= _B14 ? jointNum : _B14;
    for (u32 i = 1; i < 8; i++) {
        const u32 idx = static_cast< u32 >(i + _B12) & 7;
        model->setDrawViewBuffer(mBlurMatrices[_B10][idx][0]);

        if (!_1C1) {
            for (u32 joint = 0; joint < count; joint++) {
                MR::multMtx(mBlurMatrices[_B10][idx][joint], mBlurMatrices[1 - _B10][idx][joint], inv);
            }
        }

        DCStoreRange(mBlurMatrices[_B10][idx], count * sizeof(Mtx));

        _94[idx + ((i - 1) << 3)]->addDL(model);
        model->directDraw(nullptr);
    }

    model->mFlags._13 = false;
}

void MarioActor::createTextureDL(DLholder* pHolder, u16 texMapID, u16 texIndex) {
#ifdef TARGET_PC
    // beefix25: _B64 has _B60 entries (the normal body's texture count); a form's eyelid index past that, or an unset entry, made no list.
    if (_B64 == nullptr || texIndex >= _B60 || _B64[texIndex] == nullptr) {
        pHolder->mDL = nullptr;
        pHolder->mSize = 0;
        return;
    }
#endif
    MR::ProhibitSchedulerAndInterrupts prohibit(false);

    u8 tempDL[0x200] ATTRIBUTE_ALIGN(32);
    GDLObj obj;
    GDInitGDLObj(&obj, tempDL, sizeof(tempDL));
    __GDCurrentDL = &obj;

    ResTIMG* texture = _B64[texIndex];
    GDSetTexImgPtr(static_cast< GXTexMapID >(texMapID), port_offset32(texture, texture->mImageDataOffset));

    GDPadCurr32();

    const u32 dlSize = static_cast< u32 >(obj.ptr - obj.start);
    const u32 alignedSize = (dlSize + 0x1F) & ~0x1F;

    pHolder->mSize = dlSize;
    pHolder->mDL = new (0x20) u8[alignedSize];

    MR::copyMemory(pHolder->mDL, tempDL, alignedSize);
    DCStoreRange(pHolder->mDL, alignedSize);
}

void MarioActor::swapTexture(const char* pMaterialName, u8 texNo) const {
    switch (mPlayerMode) {
    case 4:
        if (texNo > 7) {
            return;
        }

        break;
    case 5:
        if (texNo > 11) {
            return;
        }

        break;
    default:
        if (texNo > 3) {
            return;
        }
    }

    J3DModelData* modelData = MR::getJ3DModelData(this);
    u16 materialNo = MR::getMaterialNo(modelData, pMaterialName);

#ifdef TARGET_PC
    if (_B6C == nullptr) {
        return;
    }
#endif
    const DLholder* holder = _B6C;
    const u8 modelIdx = mCurrModel;
    u8* dl = holder[texNo].mDL;
    u16 dlSize = holder[texNo].mSize;
    J3DModelX* model = mModels[modelIdx];

    if (dl == nullptr) {
        dlSize = 0;
    }

    model->_1C8[materialNo] = dl;
    model->_1CC[materialNo] = dlSize;
}

void MarioActor::copyMaterial(J3DModel* pModel, u16 materialNo, s32 packetIndex) {
    J3DModelData* modelData = getJ3DModel()->getModelData();
    J3DMaterial* material = modelData->getJointNodePointer(materialNo)->getMesh();
    if (material == nullptr) {
        return;
    }

    u16 materialIndex = material->mIndex;

    u16 start;
    u16 end;

    if (packetIndex == -1) {
        start = 0;
        end = 7;
    } else {
        start = static_cast< u16 >(packetIndex);
        end = static_cast< u16 >(packetIndex);
    }

    for (u16 i = start; i <= end; i++) {
        J3DMatPacket* matPacket = pModel->getMatPacket(i);
        matPacket->mpMaterial = modelData->getMaterialNodePointer(materialIndex);
        J3DShapePacket* shapePacket = &pModel->mShapePacket[i];
        matPacket->mpInitShapePacket = shapePacket;
        matPacket->addShapePacket(shapePacket);
        matPacket->mpTexture = modelData->mMaterialTable.mTexture;
        matPacket->mpDisplayListObj = modelData->getMaterialNodePointer(materialIndex)->mSharedDLObj;
    }
}

void J3DModelX::copyExtraMtxBuffer(const J3DModelX* pModel) {
    _DD = pModel->_DD;

    for (u32 i = 0; i < _DD; i++) {
        mExtraMtxBuffer[i] = pModel->mExtraMtxBuffer[i];
    }
}

void J3DModelX::swapDrawBuffer(u32 drawBuffer) {
    if (_DC == drawBuffer) {
        _DC = 0;
        return;
    }

    _DC = drawBuffer;
}

void DLchanger::addDL(J3DModelX* pModel) {
    DLholder* buffer = &mBuffers[mCurrentBuffer];
    pModel->setDynamicDL(buffer->mDL, buffer->mSize);
}

void J3DModelX::setDynamicDL(u8* pDL, u32 dlSize) {
    if (pDL == nullptr) {
        dlSize = 0;
    }

    _1B8 = pDL;
    _1BC = dlSize;
}
