#include "Game/Map/OceanBowl.hpp"
#include "Game/Map/OceanBowlBloomDrawer.hpp"
#include "Game/Map/OceanBowlPoint.hpp"
#include "Game/Map/WaterAreaHolder.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Util/ActorMovementUtil.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/Color.hpp"
#include "Game/Util/DrawUtil.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/ScreenUtil.hpp"
#include "JSystem/JUtility/JUTTexture.hpp"
#ifdef TARGET_PC
#include "port/ocean_pending.h"
#define PORT_OCEAN_MESH_GX 1
#include "port/ocean_mesh.h"
#include "port/ocean_shade.h"
#endif

// These are from the debug symbol map
namespace {
    const f32 sPointInterval = 200.0f;
    const f32 sPointWaveRateDistMax = 500.0f;
    const f32 sTexRate0 = 0.05f;
    const f32 sTexRate1 = 0.05f;
    const f32 sTexRate2 = 0.1f;
    const f32 sWaveSpeed0 = -0.04f;
    const f32 sWaveSpeed1 = -0.04f;
    const f32 sTexSpeedU0 = -0.0008f;
    const f32 sTexSpeedV0 = -0.0008f;
    const f32 sTexSpeedU1 = -0.001f;
    const f32 sTexSpeedV1 = 0.0008f;
    const f32 sTexSpeedU2 = -0.003f;
    const f32 sTexSpeedV2 = -0.001f;
    const f32 sIndirectScale = 0.1f;
    const f32 sClippingDistance = 1000.0f;
    const f32 sPointIntervalHalf = ::sPointInterval / 2.0f;

    static GXColor sOceanBowlTevReg0 = {40, 40, 40, 20};
    static GXColor sOceanBowlTevReg1 = {200, 230, 210, 255};
    static u8 sOceanBowlBloomTevReg0V = 95;
    static u8 sOceanBowlBloomTevReg1V = 50;
};  // namespace

OceanBowl::OceanBowl(const char* pName)
    : LiveActor(pName), mSide(1.0f, 0.0f, 0.0f), mUp(0.0f, 1.0f, 0.0f), mFront(0.0f, 0.0f, 1.0f), mRadius(), mWaveX(), mWaveZ(), mTexU0(), mTexV0(),
      mTexU1(), mTexV1(), mTexU2(), mTexV2(), _A98(5.0f / 120.0f), mVtxTex0Array(), mVtxTex1Array(), mVtxTex2Array(), mVtxTex3Array(), mWaterTex(),
      mWaterIndirectTex(), mMaskTex(), mBloomDrawer(), mIsClipped() {
    for (s32 x = 0; x < 25; x++) {
        for (s32 y = 0; y < 25; y++) {
            setPoint(x, y, nullptr);
        }
    }
}

void OceanBowl::init(const JMapInfoIter& rIter) {
    MR::connectToScene(this, MR::MovementType_MapObj, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_OceanBowl);

    MR::initDefaultPos(this, rIter);

    MR::calcActorAxis(&mSide, &mUp, &mFront, this);

    mRadius = 100.0f * mScale.x;
    initPoints();
#ifdef TARGET_PC
    port::ocean::MeshInvalidate(this, true);
#endif
    WaterAreaFunction::entryOceanBowl(this);

    mWaterTex = new JUTTexture(MR::loadTexFromArc("WaterWave.arc", "Water.bti"), 0);
    mWaterIndirectTex = new JUTTexture(MR::loadTexFromArc("WaterWave.arc", "WaterIndirect.bti"), 0);
    mMaskTex = new JUTTexture(MR::loadTexFromArc("WaterWave.arc", "Mask.bti"), 0);

    mBloomDrawer = new OceanBowlBloomDrawer(this);
    mBloomDrawer->initWithoutIter();

    MR::invalidateClipping(this);

    makeActorAppeared();
}

bool OceanBowl::isInWater(const TVec3f& rPos) const {
    if (rPos.distance(mPosition) > mRadius) {
        return false;
    }

    return !(mUp.dot(rPos - mPosition) > 0.0f);
}

