#include "Game/MapObj/PlantGroup.hpp"
#include "Game/LiveActor/HitSensor.hpp"
#ifdef TARGET_PC
#include "Game/LiveActor/ClippingActorHolder.hpp"
#include "Game/LiveActor/ClippingActorInfo.hpp"
#include "Game/LiveActor/ClippingDirector.hpp"
#endif
#include "Game/LiveActor/Nerve.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Util.hpp"
#include <JSystem/JMath/JMATrigonometric.hpp>
#ifdef TARGET_PC
#include "Game/Animation/XanimePlayer.hpp"
#include "Game/LiveActor/ActorLightCtrl.hpp"
#include "Game/LiveActor/ModelManager.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include <JSystem/J3DGraphAnimator/J3DModel.hpp>
#include "port/diagnostics.h"
#include "port/plantfar.h"
#include "port/plantmerge.h"
#include "port/host_vector.h"
#include "Game/Util/MemoryUtil.hpp"
#include <JSystem/JKernel/JKRSolidHeap.hpp>
#include <JSystem/J3DGraphAnimator/J3DJoint.hpp>
#include <JSystem/J3DGraphAnimator/J3DModelData.hpp>
#include <JSystem/J3DGraphAnimator/J3DMtxBuffer.hpp>
#include <JSystem/J3DGraphBase/J3DShape.hpp>
#include <JSystem/J3DGraphBase/J3DShapeDraw.hpp>
#include <JSystem/J3DGraphBase/J3DShapeMtx.hpp>
#include <JSystem/J3DGraphBase/J3DVertex.hpp>
#include "port/popin.h"
#include "port/popin_site.h"  // (fix31: port_pb_floor, the floor's / release's guard word)
#include "port/turn_prof.h"  // (GXV_HR_PLANTMOVE, GXV_TURN_PROF: perf.cpp)
#include <cstdlib>
extern "C" const TVec3f* port_safe_player_pos(void);  // (decomp/src/Game/LiveActor/LodCtrl.cpp; flow23)
#include "port/pose_phase.h"  // (ratecut31: GXV_POSE_PHASE, GXV_HR_PLANTMOVE's left-out movements on the skip turn; perf.cpp)
extern "C" int port_pose_phase_mode(void);
extern "C" int port_pose_phase_skip;
extern "C" int port_pose_phase_census_flag;
extern "C" void port_pose_phase_note(int kind, int age, int tagged);
extern "C" int port_pb_budget_on(void);
extern "C" int port_safe_cam_exists(void);
extern "C" float port_pb_plant_far_dist(void);  // (GXV_DECOR_KEEP=2; 0 = off, also in a multiplayer session)
extern "C" int port_pb_demo_off(void);
extern "C" float port_pb_scale(void);
extern "C" int64_t port_host_time_ns(void);  // (popin31b: the census's price line)
extern "C" int port_perf_mode_60(void);
extern "C" float port_popin_zoom(void);  // (LodCtrl.cpp)
extern "C" int port_net_session_lockstep(void);
#include "port/lockstep.h"
#endif

namespace {
    const s32 hIsShakableStep = 20;
    const f32 sSize = 160.0f;
    const f32 sCollisionRadius = 50.0f;
    // sWindRadius
    // sMaxAnimRate
    // sMinAnimRate
    const f32 sCheckLineLength = 1000.0f;
    const f32 sCoinVel = 30.0f;
    const f32 sDPDTouchRadius = 100.0f;
    const f32 sScratchVel = 6.0f;
    const s32 hGenerateItemTouch = 1;
    const s32 sHintEffectEmitInterval = 300;
    const f32 hShakeStartFrame = 3.0f;
    const f32 hWeakRate = 0.5f;
    const f32 hMiddleRate = 1.0f;
    const f32 hStrongRate = 1.5f;
    const f32 hStrongDist = 100.0f;
    const f32 hMiddleDist = 300.0f;
    const f32 hWeakDist = 500.0f;
}  // namespace

void PlantGroup_FORCE_MATCH_SDATA2() {
    (void)1.0f;
    (void)0.0f;
    (void)3.8146973e-06f;
    (void)-3.8146973e-06f;
    (void)0.5f;
    (void)3.0f;
    (void)PI;
    (void)HALF_PI;
    (void)2.0f;
    (void)-HALF_PI;
}

namespace NrvPlantMember {
    NEW_NERVE(HostTypeNrvWait, PlantMember, Wait);
    NEW_NERVE(HostTypeNrvHint, PlantMember, Hint);
    NEW_NERVE(HostTypeNrvShakeWeak, PlantMember, ShakeWeak);
    NEW_NERVE(HostTypeNrvShakeMiddle, PlantMember, ShakeMiddle);
    NEW_NERVE(HostTypeNrvShakeStrong, PlantMember, ShakeStrong);
}  // namespace NrvPlantMember

PlantGroup::PlantGroup(const char* pName)
    : LiveActor(pName), mMembers(), mMemberCount(7), mPlantType(), mIsStarPiece(), mHintPosition(0.0f), mHintRotation(0.0f),
      mHintTimer(::sHintEffectEmitInterval), mHintIndex() {
}

void PlantGroup::init(const JMapInfoIter& rIter) {
    MR::connectToScene(this, MR::MovementType_MapObj, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_None);
    MR::initDefaultPos(this, rIter);
    const char* name = nullptr;
    MR::getObjectName(&name, rIter);

    if (MR::isEqualString(name, "FlowerGroup")) {
        mPlantType = 1;
    } else if (MR::isEqualString(name, "FlowerBlueGroup")) {
        mPlantType = 2;
    } else {
        mPlantType = 0;
    }

    s32 count = -1;
    MR::getJMapInfoArg0NoInit(rIter, &count);

    if (count > 0) {
        mMemberCount = count;
    } else if (count == -1) {
        mMemberCount = 7;
    }

    s32 itemCount = 0;
    MR::getJMapInfoArg1NoInit(rIter, &itemCount);

    if (itemCount < 0) {
        itemCount = 0;
    }
#ifdef TARGET_PC
    if (itemCount == 0 && (MR::isEqualString(name, "CutBushGroup") || MR::isEqualString(name, "FlowerBlueGroup")) &&
        MR::isEqualStageName("HoneyBeeKingdomGalaxy")) {
        const char* mode = std::getenv("GXV_HONEY_PLANT_REVEAL");
        mPortSplitNeutral = !(mode && *mode == '0');
    }
#endif

    s32 itemType = -1;
    MR::getJMapInfoArg2NoInit(rIter, &itemType);

    if (itemType == 1) {
        mIsStarPiece = true;
        MR::declareStarPiece(this, itemCount);
    } else {
        mIsStarPiece = false;
        MR::declareCoin(this, itemCount);
    }

    initMember(itemCount, rIter);
    initSound(4, false);
    initEffectKeeper(0, "Bush", false);
    MR::setEffectHostSRT(this, "HintShakeLeaf", &mHintPosition, &mHintRotation, nullptr);
    MR::initStarPointerTarget(this, 0.0f, TVec3f(0.0f));
    MR::useStageSwitchSleep(this, rIter);
    MR::useStageSwitchReadAppear(this, rIter);

    if (MR::isValidSwitchAppear(this)) {
        makeActorDead();
        MR::syncStageSwitchAppear(this);
    } else {
        makeActorAppeared();
    }

    MR::tryRegisterDemoCast(this, rIter);
    mHintTimer = MR::getRandom(3, 10) * 10;
}

void PlantGroup::makeActorAppeared() {
#ifdef TARGET_PC
    portPayOwed();
#endif
    LiveActor::makeActorAppeared();

    for (s32 i = 0; i < mMemberCount; i++) {
        mMembers[i]->makeActorAppeared();
    }
}

void PlantGroup::makeActorDead() {
#ifdef TARGET_PC
    portPayOwed();
#endif
    LiveActor::makeActorDead();

    for (s32 i = 0; i < mMemberCount; i++) {
        mMembers[i]->makeActorDead();
    }
}

