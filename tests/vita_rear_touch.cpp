// Rear touch aiming (vita/runtime/input.cpp), on the host with the Vita SDK's headers and stub system calls.
// Build: tools/test_vita_rear_touch.sh
#ifdef NDEBUG
#error "needs assert()"
#endif
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include <psp2/ctrl.h>
#include <psp2/motion.h>
#include <psp2/touch.h>

#include "../vita/runtime/input.h"

// ---- the system, as the input code sees it
static SceCtrlData gCtrl;
static SceTouchData gFront, gRear;
static int gRearAim = 1, gZoomMenu = 0, gMenus = 0, gToggles = 0, gDragMode = 0, gTapJump = 1;
static int gRearMinAaX = 0, gRearMaxAaX = 0, gRearMinAaY = 0, gRearMaxAaY = 0;
extern "C" {
int sceCtrlSetSamplingMode(SceCtrlPadInputMode) { return 0; }
int sceCtrlPeekBufferPositive(int, SceCtrlData* d, int) { *d = gCtrl; return 1; }
int sceCtrlPeekBufferPositive2(int, SceCtrlData* d, int) { *d = gCtrl; return 1; }
int sceCtrlGetControllerPortInfo(SceCtrlPortInfo* info) { *info = {}; info->port[0] = SCE_CTRL_TYPE_PHY; return 0; }
int sceMotionStartSampling(void) { return -1; }
int sceMotionStopSampling(void) { return 0; }
int sceMotionGetState(SceMotionState*) { return -1; }
int sceMotionGetSensorState(SceMotionSensorState*, int) { return -1; }
int sceTouchGetPanelInfo(SceUInt32 port, SceTouchPanelInfo* p) {
    std::memset(p, 0, sizeof(*p));
    p->minDispX = 0; p->minDispY = 0;
    p->maxDispX = 1919; p->maxDispY = port == SCE_TOUCH_PORT_FRONT ? 1087 : 889;
    if (port == SCE_TOUCH_PORT_BACK && gRearMaxAaX > gRearMinAaX && gRearMaxAaY > gRearMinAaY) {
        p->minAaX = gRearMinAaX; p->maxAaX = gRearMaxAaX;
        p->minAaY = gRearMinAaY; p->maxAaY = gRearMaxAaY;
    }
    return 0;
}
int sceTouchSetSamplingState(SceUInt32, SceTouchSamplingState) { return 0; }
int sceTouchPeek(SceUInt32 port, SceTouchData* d, SceUInt32) { *d = port == SCE_TOUCH_PORT_FRONT ? gFront : gRear; return 1; }
int port_input_tilt_active(void) { return 0; }
int port_pointer_on_menus(void) { return gMenus; }
int port_zoom_menu_active(void) { return gZoomMenu; }
int port_zoom_adjust(int) { return 15; }
int port_rear_aim_enabled(void) { return gRearAim; }
int port_rear_aim_toggle(void) { ++gToggles; gRearAim = !gRearAim; return gRearAim; }
int port_stick_pointer_enabled(void) { return 0; }
int port_stick_pointer_toggle(void) { return 0; }
int port_star_bit_reach_next(void) { return 1; }
int port_tap_jump_enabled(void) { return gTapJump; }
int port_settings_hint_visible(void) { return 1; }
void port_settings_open_request(void) { ++gToggles; }
int port_pointer_drag_mode(void) { return gDragMode; }
}

struct Contact { int id; float x, y; };
static PortPadState poll(std::vector<Contact> rear, std::vector<Contact> front = {}, unsigned buttons = 0) {
    gCtrl = {};
    gCtrl.buttons = buttons;
    gCtrl.lx = gCtrl.ly = gCtrl.rx = gCtrl.ry = 128;
    gRear = {}; gFront = {};
    gRear.reportNum = static_cast<SceUInt8>(rear.size());
    for (size_t i = 0; i < rear.size(); i++) { gRear.report[i].id = rear[i].id; gRear.report[i].x = rear[i].x; gRear.report[i].y = rear[i].y; }
    gFront.reportNum = static_cast<SceUInt8>(front.size());
    for (size_t i = 0; i < front.size(); i++) { gFront.report[i].id = front[i].id; gFront.report[i].x = front[i].x; gFront.report[i].y = front[i].y; }
    PortPadState pad{};
    port_vita_input_poll(1.0f / 60.0f, &pad);
    return pad;
}

