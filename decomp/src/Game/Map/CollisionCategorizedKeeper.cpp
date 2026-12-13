#include "Game/Map/CollisionCategorizedKeeper.hpp"
#include "Game/LiveActor/HitSensor.hpp"
#include "Game/Map/CollisionDirector.hpp"
#include "Game/Map/CollisionParts.hpp"
#include "Game/Util/CollisionPartsFilter.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include <cstring>
#ifdef TARGET_PC
extern "C" void port_logic_count(int what, unsigned n);  // (logic12: logging builds' per-turn counts, platform/src/port/perf.cpp)
#include "port/shadow_memo_hooks.h"  // (shadowmemo2: zone lists and zone spheres report their changes)
#include "port/logic_prof.h"  // (GXV_LOGIC_PROF, logic23: the queries timed as "collision"; parts looked at / searched counted)
#define PORT_COLL_PROF() PORT_LOGIC_SYS(PORT_LS_COLL)
#define PORT_COLL_COUNT(id, n) PORT_LOGIC_COUNT((id), static_cast< unsigned >(n))
#define PORT_SHADOWMEMO_RESHAPE()          \
    do {                                   \
        if (port_shadowmemo_armed) {       \
            port_shadowmemo_reshape();     \
        }                                  \
    } while (0)
#else
#define PORT_SHADOWMEMO_RESHAPE() \
    do {                          \
    } while (0)
#define PORT_COLL_PROF() ((void)0)
#define PORT_COLL_COUNT(id, n) ((void)0)
#endif

#ifdef TARGET_PC
#include "port/hot_knob.h"
namespace {
// GXV_COLL_PF (gamehot, 12 Dec 2026; default 1; exact: cache hints only, nothing read for a result changes). The query loops below walk every
// part of a zone (zone 0, the whole map, holds hundreds) and read, per part, its enabled flag and bounding radius (offsets 0xCC / 0xD8) and the
// translation of its base matrix (0x40 .. 0x68): three cache lines of a heap object, one miss after another (checkStrikeBall + checkStrikeLine
// were 4.4 % of a Honeyhive game thread in the console sampler). Ask for those lines of the part kCollPfAhead entries on while the current one is
// tested. A hint for an address never faults; the pointers hinted are the zone array's own entries (read below as the loop reaches them).
// 0: off.
inline bool CollPf() {
    return PORT_HOT_KNOB(int, [] {
        const char* e = getenv("GXV_COLL_PF");
        return e != nullptr && *e != '\0' ? (atoi(e) != 0 ? 1 : 0) : 1;
    }()) != 0;
}
constexpr int kCollPfAhead = 4;
inline void CollPrefetch(CollisionParts* const* pParts, int i, int n) {
    if (i + kCollPfAhead < n) {
        const char* p = reinterpret_cast< const char* >(pParts[i + kCollPfAhead]);
        __builtin_prefetch(p + 0xCC);
        __builtin_prefetch(p + 0xD8);
        __builtin_prefetch(p + 0x40);
        __builtin_prefetch(p + 0x60);
    }
}
}  // namespace
#endif

CollisionCategorizedKeeper::CollisionCategorizedKeeper(s32 category)
    : NameObj("\x92\x6e\x8c\x60\x83\x52\x83\x8a\x83\x57\x83\x87\x83\x93\x83\x4a\x83\x65\x83\x53\x83\x8a\x83\x4c\x81\x5b\x83\x70\x81\x5b"), mHitInfoArray(), _10(), mPartsCount(), mCategory(category), mZonesInitialized(),
      mUpdateZoneBounds(true) {
    mHitInfoArray = new HitInfo[32];
}

void CollisionCategorizedKeeper::movement() {
    CollisionParts* pParts;

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        s32 count = (*pZone)->mParts.size();

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (pParts->_CC) {
                if (mCategory == pParts->mKeeperIndex) {
                    pParts->updateMtx();
                }

                if (mUpdateZoneBounds) {
                    (*pZone)->calcMinMaxAndRadius();
                } else if (pParts->_D4 == 0) {
                    (*pZone)->calcMinMaxAndRadiusIfMoveOuter(pParts);
                }
            }
        }
    }

    mUpdateZoneBounds = false;
}