void PlantGroup::initMember(s32 itemCount, const JMapInfoIter&) {
    mMembers = new PlantMember*[mMemberCount];

    for (s32 i = 0; i < mMemberCount; i++) {
        if (mPlantType == 1) {
            mMembers[i] = new PlantMember("\x89\xd4", "Flower", false, nullptr);
        } else if (mPlantType == 2) {
            mMembers[i] = new PlantMember("\x90\xc2\x82\xa2\x89\xd4", "FlowerBlue", false, nullptr);
        } else {
            mMembers[i] = new PlantMember("\x91\x90", "CutBush", true, nullptr);
        }

        mMembers[i]->initWithoutIter();
#ifdef TARGET_PC
        mMembers[i]->mDetailIdx = static_cast< u16 >(i);  // (detail25: the stable choice of the thinning)
#endif
        MR::invalidateClipping(mMembers[i]);

        if (i < itemCount) {
            mMembers[i]->mHasItem = true;
        } else {
            mMembers[i]->mHasItem = false;
        }
    }

    for (s32 i = 0; i < mMemberCount; i++) {
        s32 index = MR::getRandom(0, i + 1);
        bool hasItem = mMembers[i]->mHasItem;
        mMembers[i]->mHasItem = mMembers[index]->mHasItem;
        mMembers[index]->mHasItem = hasItem;
    }

    initHitSensor(1);
    MR::addHitSensorMapObj(this, "\x8b\xab\x8a\x45\x8b\x85", 16, 100.0f, TVec3f(gZeroVec));
}

