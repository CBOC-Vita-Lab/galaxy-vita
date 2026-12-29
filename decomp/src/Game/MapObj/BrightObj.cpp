#include "Game/MapObj/BrightObj.hpp"
#include "Game/MapObj/Sun.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Screen/LensFlare.hpp"
#include "Game/Util/ActorSwitchUtil.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DemoUtil.hpp"
#include "Game/Util/DirectDraw.hpp"
#include "Game/Util/JMapUtil.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/MtxUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include <JSystem/JUtility/JUTVideo.hpp>
#ifdef TARGET_PC
#include "Game/LiveActor/HitSensor.hpp"
#include "Game/Map/CollisionCode.hpp"
#include "Game/Map/CollisionParts.hpp"
#include "Game/Scene/SceneObjHolder.hpp"
#include "Game/Util/CollisionPartsFilter.hpp"
#include "Game/Util/MapUtil.hpp"
#include "Game/Util/TriangleFilter.hpp"
#include "port/bright_occlude.h"
#include "port/glare_bisect.h"
#include <atomic>
#include <cmath>
#include <cstdlib>

extern "C" int __PortGXPeekConst(void) __attribute__((weak));

bool portBrightOccludeEnabled() {
    static std::atomic< int > sEnvOn{-1};
    int v = sEnvOn.load(std::memory_order_relaxed);
    if (v < 0) {
        const char* e = std::getenv("GXV_BRIGHT_OCCLUDE");
        v = (e && *e && std::atoi(e) == 0) ? 0 : 1;
        sEnvOn.store(v, std::memory_order_relaxed);
    }
    return v != 0 && __PortGXPeekConst && __PortGXPeekConst() != 0;
}

// GXV_BRIGHT_GLASS (default 1): the map-collision visibility test sees through glass / ice-glass floors (the shell of the Good Egg domes). 0: the glass
// counts as a wall, so a sun or light behind a glass shell is hidden from inside it (a tester's A/B for issue 43, the glare inside the Good Egg capsule).
bool portBrightGlassThrough() {
    static std::atomic< int > sEnvOn{-1};
    int v = sEnvOn.load(std::memory_order_relaxed);
    if (v < 0) {
        const char* e = std::getenv("GXV_BRIGHT_GLASS");
        v = (e && *e && std::atoi(e) == 0) ? 0 : 1;
        sEnvOn.store(v, std::memory_order_relaxed);
    }
    return v != 0;
}

namespace {
class BrightOpaquePartsFilter : public CollisionPartsFilterBase {
public:
    virtual bool isInvalidParts(const CollisionParts* pParts) const {
        if (!pParts || !pParts->mHitSensor || !pParts->mHitSensor->mHost) {
            return false;
        }
        const LiveActor* pHost = pParts->mHitSensor->mHost;
        // Skip hidden models and invisible collision-only barriers (InvisiblePolygonObj / TransparentWall).
        return MR::isHiddenModel(pHost) || pHost->mModelManager == nullptr;
    }
};

class BrightOpaqueTriangleFilter : public TriangleFilterBase {
public:
    virtual bool isInvalidTriangle(const Triangle* pTri) const {
        if (!pTri) {
            return false;
        }
        if (!portBrightGlassThrough() || port::glarebisect::Is(port::glarebisect::kGlassWall)) {
            return false;
        }
        const s32 code = MR::getFloorCodeIndex(pTri);
        return code == CollisionFloorCode_Glass || code == CollisionFloorCode_GlassIce;
    }
};
}  // namespace
#endif

void BrightObj_FORCE_MATCH_SDATA2() {
    (void)1.0f;
    (void)0.000003814697265625f;
    (void)-0.000003814697265625f;
    (void)0.0f;
    (void)0.5f;
    (void)3.1415927f;
    (void)1.5707964f;
    (void)2.0f;
    (void)-1.5707964f;
    (void)0.001f;
    (void)0.25f;
    (void)0.4f;
    (void)0.7f;
    (void)1.1f;
    (void)100.0f;
    (void)100000.0f;
    (void)3000.0f;
    (void)-0.999f;
    (void)180.0f;
    (void)57.295776f;
}

namespace {
    inline const TPos3f& getBrightView(const BrightCamInfo& rInfo, u16 index) {
        return rInfo.mViewMtx[index];
    }

    const static f32 sSunRadius = 3000.0f;
    const static f32 sSunModelScale = 100.0f;

