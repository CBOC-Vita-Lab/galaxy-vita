// prewarm312 (GXV_PREWARM312, read by the renderer: vgx_dlcache.cpp; platform/include/port/prewarm312.h; the walk runs only while it says so): the game's half of "build the display-list
// cache entries of this stage's models before they are first drawn". The renderer decodes a shape's geometry list at its first draw and makes its static buffer at the second
// (R18: 78 lists, 89391 vertices in the stage's first picture; TwinFallLakePlanet's 15 lists, 27012 vertices the first time it comes into view, 24-48 s into play). What can be
// drawn is in the J3DModelData of every resource archive the stage has loaded, and a shape's geometry is decoded from exactly two things the model data holds: the shape's
// vertex description list (J3DShape::getVcdVatCmd: the descriptor, the vertex format and every array's address and stride, the very list J3DShape::drawFast calls before the
// geometry) and the geometry lists themselves (J3DShapeDraw).
//
// The walk. The one PortStageEnum.cpp / PortTexEnum.cpp make (every ResourceHolder the ResourceHolderManager holds, in the order they were added; every model of the holder), here
// every shape of the model. Per frame, inside ONE warm-up scope (PORT_GX_MARK_WARM_BEGIN / _END: the renderer puts its registers back at the end):
//     GXCallDisplayList(shape->getVcdVatCmd(), J3DShape::kVcdVatDLSize)          the registers are now what they are at the shape's draw
//     PORT_GX_MARK_PREWARM312_ADDR_HI / _ADDR_LO / _SIZE_HI / _SIZE_LO_GO        once per matrix group: names the group's geometry list (the address GXCallDisplayList would send)
// and the renderer builds the list's cache entry under those registers without drawing it. Nothing else is written: no material, no matrix, no draw.
// What is put back afterwards: the GX library's state (GXData, which a display-list call flushes) and the draw counter, as PortStageEnum's scopes do. J3DShape::sOldVcdVatCmd is
// not touched (the list is called directly), and the port's shadows of what the stream holds (GXV_ARRAYSKIP, GXV_GX_DEDUP) are forgotten by every marker and list call as always.
//
// What this does NOT cover (the renderer's line counts what play still builds: "display lists first built in play"): a model drawn with vertex arrays of its own (J3DShape::
// loadVtxArray takes position / normal / colour from the model instance: when they are not the model data's arrays the draw's key differs, the prewarmed entry is never used and
// the draw builds its own, as before), geometry made by code (fur layers, DisplayListMaker), particles, layouts, models made from archives that load after the walk (walked at
// the next closed screen), and lists the cache does not keep at all (tiny lists, lists rewritten every picture).
//
// When. Only in frames whose screen is closed (port_screen_quiet() == 2), once a frame (the particle manager's first draw group), at most GXV_PREWARM312_FRAME_KIB (256) KiB of
// geometry lists a frame: the renderer's cost goes with the bytes (about 0.27 ms a KiB at 500 MHz), and the opening wipe waits for the walk (port_prewarm312_pending,
// vgx_backend_gl.cpp port_wipe_open_hold) at most GXV_PREWARM312_HOLD_MS. Never in play.
#ifdef TARGET_PC
#include "Game/System/ResourceHolder.hpp"
#include "Game/System/ResourceHolderManager.hpp"
#include "Game/Util/SingletonHolder.hpp"
#include <JSystem/J3DGraphAnimator/J3DModelData.hpp>
#include <JSystem/J3DGraphBase/J3DShape.hpp>
#include <JSystem/J3DGraphBase/J3DShapeDraw.hpp>
#include <revolution.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PORT_PREWARM312_NO_MANIFEST 1
#include "port/prewarm312.h"

extern "C" int port_prewarm312_mode(void) __attribute__((weak));
extern "C" void port_prewarm312_walk(uint32_t key, unsigned shapes, unsigned lists, unsigned scopes, int done) __attribute__((weak));
extern "C" int port_screen_quiet(void) __attribute__((weak));
extern "C" uint32_t port_scene_key(void) __attribute__((weak));
extern "C" uint32_t port_scene_loading_key(void) __attribute__((weak));
extern "C" uint32_t port_scene_serial(void) __attribute__((weak));
extern "C" uint64_t port_gx_recording_frame(void) __attribute__((weak));
extern "C" void port_gx_marker(unsigned int kind);
extern "C" u32 __PortGXDrawSerial;