#ifdef TARGET_PC
// GXV_PLANT_MERGE (port/plantmerge.h has the why and the how): a resting bed beyond GXV_PLANT_MERGE_DIST (3000 units = 30 m) of the camera is drawn as one model.
// Default: on in Performance mode; 0 off, 1 on in both modes. Off in a multiplayer / lockstep session (a merged bed's members do not move).
//   - what is drawn: every member, its size, place and pose, as before; only the sway stands still while the bed is merged (it stops where it was and goes on from there).
//   - which beds: 3..7 members alive, a model whose every shape is rigid groups ('SMTX', no billboard, no envelope, no CPU skinning, indexed 16-bit or float vertices).
//   - states: live -> each member is held (plantfar::kHold, posed once by the flush) -> geometry made from the held members' joint matrices (one bed a turn) -> merged: the
//     leader's shape packets carry the merged shapes, the others are kDrop (not moved, posed, viewed or drawn). A touch, a shake, a hint, the pointer or the distance puts the
//     bed back in the same turn, before its next draw.
//   - the leader's flush radius covers the bed while merged (GXV_FLUSH_OFFSCREEN tests it at the leader's place).
// The text between the PORT_PLANTMERGE markers is compiled as it stands by the host test (tools/test_plantmerge.sh).
// PORT_PLANTMERGE_BEGIN
struct PortPlantMerge {
    struct Run {
        u16 shape, group, joint;
        u32 posNum, nrmNum, posBase, nrmBase;
        u16 *posSrc, *nrmSrc;
    };
    int members = 0, runs = 0, shapes = 0;
    PlantMember* list[port::plantmerge::kMaxMembers];
    f32 madeFrame[port::plantmerge::kMaxMembers];
    Run run[port::plantmerge::kMaxRuns];
    J3DShape** own = nullptr;
    J3DShape** orig = nullptr;
    J3DVertexData* vd = nullptr;
    f32 *pos = nullptr, *nrm = nullptr;
    u32 posNum = 0, nrmNum = 0;
    void *origPos = nullptr, *origNrm = nullptr;
    f32 origRadius = 0.0f;
    bool made = false, merged = false, bad = false;
    bool unseen = false;  // (this turn is the bed's first after being clipped)
    u32 lastPicture = 0;  // (the last picture the geometry may have been drawn in)
    s32 wait = 0;   // turns the bed has waited for the made geometry's frame
    s32 busy = 0;   // turns in a row (between merges) in which it was far enough and a member could not rest
};
namespace {
u32 sMergeTurnTick = 0, sMergeMakeTick = 0;
struct MergeCensus { u32 turns = 0, usable = 0, refused = 0, makes = 0, merges = 0, splits = 0, most = 0, now = 0; u64 sum = 0; } sMergeCensus;
int PortMergeOn() {
    static const int v = [] { const char* e = std::getenv("GXV_PLANT_MERGE"); return e && *e ? std::atoi(e) : -1; }();
    return v < 0 ? port_perf_mode_60() : v;
}
f32 PortMergeDist() {
    static const f32 v = [] { const char* e = std::getenv("GXV_PLANT_MERGE_DIST"); const f32 d = e && *e ? static_cast< f32 >(std::atof(e)) : 3000.0f; return d < 1500.0f ? 1500.0f : d; }();
    return v;
}
// GXV_PLANT_MERGE_LIMIT (1; 0 = as rc3f): GXV_DECOR_KEEP_BEDS also counts merged beds. GXV_PLANT_MERGE_SNAP (1): a bed coming into view with its geometry made takes that
// geometry's pose at once, instead of being drawn as 7 flowers until its sway passes it (up to a whole loop).
bool PortMergeLimit() {
    static const bool v = [] { const char* e = std::getenv("GXV_PLANT_MERGE_LIMIT"); return !(e && *e == '0'); }();
    return v;
}
bool PortMergeSnap() {
    static const bool v = [] { const char* e = std::getenv("GXV_PLANT_MERGE_SNAP"); return !(e && *e == '0'); }();
    return v;
}
bool PortMergeSession() { return port_net_session_lockstep() != 0 || port::lockstep::On(); }
// the vertex of a shape's list; false: not one the merge can rewrite
bool PortMergeFormat(J3DShape* shape, port::plantmerge::Format* f) {
    const GXVtxDescList* d = shape->getVtxDesc();
    if (d == nullptr) {
        return false;
    }
    for (u32 guard = 0; d->attr != GX_VA_NULL; ++d) {
        if (++guard > 26) {
            return false;
        }
        if (d->type == GX_NONE) {
            continue;
        }
        if ((d->type != GX_INDEX8 && d->type != GX_INDEX16) || d->attr < GX_VA_POS || d->attr > GX_VA_TEX7) {
            return false;  // (a matrix index, a direct value, NBT)
        }
        const u32 z = d->type == GX_INDEX8 ? 1 : 2;
        if (d->attr == GX_VA_POS) {
            f->posOff = f->stride;
            f->posSize = z;
        } else if (d->attr == GX_VA_NRM) {
            f->nrmOff = f->stride;
            f->nrmSize = z;
        }
        f->stride += z;
    }
    return f->posSize != 0;
}
// a value of the model's own position / normal array (GX: a 16-bit normal always has 14 fraction bits)
void PortMergeRead(const void* array, int type, u32 frac, u32 idx, f32* o) {
    if (type == GX_F32) {
        memcpy(o, static_cast< const u8* >(array) + 12u * idx, 12);
        return;
    }
    s16 v[3];
    memcpy(v, static_cast< const u8* >(array) + 6u * idx, 6);
    const f32 k = 1.0f / static_cast< f32 >(1u << frac);
    for (int i = 0; i < 3; ++i) {
        o[i] = static_cast< f32 >(v[i]) * k;
    }
}
bool PortMergeTypes(const J3DVertexData& vd, int* posType, u32* posFrac, int* nrmType) {
    *posType = -1;
    *nrmType = -1;
    *posFrac = 0;
    const GXVtxAttrFmtList* l = vd.getVtxAttrFmtList();
    for (u32 guard = 0; l != nullptr && l->attr != GX_VA_NULL && guard < 26; ++l, ++guard) {
        if (l->attr == GX_VA_POS) {
            if (l->cnt != GX_POS_XYZ || (l->type != GX_F32 && l->type != GX_S16) || l->frac > 15) {
                return false;
            }
            *posType = l->type;
            *posFrac = l->frac;
        } else if (l->attr == GX_VA_NRM) {
            if (l->cnt != GX_NRM_XYZ || (l->type != GX_F32 && l->type != GX_S16)) {
                return false;
            }
            *nrmType = l->type;
        }
    }
    return *posType >= 0;
}
// The bed's merged shapes, made once at the stage's load (scene heap): the lists and the vertex state. The vertices follow when the bed first merges.
PortPlantMerge* PortMergeMake(PlantGroup* bed) {
    using namespace port::plantmerge;
    if (PortMergeOn() == 0 || PortMergeSession() || bed->mMemberCount < 3 || bed->mMemberCount > kMaxMembers) {
        return nullptr;
    }
    ++sMergeCensus.refused;
    PortPlantMerge tmp;
    for (s32 i = 0; i < bed->mMemberCount; ++i) {
        PlantMember* m = bed->mMembers[i];
        if (!MR::isDead(m) && MR::getJ3DModel(m) != nullptr) {
            tmp.list[tmp.members++] = m;
        }
    }
    if (tmp.members < 3) {
        return nullptr;
    }
    J3DModel* lead = MR::getJ3DModel(tmp.list[0]);
    J3DModelData* data = lead->getModelData();
    for (int i = 0; i < tmp.members; ++i) {
        J3DModel* model = MR::getJ3DModel(tmp.list[i]);
        if (model->getModelData() != data || (model->mFlags & 0x1Cu) != 0 || (model->getMtxCalcMode() != 0 && model->getMtxCalcMode() != 2)) {
            return nullptr;
        }
    }
    const J3DVertexData& vd = data->getVertexData();
    int posType, nrmType;
    u32 posFrac;
    if (!PortMergeTypes(vd, &posType, &posFrac, &nrmType) || vd.getVtxPosArray() == nullptr || lead->mVertexBuffer.mVtxPosArray[0] != vd.getVtxPosArray() ||
        lead->mVertexBuffer.mVtxNrmArray[0] != vd.getVtxNrmArray() || lead->mUnkCalc1 != nullptr || lead->mSkinDeform != nullptr || lead->mDeformData != nullptr) {
        return nullptr;
    }
    const u32 srcPos = vd.getVtxNum(), srcNrm = vd.getNrmNum();
    const int shapeNum = data->getShapeNum();
    if (srcPos == 0 || srcPos > 4096 || srcNrm > 4096 || shapeNum == 0 || shapeNum > kMaxRuns) {
        return nullptr;
    }
    // first pass: every run's distinct vertices and the sizes
    PortHostVector< u16 > pm(srcPos), nm(srcNrm + 1), ps(srcPos), ns(srcNrm + 1);
    Count count[kMaxRuns];
    Format fmt[kMaxRuns];
    for (int s = 0; s < shapeNum; ++s) {
        J3DShape* shape = data->getShapeNodePointer(s);
        Format f;
        if (shape->mHasNBT || shape->mHasPNMTXIdx || (shape->mFlags & (J3DShpFlag_EnableLod | J3DShpFlag_NoMtx)) != 0 || !PortMergeFormat(shape, &f) ||
            (f.nrmSize != 0 && (nrmType < 0 || vd.getVtxNrmArray() == nullptr))) {
            return nullptr;
        }
        for (u32 g = 0; g < shape->getMtxGroupNum(); ++g) {
            J3DShapeMtx* mtx = shape->mShapeMtx[g];
            J3DShapeDraw* draw = shape->mShapeDraw[g];
            if (tmp.runs == kMaxRuns || mtx == nullptr || draw == nullptr || mtx->getType() != 'SMTX') {
                return nullptr;
            }
            const u16 row = mtx->getUseMtxIndex(0);
            if (data->getDrawMtxFlag(row) != 0 || data->getJointNodePointer(data->getDrawMtxIndex(row))->getMtxType() != 0) {
                return nullptr;  // (an envelope, a billboard)
            }
            PortPlantMerge::Run& r = tmp.run[tmp.runs];
            for (u32 i = 0; i < srcPos; ++i) pm[i] = kNone;
            for (u32 i = 0; i <= srcNrm; ++i) nm[i] = kNone;
            if (!Scan(draw->getDisplayList(), draw->getDisplayListSize(), f, srcPos, srcNrm, pm.data(), nm.data(), nullptr, nullptr, &count[tmp.runs])) {
                return nullptr;
            }
            fmt[tmp.runs] = f;
            r.shape = static_cast< u16 >(s);
            r.group = static_cast< u16 >(g);
            r.joint = data->getDrawMtxIndex(row);
            r.posNum = count[tmp.runs].pos;
            r.nrmNum = count[tmp.runs].nrm;
            r.posBase = tmp.posNum;
            r.nrmBase = tmp.nrmNum;
            tmp.posNum += r.posNum * tmp.members;
            tmp.nrmNum += r.nrmNum * tmp.members;
            ++tmp.runs;
        }
    }
    if (tmp.runs == 0 || tmp.posNum > 6000 || tmp.nrmNum > 6000) {  // (a big model gains little by it: at most ~200 KB a bed)
        return nullptr;
    }
    {
        // The memory is the scene's own large heap (GX reads the vertices and lists only from the game's memory); the bed stays as it is where that would leave under 2 MiB.
        u32 need = (tmp.posNum + tmp.nrmNum) * 12 + shapeNum * 512;
        for (int i = 0; i < tmp.runs; ++i) {
            need += ListBytes(count[i], tmp.members) + (count[i].pos + count[i].nrm) * 2;
        }
        JKRHeap* heap = MR::getSceneHeapGDDR3();
        if (heap == nullptr || heap->getFreeSize() < static_cast< s32 >(need + 4096u + (2u << 20))) {
            return nullptr;
        }
    }
    MR::CurrentHeapRestorer heapScope(MR::getSceneHeapGDDR3());
    // second pass: the memory, the lists, the shapes
    PortPlantMerge* m = new PortPlantMerge(tmp);
    m->shapes = shapeNum;
    m->own = new J3DShape*[shapeNum];
    m->orig = new J3DShape*[shapeNum];
    m->pos = reinterpret_cast< f32* >(new (0x20) u8[ALIGN_NEXT(m->posNum * 12, 0x20)]);
    m->nrm = m->nrmNum != 0 ? reinterpret_cast< f32* >(new (0x20) u8[ALIGN_NEXT(m->nrmNum * 12, 0x20)]) : nullptr;
    m->vd = new J3DVertexData(vd);
    m->vd->mVtxNum = m->posNum;
    m->vd->mNrmNum = m->nrmNum;
    m->vd->mVtxPosArray = m->pos;
    m->vd->mVtxNrmArray = m->nrm != nullptr ? static_cast< void* >(m->nrm) : vd.getVtxNrmArray();
    u32 fn = 0;
    while (vd.getVtxAttrFmtList()[fn].attr != GX_VA_NULL) {
        ++fn;
    }
    GXVtxAttrFmtList* fl = new GXVtxAttrFmtList[fn + 1];
    for (u32 i = 0; i <= fn; ++i) {
        fl[i] = vd.getVtxAttrFmtList()[i];
        if (fl[i].attr == GX_VA_POS || fl[i].attr == GX_VA_NRM) {
            fl[i].type = GX_F32;
            fl[i].frac = 0;
        }
    }
    m->vd->mVtxAttrFmtList = fl;
    for (int s = 0; s < shapeNum; ++s) {
        J3DShape* from = data->getShapeNodePointer(s);
        J3DShape* to = new J3DShape(*from);
        u32 dn = 0;
        while (from->getVtxDesc()[dn].attr != GX_VA_NULL) {
            ++dn;
        }
        GXVtxDescList* dl = new GXVtxDescList[dn + 1];
        for (u32 i = 0; i <= dn; ++i) {
            dl[i] = from->getVtxDesc()[i];
            if ((dl[i].attr == GX_VA_POS || dl[i].attr == GX_VA_NRM) && dl[i].type != GX_NONE) {
                dl[i].type = GX_INDEX16;
            }
        }
        to->mVtxDesc = dl;
        to->mVertexData = m->vd;
        to->mShapeDraw = new J3DShapeDraw*[from->getMtxGroupNum()];
        to->mVcdVatCmd = new (0x20) u8[J3DShape::kVcdVatDLSize];
        to->makeVcdVatCmd();
        m->orig[s] = from;
        m->own[s] = to;
    }
    for (int i = 0; i < m->runs; ++i) {
        PortPlantMerge::Run& r = m->run[i];
        J3DShapeDraw* draw = m->orig[r.shape]->mShapeDraw[r.group];
        for (u32 k = 0; k < srcPos; ++k) pm[k] = kNone;
        for (u32 k = 0; k <= srcNrm; ++k) nm[k] = kNone;
        Count c;
        Scan(draw->getDisplayList(), draw->getDisplayListSize(), fmt[i], srcPos, srcNrm, pm.data(), nm.data(), ps.data(), ns.data(), &c);
        r.posSrc = new u16[r.posNum];
        memcpy(r.posSrc, ps.data(), r.posNum * 2);
        r.nrmSrc = r.nrmNum != 0 ? new u16[r.nrmNum] : nullptr;
        if (r.nrmNum != 0) {
            memcpy(r.nrmSrc, ns.data(), r.nrmNum * 2);
        }
        const u32 bytes = ListBytes(c, m->members);
        u8* list = new (0x20) u8[bytes];
        Write(draw->getDisplayList(), draw->getDisplayListSize(), fmt[i], c, pm.data(), nm.data(), r.posBase, r.nrmBase, m->members, list);
        DCStoreRange(list, bytes);
        m->own[r.shape]->mShapeDraw[r.group] = new J3DShapeDraw(list, bytes);
    }
    --sMergeCensus.refused;
    ++sMergeCensus.usable;
    return m;
}
void PortMergeJoint(PlantMember* a, u16 joint, Mtx out) {
    J3DModel* model = MR::getJ3DModel(a);
    if (model->getMtxCalcMode() == 2) {
        Mtx one, base;
        PSMTXIdentity(one);
        J3DCalcViewBaseMtx(one, model->mBaseScale, model->mBaseTransformMtx, base);
        PSMTXConcat(base, model->getAnmMtx(joint), out);
    } else {
        PSMTXCopy(model->getAnmMtx(joint), out);
    }
}
// The merged vertices from the members' joint matrices as they were posed last. false: a matrix cannot be used (the bed is then drawn as before, for good).
bool PortMergeFill(PortPlantMerge* m) {
    using namespace port::plantmerge;
    const J3DVertexData& vd = MR::getJ3DModel(m->list[0])->getModelData()->getVertexData();
    int posType, nrmType;
    u32 posFrac;
    if (!PortMergeTypes(vd, &posType, &posFrac, &nrmType)) {
        return false;
    }
    f32 most = 0.0f;
    for (int i = 0; i < m->runs; ++i) {
        const PortPlantMerge::Run& r = m->run[i];
        Mtx lead, other;
        PortMergeJoint(m->list[0], r.joint, lead);
        for (int k = 0; k < m->members; ++k) {
            f32 rel[3][4], nrm[3][3];
            PortMergeJoint(m->list[k], r.joint, other);
            if (!Relative(lead, other, rel, nrm)) {
                return false;
            }
            f32* p = m->pos + 3 * (r.posBase + k * r.posNum);
            for (u32 v = 0; v < r.posNum; ++v, p += 3) {
                f32 s[3];
                PortMergeRead(vd.getVtxPosArray(), posType, posFrac, r.posSrc[v], s);
                Point(rel, s, p);
                for (int c = 0; c < 3; ++c) {
                    const f32 a = __builtin_fabsf(p[c]);
                    if (!(a < 30000.0f)) {
                        return false;
                    }
                    most = a > most ? a : most;
                }
            }
            f32* n = m->nrm != nullptr ? m->nrm + 3 * (r.nrmBase + k * r.nrmNum) : nullptr;
            for (u32 v = 0; v < r.nrmNum; ++v, n += 3) {
                f32 s[3];
                PortMergeRead(vd.getVtxNrmArray(), nrmType, 14, r.nrmSrc[v], s);
                Dir(nrm, s, n);
                for (int c = 0; c < 3; ++c) {
                    n[c] = Snap(n[c], 14);
                }
            }
        }
    }
    const int grid = GridBits(most, 10);
    for (u32 v = 0; v < m->posNum * 3; ++v) {
        m->pos[v] = Snap(m->pos[v], grid);
    }
    DCStoreRange(m->pos, m->posNum * 12);
    if (m->nrm != nullptr) {
        DCStoreRange(m->nrm, m->nrmNum * 12);
    }
    return true;
}
void PortMergeJoin(PortPlantMerge* m) {
    PlantMember* a = m->list[0];
    J3DModel* model = MR::getJ3DModel(a);
    for (int s = 0; s < m->shapes; ++s) {
        model->mShapePacket[s].mpShape = m->own[s];
    }
    J3DVertexBuffer& vb = model->mVertexBuffer;
    m->origPos = vb.mVtxPosArray[0];
    m->origNrm = vb.mVtxNrmArray[0];
    vb.mVtxPosArray[0] = m->pos;
    vb.mCurrentVtxPos = m->pos;
    if (m->nrm != nullptr) {
        vb.mVtxNrmArray[0] = m->nrm;
        vb.mCurrentVtxNrm = m->nrm;
    }
    m->origRadius = a->mLodRadius;
    if (a->mLodRadius > 0.0f) {  // (0 / unset: never left out as off-screen)
        f32 far2 = 0.0f;
        for (int k = 1; k < m->members; ++k) {
            const f32 d2 = (m->list[k]->mPosition - a->mPosition).squared();
            far2 = d2 > far2 ? d2 : far2;
        }
        const f32 sc = __builtin_fabsf(a->mScale.x) > 0.01f ? __builtin_fabsf(a->mScale.x) : 0.01f;
        a->mLodRadius += __builtin_sqrtf(far2) / sc;
    }
    m->merged = true;
    m->busy = 0;
    ++sMergeCensus.merges;
}
void PortMergeSplit(PortPlantMerge* m) {
    PlantMember* a = m->list[0];
    J3DModel* model = MR::getJ3DModel(a);
    for (int s = 0; s < m->shapes; ++s) {
        model->mShapePacket[s].mpShape = m->orig[s];
    }
    J3DVertexBuffer& vb = model->mVertexBuffer;
    vb.mVtxPosArray[0] = vb.mCurrentVtxPos = m->origPos;
    vb.mVtxNrmArray[0] = vb.mCurrentVtxNrm = m->origNrm;
    a->mLodRadius = m->origRadius;
    m->merged = false;
    m->lastPicture = J3DPortPicture();
    m->wait = 0;
    ++sMergeCensus.splits;
}
}  // namespace
// Once a turn for a bed that has merged geometry, after the members' sizes. Returns true while the bed is merged (every member's flag is set).
bool PlantGroup::portMergeTurn(bool want) {
    using namespace port::plantmerge;
    PortPlantMerge* m = mPortMerge;
    if (m == nullptr) {
        return false;
    }
    int alive = 0;
    for (s32 i = 0; i < mMemberCount; ++i) {
        alive += MR::isDead(mMembers[i]) ? 0 : 1;
    }
    bool ok = want && !m->bad && alive == m->members;
    for (int k = 0; ok && k < m->members; ++k) {
        PlantMember* a = m->list[k];
        ok = a->portCanRest() && a->mPortFarScale == 1.0f && !MR::isHiddenModel(a) && a->mDetailThin == 0 &&
             (a->mActorLightCtrl == nullptr || m->list[0]->mActorLightCtrl == nullptr || a->mActorLightCtrl->mAreaLightInf == m->list[0]->mActorLightCtrl->mAreaLightInf);
    }
    if (!ok) {
        if (m->merged) {
            PortMergeSplit(m);  // (every member has the pose it was held in; it moves and is posed again this turn)
        }
        if (want) {
            for (s32 i = 0; i < mMemberCount; ++i) {
                mMembers[i]->mPortPlantFar = 0;  // (one member is busy: all of them live, none stays held)
            }
            if (++m->busy > 1200) {
                m->bad = true;  // (20 s in which it could not be merged: treated as a bed without this from now on)
            }
        }
        return false;
    }
    if (!m->merged) {
        const bool remake = m->made && ++m->wait > kRemakeTurns;
        bool all = true;
        for (int k = 0; k < m->members; ++k) {
            PlantMember* a = m->list[k];
            if ((a->mPortPlantFar & port::plantfar::kHold) == 0) {
                J3DFrameCtrl* c = MR::getBckCtrl(a);
                if (m->made && !remake && c != nullptr && !AtFrame(c->mFrame, m->madeFrame[k], c->mRate)) {
                    if (m->unseen && PortMergeSnap()) {
                        c->mFrame = m->madeFrame[k];  // (a looping idle clock nothing but the picture reads; sessions never merge)
                        if (a->mModelManager != nullptr && a->mModelManager->mXanimePlayer != nullptr) {
                            a->mModelManager->mXanimePlayer->_84 = m->madeFrame[k];  // (the frame a pose latched before it was clipped would read)
                        }
                    } else {
                        all = false;
                        continue;  // (it sways on until it passes the pose the geometry has)
                    }
                }
                a->mPortPlantFar = port::plantfar::kHold;
            }
            all = all && (a->mPortPlantFar & port::plantfar::kPosed) != 0;
        }
        if (!all) {
            return false;
        }
        if (!m->made || remake) {
            if (sMergeMakeTick == sMergeTurnTick || (m->made && J3DPortPicture() - m->lastPicture < kQuietPics)) {
                return false;  // (one bed a turn; never while an earlier picture may still read the vertices)
            }
            sMergeMakeTick = sMergeTurnTick;
            if (!PortMergeFill(m)) {
                m->bad = true;
                for (int k = 0; k < m->members; ++k) {
                    m->list[k]->mPortPlantFar = 0;
                }
                return false;
            }
            for (int k = 0; k < m->members; ++k) {
                const J3DFrameCtrl* c = MR::getBckCtrl(m->list[k]);
                m->madeFrame[k] = c != nullptr ? c->mFrame : 0.0f;
            }
            m->made = true;
            ++sMergeCensus.makes;
        }
        PortMergeJoin(m);
    }
    for (s32 i = 0; i < mMemberCount; ++i) {
        mMembers[i]->mPortPlantFar = mMembers[i] == m->list[0] ? static_cast< u8 >(port::plantfar::kHold | port::plantfar::kPosed) : static_cast< u8 >(port::plantfar::kDrop);
    }
    ++sMergeCensus.now;
    return true;
}
// PORT_PLANTMERGE_END
#endif

