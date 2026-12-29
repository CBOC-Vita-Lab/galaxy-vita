#include "Game/NPC/Rosetta.hpp"
#include "Game/Demo/AstroDemoFunction.hpp"
#include "Game/LiveActor/Nerve.hpp"
#include "Game/NameObj/NameObjArchiveListCollector.hpp"
#include "Game/NPC/RosettaDemoAstroDome.hpp"
#include "Game/NPC/RosettaDemoEpilogue.hpp"
#include "Game/NPC/RosettaDemoHeavensDoor.hpp"
#include "Game/NPC/TalkMessageCtrl.hpp"
#include "Game/NPC/TalkMessageFunc.hpp"
#include "Game/NPC/TurnJointCtrl.hpp"
#include "Game/Util.hpp"
#ifdef TARGET_PC
#include "Game/LiveActor/LodCtrl.hpp"
#include "Game/LiveActor/ModelObj.hpp"
#include "port/diagnostics.h"
#include "port/host_vector.h"
#include "port/seam_fill.h"
#include <JSystem/J3DGraphAnimator/J3DModel.hpp>
#include <JSystem/J3DGraphAnimator/J3DModelData.hpp>
#include <JSystem/J3DGraphAnimator/J3DMtxBuffer.hpp>
#include <JSystem/J3DGraphBase/J3DMaterial.hpp>
#include <JSystem/J3DGraphBase/J3DShape.hpp>
#include <JSystem/J3DGraphBase/J3DShapeDraw.hpp>
#include <JSystem/J3DGraphBase/J3DShapeMtx.hpp>
#include <JSystem/J3DGraphBase/J3DVertex.hpp>
#include <JSystem/JUtility/JUTNameTab.hpp>
#include <cstdlib>
#include <cstring>
#endif

namespace {
    static const s32 sWaitActionInterval = 300;
};  // namespace