    bool calcScreenPosition(TVec2f* pDst, const TVec3f& rTrans, const TPos3f& rViewMtx, const TProj3f& rProjMtx) {
        TVec3f newPos;
        TVec3f screenPos;
        {
            TVec4f clipPos;
            TVec3f vec;
            rViewMtx.mult(rTrans, vec);
#ifdef TARGET_PC
            if (vec.z >= -1e-3f) {
                pDst->zero();
                return false;
            }
#endif
            f32 z = vec.z * rProjMtx[2][2] + rProjMtx[2][3];
            f32 w = -vec.z;
            f32 y = vec.y * rProjMtx[1][1] + vec.z * rProjMtx[1][2];
            f32 x = vec.x * rProjMtx[0][0] + vec.z * rProjMtx[0][2];
            clipPos.x = x;
            clipPos.y = y;
            clipPos.z = z;
            clipPos.w = w;
            newPos.scale(1.0f / clipPos.w, *clipPos.toTVec3());
        }

        bool ret;

#ifdef TARGET_PC
        if (!std::isfinite(newPos.x) || !std::isfinite(newPos.y) || !std::isfinite(newPos.z) ||
            1.0f < MR::abs(newPos.x) || 1.0f < MR::abs(newPos.y)) {
            ret = false;
        } else {
            ret = !(0.0f < newPos.z);
        }
#else
        if (1.0f < MR::abs(newPos.x) || 1.0f < MR::abs(newPos.y)) {
            ret = false;
        } else {
            ret = 0.0f < newPos.z == false;
        }
#endif

        f32 width = MR::getScreenWidth();
        f32 height = static_cast< s32 >(JUTGetVideoManager()->getEfbHeight());
        screenPos.set< f32 >(0.5f * width + 0.5f * (newPos.x * width), 0.5f * height + 0.5f * (-newPos.y * height), newPos.z);

        pDst->x = screenPos.x;
        pDst->y = screenPos.y;

        return ret;
    }
};  // namespace

BrightInfo::BrightInfo() {
    reset();
}

void BrightInfo::write(const TVec2f& rBrightnessCenter, const TVec2f& rRealCenter, f32 brightness) {
    mBrightnessCenter[mIndex].set(rBrightnessCenter);
    mRealCenter[mIndex].set(rRealCenter);
    mBright[mIndex] = brightness;

    u32 val = mIndex;

    val++;

    if (val > 2) {
        val = 0;
    }

    if (val != mCurrIndex) {
        mIndex = val;
    }
}

void BrightInfo::endRead() {
    if (mCurrIndex == mIndex) {
        return;
    }

    mCurrIndex++;

    if (mCurrIndex > 2) {
        mCurrIndex = 0;
    }
}

void BrightInfo::reset() {
    mIndex = 0;
    mCurrIndex = 0;

    for (u32 i = 0; i < 3; i++) {
        mBrightnessCenter[i].zero();
        mRealCenter[i].zero();
        mBright[i] = 0.0f;
    }
}

BrightDrawInfo::BrightDrawInfo() {
    for (u32 idx = 0; idx < 2; idx++) {
        mPosition[idx].zero();
        mRadius[idx] = 0.0f;
    }
}

void BrightDrawInfo::write(u16 index, const TVec3f& rPosition, f32 radius) {
    mPosition[index].set(rPosition);
    mRadius[index] = radius;
}

BrightCamInfo::BrightCamInfo() {
    for (u32 idx = 0; idx < ARRAY_SIZE(mViewMtx); idx++) {
        mViewMtx[idx].identity();

        /* set mtx to identity mtx */
        mProjectionMtx[idx][2][3] = 0.0f;
        mProjectionMtx[idx][1][3] = 0.0f;
        mProjectionMtx[idx][0][3] = 0.0f;
        mProjectionMtx[idx][3][2] = 0.0f;
        mProjectionMtx[idx][1][2] = 0.0f;
        mProjectionMtx[idx][0][2] = 0.0f;
        mProjectionMtx[idx][3][1] = 0.0f;
        mProjectionMtx[idx][2][1] = 0.0f;
        mProjectionMtx[idx][0][1] = 0.0f;
        mProjectionMtx[idx][3][0] = 0.0f;
        mProjectionMtx[idx][2][0] = 0.0f;
        mProjectionMtx[idx][1][0] = 0.0f;
        mProjectionMtx[idx][3][3] = 1.0f;
        mProjectionMtx[idx][2][2] = 1.0f;
        mProjectionMtx[idx][1][1] = 1.0f;
        mProjectionMtx[idx][0][0] = 1.0f;

        mCameraDir[idx].set< f32 >(0.0f, 1.0f, 0.0f);
        mCameraPos[idx].zero();
    }
}