// only way I could get it to match.
// TODO remove me
#pragma push
#pragma opt_propagation off
bool OceanBowl::calcWaterInfo(const TVec3f& rPos, const TVec3f& rGravity, WaterInfo* pInfo) const {
    const TVec3f* pPosition = &mPosition;
    f32 B0 = mRadius;
    TVec3f v(rPos);
    v.sub(*pPosition);
    f32 fa = MR::vecKillElement(v, mUp, &v);
    f32 fc = v.length() / B0;
    f32 fb = fc;
    fb *= PI;
    fb *= 0.5f;

    pInfo->_4 = MR::cos(fb) * B0;
    pInfo->_4 += fa;

    pInfo->mCamWaterDepth = -fa;
    pInfo->mWaveHeight = OceanBowlPoint::calcHeightStatic(mWaveX, mWaveZ, rPos.x, rPos.z);

    TVec3f v2(rPos), v3;
    v2.sub(*pPosition);
    MR::normalizeOrZero(&v2);

    pInfo->mSurfaceNormal.set(mUp);

    MR::vecKillElement(rPos - *pPosition, mUp, &v3);
    pInfo->mSurfacePos.set(*pPosition + v3);

    TVec3f v5(rPos);
    const TVec3f& rPosition1 = mPosition;
    v5.sub(rPosition1);

    if (v5.y > 0.0f) {
        v5.y = 0.0f;
    }

    if (MR::isNearZero(v5)) {
        pInfo->mEdgeDistance = B0;
        TVec3f v6(rGravity);
        v6.scale(B0);
        const TVec3f& rPosition2 = mPosition;
        v6.add(rPosition2);
        pInfo->mEdgePos.set(v6);
    } else {
        MR::normalize(&v5);
        v5.scale(B0);
        const TVec3f& rPosition3 = mPosition;
        v5.add(rPosition3);
        pInfo->mEdgeDistance = v5.distance(rPos);
        pInfo->mEdgePos.set(v5);
    }

    return true;
}
#pragma pop

void OceanBowl::movement() {
#ifdef TARGET_PC
    port::ocean::MeshInvalidate(this);  // (GXV_OCEAN_MESH: the passes' shared copy of the points is of the last turn)
#endif
    const TVec3f* pPosition = &getPoint(12, 12)->mPosition;
    f32 distToPlayer = MR::calcDistanceToPlayer(mPosition);

    if ((MR::isCameraInWater() && WaterAreaFunction::getCameraWaterInfo()->mOceanBowl != this) || distToPlayer > ::sClippingDistance + mRadius) {
        mIsClipped = true;
        return;
    }

    mIsClipped = false;
    TVec3f playerpos(*MR::getPlayerPos());
    playerpos.sub(*pPosition);
    f32 dotA = mSide.dot(playerpos);
    f32 dotB = mFront.dot(playerpos);

    if (dotA < -::sPointIntervalHalf && dotA > -mRadius) {
        moveToLeft();
    } else if (dotA > ::sPointIntervalHalf && dotA < mRadius) {
        moveToRight();
    } else if (dotB < -::sPointIntervalHalf && dotB > -mRadius) {
        moveToUpper();
    } else if (dotB > ::sPointIntervalHalf && dotB < mRadius) {
        moveToLower();
    }

    mWaveX += ::sWaveSpeed0;
    mWaveZ += ::sWaveSpeed1;

#ifdef TARGET_PC
    // Only mVertexPosition is derived lazily. Shifts use mPosition, reset()
    // sets even zero-scale vertices, and calcWaterInfo uses the live waves.
#if PORT_RUNTIME_DIAGNOSTICS && PORT_LOGGING
    static unsigned moves = 0, superseded = 0;
    superseded += mPointsPending;
    if (!(++moves % 512))
        port_log_summary("ocean-defer: %u movements, %u vertex updates superseded before any draw", moves, superseded);
#endif
    port::ocean::PointsMoved(*this);
#else
    updatePoints();
#endif

    mTexU0 = MR::repeat2(mTexU0 + ::sTexSpeedU0, 0.0f, 1.0f);
    mTexV0 = MR::repeat2(mTexV0 + ::sTexSpeedV0, 0.0f, 1.0f);
    mTexU1 = MR::repeat2(mTexU1 + ::sTexSpeedU1, 0.0f, 1.0f);
    mTexV1 = MR::repeat2(mTexV1 + ::sTexSpeedV1, 0.0f, 1.0f);
    mTexU2 = MR::repeat2(mTexU2 + ::sTexSpeedU2, 0.0f, 1.0f);
    mTexV2 = MR::repeat2(mTexV2 + ::sTexSpeedV2, 0.0f, 1.0f);
}