#ifdef TARGET_PC
// GXV_SEAM_FILL (rosa325, #56, port/seam_fill.h): 1 (default; the Middle model's dress is slit down its front, 40 open edges, console A/B): the dress of all three
// models (High, Middle, Low) is drawn from both sides, so that a hole in its front shows dress and not what is behind her; 0 as 3.2.4. The "seam-fill:" lines are written either way: whether each model's dress is closed, and its textures. Once a scene, while it loads.
namespace {
    bool portSeamTris(J3DModel* model, J3DShape* shape, int index, PortHostVector< port::seamfill::Tri >* out) {
        J3DModelData* data = model->getModelData();
        const J3DVertexData& vd = data->getVertexData();
        int type = -1;
        u32 frac = 0;
        for (const GXVtxAttrFmtList* l = vd.getVtxAttrFmtList(); l != nullptr && l->attr != GX_VA_NULL; ++l) {
            if (l->attr == GX_VA_POS && l->cnt == GX_POS_XYZ && l->frac <= 15) {
                type = l->type;
                frac = l->frac;
            }
        }
        const u8* array = static_cast< const u8* >(vd.getVtxPosArray());
        if (array == nullptr || (type != GX_F32 && type != GX_S16) || shape->getVtxDesc() == nullptr) {
            return false;
        }
        u32 stride = 0, posOff = 0, posSize = 0, mtxOff = 0;
        bool hasMtx = false;
        for (const GXVtxDescList* d = shape->getVtxDesc(); d->attr != GX_VA_NULL; ++d) {
            if (d->type == GX_NONE) {
                continue;
            }
            if (d->type == GX_DIRECT && d->attr > GX_VA_TEX7MTXIDX) {
                return false;
            }
            const u32 size = d->type == GX_INDEX16 ? 2 : 1;
            if (d->attr == GX_VA_PNMTXIDX) {
                hasMtx = true;
                mtxOff = stride;
            } else if (d->attr == GX_VA_POS) {
                posOff = stride;
                posSize = size;
            }
            stride += size;
        }
        if (posSize == 0) {
            return false;
        }
        u16 slot[10];
        for (int i = 0; i < 10; ++i) {
            slot[i] = 0xFFFF;
        }
        bool good = true;
        for (u32 g = 0; g < shape->getMtxGroupNum(); ++g) {
            J3DShapeMtx* mtx = shape->getShapeMtx(g);
            J3DShapeDraw* draw = shape->getShapeDraw(g);
            if (mtx == nullptr || draw == nullptr || draw->getDisplayList() == nullptr) {
                return false;
            }
            for (u16 i = 0; i < mtx->getUseMtxNum() && i < 10; ++i) {
                if (mtx->getUseMtxIndex(i) != 0xFFFF) {
                    slot[i] = mtx->getUseMtxIndex(i);  // (0xFFFF: the group keeps the one before's)
                }
            }
            const auto corner = [&](const u8* v, port::seamfill::Corner* c) {
                const u32 s = hasMtx ? v[mtxOff] / 3u : 0u;
                const u32 p = posSize == 1 ? v[posOff] : static_cast< u32 >(v[posOff] << 8 | v[posOff + 1]);
                if (s > 9 || slot[s] >= data->getDrawMtxNum() || p >= vd.getVtxNum()) {
                    good = false;
                    return;
                }
                f32 in[3];
                if (type == GX_F32) {
                    memcpy(in, array + 12 * p, 12);
                } else {
                    s16 q[3];
                    memcpy(q, array + 6 * p, 6);
                    for (int i = 0; i < 3; ++i) {
                        in[i] = static_cast< f32 >(q[i]) / static_cast< f32 >(1u << frac);
                    }
                }
                const u16 row = slot[s], idx = data->getDrawMtxIndex(row);
                const f32(*m)[4] = data->getDrawMtxFlag(row) == 0 ? model->getAnmMtx(idx) : model->getWeightAnmMtx(idx);
                for (int i = 0; i < 3; ++i) {
                    c->p[i] = m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2] + m[i][3];
                }
                c->mtx = row;
            };
            const bool whole = port::seamfill::Triangles(draw->getDisplayList(), draw->getDisplayListSize(), stride, [&](const u8* a, const u8* b, const u8* c) {
                port::seamfill::Tri t;
                corner(a, &t.c[0]);
                corner(b, &t.c[1]);
                corner(c, &t.c[2]);
                t.shape = static_cast< u16 >(index);
                if (good) {
                    out->push_back(t);
                }
            });
            if (!whole || !good) {
                return false;
            }
        }
        return true;
    }

    void portSeamFill(LiveActor* actor, const char* level) {
        J3DModel* model = actor != nullptr ? MR::getJ3DModel(actor) : nullptr;
        if (model == nullptr || model->getModelData() == nullptr) {
            port_log_summary("seam-fill: %s: no model", level);
            return;
        }
        J3DModelData* data = model->getModelData();
        const char* e = std::getenv("GXV_SEAM_FILL");
        const bool on = e == nullptr || *e != '0';
        const int shapes = data->getShapeNum();
        PortHostVector< port::seamfill::Tri > tris;
        for (int s = 0; s < shapes; ++s) {
            if (!portSeamTris(model, data->getShapeNodePointer(s), s, &tris)) {
                port_log_summary("seam-fill: %s: shape %d of %d is not one this reads: nothing changed", level, s, shapes);
                return;
            }
        }
        TVec3f up;
        MR::calcUpVec(&up, actor);
        const f32 axis[3] = {up.x, up.y, up.z};
        PortHostVector< port::seamfill::Report > rep(shapes);
        port::seamfill::Analyse< PortHostVector >(tris, axis, shapes, 0.05f, rep.data());
        JUTNameTab* names = data->getMaterialName();
        int dresses = 0;
        for (int s = 0; s < shapes; ++s) {
            const port::seamfill::Report& r = rep[s];
            J3DMaterial* material = data->getShapeNodePointer(s)->getMaterial();
            const char* name = material != nullptr && names != nullptr ? names->getName(material->getIndex()) : nullptr;
            if (name == nullptr || strstr(name, "Clothe") == nullptr) {
                continue;
            }
            ++dresses;
            J3DDisplayListObj* list = material->getSharedDisplayListObj();
            u8* dl = list != nullptr ? list->getDisplayList(0) : nullptr;
            const u32 at = dl != nullptr ? port::seamfill::GenModeAt(dl, list->getDisplayListSize()) : 0;
            const bool opaque = (material->mMaterialMode & 1) != 0;
            const char* what = !opaque ? "see-through: left" : at == 0 ? "its material is not understood: left" : r.tris == 0 ? "no triangle read: left" : !port::seamfill::Take(r) ? "a lining on its corners: left" : !on ? "off" : "";
            if (*what == '\0') {
                if (port::seamfill::DrawBothSides(dl + at)) {
                    DCStoreRange(dl, list->getDisplayListSize());
                    list->portBump();
                    what = "drawn from both sides";
                } else {
                    what = "both sides already, or another cull mode: left";
                }
            }
            port_log_summary("seam-fill: GXV_SEAM_FILL=%d: %s model, shape %d (%s), %.0f-%.0f %% of the height, %u triangles: open edges %u, wrongly wound %u (of both, %u at 28-40 %% of "
                             "the height), between two matrices %u (up to %.4f apart), lining %u triangles / %u edges: %s",
                             on ? 1 : 0, level, s, name, static_cast< double >(r.lo * 100.0f), static_cast< double >(r.hi * 100.0f), r.tris, r.open, r.flip, r.near, r.split,
                             static_cast< double >(r.gap), r.twins, r.layered, what);
            for (u32 i = 0; i < 8 && material->getTevBlock() != nullptr; ++i) {
                const u16 no = material->getTevBlock()->getTexNo(i);
                if (no == 0xFFFF || no >= data->getTexture()->getNum()) {
                    continue;
                }
                const ResTIMG* t = data->getTexture()->getResTIMG(no);
                port_log_summary("seam-fill: %s model, %s texture %u: %ux%u, format %d, wrap %d / %d (0 clamp, 1 repeat, 2 mirror), filter %d / %d, %d level(s), LOD bias %.2f", level,
                                 name, i, static_cast< unsigned >(t->mWidth), static_cast< unsigned >(t->mHeight), static_cast< int >(t->mFormat), static_cast< int >(t->mWrapS),
                                 static_cast< int >(t->mWrapT), static_cast< int >(t->mMinType), static_cast< int >(t->mMagType), static_cast< int >(t->mImageNum),
                                 static_cast< double >(t->mLodBias) / 100.0);
            }
        }
        if (dresses == 0) {
            port_log_summary("seam-fill: %s model: none of its %d shapes is named as the dress: nothing changed", level, shapes);
        }
    }
}  // namespace
#endif