#pragma push
#pragma global_optimizer off
s32 PlantGroup::placeOnCollisionFormCircle(TVec3f* pCenter, const TVec3f& rGravity, const TVec3f& rAxisX, const TVec3f& rAxisY) {
    pCenter->set(0, 0, 0);
    s32 ring = 0;
    f32 angle = 0.0f;
    f32 angleStep = 2.0f * PI;
    f32 radius = ::sSize * (s16)ring;
    s32 placedCount = 0;

    for (s32 i = 0; i < mMemberCount; i++) {
        TVec3f offset(rAxisX);
        offset.scale(JMACosRadian(angle));
        offset += rAxisY * JMASinRadian(angle);
        offset.scale(radius);
        TVec3f start(mPosition);
        start += offset;
        TVec3f up = rGravity * 100.0f;
        const TVec3f* pUp = &up;
        start -= *pUp;

        TVec3f ray = rGravity * ::sCheckLineLength;
        const TVec3f* pRay = &ray;

        if (MR::getFirstPolyOnLineToMap(&mMembers[i]->mPosition, nullptr, start, *pRay)) {
            *pCenter += mMembers[i]->mPosition;
            placedCount++;
        } else {
            mMembers[i]->kill();
        }

        mMembers[i]->initPosture();
        angle += angleStep;

        if (angle >= 2.0f * PI) {
            ring++;
            angle = 0.0f;
            angleStep = 2.0f * PI / (ring * 6);
            radius = ::sSize * ring;
        }
    }

    pCenter->scale(1.0f / placedCount);
    return placedCount;
}
#pragma pop