void OceanBowl::initPoints() {
    for (s32 x = 0; x < 25; x++) {
        for (s32 y = 0; y < 25; y++) {
            TVec3f vecA(mSide);
            TVec3f vecB(mFront);
            vecA.scale(((static_cast< f32 >(y) * ::sPointInterval) - 2500.0f) + ::sPointIntervalHalf);
            vecB.scale(((static_cast< f32 >(x) * ::sPointInterval) - 2500.0f) + ::sPointIntervalHalf);
            TVec3f finalpos(mPosition);
            finalpos.add(vecA);
            finalpos.add(vecB);

            setPoint(x, y, new OceanBowlPoint(finalpos));
        }
    }

    mVtxTex0Array = new (0x20) f32[24 * 25 * 4];
    mVtxTex1Array = new (0x20) f32[24 * 25 * 4];
    mVtxTex2Array = new (0x20) f32[24 * 25 * 4];
    mVtxTex3Array = new (0x20) f32[24 * 25 * 4];

    s32 index = 0;

    f32 f5 = ::sTexRate0;
    f32 f6 = 0.0f;

    f32 f7 = ::sTexRate1;
    f32 f8 = 0.0f;

    f32 f9 = ::sTexRate2;
    f32 f10 = 0.0f;

    f32 f11 = 0.0f;
    f32 f12 = _A98;

    for (s32 x = 0; x < 24; x++) {
        f32 r13 = 0.0f;
        f32 r28 = 0.0f;
        f32 r29 = 0.0f;
        f32 r30 = 0.0f;
        for (s32 y = 0; y < 25; y++) {
            mVtxTex0Array[index + 0] = f5;
            mVtxTex0Array[index + 1] = r13;
            mVtxTex0Array[index + 2] = f6;
            mVtxTex0Array[index + 3] = r13;
            r13 += ::sTexRate0;

            mVtxTex1Array[index + 0] = f7;
            mVtxTex1Array[index + 1] = r28;
            mVtxTex1Array[index + 2] = f8;
            mVtxTex1Array[index + 3] = r28;
            r28 += ::sTexRate1;

            mVtxTex2Array[index + 0] = f9;
            mVtxTex2Array[index + 1] = r29;
            mVtxTex2Array[index + 2] = f10;
            mVtxTex2Array[index + 3] = r29;
            r29 += ::sTexRate2;

            mVtxTex3Array[index + 0] = f12;
            mVtxTex3Array[index + 1] = r30;
            mVtxTex3Array[index + 2] = f11;
            mVtxTex3Array[index + 3] = r30;
            r30 += _A98;

            index += 4;
        }

        f6 = f5;
        f8 = f7;
        f10 = f9;
        f11 = f12;
        f5 += ::sTexRate0;
        f7 += ::sTexRate1;
        f9 += ::sTexRate2;
        f12 += _A98;
    }
}

#ifdef TARGET_PC
// GXV_OCEAN_PF (core0, 11 Dec; default 0; exact: cache hints only, nothing read here changes a result, and a prefetch of any address does
// not fault). updatePoints walks the 625 wave points through the pointer grid; each point is its own 32-byte heap block and the whole
// set (20 KiB and the heap headers) is cold again after a turn of other work, so the walk waits for one line after another: the loop was
// 1.2 % of the game thread in the Beach Bowl sampling profile of 11 Dec. With the switch on, the point 8 places ahead in the grid's
// order is asked for while a point is computed (the grid of pointers itself is one contiguous array inside the object). 0: as before.
#include "port/hot_knob.h"
#include "port/ocean_pack.h"
#include <cstdlib>
static inline int PortOceanPfOn() {
    return PORT_HOT_KNOB(int, [] { const char* e = getenv("GXV_OCEAN_PF"); return e != nullptr && *e == '1' ? 1 : 0; }());
}
#endif