namespace NrvRosetta {
    NEW_NERVE(RosettaNrvReaction, Rosetta, Reaction);
    NEW_NERVE(RosettaNrvDemo, Rosetta, Demo);
};  // namespace NrvRosetta

Rosetta::Rosetta(const char* pName) : NPCActor(pName), mFadeStarter(this, -1), mDemoExecutor(), mTalkDemoExecutor(), mObjArg0(-1) {
}

void Rosetta::makeArchiveList(NameObjArchiveListCollector* pCollector, const JMapInfoIter& rIter) {
    pCollector->addArchive("Rosetta");
    pCollector->addArchive("RosettaMiddle");
    pCollector->addArchive("RosettaLow");

    s32 arg0;
    MR::getJMapInfoArg0WithInit(rIter, &arg0);

    switch (arg0) {
    case 0:
        RosettaDemoHeavensDoor1::makeArchiveList(pCollector, rIter);
        break;
    case 1:
        RosettaDemoHeavensDoor2::makeArchiveList(pCollector, rIter);
        break;
    case 2:
        RosettaDemoAstroDomeExplain::makeArchiveList(pCollector, rIter);
        break;
    }
}

void Rosetta::init(const JMapInfoIter& rIter) {
    NPCActorCaps caps("Rosetta");
    caps.setDefault();
    caps.setIndirect();
    caps.mSensor = false;
    caps.mUseShadow = true;
    caps.mMakeActor = false;
    caps.mBinder = false;
    caps.mMessageOffset.x = 0.0f;
    caps.mMessageOffset.y = 0.0f;
    caps.mMessageOffset.z = 0.0f;
    caps.mTalkJointName = "Chin";
    caps.mReactionNerve = &NrvRosetta::RosettaNrvReaction::sInstance;
    NPCActor::initialize(rIter, caps);

    initHitSensor(2);
    MR::addHitSensorNpc(this, "Head", 8, 70.0f, TVec3f(0.0f, 160.0f, 0.0f));
    MR::addHitSensorNpc(this, "Body", 8, 80.0f, TVec3f(0.0f, 50.0f, 0.0f));

    if (mMsgCtrl != nullptr) {
        MR::registerBranchFunc(getMsgCtrl(), TalkMessageFunc(this, &Rosetta::branchFunc));
        MR::registerEventFunc(getMsgCtrl(), TalkMessageFunc(this, &Rosetta::eventFunc));
        MR::onStartOnlyFront(mMsgCtrl);
    }

    MR::startBrk(this, "Normal");
    MR::getJMapInfoArg0NoInit(rIter, &mObjArg0);
    AstroDemoFunction::tryRegisterAstroDemoAll(this, rIter);
    MR::tryRegisterDemoCast(this, "\x90\xd4\x82\xa2\x83\x58\x83\x5e\x81\x5b", rIter);
    MR::tryRegisterDemoCast(this, "\x83\x60\x83\x52\x83\x4b\x83\x43\x83\x68\x83\x66\x83\x82", rIter);
    MR::tryRegisterDemoCast(this, "\x83\x47\x83\x73\x83\x8d\x81\x5b\x83\x4f\x83\x66\x83\x82", rIter);
    AstroDemoFunction::tryRegisterSimpleCastIfAstroGalaxy(this);

    mTurnJointCtrl = new TurnJointCtrl(this);
    mTurnJointCtrl->init(40.0f, 0.0f, 5.0f);
    mTurnJointCtrl->addFace("Head", 0.6f, TurnJointCtrl::Z, TurnJointCtrl::Y, TurnJointCtrl::X);
    mTurnJointCtrl->addWaist("Spine2", 0.4f, TurnJointCtrl::Z, TurnJointCtrl::X, TurnJointCtrl::Y);
    makeActorAppeared();

    if (MR::isDemoCast(this, "\x83\x60\x83\x52\x83\x4b\x83\x43\x83\x68\x83\x66\x83\x82")) {
        mDemoExecutor = new RosettaDemoHeavensDoor1(this, rIter);
    } else if (MR::isDemoCast(this, "\x90\xd4\x82\xa2\x83\x58\x83\x5e\x81\x5b")) {
        mDemoExecutor = new RosettaDemoHeavensDoor2(this, rIter);
    } else if (MR::isDemoCast(this, "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x8f\xf3\x8b\xb5\x90\xe0\x96\xbe\x83\x66\x83\x82")) {
        mDemoExecutor = new RosettaDemoAstroDomeExplain(this, rIter);
    } else if (MR::isDemoCast(this, "\x83\x47\x83\x73\x83\x8d\x81\x5b\x83\x4f\x83\x66\x83\x82")) {
        mDemoExecutor = new RosettaDemoEpilogue(this, rIter);
    } else if (MR::isDemoCast(this, "\x83\x8d\x83\x5b\x83\x62\x83\x5e\x8d\xc5\x8f\x49\x8c\x88\x90\xed\x83\x66\x83\x82")) {
        mDemoExecutor = new RosettaDemoAstroDomeFinalBattle(this, rIter);
    }

    mTalkDemoExecutor = new RosettaDemoAstroDomeTalk(this, rIter);
    MR::startBckNoInterpole(this, "WaitA");
    MR::calcAnimDirect(this);
#ifdef TARGET_PC
    portSeamFill(this, "High");
    if (mLodCtrl != nullptr) {
        LiveActor* const lower[2] = {mLodCtrl->_10, mLodCtrl->_14};
        for (int i = 0; i < 2; ++i) {
            if (lower[i] != nullptr) {
                MR::calcAnimDirect(lower[i]);
            }
            portSeamFill(lower[i], i == 0 ? "Middle" : "Low");
        }
    }
#endif

    if (mMsgCtrl != nullptr) {
        MR::setDistanceToTalk(mMsgCtrl, 200.0f);
    }

    MR::useStageSwitchWriteB(this, rIter);
    mParam.setMoveTalkNoTurnAction("WaitA", "TalkA");
    setDefaults();
    _12C = 1500.0f;
}

