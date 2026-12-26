#include "Game/Camera/CameraRotChecker.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/MathUtil.hpp"

namespace {
    static const f32 sThreshold = JGeometry::TUtil< f32 >::PI() / 180.0f;
};  // namespace

#ifdef TARGET_PC
static u32 sRotTurns = 0;  // (game thread only)
extern "C" u32 port_camera_rot_turns(void) {
    return sRotTurns;  // (GXV_BLOOM_TURN: game turns between two pictures)
}
#endif

CameraRotChecker::CameraRotChecker() {
    mMtx.identity();
}

void CameraRotChecker::update() {
#ifdef TARGET_PC
    ++sRotTurns;
#endif
    TPos3f mtx;
    mtx.concat(MR::getCameraViewMtx(), mMtx);

    TVec3f axis;
    mIsRotatingHard = MR::abs(mtx.getRotate(axis)) > ::sThreshold;

    mMtx.set(MR::getCameraInvViewMtx());
}
