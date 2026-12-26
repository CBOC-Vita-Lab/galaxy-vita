// GXV_PLANT_PARK: the rule of Game/MapObj/PlantGroup.cpp (its text between the PORT_PLANTPARK markers) over the game's own list states
// (NameObjExecuteInfo::requestConnect / requestDisconnect, taken from NameObjExecuteHolder.cpp). Run by tools/test_plant_park.sh.
#include "port/plantfar.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
typedef uint8_t u8; typedef uint32_t u32; typedef int32_t s32;
struct NameObjExecuteInfo { void requestConnect(u8*); void requestDisconnect(u8*, bool); };
#include STATE_BLOCK
static NameObjExecuteInfo gInfo;
static int adds, removes;
struct PlantMember {
    u8 mPortPlantFar = 0, state = 3;  // 3: on the lists, 5: off, 4 / 6: asked for
    bool clipped = false, dead = false, list = true;
    int starts = 0, ends = 0;
    float scale = 1.0f;
    void startClipped() { clipped = true; ++starts; gInfo.requestDisconnect(&state, false); }
    void endClipped() { clipped = false; ++ends; gInfo.requestConnect(&state); }
};
static void connects(PlantMember& m) { if (m.state == 4) { m.state = 3; if (m.list) std::abort(); m.list = true; ++adds; } }
static void disconnects(PlantMember& m) { if (m.state == 6) { m.state = 5; if (!m.list) std::abort(); m.list = false; ++removes; } }
namespace MR { static bool isDead(const PlantMember* m) { return m->dead; } static bool isClipped(const PlantMember* m) { return m->clipped; } }
static u32 sParkedNow = 0;
#include PARK_BLOCK
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d turn %d: %s\n", __LINE__, turn, #c); return 1; } } while (0)
int main() {
    using namespace port::plantfar;
    const char* off = std::getenv("GXV_PLANT_PARK");
    const bool on = !(off && *off == '0');
    PlantMember m[7];
    PlantMember* list[7];
    for (int i = 0; i < 7; ++i) list[i] = &m[i];
    m[6].dead = true; m[6].state = 5; m[6].list = false;  // (one without ground under it: killed at the load)
    bool bedClipped = false, seen = true, over = false;
    int busy[7] = {};
    long parked = 0;
    unsigned rnd = 1;
    auto rand = [&] { rnd = rnd * 1103515245u + 12345u; return (rnd >> 16) & 0x7fff; };
    for (int turn = 0; turn < 400000; ++turn) {
        // the clipping, then the list requests (SceneFunction::executeMovementList's order)
        if (rand() % 300 == 0) {
            bedClipped = !bedClipped;
            for (auto& x : m) if (!x.dead) { if (bedClipped) x.startClipped(); else x.endClipped(); }
            if (!bedClipped) seen = false;
        }
        for (auto& x : m) connects(x);
        for (auto& x : m) disconnects(x);
        if (rand() % 120 == 0) over = !over;
        if (!bedClipped) {
            for (int i = 0; i < 7; ++i) {
                if (busy[i] > 0) --busy[i]; else if (rand() % 900 == 0) busy[i] = 60;  // (a shake)
                const float target = Target(over ? kOver : 0, i, 7);
                const float next = seen ? Step(m[i].scale, target) : target;
                m[i].scale = next;
                m[i].mPortPlantFar = over && next == target && busy[i] == 0 && !m[i].dead ? kDrop : 0;
            }
            seen = true;
            sParkedNow = 0;
            PortPlantPark(list, 7, over);
            parked += sParkedNow;
        }
        for (auto& x : m) disconnects(x);
        // what the next picture finds
        for (int i = 0; i < 7; ++i) {
            const PlantMember& x = m[i];
            if (x.dead) { CHECK(!x.list && x.starts == 0 && x.ends == 0); continue; }
            if (bedClipped) { CHECK(!x.list); continue; }
            const bool drop = (x.mPortPlantFar & kDrop) != 0;
            CHECK(x.list || drop || x.scale < 0.1f);     // a flower that should show is never missing
            if (on) CHECK(!(x.list && drop));            // a dropped one is never carried
            else CHECK(x.list);                          // 0: as before
        }
    }
    int turn = 0;
    CHECK(on ? parked > 1000 : parked == 0);
    std::printf("plant_park (GXV_PLANT_PARK=%d): ok, %ld flower turns off the lists, %d list adds, %d removes\n", on ? 1 : 0, parked, adds, removes);
    return 0;
}