namespace {
enum { kWarmBegin = 14, kWarmEnd = 15 };
struct PortDlWalk {
    int mode = -1;
    port::prewarm312::WalkBudget budget;
    uint32_t closedKiB = 256, playKiB = 0;  // GXV_PREWARM312_FRAME_KIB, GXV_PREWARM312_PLAY_KIB
    uint32_t key = 0, serial = 0;
    u32 holderCount = 0;      // the manager's size when the walk last began (it grows while a stage loads)
    u32 hi = 0, mi = 0, si = 0;
    bool done = false, started = false;
    uint64_t frame = ~0ull;
    unsigned shapes = 0, lists = 0, scopes = 0;
    unsigned asked = 0;       // polls of port_prewarm312_pending before the walk's first slice of this scene (a scene that never draws its particles is not waited for)
};
PortDlWalk sDw;

bool Enabled() {
    if (sDw.mode < 0) {
        sDw.mode = (port_prewarm312_mode && port_prewarm312_walk) ? port_prewarm312_mode() : 0;
        const char* f = getenv("GXV_PREWARM312_FRAME_KIB");
        const int kib = f != NULL ? atoi(f) : 256;
        sDw.closedKiB = static_cast< uint32_t >(kib < 16 ? 16 : kib > 8192 ? 8192 : kib);
        const char* p = getenv("GXV_PREWARM312_PLAY_KIB");
        const int pk = p != NULL ? atoi(p) : 0;
        sDw.playKiB = static_cast< uint32_t >(pk < 0 ? 0 : pk > 64 ? 64 : pk);
    }
    return sDw.mode > 0;
}
void Restart(uint32_t key, uint32_t serial) {
    const int mode = sDw.mode;
    const uint32_t closedKiB = sDw.closedKiB, playKiB = sDw.playKiB;
    sDw = PortDlWalk();
    sDw.mode = mode;
    sDw.closedKiB = closedKiB;
    sDw.playKiB = playKiB;
    sDw.key = key;
    sDw.serial = serial;
}
// The next shape with a vertex description list, or NULL (the walk is over, or `steps` cursor steps were taken).
J3DShape* NextShape(ResourceHolderManager* mgr, u32 steps) {
    for (u32 s = 0; s < steps; ++s) {
        if (sDw.hi >= mgr->portHolderCount()) {
            sDw.done = true;
            return NULL;
        }
        ResourceHolder* rh = mgr->portHolderAt(sDw.hi);
        ResTable* t = rh != NULL ? rh->mModelResTable : NULL;
        if (t == NULL || sDw.mi >= t->mCount) {
            ++sDw.hi;
            sDw.mi = 0;
            sDw.si = 0;
            continue;
        }
        J3DModelData* md = static_cast< J3DModelData* >(t->getRes(sDw.mi));
        if (md == NULL || sDw.si >= md->getShapeNum()) {
            ++sDw.mi;
            sDw.si = 0;
            continue;
        }
        J3DShape* shape = md->getShapeNodePointer(static_cast< u16 >(sDw.si++));
        if (shape == NULL || shape->getVcdVatCmd() == NULL)
            continue;
        return shape;
    }
    return NULL;
}
// The bytes of the shape's geometry lists (what the frame's share is counted in).
u32 ShapeBytes(J3DShape* shape) {
    u32 n = 0;
    for (u32 g = 0; g < shape->getMtxGroupNum(); ++g) {
        J3DShapeDraw* d = shape->getShapeDraw(static_cast< u16 >(g));
        if (d != NULL && d->getDisplayList() != NULL)
            n += d->getDisplayListSize();
    }
    return n;
}
}  // namespace