#ifdef TARGET_PC
void OceanBowl::updatePoints() const {
    port::ocean::MeshInvalidate(this);  // (a deferred update runs inside a pass's material load)
    if (PortOceanPfOn() != 0) {
        // (the same calls in the same order: x outer, y inner)
        OceanBowlPoint* const* const flat = &mPoints[0][0];
        for (s32 i = 0; i < 25 * 25; i++) {
            if (i + 8 < 25 * 25) {
                __builtin_prefetch(flat[i + 8], 1);
            }
            flat[i]->updatePos(mWaveX, mWaveZ);
        }
        return;
    }
#else
void OceanBowl::updatePoints() {
#endif
    for (s32 x = 0; x < 25; x++) {
        for (s32 y = 0; y < 25; y++) {
            getPoint(x, y)->updatePos(mWaveX, mWaveZ);
        }
    }
}

void OceanBowl::moveToLeft() {
    OceanBowlPoint* mLastPoint;

    for (s32 x = 0; x < 25; x++) {
        mLastPoint = getPoint(x, 24);

        for (s32 y = 24; y > 0; y--) {
            setPoint(x, y, getPoint(x, y - 1));
        }

        setPoint(x, 0, mLastPoint);

        TVec3f resetvec(mSide);
        resetvec.scale(-200.0f);
        resetvec.add(getPoint(x, 1)->mPosition);
        mLastPoint->reset(resetvec, MR::clamp((mRadius - getPosition()->distance(resetvec)) / ::sPointWaveRateDistMax, 0.0f, 1.0f));
    }

    mTexV0 -= ::sTexRate0;
    mTexV1 -= ::sTexRate1;
    mTexV2 -= ::sTexRate2;
}

void OceanBowl::moveToRight() {
    OceanBowlPoint* mLastPoint;

    for (s32 x = 0; x < 25; x++) {
        mLastPoint = getPoint(x, 0);

        for (s32 y = 0; y < 24; y++) {
            setPoint(x, y, getPoint(x, y + 1));
        }

        setPoint(x, 24, mLastPoint);

        TVec3f resetvec(mSide);
        resetvec.scale(::sPointInterval);
        resetvec.add(getPoint(x, 23)->mPosition);
        mLastPoint->reset(resetvec, MR::clamp((mRadius - getPosition()->distance(resetvec)) / ::sPointWaveRateDistMax, 0.0f, 1.0f));
    }

    mTexV0 += ::sTexRate0;
    mTexV1 += ::sTexRate1;
    mTexV2 += ::sTexRate2;
}

void OceanBowl::moveToUpper() {
    OceanBowlPoint* mLastPoint;

    for (s32 y = 0; y < 25; y++) {
        mLastPoint = getPoint(24, y);

        for (s32 x = 24; x > 0; x--) {
            setPoint(x, y, getPoint(x - 1, y));
        }

        setPoint(0, y, mLastPoint);

        TVec3f resetvec(mFront);
        resetvec.scale(-::sPointInterval);
        resetvec.add(getPoint(1, y)->mPosition);
        mLastPoint->reset(resetvec, MR::clamp((mRadius - getPosition()->distance(resetvec)) / ::sPointWaveRateDistMax, 0.0f, 1.0f));
    }

    mTexU0 -= ::sTexRate0;
    mTexU1 -= ::sTexRate1;
    mTexU2 -= ::sTexRate2;
}

void OceanBowl::moveToLower() {
    OceanBowlPoint* mLastPoint;

    for (s32 y = 0; y < 25; y++) {
        mLastPoint = getPoint(0, y);

        for (s32 x = 0; x < 24; x++) {
            setPoint(x, y, getPoint(x + 1, y));
        }

        setPoint(24, y, mLastPoint);

        TVec3f resetvec(mFront);
        resetvec.scale(::sPointInterval);
        resetvec.add(getPoint(23, y)->mPosition);
        mLastPoint->reset(resetvec, MR::clamp((mRadius - getPosition()->distance(resetvec)) / ::sPointWaveRateDistMax, 0.0f, 1.0f));
    }

    mTexU0 += ::sTexRate0;
    mTexU1 += ::sTexRate1;
    mTexU2 += ::sTexRate2;
}

#ifdef TARGET_PC
// GXV_OCEAN_LIVE=2 (port/ocean_live.h), the first draw: the picture x (1 - a x (1 - K)) over the bowl's grid, a = the points' alpha x the mask texture's, taken here at the points
// (the mask is one soft disc over the grid). false: nothing drawn (a mask of a format not known here, or the sea lies over itself): the caller lays the surface over its copy as before.
static bool PortOceanShade(const OceanBowl& bowl) {
    const ResTIMG* pMask = bowl.mMaskTex->mTIMG;
    const u8* pImage = bowl.mMaskTex->mImage;
    static port::oceanlive::Mask sMask;  // (its alpha, taken out of the image once a stage)
    if (pMask == nullptr || pImage == nullptr ||
        !sMask.Set(pImage, pMask->mFormat, pMask->mWidth, pMask->mHeight, pMask->mWrapS == GX_REPEAT, pMask->mWrapT == GX_REPEAT)) {
        static bool sTold = false;
        if (!sTold) {
            sTold = true;
            port_log_summary("ocean-live: the mask (%ux%u, format %u) is not one this knows: the sea reads its copy of the picture", pMask != nullptr ? pMask->mWidth : 0,
                             pMask != nullptr ? pMask->mHeight : 0, pMask != nullptr ? pMask->mFormat : 0);
        }
        return false;
    }
    port::ocean::PointsForDraw(bowl);
    port::oceanlive::FoldMeter meter = port::oceanlive::FoldMeterNow();
    port::oceanlive::FoldMeter::Point line[2][25];
    for (s32 x = 0; x < 25; x++) {
        for (s32 y = 0; y < 25; y++) {
            const TVec3f& p = bowl.getPoint(x, y)->mVertexPosition;
            line[x & 1][y] = meter.At(p.x, p.y, p.z);
        }
        if (x != 0) {
            meter.Strip(line[x & 1], line[(x - 1) & 1], 25);
        }
    }
    if (!port::oceanlive::Decide(meter)) {
        return false;
    }
    // (the coordinate the material below makes: TEXMTX4's shift, then GXSetTexCoordGen2's normalize)
    const f32 shiftS = (bowl.getPoint(0, 0)->mVertexPosition.z - MR::getPlayerPos()->z + 2400.0f) / 4800.0f;
    const f32 shiftT = (bowl.getPoint(0, 0)->mVertexPosition.x - MR::getPlayerPos()->x + 2400.0f) / 4800.0f;
    f32 a[25][25];
    for (s32 x = 0; x < 25; x++) {
        for (s32 y = 0; y < 25; y++) {
            const f32* pUV = &bowl.mVtxTex3Array[2 * (x ? (x - 1) * 50 + 2 * y : 2 * y + 1)];
            const f32 s = pUV[0] + shiftS, t = pUV[1] + shiftT, inv = 1.0f / sqrtf(s * s + t * t + 1.0f);
            const u8 alpha = bowl.getPoint(x, y)->mAlpha;
            a[x][y] = alpha == 0 ? 0.0f : alpha / 255.0f * sMask.At(s * inv, t * inv);
        }
    }
    port::oceanlive::ShadeMaterial(::sOceanBowlTevReg1);
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 24 * 50 + 23 * 2);  // (the 24 strips of draw() as one, two points more at each join)
    for (s32 x = 0; x < 24; x++) {
        if (x != 0) {
            port::oceanlive::ShadeVertex(bowl.getPoint(x - 1, 24)->mVertexPosition, 0.0f);  // (the last point again, the next one early)
            port::oceanlive::ShadeVertex(bowl.getPoint(x + 1, 0)->mVertexPosition, 0.0f);
        }
        for (s32 y = 0; y < 25; y++) {
            port::oceanlive::ShadeVertex(bowl.getPoint(x + 1, y)->mVertexPosition, a[x + 1][y]);
            port::oceanlive::ShadeVertex(bowl.getPoint(x, y)->mVertexPosition, a[x][y]);
        }
    }
    GXEnd();
    static bool sLogged = false;
    if (!sLogged) {
        sLogged = true;
        port_log_summary("ocean-live: GXV_OCEAN_LIVE=2: the sea seen from above is laid over the picture itself (no copy of it), mask %ux%u format %u", pMask->mWidth, pMask->mHeight,
                         pMask->mFormat);
    }
    return true;
}
#endif