f32 PlantGroup::calcBoundingSphereRadius(const TVec3f& rCenter) {
    TVec3f min(rCenter);
    TVec3f max(rCenter);

    for (s32 i = 0; i < mMemberCount; i++) {
        if (!MR::isDead(mMembers[i])) {
            const TVec3f& pos = mMembers[i]->mPosition;

            if (pos.x < min.x) {
                min.x = pos.x;
            } else if (max.x < pos.x) {
                max.x = pos.x;
            }

            if (pos.y < min.y) {
                min.y = pos.y;
            } else if (max.y < pos.y) {
                max.y = pos.y;
            }

            if (pos.z < min.z) {
                min.z = pos.z;
            } else if (max.z < pos.z) {
                max.z = pos.z;
            }

            MR::isNoCalcAnim(mMembers[i]);
            mMembers[i]->calcAnim();
        }
    }

    mPosition.set((max + min) / 2.0f);
    TVec3f size(max - min);

    if (size.x < size.y) {
        if (size.y < size.z) {
            return size.z / 2.0f;
        }

        return size.y / 2.0f;
    }

    if (size.x < size.z) {
        return size.z / 2.0f;
    }

    return size.x / 2.0f;
}

void PlantGroup::initAfterPlacement() {
    TVec3f gravity;
    TVec3f axisX;
    axisX.set(1, 0, 0);
    TVec3f axisY;
    axisY.set(0, 1, 0);
    MR::calcGravityVector(this, mPosition, &gravity, nullptr, 0);
    MR::makeAxisCrossPlane(&axisX, &axisY, gravity);
    TVec3f center;
    placeOnCollisionFormCircle(&center, gravity, axisX, axisY);
    f32 radius = calcBoundingSphereRadius(center);
    f32 scale = mScale.y;
    HitSensor* sensor = getSensor("\x8b\xab\x8a\x45\x8b\x85");
    sensor->mRadius = ::sSize + radius * scale;
    MR::setStarPointerTargetRadius3d(this, ::sSize + radius * scale);
    MR::setClippingTypeSphere(this, ::sSize + radius * scale);
#ifdef TARGET_PC
    mPortHrRadius = ::sSize + radius * scale;
    // GXV_PB_DECOR (Performance-mode visual budget): flower and bush groups far from the camera and the player are clipped (ClippingActorInfo.cpp).
    // The group has a sensor and a star-pointer target (both at its own position); a clipped group's are off like any clipped actor's.
    MR::getClippingDirector()->mActorHolder->find(this)->mPbDecor = true;
    mPortMerge = PortMergeMake(this);
#endif
}

#ifdef TARGET_PC
// The budget resumes an entire group on one turn. Leave at least half on that
// first picture, then let the remaining draw stamps expire on the next picture.
// This does not change the group's clip verdict or any member's simulation.
extern "C" int port_pb_demo_off(void);  // (popin25, LodCtrl.cpp: GXV_PB_DEMO=2 in a flight: the budget is off)
extern "C" void port_popin_event(int kind, int appear, const LiveActor* pActor, const TVec3f* pPos, float radius);  // (LodCtrl.cpp: the pop-in census)
void PlantGroup::portSplitDecorReveal(const TVec3f& camera, u32 picture) {
    // (fix31) Not in a GXV_PB_DEMO=2 flight: PortPbDecorFar clears mPbFar there, so every held group "comes back" on the flight's first turn and would stagger;
    // not while the popin31 floor or the release after a flight is in force (popin31b: the plant groups' guard word, GXV_PB_MINPX_DECOR or the release):
    // a group the floor gives back is under the floor's size
    // (the stagger would be invisible work) and the release decides what may change in the picture. Both are off by default.
    if (!mPortSplitNeutral || picture == 0 || mMemberCount < 3 || mMemberCount > 7 || !port_pb_budget_on() || port_pb_demo_off() || port::popin::GuardOn(port::popin::kFlDecor)) {
        return;
    }
    const TVec3f* player = port_safe_player_pos();
    const f32 near = mPortHrRadius + 900.0f;
    if (!player || !((mPosition - *player).squared() > near * near && (mPosition - camera).squared() > near * near)) {
        return;
    }
    J3DModel* visible[7];
    s32 member[7];  // (fix31: which member each visible model is, for the census)
    s32 count = 0;
    for (s32 i = 0; i < mMemberCount; ++i) {
        PlantMember* m = mMembers[i];
        if (m->mHasItem || m->mDetailThin || m->mDetailTgt) {
            return;  // Never combine with a collectible or an already thinned cluster.
        }
        if (!MR::isDead(m) && !MR::isClipped(m) && !MR::isHiddenModel(m)) {
            J3DModel* model = MR::getJ3DModel(m);
            if (model && model->mPortCullPicture != picture) {
                member[count] = i;
                visible[count++] = model;
            }
        }
    }
    if (count < 3) {
        return;
    }
    for (s32 i = 1; i < count; i += 2) {
        visible[i]->mPortCullPicture = picture;
    }
    // (fix31) the census: each member held back appears one picture later than the game would show it, a port-made appearance (kPlantReveal) in the play or
    // flight window. Without this the reveal changed pictures that no census line counted.
    if (port::popin::LogOn()) {
        for (s32 i = 1; i < count; i += 2) {
            port_popin_event(port::popin::kPlantReveal, 1, mMembers[member[i]], &mMembers[member[i]]->mPosition, 0.0f);
        }
    }
#if PORT_LOGGING
    if (port::popin::LogOn()) {
        static unsigned reported = 0;
        if (reported < 64) {
            ++reported;
            port_log_summary("honey-plant: %s native picture %u at %.0f,%.0f,%.0f eligible %d, first %d, delayed one picture %d",
                             mPlantType == 2 ? "FlowerBlue" : "CutBush", picture, mPosition.x, mPosition.y, mPosition.z,
                             count, (count + 1) / 2, count / 2);
        }
    }
#endif
}

