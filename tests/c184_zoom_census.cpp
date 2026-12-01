// The actual zoom-cull and release code. A released stamp is not necessarily an appearance.
#include <cassert>
#include <cstdio>
using u32 = unsigned;
using f32 = float;
struct TVec3f { float x = 0, y = 0, z = 0; };
struct J3DModel { u32 mPortCullPicture = 0; };
struct ModelManager { J3DModel* mModel; };
struct LiveActor { ModelManager* mModelManager; int mLogicFreeJoints = 0; bool dead = false, hidden = false, clipped = false; void* mCollisionParts = nullptr; };
struct ClippingActorInfo { LiveActor* mActor; TVec3f* _4; float _8 = 100; bool mPortZoomCulled = false; };
struct Judge { bool outside = false; bool isJudgedToClipPictureFrustum(const TVec3f&, float) const { return outside; } };
struct ZoomCullTurn { Judge* judge; u32 next; bool zoomed, cull; };
static float playerDist = 5000.0f;
static TVec3f camPosStub{5000.0f, 0.0f, 0.0f};
namespace MR {
bool isDead(const LiveActor* a) { return a->dead; }
bool isHiddenModel(const LiveActor* a) { return a->hidden; }
bool isClipped(const LiveActor* a) { return a->clipped; }
float calcDistanceToPlayer(const TVec3f&) { return playerDist; }
TVec3f getCamPos() { return camPosStub; }
}
static bool logging = true;
namespace port { namespace popin { enum { kZoomCull }; bool LogOn() { return logging; } } }
static int appears, disappears, sZoomKept, sZoomCulled;
static u32 J3DPortPicture() { return 41; }
static void port_popin_event(int, int appear, const LiveActor*, const TVec3f*, float) { (appear ? appears : disappears)++; }
#include "zoom-census.inc"
int main() {
    for (int zoom = 0; zoom < 2; ++zoom) for (int mask = 0; mask < 32; ++mask) {
        const bool clipped = mask & 1, hidden = mask & 2, dead = mask & 4, missing = mask & 8;
        logging = !(mask & 16);
        J3DModel m{42}; ModelManager mm{&m}; LiveActor actor{missing ? nullptr : &mm, 0, dead, hidden};
        TVec3f center; ClippingActorInfo info{&actor, &center, 100, true};
        Judge judge; ZoomCullTurn turn{&judge,42,bool(zoom),true};
        appears = disappears = 0;
        ZoomCullJudge(&info, clipped, turn);
        assert(!info.mPortZoomCulled && m.mPortCullPicture == (missing ? 42u : 0u));
        assert(appears == int(logging && !clipped && !hidden && !dead && !missing));
        judge.outside = true;
        ZoomCullJudge(&info, clipped, turn);
        const bool stamped = zoom && !clipped && !missing;
        assert(info.mPortZoomCulled == stamped);
        assert(disappears == int(logging && stamped && !hidden && !dead));
    }
    J3DModel m{42}; ModelManager mm{&m}; LiveActor clippedActor{&mm,0,false,false,true};
    TVec3f c; ClippingActorInfo info{&clippedActor,&c,100,true};
    logging = true; appears = 0;
    ZoomUncull(&info);
    assert(!info.mPortZoomCulled && !m.mPortCullPicture && !appears);
    // 3.0.3 (#49): a solid planet/interior actor OR large visual interior layer (r >= 400) whose clipping sphere
    // Mario OR the camera is inside/near (<= r + 600) must NEVER be zoom-culled, while distant actors still cull.
    {
        int dummyCol = 1;
        J3DModel sm{0}; ModelManager smm{&sm};
        LiveActor solidActor{&smm, 0, false, false, false, &dummyCol};
        TVec3f sc{0.0f, 0.0f, 0.0f}; ClippingActorInfo sinfo{&solidActor, &sc, 1000.0f, false};
        Judge judge{true}; ZoomCullTurn turn{&judge, 42, true, true};
        camPosStub = {5000.0f, 0.0f, 0.0f};
        playerDist = 1500.0f;  // Mario inside 1000 + 600 -> protected!
        ZoomCullJudge(&sinfo, false, turn);
        assert(!sinfo.mPortZoomCulled && sm.mPortCullPicture == 0u);
        playerDist = 2500.0f;  // Mario far, camera far -> zoom-culled normally!
        ZoomCullJudge(&sinfo, false, turn);
        assert(sinfo.mPortZoomCulled && sm.mPortCullPicture == 42u);

        // Visual-only interior layer (mCollisionParts == nullptr, r = 800) near camera (FreeCam): protected!
        J3DModel vm{0}; ModelManager vmm{&vm};
        LiveActor visInterior{&vmm, 0, false, false, false, nullptr};
        ClippingActorInfo vinfo{&visInterior, &sc, 800.0f, false};
        playerDist = 3000.0f;
        camPosStub = {1200.0f, 0.0f, 0.0f};  // camera within 800 + 600 -> protected!
        ZoomCullJudge(&vinfo, false, turn);
        assert(!vinfo.mPortZoomCulled && vm.mPortCullPicture == 0u);
        camPosStub = {5000.0f, 0.0f, 0.0f};  // both far -> zoom-culled normally!
        ZoomCullJudge(&vinfo, false, turn);
        assert(vinfo.mPortZoomCulled && vm.mPortCullPicture == 42u);
    }
    std::puts("C184 zoom census: 64 combinations + release outside judging + near-solid interior guard; PASS");
}