void OceanBowl::draw() const {
    if (mIsClipped || !MR::isValidDraw(this)) {
        return;
    }

#ifdef TARGET_PC
    // (GXV_OCEAN_LIVE=2: after the first draw the surface is its underwater form, the waves added)
    const bool wet = MR::isCameraInWater() || (port::oceanlive::Mode() == 2 && PortOceanShade(*this));
    loadMaterialForm(wet);
    port::ocean::Strips<false> strips;
    const int zeroMode = wet ? 0 : port::ocean::ZeroMode();
    unsigned zeroStrips = 0, zeroTriangles = 0;
    // GXV_OCEAN_MESH (port/ocean_mesh.h): the 24 strips below as one grid of the 625 points, each sent once; the same material.
    if (port::ocean::MeshSubmit<false>(*this, MR::getCameraViewMtx())) return;
#else
    loadMaterial();
#endif
    for (s32 x = 0; x < 24; x++) {
#ifdef TARGET_PC
        const auto range = zeroMode ? port::ocean::FindZeroRange(*this, x) : port::ocean::ZeroRange{};
        zeroStrips += range.empty;
        zeroTriangles += range.removedTriangles;
        if (zeroMode == 1 && range.empty) continue;
        const unsigned firstVertex = zeroMode == 1 ? range.first : 0;
        const unsigned vertexCount = zeroMode == 1 ? range.count : strips.kCount;
#else
        const unsigned firstVertex = 0;
        const unsigned vertexCount = 50;
#endif
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, vertexCount);
#ifdef TARGET_PC
        if (strips.TryWrite(*this, x, firstVertex, vertexCount)) {
            GXEnd();
            continue;
        }
#endif

        for (unsigned vertex = firstVertex; vertex < firstVertex + vertexCount; vertex++) {
            const s32 y = vertex / 2;
            OceanBowlPoint* pPoint = getPoint(x + ((vertex & 1) ? 0 : 1), y);

            GXPosition3f32(pPoint->mVertexPosition.x, pPoint->mVertexPosition.y, pPoint->mVertexPosition.z);
            GXColor4u8(255, 255, 255, pPoint->mAlpha);
            const u16 texIndex = static_cast<u16>(x * 50 + vertex);
            GXTexCoord2s16(texIndex, texIndex);
            GXTexCoord2s16(texIndex, texIndex);
        }

#ifdef TARGET_PC
        if (strips.original) strips.Verify(*this, x, firstVertex, vertexCount);
#endif
        GXEnd();
    }