void BrightCamInfo::write(u16 index, const TPos3f& rViewMtx, const TProj3f& rProjMtx, const TVec3f& rCamDir, const TVec3f& rCamPos) {
    mViewMtx[index].set(rViewMtx);
    mProjectionMtx[index].set(rProjMtx);
    mCameraDir[index].set(rCamDir);
    mCameraPos[index].set(rCamPos);
}

BrightObjBase::BrightObjBase() : mInfo(), mBrightCenter(0.0f, 0.0f), mNowCenter(0.0f, 0.0f), mBrightness(), mIsNotVisible(true), mDrawInfo() {
    MR::addBrightObj(this);
}

void BrightObjBase::checkVisibilityOfSphere(u16 index, const BrightCamInfo& rCamInfo) {
#ifdef TARGET_PC
    // Under vgx, GXPeekARGB returns a constant 0xFFFFFFFF without reading the EFB, so drawSyncCallback would mark every sun/light
    // 100% visible through walls/ceilings/sand (issues #16/#17). LensFlareDirector::movement() evaluates visibility on the main thread
    // via calcBrightInfoByMapCollision() instead.
    if (portBrightOccludeEnabled()) {
        return;
    }
#endif
    GXPokeAlphaRead(GX_READ_NONE);

    TVec3f drawPos(mDrawInfo.mPosition[index]);
    TVec3f camDir(rCamInfo.mCameraDir[index]);
    TVec3f drawDir(rCamInfo.mCameraPos[index] - drawPos);

    if (MR::isNearZero(drawDir)) {
        mIsNotVisible = true;
        mBrightness = 0.0f;

        return;
    }

    MR::normalize(&drawDir);

    TVec3f vec110;
    vec110.cross(camDir, drawDir);
    camDir.cross(drawDir, vec110);

    TPos3f mtx;
    mtx.setTR(vec110, camDir, drawDir, drawPos);

    const TPos3f& rView = ::getBrightView(rCamInfo, index);
    CheckArg args = CheckArg();
    const TProj3f& rProj = rCamInfo.mProjectionMtx[index];

    ::calcScreenPosition(&args.mCenter, drawPos, rView, rProj);
    checkVisible(&args, drawPos, rView, rProj);

    for (u32 idx = 0; idx < 8; idx++) {
        f32 angle = idx * MR::pi() / 4.0f;
        TVec3f vec11C(MR::cos(angle), MR::sin(angle), 0.0f);
        vec11C.scale(mDrawInfo.mRadius[index] * 0.4f);

        mtx.mult(vec11C, vec11C);

        checkVisible(&args, vec11C, rView, rProj);
    }

    for (u32 idx = 0; idx < 8; idx++) {
        f32 angle = (idx + 0.5f) * MR::pi() / 4.0f;
        TVec3f vec128(MR::cos(angle), MR::sin(angle), 0.0f);
        vec128.scale(mDrawInfo.mRadius[index] * 0.7f);

        mtx.mult(vec128, vec128);

        checkVisible(&args, vec128, rView, rProj);
    }

    setResult(args);
}

