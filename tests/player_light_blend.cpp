// #56 "Mario is dark for some seconds after the first talk with Rosalina": the port's light path (the real ActorLightCtrl.cpp, LightAreaHolder.cpp with GXV_OC_LIGHTFIND, AreaObj.cpp)
// for a player who stands still while a stage switch ends a light area. argv[1]: GXV_OC_LIGHTFIND (0 the original walk, 1 the memo). Prints the light of every turn: the script
// compares the two runs. Here: the change starts in the very turn the switch goes, lasts the turns the game's data gives, moves every turn, and stands still while the model is hidden.
#include "Game/AreaObj/AreaForm.hpp"
#include "Game/AreaObj/LightArea.hpp"
#include "Game/AreaObj/LightAreaHolder.hpp"
#include "Game/LiveActor/ActorLightCtrl.hpp"
#include "Game/LiveActor/LiveActor.hpp"
#include "Game/Map/LightDirector.hpp"
#include "Game/Map/LightFunction.hpp"
#include "Game/Scene/SceneObjHolder.hpp"
#include "Game/System/DrawBuffer.hpp"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#undef vsnprintf
static int logged = 0;
static char lastLine[256];
extern "C" int port_on_frame_thread(void) { return 1; }
extern "C" int64_t port_host_time_ns(void) { return 0; }
extern "C" void port_log_summary(const char* fmt, ...) { va_list a; va_start(a, fmt); vsnprintf(lastLine, sizeof lastLine, fmt, a); va_end(a); if (!strncmp(lastLine, "player-light:", 13)) ++logged; }
extern "C" void port_logic_count(int, unsigned) {}
extern "C" int port_move_sys_flag = 0;
extern "C" void port_move_sys_begin(int) {}
extern "C" void port_move_sys_end(int) {}
extern "C" int port_logic_prof_flag = 0;
extern "C" void port_logic_prof_sys_begin(int) {}
extern "C" void port_logic_prof_sys_end(int) {}
extern "C" void port_logic_prof_count(int, unsigned) {}
extern "C" int port_hl_areacube_on(void) { return 1; }
extern "C" void port_hl_verify_area(int, int, int, const char*, const float*, const float*) {}
extern "C" f32 PSVECMag(const Vec* v) { return sqrtf(v->x * v->x + v->y * v->y + v->z * v->z); }
extern "C" f32 PSVECSquareMag(const Vec* v) { return v->x * v->x + v->y * v->y + v->z * v->z; }
extern "C" void PSVECSubtract(const Vec* a, const Vec* b, Vec* o) { *o = Vec{a->x - b->x, a->y - b->y, a->z - b->z}; }
extern "C" f32 PSVECSquareDistance(const Vec* a, const Vec* b) { const Vec d = {a->x - b->x, a->y - b->y, a->z - b->z}; return PSVECSquareMag(&d); }
extern "C" f32 PSVECDistance(const Vec* a, const Vec* b) { return sqrtf(PSVECSquareDistance(a, b)); }
extern "C" f32 PSVECDotProduct(const Vec* a, const Vec* b) { return a->x * b->x + a->y * b->y + a->z * b->z; }
NameObj::NameObj(const char*) {}
NameObj::~NameObj() {}
void NameObj::calcViewAndEntry() {}
void NameObj::initAfterPlacement() {}
void NameObj::calcAnim() {}
void NameObj::draw() const {}