bool Rosetta::receiveMsgPlayerAttack(u32 msg, HitSensor* pSender, HitSensor* pReceiver) {
    return NPCActor::receiveMsgPlayerAttack(msg, pSender, pReceiver);
}

void Rosetta::calcAndSetBaseMtx() {
    mTurnJointCtrl->setCallBackFunction();
    NPCActor::calcAndSetBaseMtx();
}

void Rosetta::startDemo(NerveExecutor* pExecutor) {
    mDemoExecutor = pExecutor;
    pushNerve(&NrvRosetta::RosettaNrvDemo::sInstance);
    mTurnJointCtrl->invalidate();
}

void Rosetta::endDemo() {
    MR::startBckNoInterpole(this, "WaitA");
    mDemoExecutor = nullptr;
    setToDefault();
    popNerve();
    mTurnJointCtrl->validate();
}

void Rosetta::endDemoWithInterpole() {
    mDemoExecutor = nullptr;
    popNerve();
    mTurnJointCtrl->startCtrl(60);
}

void Rosetta::control() {
    if (canUpdateStarePos()) {
        TVec3f starePos;
        MR::calcPlayerFaceStarePos(&starePos, MR::getJointMtx(this, "Head"), getBaseMtx());
        mTurnJointCtrl->setStarePos(starePos);
    }

    mTurnJointCtrl->update();

    if (mMsgCtrl != nullptr && MR::isTalkStart(mMsgCtrl)) {
        switch (MR::getRandom(0, 3)) {
        case 0:
            mParam._1C = "TalkA";
            break;
        case 1:
            mParam._1C = "TalkB";
            break;
        case 2:
            mParam._1C = "TalkC";
            break;
        }
    }

    if (MR::isIntervalStep(this, ::sWaitActionInterval)) {
        switch (MR::getRandom(0, 2)) {
        case 0:
            mParam._14 = "WaitA";
            break;
        case 1:
            mParam._14 = "WaitB";
            break;
        }
    }

    NPCActor::control();
#ifdef TARGET_PC
    // (GXV_SEAM_FILL's log: which of her models the picture shows, at the first turn and at each change)
    static const LiveActor* sShown = nullptr;
    static int sLines = 0;
    if (mLodCtrl != nullptr && mLodCtrl->_8 != sShown && sLines < 48 && !MR::isClipped(this)) {
        sShown = mLodCtrl->_8;
        ++sLines;
        port_log_summary("seam-fill: Rosalina is shown with the %s model, %.0f units deep", sShown == this ? "High" : sShown == mLodCtrl->_10 ? "Middle" : sShown == mLodCtrl->_14 ? "Low" : "?",
                         static_cast< double >(MR::calcCameraDistanceZ(mPosition)));
    }
#endif
}