#ifdef TARGET_PC
void BrightObjBase::calcBrightInfoByMapCollision(const BrightCamInfo& rCamInfo) {
    auto writeEmpty = [&]() {
        CheckArg empty = CheckArg();
        empty.mMaxBrightness = 1;
        setResult(empty);
    };

    TVec3f drawPos;
    f32 radius = 0.0f;
    f32 endMargin = port::bright::kDefaultEndMargin;
    if (!getPortBrightSphere(&drawPos, &radius, &endMargin) || radius <= 0.0f) {
        writeEmpty();
        return;
    }

    const TVec3f& camPos = rCamInfo.mCameraPos[0];
    TVec3f camDir(rCamInfo.mCameraDir[0]);
    TVec3f drawDir(camPos - drawPos);
    if (MR::isNearZero(drawDir)) {
        writeEmpty();
        return;
    }

    MR::normalize(&drawDir);
    TVec3f side;
    side.cross(camDir, drawDir);
    if (MR::isNearZero(side)) {
        const TVec3f fallbackAxis = (MR::abs(drawDir.x) < 0.9f) ? TVec3f(1.0f, 0.0f, 0.0f) : TVec3f(0.0f, 0.0f, 1.0f);
        side.cross(fallbackAxis, drawDir);
        if (MR::isNearZero(side)) {
            writeEmpty();
            return;
        }
    }
    MR::normalize(&side);
    camDir.cross(drawDir, side);
    MR::normalize(&camDir);

    TPos3f mtx;
    mtx.setTR(side, camDir, drawDir, drawPos);

    const TPos3f& rView = rCamInfo.mViewMtx[0];
    const TProj3f& rProj = rCamInfo.mProjectionMtx[0];
    const bool hasCollision = MR::isExistSceneObj(SceneObj_CollisionDirector);
    BrightOpaquePartsFilter partsFilter;
    BrightOpaqueTriangleFilter triFilter;
    CheckArg args = CheckArg();

    auto isPointOccluded = [&](const TVec3f& pt) -> bool {
        if (!hasCollision) return false;
        const port::bright::RaySegment fwd =
            port::bright::MakeOcclusionRay(camPos.x, camPos.y, camPos.z, pt.x, pt.y, pt.z,
                                           port::bright::kDefaultStartOffset, endMargin);
        if (!fwd.valid) return false;
        if (Collision::checkStrikeLineToMap(TVec3f(fwd.sx, fwd.sy, fwd.sz), TVec3f(fwd.dx, fwd.dy, fwd.dz), 1, &partsFilter, &triFilter) != 0) {
            return true;
        }
        // Two-sided fallback: KCHitArrow backface-culls one-sided ceilings/overhangs/sand surfaces when viewed from underneath.
        const port::bright::RaySegment rev = port::bright::MakeReverseOcclusionRay(fwd);
        return Collision::checkStrikeLineToMap(TVec3f(rev.sx, rev.sy, rev.sz), TVec3f(rev.dx, rev.dy, rev.dz), 1, &partsFilter, &triFilter) != 0;
    };

    auto testPoint = [&](const TVec3f& pt, u32* onScreenCounter) {
        TVec2f screenPos;
        if (::calcScreenPosition(&screenPos, pt, rView, rProj) && std::isfinite(screenPos.x) && std::isfinite(screenPos.y)) {
            if (onScreenCounter) ++(*onScreenCounter);
            if (!isPointOccluded(pt)) {
                args.mCurrBrightness++;
                args.mObjCenter += screenPos;
            }
        }
        args.mMaxBrightness++;
    };

    auto makeRingPoint = [&](f32 angle, f32 scale) -> TVec3f {
        TVec3f pt(MR::cos(angle), MR::sin(angle), 0.0f);
        pt.scale(scale);
        mtx.mult(pt, pt);
        return pt;
    };

    ::calcScreenPosition(&args.mCenter, drawPos, rView, rProj);

    // Coarse-to-fine: test center + 4 cardinal outer ring points first; skip remaining 12 rays when all 5 agree on screen.
    u32 coarseOnScreen = 0;
    testPoint(drawPos, &coarseOnScreen);
    for (u32 idx = 0; idx < 8; idx += 2) {
        f32 angle = (idx + 0.5f) * MR::pi() / 4.0f;
        testPoint(makeRingPoint(angle, radius * 0.7f), &coarseOnScreen);
    }
    const port::bright::CoarseVerdict verdict = port::bright::DecideCoarseSamples(coarseOnScreen, args.mCurrBrightness, 5u);
    if (verdict == port::bright::CoarseVerdict::Refine) {
        for (u32 idx = 1; idx < 8; idx += 2) {
            f32 angle = (idx + 0.5f) * MR::pi() / 4.0f;
            testPoint(makeRingPoint(angle, radius * 0.7f), nullptr);
        }
        for (u32 idx = 0; idx < 8; idx++) {
            f32 angle = idx * MR::pi() / 4.0f;
            testPoint(makeRingPoint(angle, radius * 0.4f), nullptr);
        }
    }

    setResult(args);
}

bool BrightObj::getPortBrightSphere(TVec3f* pPos, f32* pRadius, f32* pEndMargin) const {
    if (MR::isDead(this) || MR::isHiddenModel(this) || MR::isClipped(this)) {
        return false;
    }
    *pPos = mPosition;
    *pRadius = mRadius;
    *pEndMargin = mRadius;
    return true;
}