void CollisionCategorizedKeeper::addToZone(CollisionParts* pParts, s32 zone) {
    PORT_SHADOWMEMO_RESHAPE();
    mZones[zone]->addParts(pParts);
    mPartsCount++;
}

void CollisionCategorizedKeeper::removeFromZone(CollisionParts* pParts, s32 zone) {
    PORT_SHADOWMEMO_RESHAPE();
    mZones[zone]->eraseParts(pParts);
    mPartsCount--;
}

void CollisionCategorizedKeeper::addToGlobal(CollisionParts* pParts) {
    PORT_SHADOWMEMO_RESHAPE();
    mZones[0]->addParts(pParts);
    mPartsCount++;
}

void CollisionCategorizedKeeper::removeFromGlobal(CollisionParts* pParts) {
    PORT_SHADOWMEMO_RESHAPE();
    mZones[0]->eraseParts(pParts);
    mPartsCount--;
}

s32 CollisionCategorizedKeeper::checkStrikePoint(const TVec3f& rPosition, HitInfo* pHitInfo) {
    MR::getCollisionDirector();
    PORT_COLL_PROF();
    _10 = 0;

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        if (pZone != mZones.begin()) {
            if (!isSphereOverlappingWithBox((*pZone)->mMin, (*pZone)->mMax, rPosition, 0.0f)) {
                continue;
            }

            f32 radius = (*pZone)->mRadius;
            TVec3f offset((*pZone)->mCenter);
            offset -= rPosition;

            if (radius * radius < offset.squared()) {
                continue;
            }
        }

        int count = (*pZone)->mParts.size();

        PORT_COLL_COUNT(PORT_LC_COLL_PARTS, count);
        CollisionParts* pParts;

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (!pParts->_CC) {
                continue;
            }

            f32 radius = pParts->_D8;
            TVec3f offset;
            offset.x = MR::abs(pParts->getTrans().x - rPosition.x);

            if (radius < offset.x) {
                continue;
            }

            offset.y = MR::abs(pParts->getTrans().y - rPosition.y);

            if (radius < offset.y) {
                continue;
            }

            offset.z = MR::abs(pParts->getTrans().z - rPosition.z);

            if (radius < offset.z) {
                continue;
            }

            if (offset.squared() > radius * radius) {
                continue;
            }

            PORT_COLL_COUNT(PORT_LC_COLL_SEARCH, 1);

            if (pParts->checkStrikePoint(pHitInfo, rPosition)) {
                _10 = 1;
                return 1;
            }
        }
    }

    return _10;
}

s32 CollisionCategorizedKeeper::checkStrikeBall(const TVec3f& rPosition, f32 ballRadius, bool moving, const CollisionPartsFilterBase* pPartsFilter,
                                                const TriangleFilterBase* pTriangleFilter) {
    MR::getCollisionDirector();
    PORT_COLL_PROF();
#ifdef TARGET_PC
    port_logic_count(6, 1);
#endif
    _10 = 0;
    s32 hitCount = 0;

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        if (pZone != mZones.begin()) {
            if (!isSphereOverlappingWithBox((*pZone)->mMin, (*pZone)->mMax, rPosition, ballRadius)) {
                continue;
            }

            f32 radius = ballRadius + (*pZone)->mRadius;
            TVec3f offset((*pZone)->mCenter);
            offset -= rPosition;

            if (radius * radius < offset.squared()) {
                continue;
            }
        }

        s32 count = (*pZone)->mParts.size();

        PORT_COLL_COUNT(PORT_LC_COLL_PARTS, count);
        CollisionParts* pParts;

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (!pParts->_CC) {
                continue;
            }

            if (pPartsFilter != nullptr && pPartsFilter->isInvalidParts(pParts)) {
                continue;
            }

            f32 radius = ballRadius + pParts->_D8;
            TVec3f offset;
            offset.x = MR::abs(pParts->getTrans().x - rPosition.x);

            if (radius < offset.x) {
                continue;
            }

            offset.y = MR::abs(pParts->getTrans().y - rPosition.y);

            if (radius < offset.y) {
                continue;
            }

            offset.z = MR::abs(pParts->getTrans().z - rPosition.z);

            if (radius < offset.z) {
                continue;
            }

            if (offset.squared() > radius * radius) {
                continue;
            }

            PORT_COLL_COUNT(PORT_LC_COLL_SEARCH, 1);

            hitCount += pParts->checkStrikeBall(&mHitInfoArray[hitCount], 32 - hitCount, rPosition, ballRadius, moving, pTriangleFilter);

            if (hitCount >= 32) {
                _10 = hitCount;
                return hitCount;
            }
        }
    }

    _10 = hitCount;
    return hitCount;
}