// GXV_DECOR_KEEP=2 (port/plantfar.h): once a turn. Sets each member's size for the bed's tier and, for a resting member of a far bed whose size has arrived, the
// flags under which it is neither moved nor posed again (a dropped one is not drawn either). Draw only: no sensor, item or nerve changes.
namespace {
port::plantfar::FarBeds sFarBeds;  // (game thread only)
u32 sParkedNow = 0;                // (flowers off the lists in this turn, for the plant-far line)
}
extern "C" void port_plant_far_begin(void) {  // (ClippingActorHolder::movement: once a turn, before any group's control)
    static const int limit = [] { const char* e = std::getenv("GXV_DECOR_KEEP_BEDS"); return e && *e ? std::atoi(e) : 8; }();
    static int turns = 0, most = 0;
    static long long sum = 0, parked = 0;
    const int n = sFarBeds.Asked();
    parked += sParkedNow;
    sParkedNow = 0;
    sFarBeds.Begin(limit);
    sum += n;
    most = n > most ? n : most;
    ++sMergeTurnTick;
    MergeCensus& mc = sMergeCensus;
    mc.sum += mc.now;
    mc.most = mc.now > mc.most ? mc.now : mc.most;
    mc.now = 0;
    if (++mc.turns >= 1800) {
        if (mc.usable + mc.refused != 0) {
            port_log_summary("plant-merge: GXV_PLANT_MERGE=%d dist=%.0f: flower / bush beds drawn as one model: %.1f a turn, at most %u; beds made ready at loads %u, not suitable %u; "
                             "since the last line: geometry made %u, joined %u, taken apart %u",
                             PortMergeOn(), PortMergeDist(), static_cast< double >(mc.sum) / mc.turns, mc.most, mc.usable, mc.refused, mc.makes, mc.merges, mc.splits);
        }
        mc.turns = mc.makes = mc.merges = mc.splits = mc.most = 0;
        mc.sum = 0;
    }
    if (++turns >= 1800) {  // (about 30 s: the figures that say whether the limit is right for a stage; nothing where no far bed is in view)
        if (most > 0) {
            port_log_summary("plant-far: far flower / bush beds in view: %.1f a turn, at most %d; GXV_DECOR_KEEP_BEDS=%d%s; flowers off the lists (GXV_PLANT_PARK) %.1f a turn",
                             static_cast< double >(sum) / turns, most, limit, limit > 0 && most > limit ? " (the farthest ones left out)" : "", static_cast< double >(parked) / turns);
        }
        turns = most = 0;
        sum = parked = 0;
    }
}
// GXV_PLANT_PARK (default 1; 0 as before): the flowers of a bed over GXV_DECOR_KEEP_BEDS, once they have shrunk away, leave the calc-anim and draw lists the way the game takes
// a clipped actor off them (LiveActor::startClipped / endClipped; a flower has no sensor, effect or shadow of its own). Before, such a flower was still listed for the pose
// flush, the view pass and the draw in every picture. It is back on the lists from the next turn on, at under a tenth of its size, so nothing shows. The bed itself (sensor, items, hints, switches) runs as before. After every member's flags, once a turn.
// PORT_PLANTPARK_BEGIN
namespace {
void PortPlantPark(PlantMember** members, s32 count, bool over) {
    static const bool on = [] { const char* e = std::getenv("GXV_PLANT_PARK"); return !(e && *e == '0'); }();
    for (s32 i = 0; i < count; ++i) {
        PlantMember* m = members[i];
        if (MR::isDead(m)) {
            continue;
        }
        const bool park = on && over && m->mPortPlantFar == port::plantfar::kDrop;
        if (park != MR::isClipped(m)) {  // (the bed is not clipped here, so only this rule has clipped a member)
            if (park) {
                m->startClipped();
            } else {
                m->endClipped();
            }
        }
        sParkedNow += park ? 1 : 0;
    }
}
}  // namespace
// PORT_PLANTPARK_END
void PlantGroup::portFarTurn(bool pointing) {
    using namespace port::plantfar;
    const float limit = port_pb_plant_far_dist();
    int tier = 0;
    bool merge = false;
    if (mPortMerge != nullptr && !mPortMerge->bad && port_safe_cam_exists() && !PortMergeSession()) {
        // (GXV_PLANT_MERGE: such a bed is never thinned by the tiers below: all its members cost what one does. Also in a flight: nothing is left out)
        const TVec3f* player = port_safe_player_pos();
        const f32 d = __builtin_sqrtf((mPosition - MR::getCamPos()).squared()) - mPortHrRadius;
        const f32 p = player != nullptr ? __builtin_sqrtf((mPosition - *player).squared()) - mPortHrRadius : -1.0f;
        merge = !pointing && port::plantmerge::Want(mPortMerge->merged, d, player != nullptr && p < 0.0f ? 0.0f : p, PortMergeDist() * port_popin_zoom());
        // (GXV_DECOR_KEEP_BEDS counts these too: Honeyhive has up to 29 merged beds in view, 1.4 ms of game thread a turn and ~1 ms of front end after a restart, and
        // 3.2.3 drew none of those beyond its horizon. The nearest ones stay, the others shrink away; not in a flight, not near the player.)
        const f32 horizon = limit * port_pb_scale();
        if (merge && PortMergeLimit() && horizon > 0.0f && !port_pb_demo_off() && d > horizon * (mPortFarTier == kOver ? 1.0f - kHyst : 1.0f) &&
            (player == nullptr || p > 2500.0f * port_pb_scale()) && sFarBeds.Over(d, mPortFarTier == kOver)) {
            tier = kOver;
            merge = false;
        }
    } else if (limit > 0.0f && port_safe_cam_exists() && !port_pb_demo_off()) {
        const f32 zoom = port_pb_scale();
        const TVec3f cam = MR::getCamPos();
        const f32 d = __builtin_sqrtf((mPosition - cam).squared()) - mPortHrRadius;
        tier = Tier(mPortFarTier, d, limit * zoom);
        const TVec3f* player = port_safe_player_pos();
        const f32 guard = 2500.0f * zoom * (mPortFarTier != 0 ? 1.0f - kHyst : 1.0f);
        if (player != nullptr && (mPosition - *player).squared() <= guard * guard) {
            tier = 0;
        }
        if (tier != 0 && sFarBeds.Over(d, mPortFarTier == kOver)) {
            tier = kOver;
        }
    }
    mPortFarTier = static_cast< u8 >(tier);
    for (s32 i = 0; i < mMemberCount; i++) {
        PlantMember* m = mMembers[i];
        const float target = Target(tier, i, mMemberCount);
        const float next = mPortFarSeen ? Step(m->mPortFarScale, target) : target;
        if (next != m->mPortFarScale) {
            const float k = Shown(next) / Shown(m->mPortFarScale);
            m->mScale.x *= k;
            m->mScale.y *= k;
            m->mScale.z *= k;
            m->mPortFarScale = next;
            m->mPortPlantFar = 0;  // (posed again at the new size)
        }
        u8 flags = 0;
        if (tier != 0 && next == target && !pointing && m->portCanRest()) {
            flags = target == 0.0f ? kDrop : static_cast< u8 >(kHold | (m->mPortPlantFar & kPosed));
        }
        if (!merge) {
            m->mPortPlantFar = flags;  // (else portMergeTurn's)
        }
    }
    if (mPortMerge != nullptr) {
        mPortMerge->unseen = !mPortFarSeen;  // (first turn after being clipped: no picture has shown its pose, so it may take the made geometry's at once)
    }
    mPortFarSeen = port_safe_cam_exists() != 0;
    portMergeTurn(merge);
    PortPlantPark(mMembers, mMemberCount, tier == kOver);
}