void BrightSun::calcPortSunPos(TVec3f* pPos) const {
    TVec3f camPos = MR::getCamPos();
    TPos3f mtx;
    mtx.identity33();
    mtx.setTrans(0.0f, 0.0f, 100000.0f);
    TPos3f mtxTR;
    MR::makeMtxTR(mtxTR, camPos.x, camPos.y, camPos.z, mRotation.x, mRotation.y, mRotation.z);
    mtxTR.concat(mtx);
    mtxTR.getTrans(*pPos);
}

bool BrightSun::getPortBrightSphere(TVec3f* pPos, f32* pRadius, f32* pEndMargin) const {
    if (MR::isDead(this) || MR::isHiddenModel(this) || MR::isClipped(this)) {
        return false;
    }
    calcPortSunPos(pPos);
    *pRadius = ::sSunRadius;
    *pEndMargin = port::bright::kDefaultEndMargin;
    return true;
}
#endif

void BrightObjBase::checkVisible(BrightObjBase::CheckArg* pArg, const TVec3f& rTrans, const TPos3f& rViewMtx, const TProj3f& rProjMtx) {
    TVec2f screenPos;

    if (::calcScreenPosition(&screenPos, rTrans, rViewMtx, rProjMtx)) {
        TVec2f frameBufferPos;
        MR::convertScreenPosToFrameBufferPos(&frameBufferPos, screenPos);

        u32 color;
        GXPeekARGB(frameBufferPos.x, frameBufferPos.y, &color);

        if ((color & 0xFF000000) >= 0xF0000000) {
            pArg->mCurrBrightness++;
            pArg->mObjCenter += screenPos;
        }
    }

    pArg->mMaxBrightness++;
}

void BrightObjBase::setResult(const BrightObjBase::CheckArg& rArg) {
    f32 ratio = static_cast< f32 >(rArg.mCurrBrightness) / rArg.mMaxBrightness;

    if (rArg.mCurrBrightness != 0) {
        mBrightCenter.set(TVec2f(rArg.mObjCenter * (1.0f / rArg.mCurrBrightness)));
        mBrightness = ratio;
        mNowCenter.set(rArg.mCenter);
        mIsNotVisible = false;
    } else {
        mBrightness = ratio;
        mIsNotVisible = true;
    }

    mInfo.write(mBrightCenter, rArg.mCenter, mBrightness);
}

void BrightObjBase::drawSphere(const TVec3f& rPos, float radius) const {
    TPos3f viewMtx(MR::getCameraViewMtx());

    TPos3f mtx;
    mtx.identity33();
    mtx.setTrans(rPos);
    mtx.concat(viewMtx, mtx);

    TDDraw::setup(0, 0, 1);
    TDDraw::loadViewMtx(mtx);

    GXSetColorUpdate(GX_FALSE);
    GXSetAlphaUpdate(GX_TRUE);
    GXSetDstAlpha(GX_FALSE, 0);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_FALSE);

    TDDraw::drawSphere(TVec3f(0, 0, 0), radius * 1.1f, 0xFF000000, 0x10);

    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);

    TDDraw::drawSphere(TVec3f(0, 0, 0), radius, 0x00FF00FF, 0x10);

    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_FALSE);
}

BrightObj::BrightObj(const char* pName) : LiveActor(pName), BrightObjBase(), mRadius(::sSunModelScale) {
}

void BrightObj::init(const JMapInfoIter& rIter) {
    MR::initDefaultPos(this, rIter);

    MR::getJMapInfoArg0NoInit(rIter, &mRadius);

    MR::invalidateClipping(this);

    MR::connectToScene(this, MR::MovementType_Environment, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_BrightSun);

    makeActorAppeared();
}

void BrightObj::control() {
    f32 radius = mRadius;
    mDrawInfo.write(MR::getLensFlareDrawSyncTokenIndex(), mPosition, radius);
}

void BrightObj::draw() const {
#ifdef TARGET_PC
    // drawSphere() paints EFB alpha solely for GXPeekARGB; skip when map-collision occlusion replaces it
    // (saves two immediate-mode sphere draws and preserves GXV_MASKFULL's clean-alpha prefix).
    if (portBrightOccludeEnabled()) {
        return;
    }
#endif
    if (MR::isDead(this) || MR::isHiddenModel(this) || MR::isClipped(this)) {
        return;
    }

    drawSphere(mPosition, mRadius);
}