#ifdef TARGET_PC
    strips.Report();
    if (zeroMode) {
#if PORT_LOGGING
        static unsigned frames = 0, totalStrips = 0, totalTriangles = 0;
        totalStrips += zeroStrips;
        totalTriangles += zeroTriangles;
        if (++frames == 1 || frames % 256 == 0)
            port_log_summary("ocean-zero: GXV_OCEAN_ZERO=%d %u surfaces, %u empty strips, %u of %u triangles %s",
                             zeroMode, frames, totalStrips, totalTriangles, frames * 1152, zeroMode == 1 ? "elided" : "eligible");
#endif
    }
#endif
}

#ifdef TARGET_PC
#define OB_WET wet
// GXV_OCEAN_LIVE=1 (port/ocean_live.h): the dry surface laid over the picture itself instead of a captured copy of it. Only with GXV_IND_FLAT (the
// copy is then read without the ripple, at each pixel's own place: Performance).
static inline bool PortOceanLiveOn() {
    return port::oceanlive::Mode() == 1;
}
#else
#define OB_WET MR::isCameraInWater()
#endif
void OceanBowl::loadMaterial() const {
#ifdef TARGET_PC
    loadMaterialForm(MR::isCameraInWater());
}

// dive27: loadMaterial's body with the camera's wetness as a parameter: the rehearsal (GXV_REHEARSE) makes the wet form's state (3 TEV stages, no indirect warp, additive blend: a program
// of its own) while the camera is dry, without a flag the rest of the game could read.
void OceanBowl::loadMaterialForm(bool wet) const {
    port::ocean::PointsForDraw(*this);
    const bool live = !wet && PortOceanLiveOn();
#endif
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_TEX_ST, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX2, GX_TEX_ST, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX3, GX_TEX_ST, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX1, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX2, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX3, GX_INDEX16);
    GXSetArray(GX_VA_TEX0, mVtxTex0Array, 8);
    GXSetArray(GX_VA_TEX1, mVtxTex1Array, 8);
    GXSetArray(GX_VA_TEX2, mVtxTex2Array, 8);
    GXSetArray(GX_VA_TEX3, mVtxTex3Array, 8);
    GXLoadPosMtxImm(MR::getCameraViewMtx(), 0);
    GXSetCurrentMtx(0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_VTX, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(5);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordGen2(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_TEXMTX1, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordGen2(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX2, GX_TEXMTX2, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordGen2(GX_TEXCOORD3, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX3, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordGen2(GX_TEXCOORD4, GX_TG_MTX3x4, GX_TG_TEX3, GX_TEXMTX4, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordGen2(GX_TEXCOORD4, GX_TG_MTX2x4, GX_TG_TEX3, GX_TEXMTX4, GX_TRUE, GX_PTIDENTITY);

    TMtx34f mat;
    mat.identity();
    mat[0][2] = mTexU0;
    mat[1][2] = mTexV0;
    GXLoadTexMtxImm(mat, GX_TEXMTX0, GX_MTX2x4);
    mat[0][2] = mTexU1;
    mat[1][2] = mTexV1;
    GXLoadTexMtxImm(mat, GX_TEXMTX1, GX_MTX2x4);
    mat[0][2] = mTexU2;
    mat[1][2] = mTexV2;
    GXLoadTexMtxImm(mat, GX_TEXMTX2, GX_MTX2x4);
    f32 a = (getPoint(0, 0)->mVertexPosition.x - MR::getPlayerPos()->x) + 2400.0f;
    f32 b = (getPoint(0, 0)->mVertexPosition.z - MR::getPlayerPos()->z) + 2400.0f;
    f32 c = a / 4800.0f;
    f32 d = b / 4800.0f;
    mat[0][2] = d;
    mat[1][2] = c;
    GXLoadTexMtxImm(mat, GX_TEXMTX4, GX_MTX2x4);
    MR::loadTexProjectionMtx(39);
    mWaterTex->load(GX_TEXMAP0);
#ifdef TARGET_PC
    if (!live) {
        JUTTexture screentex(MR::getScreenResTIMG(), 0);
        screentex.load(GX_TEXMAP1);
    }
#else
    JUTTexture screentex(MR::getScreenResTIMG(), 0);
    screentex.load(GX_TEXMAP1);
#endif
    mWaterIndirectTex->load(GX_TEXMAP2);
    mMaskTex->load(GX_TEXMAP3);
    MR::resetTextureCacheSize();
#ifdef TARGET_PC
    if (wet || live) {
#else
    if (OB_WET) {
#endif
        GXSetNumIndStages(0);
    } else {
        GXSetNumIndStages(1);
        GXSetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD2, GX_TEXMAP2);
        GXSetTevIndWarp(GX_TEVSTAGE3, GX_INDTEXSTAGE0, 1, 0, GX_ITM_0);
        f32 indmtx[2][3];
        indmtx[0][0] = ::sIndirectScale;
        indmtx[0][1] = 0.0f;
        indmtx[0][2] = 0.0f;
        indmtx[1][0] = 0.0f;
        indmtx[1][1] = ::sIndirectScale;
        indmtx[1][2] = 0.0f;

        GXSetIndTexMtx(GX_ITM_0, indmtx, 0);
    }

    if (OB_WET) {
        GXSetNumTevStages(3);
#ifdef TARGET_PC
    } else if (live) {
        GXSetNumTevStages(5);
#endif
    } else {
        GXSetNumTevStages(4);
    }

    GXSetTevColor(GX_TEVREG0, ::sOceanBowlTevReg0);
    GXSetTevColor(GX_TEVREG1, ::sOceanBowlTevReg1);

    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_TEXA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);

    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_DIVIDE_2, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_FALSE, GX_TEVPREV);

    GXSetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD4, GX_TEXMAP3, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE2, GX_CC_CPREV, GX_CC_A0, GX_CC_C0, GX_CC_CPREV);
    GXSetTevColorOp(GX_TEVSTAGE2, GX_TEV_COMP_R8_EQ, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);

#ifdef TARGET_PC
    if (live) {
        const port::oceanlive::Regs k = port::oceanlive::Make(::sOceanBowlTevReg1.r, ::sOceanBowlTevReg1.g, ::sOceanBowlTevReg1.b);
        const GXColorS10 reg = {k.tint[0], k.tint[1], k.tint[2], k.cover};
        GXSetTevColorS10(GX_TEVREG1, reg);
        // the waves' colour plus the tint's constant part
        GXSetTevDirect(GX_TEVSTAGE3);
        GXSetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE3, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C1);
        GXSetTevColorOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE3, GX_CA_APREV, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        // colour x alpha; alpha x how much of the scene behind the water takes away
        GXSetTevDirect(GX_TEVSTAGE4);
        GXSetTevOrder(GX_TEVSTAGE4, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE4, GX_CC_ZERO, GX_CC_CPREV, GX_CC_APREV, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE4, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE4, GX_CA_ZERO, GX_CA_APREV, GX_CA_A1, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE4, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    } else
#endif
    if (!OB_WET) {
        GXSetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD3, GX_TEXMAP1, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE3, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C1, GX_CC_CPREV);
        GXSetTevColorOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE3, GX_CA_APREV, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    }

#ifdef TARGET_PC
    if (live) {
        GXSetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    } else
#endif
    if (OB_WET) {
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_NOOP);
    } else {
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    }

    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    GXSetZCompLoc(GX_TRUE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
}