s32 CollisionCategorizedKeeper::checkStrikeBallWithThickness(const TVec3f& rPosition, f32 ballRadius, f32 thickness,
                                                             const CollisionPartsFilterBase* pPartsFilter,
                                                             const TriangleFilterBase* pTriangleFilter) {
    MR::getCollisionDirector();
    PORT_COLL_PROF();
    _10 = 0;
    s32 hitCount = 0;

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        if (pZone != mZones.begin()) {
            if (!isSphereOverlappingWithBox((*pZone)->mMin, (*pZone)->mMax, rPosition, ballRadius)) {
                continue;
            }

            f32 radius = ballRadius + (*pZone)->mRadius;
            TVec3f offset((*pZone)->mCenter);
            offset -= rPosition;

            if (radius * radius < offset.squared()) {
                continue;
            }
        }

        s32 count = (*pZone)->mParts.size();

        PORT_COLL_COUNT(PORT_LC_COLL_PARTS, count);
        CollisionParts* pParts;

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (!pParts->_CC) {
                continue;
            }

            if (pPartsFilter != nullptr && pPartsFilter->isInvalidParts(pParts)) {
                continue;
            }

            f32 radius = ballRadius + pParts->_D8;
            TVec3f offset;
            offset.x = MR::abs(pParts->getTrans().x - rPosition.x);

            if (radius < offset.x) {
                continue;
            }

            offset.y = MR::abs(pParts->getTrans().y - rPosition.y);

            if (radius < offset.y) {
                continue;
            }

            offset.z = MR::abs(pParts->getTrans().z - rPosition.z);

            if (radius < offset.z) {
                continue;
            }

            if (offset.squared() > radius * radius) {
                continue;
            }

            hitCount +=
                pParts->checkStrikeBallWithThickness(&mHitInfoArray[hitCount], 32 - hitCount, rPosition, ballRadius, thickness, pTriangleFilter);

            if (hitCount >= 32) {
                _10 = hitCount;
                return hitCount;
            }
        }
    }

    _10 = hitCount;
    return hitCount;
}