bool Rosetta::branchFunc(u32) {
    return false;
}

bool Rosetta::eventFunc(u32 msg) {
    switch (msg) {
    case 0:
        if (!MR::isPlayingStageBgmName("BGM_FLYING_A")) {
            MR::setNextStageBGM("BGM_SENARIO_SEL_3");
            MR::stopStageBGM(30);
        }
        break;
    case 1:
        MR::onGameEventFlagGalaxyOpen("KoopaBattleVs3Galaxy");
        if (!isEmptyNerve()) {
            popNerve();
        }
        tryPushNullNerve();
        break;
    case 2:
        if (!MR::isPlayingStageBgmName("BGM_FLYING_A")) {
            MR::setNextStageBGM("STM_ASTRO_OUT_3");
            MR::stopStageBGM(60);
        }
        break;
    case 4:
        if (mFadeStarter.update()) {
            MR::onSwitchA(this);
            return true;
        }
        return false;
    }

    return true;
}

bool Rosetta::canUpdateStarePos() const {
    if (isNerve(&NrvRosetta::RosettaNrvReaction::sInstance)) {
        return false;
    }

    TVec3f dir = *MR::getPlayerPos() - mPosition;
    TVec3f yDir;
    MR::extractMtxYDir(getBaseMtx(), &yDir);

    if (MR::normalizeOrZero(&dir)) {
        return false;
    }

    return !(MR::vecKillElement(dir, yDir, &dir) > 0.95f);
}

void Rosetta::exeReaction() {
    if (MR::isFirstStep(this)) {
    }

    if (_D8) {
        MR::startSound(this, "SE_SM_ROSETTA_BARRIER");
    }

    if (isPointingSe()) {
        MR::startDPDHitSound();
        MR::startSound(this, "SE_SV_ROSETTA_POINT");
    }

    if (_D9) {
        MR::startSound(this, "SE_SV_ROSETTA_SPIN");
    }

    if (_DB) {
        MR::startSound(this, "SE_SV_ROSETTA_STAR_PIECE_HIT");
    }

    if (MR::tryStartReactionAndPopNerve(this)) {
        return;
    }
}

void Rosetta::exeDemo() {
    mDemoExecutor->updateNerve();
}