static LightAreaHolder* holder;
static AreaLightInfo lights[2];  // 0: the stage's light; 1: the light of the demo's area
alignas(16) static unsigned char actorMem[sizeof(LiveActor)], directorMem[sizeof(LightDirector)], sceneMem[4096];
static LiveActor* actor = reinterpret_cast<LiveActor*>(actorMem);
static LightDirector* director = reinterpret_cast<LightDirector*>(directorMem);
SceneObjHolder* gHolder = reinterpret_cast<SceneObjHolder*>(sceneMem);
bool SceneObjHolder::isExist(int) const { return true; }
NameObj* SceneObjHolder::getObj(int) const { return director; }
namespace MR {
SceneObjHolder* getSceneObjHolder() { return gHolder; }
bool isExistSceneObj(int) { return true; }
bool isHiddenModel(const LiveActor* a) { return a->mFlag.mIsHiddenModel; }
void findActorLightInfo(const LiveActor*) {}
}  // namespace MR
void DrawBuffer::resetLightSort(const ActorLightCtrl*) {}
void LightFunction::registerLightAreaHolder(LightAreaHolder* h) { holder = h; }
bool LightFunction::tryFindNewAreaLightID(const TVec3f& p, ZoneLightID* id) { return holder->tryFindLightID(p, id); }
AreaLightInfo* LightFunction::getAreaLightInfo(const ZoneLightID& id) { return &lights[id.mLightID == 7 ? 1 : 0]; }
s32 LightFunction::getDefaultStepInterpolate() { return 30; }
void LightFunction::loadActorLightInfo(const ActorLightInfo*) {}
void LightFunction::blendActorLightInfo(ActorLightInfo* o, const ActorLightInfo& a, const ActorLightInfo& b, f32 r) { o->mColor.r = (u8)(a.mColor.r + (b.mColor.r - a.mColor.r) * r); }
ZoneLightID::ZoneLightID() { clear(); }
void ZoneLightID::clear() { _0 = -1; mLightID = -1; }
bool ZoneLightID::isTargetArea(const LightArea* a) const { return _0 == a->mPlacedZoneID && mLightID == a->mObjArg0; }
bool ZoneLightID::isOutOfArea() const { return mLightID < 0; }

int main(int argc, char** argv) {
    setenv("GXV_OC_LIGHTFIND", argc > 1 ? argv[1] : "1", 1);
    int bad = 0;
    for (int turns : {-1, 0, 30, 90, 180}) {  // LightData's Interpolate (-1: the default, 30)
        memset(actorMem, 0, sizeof actorMem);
        memset(directorMem, 0, sizeof directorMem);
        new LightAreaHolder(8, "LightArea");
        LightArea* area = new LightArea(AreaForm::Type_Sphere, "LightArea");
        AreaFormSphere* s = static_cast<AreaFormSphere*>(area->mForm);
        s->mTranslation.set(100.0f, 0.0f, 0.0f);
        s->mRadius = 1000.0f;
        s->mUp.set(0, 1, 0);
        area->mObjArg0 = 7;
        area->mPlacedZoneID = 0;
        holder->entry(area);
        lights[0].mInterpolate = turns;
        lights[1].mInterpolate = turns;
        lights[0].mPlayerLight.mColor.r = 200;
        lights[1].mPlayerLight.mColor.r = 40;  // (the dark one)
        ActorLightCtrl ctrl(actor);
        director->_1C = &ctrl;
        ctrl.init(0, true);
        ctrl.update(false);
        for (int i = 0; i < 400; ++i) ctrl.update(false);
        if (ctrl.getActorLight()->mColor.r != 40) ++bad;
        area->invalidate();  // (the stage switch: the player has not moved a bit)
        const int want = turns < 0 ? 30 : turns;
        int done = -1, last = 40;
        for (int i = 1; i <= 400 && done < 0; ++i) {
            if (i >= 10 && i < 15) {  // (five turns with the model hidden: the original's update does nothing then)
                actor->mFlag.mIsHiddenModel = true;
                ctrl.update(false);
                actor->mFlag.mIsHiddenModel = false;
                if (want > 10 && ctrl.getActorLight()->mColor.r != last) ++bad;
                std::printf("%d %d hidden %d\n", turns, i, ctrl.getActorLight()->mColor.r);
                continue;
            }
            ctrl.update(false);
            const int r = ctrl.getActorLight()->mColor.r;
            std::printf("%d %d %d\n", turns, i, r);
            if (r < last || (want >= 30 && i == 2 && r == 40 && want < 100)) ++bad;
            last = r;
            if (ctrl._1C == nullptr) done = i;
        }
        const int expect = want == 0 ? 1 : want + (want > 9 ? 5 : 0);
        std::printf("Interpolate %d: the light is the stage's after %d turns (expected %d)\n", turns, done, expect);
        if (done != expect || last != 200) ++bad;
    }
    std::printf("player-light lines: %d, the last one: %s\n", logged, lastLine);
    if (logged < 10) ++bad;
    std::printf(bad ? "FAIL (%d)\n" : "PASS\n", bad);
    return bad != 0;
}