// GXV_HR_PLANTMOVE (gamepar, 8 Nov; Performance mode by default, perf.cpp port_hr_plantmove_mode). A member resting in its looping Wait
// animation (past its first 30 steps, no light blend, no animation keeper, not stopped) moves on every second turn only, half of the
// group's resting members each turn; the group must be farther than GXV_HR_PLANT_PDIST beyond its touch sensor from the player and not
// scratched by the second player's pointer. What a left-out movement does, and why leaving it out is the same game:
//  - ModelManager::update (the BCK clock, XanimePlayer::updateBefore/AfterMovement, and any material players): REPLAYED before the
//    member's next movement (portPayOwed): update(), then the latch _88 cleared as that turn's calcAnim cleared it (the deferral or
//    calcAnm). So the clock makes the same steps in the same order. The picture of the left-out turn poses getFrame() (= f, _88 clear)
//    where the original posed _84 (= f, the frame before that turn's step): the same frame. Owed steps are also paid before the group is
//    clipped, killed or made to appear, and before a member leaves Wait (any nerve change: the gate is checked every turn).
//  - Spine::update: the nerve step counts up; in Wait nothing reads it but isFirstStep (exeWait), and the gate needs step > 30.
//  - updateBinder (no velocity), effect keeper / camera / sensors / shadows (none for a member): nothing.
//  - updateLightCtrl (cut bushes): with no blend in progress and a member that never moves, the area-light find gives the same light;
//    an area light switched on or off is taken one turn later (a far plant: invisible).
//  - actorSoundMovement: the member's sound object is updated every second turn (a far plant's rustle keys, if any, may be skipped).
// So: the same clock, poses and nerve logic; the light and sound differences above are the "minor change".
bool PlantMember::portCanRest() const {
    if (MR::isDead(this) || mModelManager == nullptr || mAnimKeeper != nullptr || mFlag.mIsStoppedAnim) {
        return false;
    }
    if (!isNerve(GET_NERVE(PlantMember, HostTypeNrvWait)) || getNerveStep() <= 30) {
        return false;
    }
    if (mActorLightCtrl != nullptr && mActorLightCtrl->_1C != nullptr) {
        return false;
    }
    return true;
}
void PlantMember::portPayOwed() {
    if (mPortOwed == 0) {
        return;
    }
    mPortOwed = 0;
    if (mModelManager == nullptr) {
        return;
    }
    mModelManager->update();  // (the left-out turn's step: LiveActor::movement's first statement)
    if (mModelManager->mXanimePlayer != nullptr) {
        mModelManager->mXanimePlayer->_88 = false;  // (as that turn's calcAnim cleared it)
    }
}
void PlantGroup::portPayOwed() {
    if (mMembers == nullptr) {
        return;
    }
    for (s32 i = 0; i < mMemberCount; i++) {
        mMembers[i]->portPayOwed();
    }
}
#endif

#ifdef TARGET_PC
namespace {
u32 sFloorCostTick = 0;  // (popin31b: the sample counter of the kept groups timed for the census)
}
#endif

void PlantGroup::control() {
#ifdef TARGET_PC
    // popin31b: a group the decor floor kept (it would be clipped without it): its control (its members' movement) timed for the census's price line
    const int64_t floorT0 = __builtin_expect(mPortFloorKept != 0, 0) && port::popin::CostSample(sFloorCostTick) ? port_host_time_ns() : 0;
#endif
    bool pointing = MR::isStarPointerPointing2POnPressButton(this, nullptr, false, false);
#ifdef TARGET_PC
    bool rest = false;
    if (!pointing && port_hr_plantmove_mode() != 0) {
        // (flow23: MR::getPlayerPos() never returns null, it reads through the MarioActor; a stage without one, or before it is placed,
        // read a null actor. port_safe_player_pos: null when there is none; then the group moves every turn, as the game.)
        const TVec3f* player = port_safe_player_pos();
        if (player != nullptr) {
            const f32 d = port_hr_plant_pdist() + mPortHrRadius;
            rest = (mPosition - *player).squared() > d * d;
        }
    }
    mPortHrTick ^= 1;
    u32 nSkip = 0, nMoved = 0;
    const int ppMode = rest ? port_pose_phase_mode() : 0;  // (ratecut31: read only for a resting group)
    const bool ppSkip = port_pose_phase_skip != 0;
    portFarTurn(pointing);
#endif

    for (s32 i = 0; i < mMemberCount; i++) {
        mMembers[i]->animControl(this);
#ifdef TARGET_PC
        // (ratecut31, GXV_POSE_PHASE: a resting member's movement is left out on the skip turn only, all of them then, so the movement before every picture is
        // made and its light and sound are current there too; mode 0: the group's half by its tick, as before; port/pose_phase.h PlantRestTurn)
        if (mMembers[i]->mPortPlantFar != 0) {
            mMembers[i]->portPayOwed();  // (a far bed's held member does not move; its loop animation waits)
        } else if (rest && mMembers[i]->mPortOwed == 0 && port::posephase::PlantRestTurn(i, mPortHrTick, ppMode, ppSkip) && mMembers[i]->portCanRest()) {
            mMembers[i]->mPortOwed = 1;  // (this turn's movement left out; its clock step is paid before the next one)
            ++nSkip;
            if (__builtin_expect(port_pose_phase_census_flag != 0, 0)) {
                port_pose_phase_note(6, 1, 0);
            }
        } else {
            mMembers[i]->portPayOwed();
            mMembers[i]->movement();
            ++nMoved;
            if (__builtin_expect(rest && port_pose_phase_census_flag != 0, 0)) {
                port_pose_phase_note(6, 0, 0);
            }
        }
#else
        mMembers[i]->movement();
#endif

        if (pointing) {
            TVec2f velocity(*MR::getStarPointerScreenVelocity(1));

            if (::sScratchVel * ::sScratchVel < velocity.squared()) {
                TVec3f pos(*MR::getStarPointerWorldPosUsingDepth(1));

                if (mMembers[i]->tryPush(pos, ::sDPDTouchRadius, 2) == true) {
                    MR::tryRumblePadVeryWeak(this, 1);
                    break;
                }
            }
        }
    }

    emitHintEffect();
#ifdef TARGET_PC
    if (nSkip != 0 || rest) {
        port_turn_prof_count(PORT_TC_PLANT_SKIP, nSkip);
        port_turn_prof_count(PORT_TC_PLANT_MOVED, nMoved);
    }
    if (floorT0 != 0) {
        port_pb_floor_cost(port::popin::kFlDecor, static_cast< u32 >(port_host_time_ns() - floorT0));
    }
#endif
}

void PlantGroup::emitHintEffect() {
    mHintTimer--;

    if (mHintTimer <= 0) {
        mHintTimer = ::sHintEffectEmitInterval;
        s32 index = (mMemberCount + mHintIndex) % mMemberCount;
        do {
            if (mMembers[index]->mHasItem && mMembers[index]->tryEmitHint()) {
                mHintIndex = (index + mMemberCount + 1) % mMemberCount;
                mHintPosition.set(mMembers[index]->mPosition);
                mHintRotation.set(mMembers[index]->mRotation);
                MR::emitEffect(this, "HintShakeLeaf");
                break;
            }

            index = (index + mMemberCount + 1) % mMemberCount;
        } while (index != mHintIndex);
    }
}