#ifdef TARGET_PC
s32 CollisionCategorizedKeeper::checkStrikeLine(const TVec3f& rStart, const TVec3f& rDirection, s32 maxHits,
                                                const CollisionPartsFilterBase* pPartsFilter, const TriangleFilterBase* pTriangleFilter,
                                                bool nearestOnly) {
#else
s32 CollisionCategorizedKeeper::checkStrikeLine(const TVec3f& rStart, const TVec3f& rDirection, s32 maxHits,
                                                const CollisionPartsFilterBase* pPartsFilter, const TriangleFilterBase* pTriangleFilter) {
#endif
    MR::getCollisionDirector();
    PORT_COLL_PROF();

    if (maxHits == 0) {
        maxHits = 32;
    }
#ifdef TARGET_PC
    port_logic_count(5, 1);
#endif

    _10 = 0;
    s32 hitCount = 0;
    TVec3f min(rStart);
    TVec3f max(rStart);

    if (rDirection.x < 0.0f) {
        min.x += rDirection.x;
    } else {
        max.x += rDirection.x;
    }

    if (rDirection.y < 0.0f) {
        min.y += rDirection.y;
    } else {
        max.y += rDirection.y;
    }

    if (rDirection.z < 0.0f) {
        min.z += rDirection.z;
    } else {
        max.z += rDirection.z;
    }

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        if (pZone != mZones.begin()) {
            TVec3f position((*pZone)->mCenter);
            f32 radius = (*pZone)->mRadius;

            if (!isSphereOverlappingWithBox(min, max, position, radius)) {
                continue;
            }

            if (!MR::checkHitSegmentSphere(position, rStart, rStart + rDirection, radius, nullptr)) {
                continue;
            }
        }

        s32 count = (*pZone)->mParts.size();

        PORT_COLL_COUNT(PORT_LC_COLL_PARTS, count);
        CollisionParts* pParts;

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (!pParts->_CC) {
                continue;
            }

            if (pPartsFilter != nullptr && pPartsFilter->isInvalidParts(pParts)) {
                continue;
            }

            TVec3f position(pParts->getTrans());
            f32 radius = pParts->_D8;

            if (!isSphereOverlappingWithBox(min, max, position, radius)) {
                continue;
            }

            if (!MR::checkHitSegmentSphere(position, rStart, rStart + rDirection, radius, nullptr)) {
                continue;
            }

#ifdef TARGET_PC
            PORT_COLL_COUNT(PORT_LC_COLL_SEARCH, 1);
            hitCount += pParts->checkStrikeLine(&mHitInfoArray[hitCount], maxHits - hitCount, rStart, rDirection, pTriangleFilter, nearestOnly);
#else
            PORT_COLL_COUNT(PORT_LC_COLL_SEARCH, 1);
            hitCount += pParts->checkStrikeLine(&mHitInfoArray[hitCount], maxHits - hitCount, rStart, rDirection, pTriangleFilter);
#endif

            if (maxHits <= hitCount) {
                _10 = hitCount;
                return hitCount;
            }
        }
    }

    _10 = hitCount;
    return hitCount;
}

u32 CollisionCategorizedKeeper::createAreaPolygonList(Triangle* pTriangles, u32 maxTriangles, const TVec3f& rStart, const TVec3f& rEnd) {
    MR::getCollisionDirector();
    PORT_COLL_PROF();
    u32 triangleCount = 0;
    TVec3f min;
    TVec3f max;

    if (rStart.x < rEnd.x) {
        min.x = rStart.x;
        max.x = rEnd.x;
    } else {
        min.x = rEnd.x;
        max.x = rStart.x;
    }

    if (rStart.y < rEnd.y) {
        min.y = rStart.y;
        max.y = rEnd.y;
    } else {
        min.y = rEnd.y;
        max.y = rStart.y;
    }

    if (rStart.z < rEnd.z) {
        min.z = rStart.z;
        max.z = rEnd.z;
    } else {
        min.z = rEnd.z;
        max.z = rStart.z;
    }

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        if (pZone != mZones.begin() && !isSphereOverlappingWithBox(min, max, (*pZone)->mCenter, (*pZone)->mRadius)) {
            continue;
        }

        s32 count = (*pZone)->mParts.size();

        PORT_COLL_COUNT(PORT_LC_COLL_PARTS, count);
        CollisionParts* pParts;

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (!pParts->_CC) {
                continue;
            }

            f32 radius = pParts->_D8;
            TVec3f position(pParts->getTrans());

            if (!isSphereOverlappingWithBox(min, max, position, radius)) {
                continue;
            }

            PORT_COLL_COUNT(PORT_LC_COLL_SEARCH, 1);

            triangleCount += pParts->createAreaPolygonList(pTriangles + triangleCount, maxTriangles - triangleCount, rStart, rEnd);

            if (maxTriangles <= triangleCount) {
                return triangleCount;
            }
        }
    }

    return triangleCount;
}