// One frame's share of the walk. `early`: asked by the scene-start hold (port_prewarm312_early below), before the scene has drawn anything.
// GXV_PREWARM312_PLAY_KIB=<n> (default 0 = never in play; at most 64): what a walk that the closed screen did not finish (the hold's cap, an archive that loaded after it) may
// still name with the screen open, n KiB of lists a frame, one list at least: about 0.27 ms of the renderer's thread a KiB, in pictures that have the room or not (there is
// no test for room: that is why it is off). The order is the load order (the start zone's objects first), not Mario's distance to anything.
static void Slice(bool early) {
    if (!Enabled())
        return;
    const bool closed = early || (port_screen_quiet && port_screen_quiet() == 2);
    if (!closed && (sDw.playKiB == 0 || !port_screen_quiet || port_screen_quiet() != 0))
        return;
    sDw.budget.maxKiB = closed ? sDw.closedKiB : sDw.playKiB;
    sDw.budget.maxLists = closed ? 512u : 4u;
    const uint32_t loading = port_scene_loading_key ? port_scene_loading_key() : 0;
    const uint32_t key = loading ? loading : (port_scene_key ? port_scene_key() : 0);
    if (key == 0)
        return;
    const uint64_t frame = port_gx_recording_frame ? port_gx_recording_frame() : 0;
    if (frame == sDw.frame)
        return;  // (once a frame)
    const uint32_t serial = port_scene_serial ? port_scene_serial() : 0;
    ResourceHolderManager* mgr = SingletonHolder< ResourceHolderManager >::get();
    if (mgr == NULL)
        return;
    if (key != sDw.key || serial != sDw.serial || (sDw.holderCount != 0 && mgr->portHolderCount() < sDw.holderCount))
        Restart(key, serial);
    sDw.frame = frame;
    sDw.started = true;
    if (sDw.done) {
        if (mgr->portHolderCount() <= sDw.holderCount)
            return;        // (nothing new)
        sDw.done = false;  // (an archive was added since: walk again from the first holder; the renderer leaves what it holds already alone)
        sDw.hi = sDw.mi = sDw.si = 0;
    }
    sDw.holderCount = mgr->portHolderCount();
    sDw.budget.NewFrame();
    static GXData sGx;
    bool open = false;
    u32 serial0 = 0;
    while (!sDw.done) {
        const u32 before = sDw.si, beforeM = sDw.mi, beforeH = sDw.hi;
        J3DShape* shape = NextShape(mgr, 4096);
        if (shape == NULL)
            break;  // (over, or a long run of models without shapes: the cursor stays for the next frame)
        const u32 bytes = ShapeBytes(shape);
        if (bytes == 0)
            continue;
        if (!sDw.budget.Allow(bytes)) {
            sDw.hi = beforeH;  // (this shape is the next frame's first)
            sDw.mi = beforeM;
            sDw.si = before;
            break;
        }
        if (!open) {
            // The GX library's state is put back after the scope, as PortStageEnum's scopes do (a display-list call flushes the library's dirty state into the stream, which the
            // renderer's scope end then discards).
            memcpy(&sGx, gx, sizeof sGx);
            serial0 = __PortGXDrawSerial;
            port_gx_marker(kWarmBegin);
            open = true;
            ++sDw.scopes;
        }
        GXCallDisplayList(shape->getVcdVatCmd(), J3DShape::kVcdVatDLSize);
        for (u32 g = 0; g < shape->getMtxGroupNum(); ++g) {
            J3DShapeDraw* d = shape->getShapeDraw(static_cast< u16 >(g));
            if (d == NULL || d->getDisplayList() == NULL || d->getDisplayListSize() == 0)
                continue;
            uint32_t w[4];
            port::prewarm312::Encode(static_cast< uint32_t >(reinterpret_cast< uintptr_t >(d->getDisplayList())), d->getDisplayListSize(), w);
            for (int i = 0; i < 4; ++i)
                port_gx_marker(w[i]);
            ++sDw.lists;
        }
        ++sDw.shapes;
        sDw.budget.Spend(bytes);
    }
    if (open) {
        port_gx_marker(kWarmEnd);
        memcpy(gx, &sGx, sizeof sGx);
        __PortGXDrawSerial = serial0;
    }
    if (port_prewarm312_walk)
        port_prewarm312_walk(sDw.key, sDw.shapes, sDw.lists, sDw.scopes, sDw.done ? 1 : 0);
}

// (JPAEmitterManager::draw -> PortPrewarmGroup) a slice of the walk, behind a closed screen only.
void PortDlEnumSlice() {
    Slice(false);
}

// GXV_PREWARM312_EARLY=1 (default 0: never run on a console yet): the scene-start hold (vgx_backend_gl.cpp StageWarmHold, polled by GameSystemSceneController::
// isReadyToStartScene once the stage's load is over and before its scene starts: the loading screen is still up and NO game turn of the stage has run) asks for a slice a
// frame and holds while this answers 1. The whole walk is then over before the stage's first turn: nothing of it shows in the stage's own timing. The slice is written from
// the update half of the frame, where the game writes no GX of its own: the scope's begin and end keep the renderer's registers, and the library's state is put back, as in
// the draw half; that the stream takes a scope there is what the console run of this sub-switch has to show.
extern "C" unsigned port_prewarm312_early(void) {
    static const int on = [] { const char* e = getenv("GXV_PREWARM312_EARLY"); return e != NULL && atoi(e) != 0 ? 1 : 0; }();
    if (!on || !Enabled())
        return 0;
    Slice(true);
    return (sDw.started && !sDw.done) ? 1u : 0u;
}

// (vgx_backend_gl.cpp port_wipe_open_hold, game thread) 1 while this scene's walk has lists left to name. A scene whose walk has not begun is waited for during its first
// 30 polls only (a scene that never reaches the particle manager's draw behind the fade must not hold the wipe to the cap).
extern "C" unsigned port_prewarm312_pending(void) {
    if (!Enabled())
        return 0;
    const uint32_t loading = port_scene_loading_key ? port_scene_loading_key() : 0;
    const uint32_t key = loading ? loading : (port_scene_key ? port_scene_key() : 0);
    const uint32_t serial = port_scene_serial ? port_scene_serial() : 0;
    if (key == 0)
        return 0;
    if (key != sDw.key || serial != sDw.serial)
        Restart(key, serial);
    if (sDw.done)
        return 0;
    if (!sDw.started)
        return ++sDw.asked <= 30 ? 1u : 0u;
    return 1;
}
#endif
