#pragma once
// (repro) Star Ball goal-hole debugging, TARGET_PC only. Everything here is OFF unless asked for:
//   PETARI_BALL_GOAL=<s>      after <s> seconds of riding a Star Ball, put the ball just above the nearest BallOpener (PETARI_BALL_GOAL_HOLE=1: JumpHole)
//   GXV_GOAL_LOG (default 0)  the "goal:" lines in log.txt; they are only written after a BallOpener ends a ride (1 = on)
// When off, each hook is a cached-flag test.
#ifdef TARGET_PC
#include "Game/Camera/CameraDirector.hpp"
#include "Game/Camera/CameraMan.hpp"
#include "Game/Camera/CameraPoseParam.hpp"
#include "Game/LiveActor/LiveActor.hpp"
#include "Game/Util/ActorMovementUtil.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/DemoUtil.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/MathUtil.hpp"
#include "Game/Util/GeometryBindUtil.hpp"
#include "Game/Util/PlayerUtil.hpp"
#include "Game/Util/SceneUtil.hpp"
#include <cmath>
#include <cstdlib>
#include <cstring>

extern "C" void port_log_summary(const char* fmt, ...);
// platform/src/gx/vgx_galaxy.cpp: the draw records / GX primitives the last finished picture had (weak: a build without the renderer reads 0)
extern "C" void port_gx_last_picture_draws(unsigned* pDraws, unsigned* pPrims) __attribute__((weak));
const char* portTamakoroNerveName(const LiveActor* pBall);  // Tamakoro.cpp