u32 CollisionCategorizedKeeper::createAreaPolygonListArray(Triangle* pTriangles, u32 maxTriangles, TVec3f* pVertices, u32 vertexCount) {
    MR::getCollisionDirector();
    PORT_COLL_PROF();
    u32 triangleCount = 0;
    TVec3f min;
    TVec3f max;
    MR::createBoundingBox(pVertices, vertexCount, &min, &max);

#ifdef TARGET_PC
    const bool pf = CollPf();
#endif
    for (CollisionZone** pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        if (pZone != mZones.begin() && !isSphereOverlappingWithBox(min, max, (*pZone)->mCenter, (*pZone)->mRadius)) {
            continue;
        }

        s32 count = (*pZone)->mParts.size();

        PORT_COLL_COUNT(PORT_LC_COLL_PARTS, count);
        CollisionParts* pParts;

        for (int i = 0; i < count; i++) {
#ifdef TARGET_PC
            if (pf) {
                CollPrefetch(&(*pZone)->mParts[0], i, count);
            }
#endif
            pParts = (*pZone)->mParts[i];

            if (!pParts->_CC) {
                continue;
            }

            f32 radius = pParts->_D8;
            TVec3f position(pParts->getTrans());

            if (!isSphereOverlappingWithBox(min, max, position, radius)) {
                continue;
            }

            PORT_COLL_COUNT(PORT_LC_COLL_SEARCH, 1);

            triangleCount += pParts->createAreaPolygonListArray(pTriangles + triangleCount, maxTriangles - triangleCount, pVertices, vertexCount);

            if (maxTriangles <= triangleCount) {
                return triangleCount;
            }
        }
    }

    return triangleCount;
}

bool CollisionCategorizedKeeper::isSphereOverlappingWithBox(const TVec3f& rMin, const TVec3f& rMax, const TVec3f& rCenter, f32 radius) {
    if (rCenter.x < rMin.x - radius || rMax.x + radius < rCenter.x) {
        return false;
    }

    if (rCenter.y < rMin.y - radius || rMax.y + radius < rCenter.y) {
        return false;
    }

    if (rCenter.z < rMin.z - radius || rMax.z + radius < rCenter.z) {
        return false;
    }

    return true;
}

bool CollisionCategorizedKeeper::searchSameHostParts(CollisionParts** pResult, CollisionParts* pParts) const {
    for (CollisionZone* const* pZone = mZones.begin(); pZone != mZones.end(); pZone++) {
        s32 count = (*pZone)->mParts.size();

        for (int i = 0; i < count; i++) {
            CollisionParts* pCandidate = (*pZone)->mParts[i];

            if (pCandidate->mHitSensor->mHost == pParts->mHitSensor->mHost) {
                *pResult = pCandidate;
                return true;
            }
        }
    }

    return false;
}

HitInfo* CollisionCategorizedKeeper::getStrikeInfo(u32 index) {
    return &mHitInfoArray[index];
}

CollisionZone* CollisionCategorizedKeeper::getZone(int zone) {
    if (!mZonesInitialized) {
        s32 count = MR::getZoneNum();

        for (int i = 0; i < count; i++) {
            mZones.push_back(new CollisionZone(i));
        }
        PORT_SHADOWMEMO_RESHAPE();

        mZonesInitialized = true;
    }

    return mZones[zone];
}

CollisionZone::CollisionZone(s32 zoneID) : mZoneID(zoneID), mCenter(0, 0, 0), mRadius(), mMin(0, 0, 0), mMax(0, 0, 0) {
}

void CollisionZone::addParts(CollisionParts* pParts) {
    mParts.push_back(pParts);

    if (mZoneID != 0) {
        calcMinMaxAndRadius();
    }
}