#undef OB_WET

#ifdef TARGET_PC
// dive27 (GXV_REHEARSE, inside a warm-up scope behind the closed wipe): the wet form of the surface material and its first strip of the real draw (50 vertices: the same vertex count, so
// the same CPU-transform / folding decision as the real strips), and the underwater-only bloom material and strip.
void OceanBowl::rehearse() const {
    rehearseForm(true);
    if (PortOceanLiveOn()) {
        rehearseForm(false);  // (GXV_OCEAN_LIVE: a program of its own too)
    }
}
void OceanBowl::rehearseForm(bool wet) const {
    loadMaterialForm(wet);
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 50);
    u16 even = 0;
    u16 odd = 1;
    for (s32 y = 0; y < 25; y++) {
        OceanBowlPoint* pPoint = getPoint(1, y);
        OceanBowlPoint* pPoint2 = getPoint(0, y);
        GXPosition3f32(pPoint->mVertexPosition.x, pPoint->mVertexPosition.y, pPoint->mVertexPosition.z);
        GXColor4u8(255, 255, 255, pPoint->mAlpha);
        GXTexCoord2s16(even, even);
        GXTexCoord2s16(even, even);
        GXPosition3f32(pPoint2->mVertexPosition.x, pPoint2->mVertexPosition.y, pPoint2->mVertexPosition.z);
        GXColor4u8(255, 255, 255, pPoint2->mAlpha);
        GXTexCoord2s16(odd, odd);
        GXTexCoord2s16(odd, odd);
        even += 2;
        odd += 2;
    }
    GXEnd();
}
#endif