bool PlantGroup::receiveOtherMsg(u32 msg, HitSensor* pSender, HitSensor*) {
    if (msg == ACTMES_TORNADO_ATTACK || msg == ACTMES_TORNADO_STORM_RANGE || msg == ACTMES_SPIN_STORM_RANGE) {
        for (s32 i = 0; i < mMemberCount; i++) {
            mMembers[i]->tryShake(pSender);
        }
    }

    return false;
}

void PlantGroup::attackSensor(HitSensor* pSender, HitSensor* pReceiver) {
    if (MR::isSensorPlayer(pReceiver) || MR::isSensorEnemy(pReceiver)) {
        TVec3f velocity(pReceiver->mHost->mVelocity);
        MR::vecKillElement(velocity, pReceiver->mHost->mGravity, &velocity);

        if (velocity.squared() < 2.0f) {
            return;
        }

        s32 touchType = 0;

        if (MR::isSensorPlayer(pReceiver) || MR::isSensorNpc(pReceiver)) {
            touchType = 1;
        } else if (MR::sendArbitraryMsg(ACTMES_PLANT_GROUP_EMIT_ITEM, pReceiver, pSender)) {
            touchType = 1;
        }

        for (s32 i = 0; i < mMemberCount; i++) {
            mMembers[i]->tryPush(pReceiver->mPosition, pReceiver->mRadius, touchType);
        }
    }
}

void PlantGroup::startClipped() {
#ifdef TARGET_PC
    portPayOwed();  // (GXV_HR_PLANTMOVE: a clipped group moves nothing; the step its members owe is the turn before's)
#endif
    LiveActor::startClipped();

    for (s32 i = 0; i < mMemberCount; i++) {
        mMembers[i]->startClipped();
    }
}

void PlantGroup::endClipped() {
    LiveActor::endClipped();
#ifdef TARGET_PC
    mPortFarSeen = false;  // (GXV_DECOR_KEEP=2: coming into view, it takes its distance's look at once)
#endif

    for (s32 i = 0; i < mMemberCount; i++) {
        mMembers[i]->endClipped();
    }
}

void PlantMember::init(const JMapInfoIter&) {
    _90 = 1.0f;
    mTouchType = 3;
    _9C = false;
    mHasItem = false;
#ifdef TARGET_PC
    // GXV_ANIM_LOD_FREE (cpuhive, 6 Nov; LiveActor.cpp AnimLodDefers): nothing but the picture reads a plant's joints or base matrix.
    // Its logic (PlantGroup::control, tryPush / tryShake, the nerves) reads its position, gravity, nerve and BCK clock (_20, kept
    // running by GXV_ANIM_LOD_XLATCH); it has no sensors, effects, shadows, collision or star-pointer target of its own (the group
    // has them, at the group's position), and no other actor follows its joints. So its joints are computed once per picture, by the
    // drawn turn's flush (port_anim_flush_stale), from the same state, at any distance: the picture and the game state are those of
    // computing it every turn.
    mLogicFreeJoints = 1;
#endif
    MR::onCalcAnim(this);
    initNerve(GET_NERVE(PlantMember, HostTypeNrvWait));
    appear();
}

bool PlantMember::tryEmitHint() {
    if (isNerve(GET_NERVE(PlantMember, HostTypeNrvWait))) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvHint));
        return true;
    }

    return false;
}

void PlantMember::exeWait() {
    if (MR::isFirstStep(this)) {
        MR::startBck(this, "Wait");
    }
}

void PlantMember::exeHint() {
    if (MR::isFirstStep(this)) {
        MR::startBck(this, "HintShake");
    }

    if (MR::isBckStopped(this)) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvWait));
    }
}

void PlantMember::exeShakeWeak() {
    if (MR::isFirstStep(this)) {
        MR::startBck(this, "Shake");
        MR::setBckFrame(this, ::hShakeStartFrame);
        MR::startSound(this, "SE_OJ_LEAVES_SWING");
        MR::setBckRate(this, ::hWeakRate);
    }

    if (MR::isBckStopped(this)) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvWait));
    }
}

void PlantMember::exeShakeMiddle() {
    if (MR::isFirstStep(this)) {
        MR::startBck(this, "Shake");
        MR::setBckFrame(this, ::hShakeStartFrame);
        MR::startSound(this, "SE_OJ_LEAVES_SWING");
        MR::setBckRate(this, ::hMiddleRate);
    }

    if (MR::isBckStopped(this)) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvWait));
    }
}

void PlantMember::exeShakeStrong() {
    if (MR::isFirstStep(this)) {
        MR::startBck(this, "Shake");
        MR::setBckFrame(this, ::hShakeStartFrame);
        MR::startSound(this, "SE_OJ_LEAVES_SWING");
        MR::setBckRate(this, ::hStrongRate);
    }

    if (MR::isBckStopped(this)) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvWait));
    }
}

bool PlantMember::generateItem(PlantGroup* pGroup) {
    if (mHasItem == true) {
        TVec3f velocity(-mGravity);
        velocity.scale(::sCoinVel);

        if (pGroup->mIsStarPiece) {
            MR::startSound(pGroup, "SE_OJ_STAR_PIECE_BURST");
            MR::appearStarPiece(pGroup, mPosition, 1, 10.0f, 40.0f, false);
        } else {
            MR::appearCoinPop(pGroup, mPosition, 1);
        }

        mHasItem = false;
        return true;
    }

    return false;
}

void PlantMember::initPosture() {
    MR::calcGravityVector(this, &mGravity, nullptr, 0);
    TVec3f axis;
    axis.set(1, 0, 0);

    if (MR::isSameDirection(mGravity, axis, 0.01f)) {
        axis.set(0, 1, 0);
    }

    TPos3f posture;
    MR::calcMtxFromGravityAndZAxis(&posture, this, mGravity, axis);
    TVec3f euler;
    TPos3f rotation;
    f32 angle = MR::getRandom(-PI, PI);
    rotation.makeRotate(mGravity, angle);
    posture.concat(rotation, posture);
    posture.getEuler(euler);
    f32 x = euler.x;
    f32 y = euler.y;
    f32 z = euler.z;
    x = _180_PI * x;
    y = _180_PI * y;
    z = _180_PI * z;
    mRotation.set(x, y, z);
    calcAnim();
}

bool PlantMember::tryShake(HitSensor* pSensor) {
    if (MR::isDead(this)) {
        return false;
    }

    if ((isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeWeak)) || isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeMiddle)) ||
         isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong))) &&
        MR::isLessStep(this, ::hIsShakableStep)) {
        return false;
    }

    TVec3f diff(pSensor->mPosition - mPosition);
    MR::vecKillElement(diff, mGravity, &diff);
    f32 distance = diff.length();

    if (distance < ::hStrongDist) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong));
    } else if (distance < ::hMiddleDist) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeMiddle));
    } else if (distance < ::hWeakDist) {
        setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeWeak));
    }

    return true;
}

bool PlantMember::tryPush(const TVec3f& rPosition, f32 radius, s32 touchType) {
    if (MR::isDead(this)) {
        return false;
    }

    if ((isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeWeak)) || isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeMiddle)) ||
         isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong))) &&
        MR::isLessStep(this, ::hIsShakableStep)) {
        return false;
    }

    TVec3f diff(rPosition - mPosition);
    radius += ::sCollisionRadius * mScale.y;
    radius *= radius;

    if (diff.squared() < radius) {
        mTouchType = touchType;

        if (isNerve(GET_NERVE(PlantMember, HostTypeNrvWait)) || isNerve(GET_NERVE(PlantMember, HostTypeNrvHint))) {
            setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeWeak));
        } else if (isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeWeak))) {
            setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeMiddle));
        } else if (isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeMiddle))) {
            setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong));
        } else if (isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong))) {
            setNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong));
        }

        return true;
    }

    return false;
}

void PlantMember::animControl(PlantGroup* pGroup) {
    if (isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeWeak))) {
        if (mTouchType == ::hGenerateItemTouch) {
            generateItem(pGroup);
        }
    } else if (isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeMiddle)) || isNerve(GET_NERVE(PlantMember, HostTypeNrvShakeStrong))) {
        if (mTouchType == 1 || mTouchType == 2) {
            generateItem(pGroup);
        }
    }
}

PlantGroup::~PlantGroup() {
}

PlantMember::~PlantMember() {
}