static unsigned rngState = 12345;
static float noise(float amp) { rngState = rngState * 1664525u + 1013904223u; return ((rngState >> 8) / float(1u << 24) - 0.5f) * 2 * amp; }

int main() {
    assert(port_vita_input_init());

    // 1. Two fingers resting on the back (holding the console), reported in changing order, with the pad's noise:
    //    the pointer never appears and never moves.
    for (int t = 0; t < 600; t++) {
        Contact a{3, 300 + noise(6), 450 + noise(6)}, b{7, 1650 + noise(6), 500 + noise(6)};
        PortPadState pad = t % 2 ? poll({a, b}) : poll({b, a});
        assert(!pad.pointerValid);
    }

    // 2. A third finger slides to the right: it takes the pointer, which moves right smoothly; the resting fingers
    //    (still reported, in changing order) do not pull it about.
    float lastX = -2, lastY = 0;
    int moved = 0;
    for (int t = 0; t < 120; t++) {
        Contact a{3, 300 + noise(6), 450 + noise(6)}, b{7, 1650 + noise(6), 500 + noise(6)};
        Contact c{9, 900 + t * 4.0f + noise(1.0f), 400 + noise(1.0f)};
        PortPadState pad = t % 3 == 0 ? poll({a, c, b}) : t % 3 == 1 ? poll({c, b, a}) : poll({b, a, c});
        if (!pad.pointerValid) { assert(t < 12); continue; }
        assert(pad.pointerX >= lastX - 1e-6f);                   // never backwards
        if (lastX > -2) assert(pad.pointerX - lastX < 0.03f);    // never a jump
        if (lastX > -2) assert(std::fabs(pad.pointerY - lastY) < 0.01f);
        if (lastX > -2 && pad.pointerX > lastX) ++moved;
        lastX = pad.pointerX; lastY = pad.pointerY;
        assert((pad.buttons & 0x0C00) == 0);  // no A, no B from the rear
    }
    assert(moved > 90 && lastX > 0.4f && lastX < 0.95f);

    // 2b. A slow, careful slide (0.6 panel units a poll, under the pad's noise step) still moves the pointer, steadily, once a
    //     deliberate slide has taken it (crash33: a slow movement alone no longer takes the pointer, see step 10).
    {
        for (int t = 0; t < 200; t++) poll({{3, 300, 450}});  // (the pointer of step 2 goes away: the slide starts in the middle)
        float x0 = -2, xs = 0;
        for (int t = 0; t < 400; t++) {
            PortPadState pad = poll({{3, 300, 450}, {9, 900 + (t < 12 ? t * 6.0f : 72.0f + (t - 12) * 0.6f), 400}});
            if (!pad.pointerValid) continue;
            if (t < 40) continue;  // (the quick slide and its smoothing)
            if (x0 < -1) x0 = pad.pointerX;
            assert(pad.pointerX >= xs - 1e-6f || xs == 0);
            xs = pad.pointerX;
        }
        // (360 polls x 0.6 units = 216 units: 0.39 of the pointer's range at 2 / 1100 a unit)
        assert(x0 > -1 && xs - x0 > 0.25f);
        poll({});
        lastX = poll({}).pointerX;
        lastY = poll({}).pointerY;
    }

    // 3. The sliding finger lifts and lands again elsewhere: the pointer stays where it was (no jump to the finger).
    const float keptX = lastX, keptY = lastY;
    for (int t = 0; t < 10; t++) {
        PortPadState pad = poll({{3, 300, 450}, {11, 200, 800}});
        assert(std::fabs(pad.pointerX - keptX) < 1e-6f && std::fabs(pad.pointerY - keptY) < 1e-6f);
    }

    // 4. A finger on the front screen wins: the pointer goes where it touches, the rear slide is ignored.
    for (int t = 0; t < 10; t++) {
        PortPadState pad = poll({{3, 300, 450}, {12, 900 + t * 30.0f, 400}}, {{1, 960, 544}});
        assert(std::fabs(pad.pointerX) < 0.01f && std::fabs(pad.pointerY) < 0.01f);
    }
    poll({});

    // 5. Option off: a sliding rear finger does nothing.
    gRearAim = 0;
    const float offX = poll({}).pointerX;
    for (int t = 0; t < 200; t++) {
        PortPadState pad = poll({{14, 200 + t * 6.0f, 400}});
        assert(pad.pointerX == offX);
    }

    // 6. Triangle in the pause menu requests native Settings once per press, and the game does not see Triangle there.
    gZoomMenu = 1;
    poll({});
    PortPadState pad = poll({}, {}, SCE_CTRL_TRIANGLE);
    assert(gToggles == 1 && (pad.buttons & 0x4000) == 0);
    for (int t = 0; t < 30; t++) poll({}, {}, SCE_CTRL_TRIANGLE);
    assert(gToggles == 1);
    poll({});
    poll({}, {}, SCE_CTRL_TRIANGLE);
    assert(gToggles == 2);
    gZoomMenu = 0;
    pad = poll({}, {}, SCE_CTRL_TRIANGLE);
    assert(gToggles == 2 && (pad.buttons & 0x4000));  // in play Triangle is C again

    // 7. On a 2D menu the rear pad does not move the pointer.
    gRearAim = 1;
    gMenus = 1;
    poll({});
    pad = poll({});
    const float menuX = pad.pointerX;
    for (int t = 0; t < 100; t++) pad = poll({{15, 200 + t * 8.0f, 400}});
    assert(std::fabs(pad.pointerX - menuX) < 1e-6f);

    // 8. The Settings menu closes (its input reset) while two fingers rest on the back: a finger that then slides takes the
    //    pointer; the resting fingers do not have to lift first, and they still do not take it.
    gMenus = 0;
    poll({});
    port_vita_input_settings_rearm();
    for (int t = 0; t < 30; t++) assert(!poll({{3, 300, 450}, {7, 1650, 500}}).pointerValid);
    bool took = false;
    for (int t = 0; t < 30 && !took; t++) took = poll({{3, 300, 450}, {7, 1650, 500}, {16, 900 + t * 8.0f, 400}}).pointerValid;
    assert(took);
    port_vita_input_settings_rearm();
    for (int t = 0; t < 120; t++) assert(!poll({{3, 300 + t * 2.0f, 450}, {7, 1650, 500}}).pointerValid);  // (already down at the reset)

    // 9. A quick slide right after the finger lands moves the pointer by all of it, the part before it took the pointer too.
    for (int t = 0; t < 200; t++) poll({});
    float x9 = 0;
    for (int t = 0; t <= 50; t++) x9 = poll({{17, 600 + t * 8.0f, 400}}).pointerX;
    for (int t = 0; t < 20; t++) x9 = poll({{17, 1000, 400}}).pointerX;
    assert(std::fabs(x9 - 400 * 2.0f / 1100) < 0.01f);

    // 10. (crash33) A resting finger in the middle that creeps (15 units a second) never takes the pointer, however far it gets.
    for (int t = 0; t < 200; t++) poll({});
    for (int t = 0; t < 2400; t++) assert(!poll({{18, 600 + t * 0.25f, 400}}).pointerValid);

    // 11. (crash33) Holding the console: fingers in the side bands that wobble and slide (a grip that shifts) never take it, and
    //     two fingers sliding together in the middle do not either.
    for (int t = 0; t < 600; t++)
        assert(!poll({{21, 250 + 60 * std::sin(t * 0.2f), 300 + t * 0.3f}, {22, 1700 + 80 * std::sin(t * 0.15f), 600 - t * 0.3f}}).pointerValid);
    poll({});
    for (int t = 0; t < 100; t++) assert(!poll({{23, 700 + t * 8.0f, 350}, {24, 800 + t * 8.0f, 550}}).pointerValid);

    // 12. (crash33) A finger that aimed and then rests lets the pointer go after 1.5 s: its wobble moves nothing, and the pointer
    //     leaves the screen 3 s after its last movement although the finger is still down.
    poll({});
    for (int t = 0; t < 30; t++) pad = poll({{25, 800 + t * 8.0f, 400}});
    assert(pad.pointerValid);
    for (int t = 0; t < 100; t++) pad = poll({{25, 1032, 400}});
    const float restX = pad.pointerX, restY = pad.pointerY;
    for (int t = 0; t < 300; t++) {
        pad = poll({{25, 1032 + 15 * std::sin(t * 0.1f), 400 + 10 * std::sin(t * 0.07f)}});
        assert(pad.pointerX == restX && pad.pointerY == restY);
    }
    assert(!pad.pointerValid);

    // 13. (3.0.3 GitHub #47) Deliberate aiming on the outer left and outer right sides of the rear pad works cleanly,
    //     even while a resting finger holds the opposite side.
    {
        for (int t = 0; t < 200; t++) poll({});
        // Settle a resting finger on the right side, then slide deliberately on the outer left side (x = 80..420).
        for (int t = 0; t < 40; t++) poll({{30, 1740 + noise(4), 480}});
        float maxX = -2.0f;
        for (int t = 0; t < 35; t++) {
            pad = poll({{30, 1740 + noise(4), 480}, {31, 80 + t * 10.0f, 440}});
            if (pad.pointerValid && pad.pointerX > maxX) maxX = pad.pointerX;
        }
        assert(maxX > 0.35f);

        // Now slide deliberately on the outer right side (x = 1840..1500) with a resting finger on the left side.
        for (int t = 0; t < 200; t++) poll({});
        for (int t = 0; t < 40; t++) poll({{32, 180 + noise(4), 480}});
        float minX = 2.0f;
        for (int t = 0; t < 35; t++) {
            pad = poll({{32, 180 + noise(4), 480}, {33, 1840 - t * 10.0f, 440}});
            if (pad.pointerValid && pad.pointerX < minX) minX = pad.pointerX;
        }
        assert(minX < -0.35f);
    }

    // 14. (3.0.3 GitHub #47) Front touch in Sling Pod / Pull Star / Bubble drag mode (port_pointer_drag_mode() == 1)
    //     waits 1 poll (preventing stale rear-touch hover false-latch), then latches held A immediately across a
    //     full-screen drag (and when dragging from empty space onto a target), releasing cleanly with zero tap pulse.
    {
        for (int t = 0; t < 30; t++) poll({});
        // Quick drag in normal play (gDragMode == 0): sweeps Star Bits, ZERO A press.
        gDragMode = 0;
        for (int t = 0; t < 10; t++) {
            pad = poll({}, {{1, 960 + t * 40.0f, 544}});
            assert((pad.buttons & 0x0800) == 0);
        }
        for (int t = 0; t < 15; t++) assert((poll({}).buttons & 0x0800) == 0);

        // Stale rear-touch hover (gDragMode == 1 on frame 0, clears to 0 on frame 1 when touching empty space):
        // must NOT false-latch A!
        gDragMode = 1;
        pad = poll({}, {{10, 400, 300}});
        assert((pad.buttons & 0x0800) == 0);
        gDragMode = 0;
        for (int t = 0; t < 8; t++) {
            pad = poll({}, {{10, 400 + t * 40.0f, 300}});
            assert((pad.buttons & 0x0800) == 0);
        }
        for (int t = 0; t < 10; t++) assert((poll({}).buttons & 0x0800) == 0);

        // Touch Sling Pod (frame 0 lands on pod, frame 1 game enters BlueStarReady -> gDragMode = 1),
        // then drag across the entire screen for 40 frames: A stays held continuously, then releases immediately!
        gDragMode = 0;
        pad = poll({}, {{2, 960, 544}});
        gDragMode = 1;
        int heldDragFrames = 0;
        for (int t = 0; t < 40; t++) {
            pad = poll({}, {{2, 960 - t * 18.0f, 544 + t * 6.0f}});
            if (pad.buttons & 0x0800) ++heldDragFrames;
        }
        assert(heldDragFrames == 40);
        // Lift finger -> immediate release, NO extra tapA pulse!
        for (int t = 0; t < 10; t++) assert((poll({}).buttons & 0x0800) == 0);

        // Drag from empty space (> 0.20s, touchMoved == true) ONTO a Pull Star (gDragMode flips 0 -> 1):
        // latches held A on hover transition and keeps holding until finger lift!
        gDragMode = 0;
        for (int t = 0; t < 15; t++) {
            pad = poll({}, {{11, 400 + t * 25.0f, 544}});
            assert((pad.buttons & 0x0800) == 0);
        }
        gDragMode = 1;
        for (int t = 0; t < 15; t++) {
            pad = poll({}, {{11, 775 + t * 10.0f, 544}});
            assert((pad.buttons & 0x0800) != 0);
        }
        assert((poll({}).buttons & 0x0800) == 0);

        // Even with Tap to Jump OFF, touching a Sling Pod / Pull Star in dragHoldMode still works!
        gTapJump = 0;
        gDragMode = 1;
        poll({}, {{3, 960, 544}});          // frame 0
        pad = poll({}, {{3, 960, 544}});    // frame 1: confirmed on target -> latches!
        assert((pad.buttons & 0x0800) != 0);
        pad = poll({}, {{3, 600, 700}});
        assert((pad.buttons & 0x0800) != 0);
        assert((poll({}).buttons & 0x0800) == 0);
        gTapJump = 1;

        // Normal play (gDragMode == 0): hold still >= 0.20s then drag -> A stays held throughout the drag!
        gDragMode = 0;
        for (int t = 0; t < 15; t++) pad = poll({}, {{4, 960, 544}});
        assert((pad.buttons & 0x0800) != 0);
        for (int t = 0; t < 20; t++) {
            pad = poll({}, {{4, 960 + t * 25.0f, 544}});
            assert((pad.buttons & 0x0800) != 0);
        }
        assert((poll({}).buttons & 0x0800) == 0);
    }

    // 15. (3.0.3 GitHub #47) Vita 2000 Slim narrower active area (Aa) scales rear gain cleanly so the same
    //     fraction of rear pad travel produces the same cursor travel as Vita 1000.
    {
        gRearMinAaX = 260; gRearMaxAaX = 1660;  // 1400 active units wide
        gRearMinAaY = 140; gRearMaxAaY = 740;   // 600 active units tall
        assert(port_vita_input_init());
        for (int t = 0; t < 200; t++) poll({});
        float xSlim = 0;
        // Slide 292 units (~20.8% of 1400 active width, matching 400/1919 = 20.8% of Vita 1000)
        for (int t = 0; t <= 40; t++) xSlim = poll({{40, 800 + t * 7.3f, 440}}).pointerX;
        for (int t = 0; t < 20; t++) xSlim = poll({{40, 800 + 40 * 7.3f, 440}}).pointerX;
        assert(std::fabs(xSlim - 400 * 2.0f / 1100.0f) < 0.02f);
    }

    // 16. (3.0.4) Dome Galaxy Map (gDragMode == 2): touching a planet never presses A on touchdown,
    //     fires tapA cleanly on finger lift at the tapped position, and dragging > 0.08 spins the globe.
    {
        gRearMinAaX = gRearMaxAaX = gRearMinAaY = gRearMaxAaY = 0;
        assert(port_vita_input_init());
        for (int t = 0; t < 30; t++) poll({});
        gDragMode = 2;
        gTapJump = 1;
        // Touch down on Planet B (stationary 6 polls ~ 100 ms): A must stay 0 while finger rests < 0.20s!
        PortPadState pad{};
        for (int t = 0; t < 6; t++) {
            pad = poll({}, {{50, 1440, 544}});
            assert(std::fabs(pad.pointerX - 0.5f) < 0.02f);
            assert((pad.buttons & 0x0800) == 0);
        }
        // Lift finger -> tapA fires A at Planet B's coordinates!
        pad = poll({});
        assert((pad.buttons & 0x0800) != 0);
        assert(std::fabs(pad.pointerX - 0.5f) < 0.02f);
        for (int t = 0; t < 10; t++) poll({});
        // Swipe/drag across empty space (> 0.08) -> latches A to rotate the 3D globe!
        pad = poll({}, {{51, 960, 544}});
        assert((pad.buttons & 0x0800) == 0);
        pad = poll({}, {{51, 1200, 544}});
        assert((pad.buttons & 0x0800) != 0);
        assert((poll({}).buttons & 0x0800) == 0);
        gDragMode = 0;
    }

    std::puts("PASS: rear touch aiming + outer left/right + Vita 2000 Aa scaling + front touch Sling Pod/Pull Star/Dome Map");
    return 0;
}