void OceanBowl::loadMaterialBloom() const {
#ifdef TARGET_PC
    port::ocean::PointsForDraw(*this);
#endif
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_TEX_ST, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX1, GX_INDEX16);
    GXSetArray(GX_VA_TEX0, mVtxTex0Array, 8);
    GXSetArray(GX_VA_TEX1, mVtxTex1Array, 8);
    GXLoadPosMtxImm(MR::getCameraViewMtx(), 0);
    GXSetCurrentMtx(0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_VTX, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(2);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0, GX_FALSE, GX_PTIDENTITY);
    GXSetTexCoordGen2(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_TEXMTX1, GX_FALSE, GX_PTIDENTITY);

    TMtx34f mat;
    mat.identity();
    mat[0][2] = mTexU0;
    mat[1][2] = mTexV0;
    GXLoadTexMtxImm(mat, GX_TEXMTX0, GX_MTX2x4);
    mat[0][2] = mTexU1;
    mat[1][2] = mTexV1;
    GXLoadTexMtxImm(mat, GX_TEXMTX1, GX_MTX2x4);
    mWaterTex->load(GX_TEXMAP0);
    GXSetNumIndStages(0);
    GXSetNumTevStages(2);
    Color8 c0 = Color8(::sOceanBowlBloomTevReg0V, ::sOceanBowlBloomTevReg0V, ::sOceanBowlBloomTevReg0V, 255);
    Color8 c1 = Color8(::sOceanBowlBloomTevReg1V, ::sOceanBowlBloomTevReg1V, ::sOceanBowlBloomTevReg1V, 255);
    GXSetTevColor(GX_TEVREG0, c0);
    GXSetTevColor(GX_TEVREG1, c1);

    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_C1);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_CPREV);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_APREV);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetZCompLoc(GX_TRUE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
}