namespace BallGoalDbg {
    struct Hole {
        LiveActor* mActor;
        const TVec3f* mGravity;  // points down into the hole
    };
    struct Holes {
        Hole mHole[24];
        s32 mNum;
    };
    struct State {
        Holes mOpeners;
        Holes mJumpHoles;
        s32 mRideFrames;
        bool mMoved;
        s32 mBoardFrames;  // (PETARI_BALL_BOARD) frames the ball has waited to be boarded
        bool mBoarded;
        bool mLogOn;  // an end-bind was sent; the log runs 30 s from it
        bool mNanSeen;
        s32 mLogFrames;
        s32 mZeroDrawFrames;  // frames in the last second whose picture had no draw records
        s32 mFramesSeen;
        const LiveActor* mBall;
        const LiveActor* mCheckBall;
        TVec3f mCheckLast;
        bool mCheckHave;
        const CameraDirector* mDirector;
        char mStage[64];
    };
    inline State& st() {
        static State s;
        return s;
    }
    inline void reset() {
        State& s = st();
        s.mOpeners.mNum = 0;
        s.mJumpHoles.mNum = 0;
        s.mRideFrames = 0;
        s.mMoved = false;
        s.mBoardFrames = 0;
        s.mBoarded = false;
        s.mLogOn = false;
        s.mNanSeen = false;
        s.mLogFrames = 0;
        s.mZeroDrawFrames = 0;
        s.mFramesSeen = 0;
        s.mBall = nullptr;
        s.mCheckBall = nullptr;
        s.mCheckHave = false;
        s.mDirector = nullptr;
        s.mStage[0] = '\0';
    }
    // Clear cached actor pointers whenever the stage or scene CameraDirector changes so leaving a stage
    // within 30 s of a Star Ball goal never dereferences a freed LiveActor.
    inline void syncStage() {
        State& s = st();
        const char* cur = MR::getCurrentStageName();
        if (!cur) {
            cur = "";
        }
        const CameraDirector* dir = MR::getCameraDirector();
        if (dir == nullptr || (s.mDirector != nullptr && dir != s.mDirector) ||
            (s.mStage[0] != '\0' && std::strncmp(s.mStage, cur, sizeof(s.mStage) - 1) != 0)) {
            reset();
        }
        s.mDirector = dir;
        if (*cur) {
            std::strncpy(s.mStage, cur, sizeof(s.mStage) - 1);
            s.mStage[sizeof(s.mStage) - 1] = '\0';
        }
    }
    inline f32 goalSeconds() {
        static f32 v = [] {
            const char* e = getenv("PETARI_BALL_GOAL");
            return e && *e ? static_cast< f32 >(atof(e)) : -1.0f;
        }();
        return v;
    }
    inline bool goalJumpHole() {
        static bool v = [] {
            const char* e = getenv("PETARI_BALL_GOAL_HOLE");
            return e && *e && *e != '0';
        }();
        return v;
    }
    inline bool logEnabled() {
        static bool v = [] {
            const char* e = getenv("GXV_GOAL_LOG");
            return e && *e && *e != '0';
        }();
        return v;
    }
    inline void registerHole(LiveActor* pActor, const TVec3f* pGravity, bool jumpHole) {
        syncStage();
        Holes& h = jumpHole ? st().mJumpHoles : st().mOpeners;
        for (s32 i = 0; i < h.mNum; i++) {
            if (h.mHole[i].mActor == pActor) {
                h.mHole[i].mGravity = pGravity;
                return;
            }
        }
        if (h.mNum < 24) {
            h.mHole[h.mNum].mActor = pActor;
            h.mHole[h.mNum].mGravity = pGravity;
            h.mNum++;
        }
    }
    inline bool fin3(const TVec3f& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    inline bool finN(const f32* p, s32 n) {
        for (s32 i = 0; i < n; i++) {
            if (!std::isfinite(p[i])) {
                return false;
            }
        }
        return true;
    }

    // ---- (3.2.1, #54/#55) GXV_HOLEGUARD (default 1): the Star Ball must never take a non-finite position ----------------------------------
    // On the console a ball that the goal hole (BallOpener) bound came out with a NaN position (seen at Melty Molten's goal), so Mario, who
    // rides it, and the camera that follows them went NaN too: every 3D draw was clipped away and only the EFB clear colour (blue) showed.
    // holeBindCheck: after BallOpener / JumpHole::bindHole, a non-finite result is thrown away (the ball stays where it was, still).
    // ballCheck: every frame from Tamakoro::control, a non-finite ball position or velocity is put back to its last good position, still.
    // The first few cases are logged as "hole:" lines with their inputs. GXV_HOLEGUARD=0: logged only, not corrected (3.2 behaviour).
    inline int holeGuardMode() {
        static int v = [] {
            const char* e = getenv("GXV_HOLEGUARD");
            return e && *e ? atoi(e) : 1;
        }();
        return v;
    }
    inline bool holeBindCheck(const char* pWho, const LiveActor* pHole, LiveActor* pBall, TVec3f* pPosition, TVec3f* pBindVelocity,
                              const TVec3f& rPrevious, const TVec3f& rVelIn, f32 radius, const BindResult& rResult) {
        if (fin3(*pPosition) && fin3(*pBindVelocity) && fin3(pBall->mVelocity) && fin3(rPrevious) && fin3(*pPosition - rPrevious)) {
            return false;
        }
        static s32 sLogged = 0;
        if (sLogged < 6) {
            sLogged++;
            port_log_summary("hole: %s bind came out non-finite (%s): previous %.2f %.2f %.2f fin=%d radius %.2f velocity in %.3f %.3f %.3f | result %.2f %.2f %.2f "
                             "bound %d normal %.3f %.3f %.3f | position %.2f %.2f %.2f | hole %.1f %.1f %.1f | %s",
                             pWho, !fin3(*pPosition) ? "position" : !fin3(*pBindVelocity) ? "bind velocity" : !fin3(rPrevious) ? "previous" : !fin3(*pPosition - rPrevious) ? "position delta" : "ball velocity", rPrevious.x, rPrevious.y,
                             rPrevious.z, fin3(rPrevious) ? 1 : 0, radius, rVelIn.x, rVelIn.y, rVelIn.z, rResult.mPosition.x, rResult.mPosition.y,
                             rResult.mPosition.z, rResult.mIsBound ? 1 : 0, rResult.mNormal.x, rResult.mNormal.y, rResult.mNormal.z, pPosition->x,
                             pPosition->y, pPosition->z, pHole->mPosition.x, pHole->mPosition.y, pHole->mPosition.z,
                             holeGuardMode() ? "the ball stays where it was (GXV_HOLEGUARD)" : "not corrected (GXV_HOLEGUARD=0)");
        }
        if (!holeGuardMode()) {
            return false;
        }
        pBindVelocity->zero();
        MR::zeroVelocity(pBall);
        if (fin3(rPrevious)) {
            pPosition->set(rPrevious);
        } else if (fin3(pBall->mPosition)) {
            pPosition->set(pBall->mPosition);  // (3.2.2) the bound sensor was NaN (the ball's rotation), its centre is fine: stay there
        } else {
            pPosition->set(pHole->mPosition);
            MR::resetPosition(pBall, *pPosition);
        }
        return true;
    }
    inline void ballCheck(LiveActor* pBall) {
        syncStage();
        State& s = st();
        static s32 sLogged = 0;
        if (s.mCheckBall != pBall) {
            s.mCheckBall = pBall;
            s.mCheckHave = false;
        }
        const bool posOk = fin3(pBall->mPosition), velOk = fin3(pBall->mVelocity);
        if (posOk && velOk) {
            s.mCheckLast.set(pBall->mPosition);
            s.mCheckHave = true;
            return;
        }
        if (sLogged < 6) {
            sLogged++;
            port_log_summary("hole: the Star Ball's %s is non-finite (nerve %s); %s", !posOk ? "position" : "velocity", portTamakoroNerveName(pBall),
                             !holeGuardMode() ? "not corrected (GXV_HOLEGUARD=0)" : (!posOk && !s.mCheckHave) ? "no good position yet" : "put back, still (GXV_HOLEGUARD)");
        }
        if (!holeGuardMode()) {
            return;
        }
        MR::zeroVelocity(pBall);
        if (!posOk && s.mCheckHave) {
            MR::resetPosition(pBall, s.mCheckLast);
        }
    }

    // Called every frame from Tamakoro::control; riding = the player is on the ball and it is in play (not waiting to be boarded, in a hole, or ending).
    inline f32 boardSeconds() {
        static f32 v = [] {
            const char* e = getenv("PETARI_BALL_BOARD");
            return e && *e ? static_cast< f32 >(atof(e)) : -1.0f;
        }();
        return v;
    }
    // (repro) PETARI_BALL_BOARD=<s>: once a Star Ball has waited <s> seconds to be boarded, Tamakoro::control asks boardDue() (true once),
    // lets the ride start as the tutorial sign would (startRide), and boardPlace() puts the player 250 units above the ball so he lands on it.
    inline bool boardDue(bool waiting) {
        if (boardSeconds() < 0.0f) {
            return false;
        }
        syncStage();
        State& s = st();
        if (s.mBoarded || !waiting) {
            return false;
        }
        return static_cast< f32 >(++s.mBoardFrames) >= boardSeconds() * 60.0f;
    }
    inline void boardPlace(LiveActor* pBall, const TVec3f& rGravity, bool wasTutorial) {
        TVec3f up = -rGravity;
        if (up.squared() < 0.0001f) {
            up.set(0.0f, 1.0f, 0.0f);
        }
        MR::normalize(&up);
        TVec3f to = pBall->mPosition + up * 250.0f;
        port_log_summary("goal: PETARI_BALL_BOARD: player put 250 above the Star Ball at %.0f %.0f %.0f%s", pBall->mPosition.x, pBall->mPosition.y,
                         pBall->mPosition.z, wasTutorial ? " (tutorial stand-by ended first)" : "");
        MR::setPlayerPos(to);
        MR::zeroVelocity(pBall);
        st().mBoarded = true;
    }

    inline void rideTurn(LiveActor* pBall, bool riding) {
        if (goalSeconds() < 0.0f) {
            return;
        }
        syncStage();
        State& s = st();
        if (!riding) {
            s.mRideFrames = 0;
            return;
        }
        s.mRideFrames++;
        if (s.mMoved || static_cast< f32 >(s.mRideFrames) < goalSeconds() * 60.0f) {
            return;
        }
        const Holes& h = goalJumpHole() ? s.mJumpHoles : s.mOpeners;
        s32 best = -1;
        f32 bestD = 0.0f;
        for (s32 i = 0; i < h.mNum; i++) {
            if (MR::isDead(h.mHole[i].mActor)) {
                continue;
            }
            f32 d = h.mHole[i].mActor->mPosition.squared(pBall->mPosition);
            if (best < 0 || d < bestD) {
                best = i;
                bestD = d;
            }
        }
        if (best < 0) {
            port_log_summary("goal: PETARI_BALL_GOAL: no %s registered in this stage; nothing moved", goalJumpHole() ? "JumpHole" : "BallOpener");
            s.mMoved = true;
            return;
        }
        const Hole& hole = h.mHole[best];
        TVec3f up = -(*hole.mGravity);
        if (up.squared() < 0.0001f) {
            up.set(0.0f, 1.0f, 0.0f);
        }
        MR::normalize(&up);
        TVec3f to = hole.mActor->mPosition + up * 300.0f;
        port_log_summary("goal: PETARI_BALL_GOAL: ball %.0f %.0f %.0f -> 300 above %s %.0f %.0f %.0f (up %.2f %.2f %.2f), velocity zeroed",
                         pBall->mPosition.x, pBall->mPosition.y, pBall->mPosition.z, hole.mActor->mName, hole.mActor->mPosition.x, hole.mActor->mPosition.y,
                         hole.mActor->mPosition.z, up.x, up.y, up.z);
        MR::resetPosition(pBall, to);
        MR::zeroVelocity(pBall);
        s.mMoved = true;
    }

    // One event line (only while the goal log runs).
    inline void evt(const char* what, const LiveActor* pBall) {
        syncStage();
        State& s = st();
        if (!s.mLogOn) {
            return;
        }
        if (pBall != nullptr) {
            s.mBall = pBall;
        }
        const char* nrv = s.mBall != nullptr ? portTamakoroNerveName(s.mBall) : "-";
        const TVec3f* mario = MR::getPlayerPos();
        port_log_summary("goal: [%d] %s | ball=%.1f %.1f %.1f nerve=%s mario=%.1f %.1f %.1f demo=%d", s.mLogFrames, what, s.mBall ? s.mBall->mPosition.x : 0.0f,
                         s.mBall ? s.mBall->mPosition.y : 0.0f, s.mBall ? s.mBall->mPosition.z : 0.0f, nrv,
                         mario ? mario->x : 0.0f, mario ? mario->y : 0.0f, mario ? mario->z : 0.0f,
                         MR::isDemoActive() ? 1 : 0);
    }
    // An event with the ball's vectors (each with a finite flag): gravity, Mario's front, position, the force-jump vector.
    inline void snap(const char* what, const LiveActor* pBall, const TVec3f& rGravity, const TVec3f& rFront, const TVec3f& rPos, const TVec3f& rJump) {
        syncStage();
        State& s = st();
        if (!s.mLogOn) {
            return;
        }
        evt(what, pBall);
        port_log_summary("goal: [%d]   ball-gravity=%.3f %.3f %.3f fin=%d  mario-front=%.3f %.3f %.3f fin=%d  ball-pos=%.1f %.1f %.1f fin=%d  force-jump=%.3f %.3f %.3f fin=%d",
                         s.mLogFrames, rGravity.x, rGravity.y, rGravity.z, fin3(rGravity), rFront.x, rFront.y, rFront.z, fin3(rFront), rPos.x, rPos.y, rPos.z,
                         fin3(rPos), rJump.x, rJump.y, rJump.z, fin3(rJump));
    }
    // BallOpener::exeOpen is about to send ACTMES_END_BALL_BIND: starts the log.
    inline void onEndBindSent(const LiveActor* pOpener, const LiveActor* pBall) {
        (void)pOpener;
        if (!logEnabled()) {
            return;
        }
        syncStage();
        State& s = st();
        s.mLogOn = true;
        s.mNanSeen = false;
        s.mLogFrames = 0;
        s.mZeroDrawFrames = 0;
        s.mFramesSeen = 0;
        s.mBall = pBall;
        evt("ACTMES_END_BALL_BIND sent by BallOpener (log runs 30 s)", pBall);
    }

    inline void drawsOfLastPicture(unsigned* d, unsigned* p) {
        *d = 0;
        *p = 0;
        if (port_gx_last_picture_draws) {
            port_gx_last_picture_draws(d, p);
        }
    }

    // Every frame (GameScene::control): the NaN watch, and one block of lines a second, for 30 s after the end-bind.
    inline void turn() {
        State& s = st();
        if (!s.mLogOn) {
            return;
        }
        syncStage();
        if (!s.mLogOn) {
            return;
        }
        if (s.mLogFrames > 1800) {
            s.mLogOn = false;
            return;
        }
        const TVec3f eye = MR::getCamPos();
        const TVec3f zd = MR::getCamZdir();
        const TVec3f yd = MR::getCamYdir();
        const f32 fovy = MR::getFovy();
        const f32 nz = MR::getNearZ();
        const f32 fz = MR::getFarZ();
        const TPos3f& view = MR::getCameraViewMtx();
        const TProj3f& proj = MR::getCameraProjectionMtx();
        const f32* vp = &view.mMtx[0][0];  // 3x4
        const f32* pp4 = &proj.mMtx[0][0];  // 4x4
        CameraDirector* dir = MR::getCameraDirector();
        const CameraMan* man = dir ? dir->getCurrentCameraMan() : nullptr;
        const CameraPoseParam* pp = dir ? dir->mPoseParam1 : nullptr;
        const TVec3f* mario = MR::getPlayerPos();
        const TVec3f* mvel = MR::getPlayerVelocity();
        const TVec3f* mgrav = MR::getPlayerGravity();
        const bool eyeFin = fin3(eye) && fin3(zd) && fin3(yd) && std::isfinite(fovy) && std::isfinite(nz) && std::isfinite(fz);
        const bool tgtFin = pp == nullptr || (fin3(pp->mPos) && fin3(pp->mWatchPos) && fin3(pp->mUpVec) && std::isfinite(pp->mFovy));
        const bool viewFin = finN(vp, 12);
        const bool projFin = finN(pp4, 16);
        const bool mpFin = mario == nullptr || fin3(*mario);
        const bool mvFin = mvel == nullptr || fin3(*mvel);
        const bool mgFin = mgrav == nullptr || fin3(*mgrav);

        if (!s.mNanSeen) {
            const char* bad = !eyeFin ? "camera eye/fwd/up/fovy/near/far" : !tgtFin ? "camera pose eye/target/up/fovy" : !viewFin ? "view matrix" : !projFin ? "projection matrix" :
                              !mpFin ? "Mario position" : !mgFin ? "Mario gravity" : nullptr;
            if (bad != nullptr) {
                port_log_summary("goal: [%d] FIRST NON-FINITE at frame %d after the end-bind (t=%.2fs): %s", s.mLogFrames, s.mLogFrames, s.mLogFrames / 60.0f, bad);
                s.mNanSeen = true;
            }
        }
        unsigned draws, prims;
        drawsOfLastPicture(&draws, &prims);
        s.mFramesSeen++;
        if (draws == 0) {
            s.mZeroDrawFrames++;
        }

        if (s.mLogFrames % 60 == 0) {
            const char* nrv = s.mBall != nullptr ? portTamakoroNerveName(s.mBall) : "-";
            const bool alive = s.mBall != nullptr && !MR::isDead(const_cast< LiveActor* >(s.mBall));
            port_log_summary("goal: [%d] t=%ds cam-view fin=%d eye=%.1f %.1f %.1f fwd=%.3f %.3f %.3f up=%.3f %.3f %.3f fovy=%.2f near=%.1f far=%.1f", s.mLogFrames,
                             s.mLogFrames / 60, eyeFin ? 1 : 0, eye.x, eye.y, eye.z, zd.x, zd.y, zd.z, yd.x, yd.y, yd.z, fovy, nz, fz);
            port_log_summary("goal: [%d]   camman=%s eventcam=%d pose fin=%d eye=%.1f %.1f %.1f target=%.1f %.1f %.1f up=%.3f %.3f %.3f fovy=%.2f", s.mLogFrames,
                             man ? man->mName : "-", dir && dir->isEventCameraActive() ? 1 : 0, tgtFin ? 1 : 0, pp ? pp->mPos.x : 0.0f, pp ? pp->mPos.y : 0.0f,
                             pp ? pp->mPos.z : 0.0f, pp ? pp->mWatchPos.x : 0.0f, pp ? pp->mWatchPos.y : 0.0f, pp ? pp->mWatchPos.z : 0.0f, pp ? pp->mUpVec.x : 0.0f,
                             pp ? pp->mUpVec.y : 0.0f, pp ? pp->mUpVec.z : 0.0f, pp ? pp->mFovy : 0.0f);
            port_log_summary("goal: [%d]   view fin=%d [%.3f %.3f %.3f %.1f | %.3f %.3f %.3f %.1f | %.3f %.3f %.3f %.1f]  proj fin=%d [%.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.4f %.4f %.4f %.4f | %.3f %.3f %.3f %.3f]",
                             s.mLogFrames, viewFin ? 1 : 0, vp[0], vp[1], vp[2], vp[3], vp[4], vp[5], vp[6], vp[7], vp[8], vp[9], vp[10], vp[11], projFin ? 1 : 0, pp4[0],
                             pp4[1], pp4[2], pp4[3], pp4[4], pp4[5], pp4[6], pp4[7], pp4[8], pp4[9], pp4[10], pp4[11], pp4[12], pp4[13], pp4[14], pp4[15]);
            port_log_summary("goal: [%d]   mario pos=%.1f %.1f %.1f fin=%d vel=%.2f %.2f %.2f fin=%d gravity=%.3f %.3f %.3f fin=%d | ball alive=%d pos=%.1f %.1f %.1f nerve=%s | demo=%d",
                             s.mLogFrames, mario ? mario->x : 0.0f, mario ? mario->y : 0.0f, mario ? mario->z : 0.0f, (mario && mpFin) ? 1 : 0,
                             mvel ? mvel->x : 0.0f, mvel ? mvel->y : 0.0f, mvel ? mvel->z : 0.0f, (mvel && mvFin) ? 1 : 0,
                             mgrav ? mgrav->x : 0.0f, mgrav ? mgrav->y : 0.0f, mgrav ? mgrav->z : 0.0f, (mgrav && mgFin) ? 1 : 0,
                             alive ? 1 : 0, s.mBall ? s.mBall->mPosition.x : 0.0f, s.mBall ? s.mBall->mPosition.y : 0.0f,
                             s.mBall ? s.mBall->mPosition.z : 0.0f, nrv, MR::isDemoActive() ? 1 : 0);
            port_log_summary("goal: [%d]   renderer: last picture %u draw records, %u GX prims; %d of the last %d frames had 0 draw records%s", s.mLogFrames, draws, prims,
                             s.mZeroDrawFrames, s.mFramesSeen, port_gx_last_picture_draws ? "" : " (no renderer counter linked)");
            s.mZeroDrawFrames = 0;
            s.mFramesSeen = 0;
        }
        s.mLogFrames++;
    }
}  // namespace BallGoalDbg
#endif
