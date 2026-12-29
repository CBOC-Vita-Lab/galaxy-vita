// GXV_PAD_GRACE_MS (issue 36): the real vita/runtime/input.cpp when the system does not answer a pad read. A short silence must not reach the game as
// "controller gone"; a long one must. Runner: tools/test_pad_grace.sh (grace 600 and 0).
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <psp2/ctrl.h>
#include <psp2/motion.h>
#include <psp2/touch.h>

#include "../vita/runtime/input.h"

static SceCtrlData gCtrl;
static SceTouchData gFront, gRear;
static int gRearAim = 0, gTilt = 0, gPortType0 = SCE_CTRL_TYPE_PHY, gPeekFail = 0;
static unsigned cPort, cRear, cMotion, cFront, cPeek;
extern "C" {
int sceCtrlSetSamplingMode(SceCtrlPadInputMode) { return 0; }
int sceCtrlPeekBufferPositive(int, SceCtrlData* d, int) { if (gPeekFail) return 0; *d = gCtrl; return 1; }
int sceCtrlPeekBufferPositive2(int, SceCtrlData* d, int) { ++cPeek; if (gPeekFail) return 0; *d = gCtrl; return 1; }
int sceCtrlGetControllerPortInfo(SceCtrlPortInfo* info) { ++cPort; *info = {}; info->port[0] = gPortType0; if (gPortType0 != SCE_CTRL_TYPE_PHY) info->port[1] = SCE_CTRL_TYPE_DS4; return 0; }
int sceMotionStartSampling(void) { return 0; }
int sceMotionStopSampling(void) { return 0; }
int sceMotionGetState(SceMotionState* s) { ++cMotion; memset(s, 0, sizeof(*s)); s->acceleration.x = 0.1f; s->acceleration.y = -0.9f; s->acceleration.z = 0.2f; return 0; }
int sceMotionGetSensorState(SceMotionSensorState* s, int) { memset(s, 0, sizeof(*s)); s->accelerometer.y = -1.0f; return 0; }
int sceTouchGetPanelInfo(SceUInt32 port, SceTouchPanelInfo* p) {
    memset(p, 0, sizeof(*p)); p->maxDispX = 1919; p->maxDispY = port == SCE_TOUCH_PORT_FRONT ? 1087 : 889; return 0;
}
int sceTouchSetSamplingState(SceUInt32, SceTouchSamplingState) { return 0; }
int sceTouchPeek(SceUInt32 port, SceTouchData* d, SceUInt32) { if (port == SCE_TOUCH_PORT_FRONT) { ++cFront; *d = gFront; } else { ++cRear; *d = gRear; } return 1; }
int port_input_tilt_active(void) { return gTilt; }
int port_pointer_on_menus(void) { return 0; }
int port_zoom_menu_active(void) { return 0; }
int port_zoom_adjust(int) { return 15; }
int port_rear_aim_enabled(void) { return gRearAim; }
int port_rear_aim_toggle(void) { return gRearAim; }
int port_stick_pointer_enabled(void) { return 0; }
int port_stick_pointer_toggle(void) { return 0; }
int port_star_bit_reach_next(void) { return 1; }
int port_tap_jump_enabled(void) { return 1; }
int port_settings_hint_visible(void) { return 0; }
void port_settings_open_request(void) {}
int port_skip_context_kind(void) { return 0; }
static unsigned gResumes = 0;
unsigned port_resume_generation(void) { return gResumes; }
unsigned port_resume_app_generation(void) { return 0; }
void port_vita_input_settings_rearm(void);
}

static int poll(int n, PortPadState& pad) {  // n polls 10 ms apart; how many said "not connected"
    int gone = 0;
    for (int i = 0; i < n; ++i) { port_vita_input_poll(0.01f, &pad); gone += pad.connected == 0; }
    return gone;
}

int main() {
    const char* e = std::getenv("GXV_PAD_GRACE_MS");
    const bool on = !(e && std::atoi(e) == 0);
    int failed = 0;
    const auto check = [&](bool ok, const char* what) { failed += !ok; std::printf("%s: %s\n", ok ? "ok" : "FAIL", what); };
    PortPadState pad{};
    gCtrl.lx = gCtrl.ly = gCtrl.rx = gCtrl.ry = 128;
    port_vita_input_init();
    gPeekFail = 1;
    check(poll(3, pad) == 3, "no controller has answered yet: not connected");
    gPeekFail = 0;
    poll(2, pad);
    gCtrl.buttons = SCE_CTRL_CROSS;
    gCtrl.lx = 255;
    const auto running = [&] { return (pad.buttons & 0x0800) && pad.stickX > 0.5f; };
    check(poll(5, pad) == 0 && running(), "it answers: connected, button down, stick pushed");
    gPeekFail = 1;
    int gone = poll(1, pad);
    check(on ? gone == 0 && running() : gone == 1, on ? "one read without an answer: nothing changes" : "grace 0: one read without an answer is a lost controller (3.2.4)");
    gPeekFail = 0;
    gone = poll(1, pad);
    check(gone == 0 && running() == on, on ? "and the run goes on" : "grace 0: and the held stick and button are dead until they are let go (3.2.4)");
    gCtrl.buttons = 0; gCtrl.lx = 128; poll(2, pad);
    gCtrl.buttons = SCE_CTRL_CROSS; gCtrl.lx = 255; poll(2, pad);
    gPeekFail = 1;
    if (on) check(poll(40, pad) == 0 && pad.buttons == 0 && pad.stickX == 0, "400 ms of silence: still there, nothing pressed");
    poll(on ? 25 : 0, pad);
    check(poll(5, pad) == 5, "a controller that stays silent is reported as gone");
    gPeekFail = 0;
    check(poll(2, pad) == 0, "and comes back");
    // held when the player leaves (home screen, sleep, Settings), and the first read afterwards does not answer: nothing of before may come through
    const auto hold = [&] { gCtrl.buttons = 0; gCtrl.lx = 128; poll(2, pad); gCtrl.buttons = SCE_CTRL_CROSS; gCtrl.lx = 255; poll(2, pad); return running(); };
    const auto nothing = [&] { return pad.buttons == 0 && pad.stickX == 0 && pad.accX == 0 && !pad.touched; };
    check(hold(), "held again");
    gPeekFail = 1; ++gResumes;
    poll(1, pad);
    check(nothing(), "a resume: what was held before it is not repeated");
    gPeekFail = 0; gCtrl.buttons = 0; gCtrl.lx = 128; poll(1, pad);
    check(hold(), "held again");
    gPeekFail = 1; port_vita_input_settings_rearm();
    poll(1, pad);
    check(nothing(), "the Settings menu has closed: what was held before it is not repeated");
    gPeekFail = 0; gCtrl.buttons = 0; gCtrl.lx = 128; poll(1, pad);
    check(hold(), "held again");
    gPeekFail = 1;
    port_vita_input_poll(0.1f, &pad);  // (the longest step the callers give)
    check(nothing(), "a poll that comes 0.1 s late or more repeats nothing");
    // a button let go during the silence is let go afterwards
    gPeekFail = 0; gCtrl.buttons = 0; gCtrl.lx = 128; poll(1, pad);
    check(hold(), "held again");
    gPeekFail = 1; poll(3, pad);
    gPeekFail = 0; gCtrl.buttons = 0; gCtrl.lx = 128; poll(1, pad);
    check(nothing(), "let go while the controller was silent: not stuck");
    return failed != 0;
}