void BrightObj::calcBrightInfo(u16 index, const BrightCamInfo& rCamInfo) {
    BrightObjBase::checkVisibilityOfSphere(index, rCamInfo);
}

void BrightObj::getNowCenter(TVec2f* pDst) const {
    ::calcScreenPosition(pDst, mPosition, MR::getCameraViewMtx(), MR::getCameraProjectionMtx());
}

BrightSun::BrightSun(const char* pName) : LiveActor(pName), BrightObjBase(), mSun() {
}

void BrightSun::control() {
    TVec3f camPos = MR::getCamPos();

    TPos3f mtx;
    mtx.identity33();
    mtx.setTrans(0.0f, 0.0f, 100000.0f);

    TPos3f mtxTR;
    MR::makeMtxTR(mtxTR, camPos.x, camPos.y, camPos.z, mRotation.x, mRotation.y, mRotation.z);

    mtxTR.concat(mtx);
    mtxTR.getTrans(mPosition);

    controlSunModel();

    mDrawInfo.write(MR::getLensFlareDrawSyncTokenIndex(), mPosition, ::sSunRadius);
}

void BrightSun::draw() const {
#ifdef TARGET_PC
    if (portBrightOccludeEnabled()) {
        return;
    }
#endif
    if (MR::isDead(this) || MR::isHiddenModel(this) || MR::isClipped(this)) {
        return;
    }

    drawSphere(mPosition, ::sSunRadius);
}

void BrightSun::calcBrightInfo(u16 index, const BrightCamInfo& rCamInfo) {
    if (MR::isDead(this)) {
        return;
    }

    checkVisibilityOfSphere(index, rCamInfo);
}

void BrightSun::getNowCenter(TVec2f* pDst) const {
#ifdef TARGET_PC
    if (portBrightOccludeEnabled()) {
        TVec3f sunPos;
        calcPortSunPos(&sunPos);
        ::calcScreenPosition(pDst, sunPos, MR::getCameraViewMtx(), MR::getCameraProjectionMtx());
        return;
    }
#endif
    ::calcScreenPosition(pDst, mPosition, MR::getCameraViewMtx(), MR::getCameraProjectionMtx());
}

void BrightSun::controlSunModel() {
    mSun->mPosition.set(mPosition);
    mSun->mScale.set(::sSunModelScale);

    TVec3f camDir(MR::getCamPos() - mPosition);
    MR::normalize(&camDir);

    TVec3f fwdVec(0.0f, 0.0f, 1.0f);
    TPos3f rotateMtx;
    rotateMtx.identity();
    rotateMtx.setRotate(fwdVec, camDir);

    TVec3f rotation;

    if (fwdVec.dot(camDir) < -0.999f) {
        rotation.set< f32 >(0.0f, 180.0f, 0.0f);
    } else {
        rotateMtx.getEulerXYZ(rotation);
        rotation.scale(57.295776f);
    }

    mSun->mRotation.set(rotation);
}

BrightObj::~BrightObj() {
}

BrightSun::~BrightSun() {
}

BrightObjBase::~BrightObjBase() {
}

void BrightObjBase::endRead() {
    mInfo.endRead();
}

const TVec2f* BrightObjBase::getCenter() const {
    return &mInfo.mRealCenter[mInfo.mCurrIndex];
}

const TVec2f* BrightObjBase::getBrightCenter() const {
    return &mInfo.mBrightnessCenter[mInfo.mCurrIndex];
}

f32 BrightObjBase::getBright() const {
    return mInfo.mBright[mInfo.mCurrIndex];
}

void BrightObjBase::getNowCenter(TVec2f* pDst) const {
    pDst->set(mNowCenter);
}

void BrightSun::init(const JMapInfoIter& rIter) {
    MR::initDefaultPos(this, rIter);

    MR::invalidateClipping(this);

    MR::connectToScene(this, MR::MovementType_Environment, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_BrightSun);

    mSun = new Sun("\x91\xbe\x97\x7a");
    mSun->initWithoutIter();

    MR::tryRegisterDemoCast(this, rIter);

    if (MR::useStageSwitchReadAppear(this, rIter)) {
        MR::syncStageSwitchAppear(this);
        makeActorDead();
    } else {
        makeActorAppeared();
    }
}