#ifdef TARGET_PC
namespace {
    // (shadowmemo2: a non-zero zone's culling sphere reports a change when calcMinMaxAndRadius returns; zone 0 is never culled)
    struct PortZoneMemoGuard {
        CollisionZone* mZone;
        bool mMemo;
        f32 mWas[4];
        explicit PortZoneMemoGuard(CollisionZone* pZone) : mZone(pZone), mMemo(port_shadowmemo_armed != 0 && pZone->mZoneID != 0) {
            mWas[0] = pZone->mCenter.x;
            mWas[1] = pZone->mCenter.y;
            mWas[2] = pZone->mCenter.z;
            mWas[3] = pZone->mRadius;
        }
        ~PortZoneMemoGuard() {
            const f32 now[4] = {mZone->mCenter.x, mZone->mCenter.y, mZone->mCenter.z, mZone->mRadius};
            if (mMemo && std::memcmp(mWas, now, sizeof(now)) != 0) {
                port_shadowmemo_zone(mZone, mWas, mWas[3], now, now[3]);
            }
        }
    };
}  // namespace
#endif

void CollisionZone::calcMinMaxAndRadius() {
#ifdef TARGET_PC
    PortZoneMemoGuard portMemoGuard(this);
#endif
    CollisionParts** pCurrent;
    mMin.zero();
    mMax.zero();
    mRadius = 0.0f;

    for (CollisionParts** pParts = mParts.begin(); pParts != mParts.end(); pParts++) {
        TVec3f min((*pParts)->getTrans());
        TVec3f max((*pParts)->getTrans());
        f32 radius = (*pParts)->_D8;
        min -= TVec3f(radius, radius, radius);
        max += TVec3f(radius, radius, radius);
        addAndUpdateMinMax(min, max);
    }

    mCenter = (mMax + mMin) / 2.0f;
    f32 radius = 0.0f;

    for (pCurrent = mParts.begin(); pCurrent != mParts.end(); pCurrent++) {
        TVec3f position((*pCurrent)->getTrans());
        position -= mCenter;
        f32 outer = position.length();
        outer += (*pCurrent)->_D8;

        if (radius < outer) {
            radius = outer;
        }
    }

    mRadius = radius;
}

void CollisionZone::calcMinMaxAndRadiusIfMoveOuter(CollisionParts* pParts) {
    f32 radius = pParts->_D8;
    TVec3f position(pParts->getTrans());
    TVec3f min(mMin);
    TVec3f max(mMax);
    min.x += radius;
    min.y += radius;
    min.z += radius;
    max.x -= radius;
    max.y -= radius;
    max.z -= radius;

    if (!MR::isInRange(position.x, min.x, max.x) || !MR::isInRange(position.y, min.y, max.y) || !MR::isInRange(position.z, min.z, max.z)) {
        calcMinMaxAndRadius();
    }
}

void CollisionZone::addAndUpdateMinMax(TVec3f min, TVec3f max) {
    if (mRadius == 0.0f) {
        mRadius = 0.1f;
        mMin.set(min);
        mMax.set(max);
    } else {
        if (min.x < mMin.x) {
            mMin.x = min.x;
        }

        if (min.y < mMin.y) {
            mMin.y = min.y;
        }

        if (min.z < mMin.z) {
            mMin.z = min.z;
        }

        if (mMax.x < max.x) {
            mMax.x = max.x;
        }

        if (mMax.y < max.y) {
            mMax.y = max.y;
        }

        if (mMax.z < max.z) {
            mMax.z = max.z;
        }
    }
}

void CollisionZone::eraseParts(CollisionParts* pParts) {
    CollisionParts** pFound = mParts.begin();
    s32 count = mParts.size();
    CollisionParts** pEnd = mParts.begin() + count;
    while (pFound != pEnd && *pFound != pParts) {
        pFound++;
    }

    if (pFound != pEnd) {
        mParts[pFound - mParts.begin()] = mParts[count - 1];
        mParts.pop_back();
    }
}

CollisionCategorizedKeeper::~CollisionCategorizedKeeper() {
}

TVec3f CollisionParts::getTrans() {
    TVec3f translation;
    mBaseMatrix.getTrans(translation);
    return translation;
}
