#include "input.h"
#include "port/pointer_aim.h"
#include "port/rear_aim.h"
#include "port/resume.h"
#include "port/tilt_autostick.h"
#include "port/tilt_gain.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <psp2/ctrl.h>
#include <psp2/motion.h>
#include <psp2/touch.h>
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#else
#include <chrono>
#endif

extern "C" int port_rear_aim_enabled(void);  // platform/src/port/perf.cpp: the option, kept in settings.ini
extern "C" int port_stick_pointer_enabled(void);  // the same file: the right stick moves the pointer, not the camera (Settings > Camera)
extern "C" int port_right_stick_mode(void) __attribute__((weak));  // freecam31 (perf.cpp): single source of truth (0 Free, 1 Classic, 2 Pointer); weak for vita_controls oracle
extern "C" int port_free_camera_enabled(void) __attribute__((weak));  // freecam31 (perf.cpp): analog free camera on right stick
extern "C" bool port_settings_native_menu_open(void) __attribute__((weak));  // settings_native.cpp: native Settings menu open (zero camX/camY)
extern "C" int mp_menu_wants_no_idle_pointer(void) __attribute__((weak));  // MpUiSystem.cpp: MP menu/results/chat open (zero camX/camY)
extern "C" bool mp_dialog_active(void) __attribute__((weak));  // mp_keyboard.cpp: system dialog/keyboard up (zero camX/camY)
extern "C" int port_tap_jump_enabled(void);  // the same file (settingsnative): a tap on the screen also presses A (Settings > Controls > Tap to Jump)
extern "C" int port_settings_hint_visible(void);  // the same file (settingsnative): the pause panel's "Triangle: Settings" is showing
extern "C" void port_handheld_pictures_changed(void) __attribute__((weak));  // platform/src/gx/vgx_galaxy.cpp: the button pictures are made again
extern "C" void port_settings_open_request(void);  // the same file: Triangle in the pause menu asks for the native Settings
extern "C" void port_log_summary(const char* fmt, ...) __attribute__((weak, format(printf, 1, 2)));  // the basic log (os_alarm.cpp)
extern "C" int port_skip_context_kind(void) __attribute__((weak));  // platform/src/port/cutscene_skip.cpp: 4 cutscene, 5 dialogue, 0 none
extern "C" int port_pointer_drag_mode(void) __attribute__((weak));  // platform/src/port/cutscene_skip.cpp: 1 Sling Pod/Pull Star/Bubble, 2 Dome/File globe
extern "C" unsigned long long port_game_frames(void) __attribute__((weak));  // game update frame counter (synchronizes touch hover settle)
extern "C" int port_input_rumble(int chan) __attribute__((weak));   // platform/src/input/wpad.cpp: WPADControlMotor rumble state (0/1)

namespace {
struct Vec { float x, y, z; };
Vec neutral, right, forward;
bool calibrated, motionStarted, touchStarted, rearStarted, pointerValid;
float pointerX, pointerY;
SceTouchPanelInfo panel, rearPanel;
// Controls (env.txt):
//   PETARI_RSTICK=pointer   the right stick moves the pointer, whatever the pause menu's setting says (forkB, from Producdevity's
//                           fork: Square in the pause menu switches the stick between Camera and Pointer, saved in settings.ini as
//                           stick_pointer; its default: it is the camera, the Wii remote's D-pad: left / right turn, up first
//                           person, down back; the D-pad stays the camera either way)
//                           With an external pad (PS TV: DS3 / DS4) on the PlayStation profile the right stick is the pointer
//                           by default (R2 shoots, the D-pad is the camera, see platform/src/input/control_bindings.cpp);
//                           PETARI_RSTICK=camera keeps the stick the camera there too, and over the pause menu's setting.
//   GXV_MOUSE_AIM=1         (Settings > Controls > Mouse-style aiming) the stick moves the pointer like a mouse: speed on a curve
//                           with acceleration while held (platform/include/port/pointer_aim.h); default off = the 1.0 linear speed
//   GXV_TILT_GAIN=50..200   (Settings > Controls > Tilt sensitivity) percent of the lean that steers Star Ball and ray surfing, in steps
//                           of 25; 100 (default) is the game's own steering, untouched (platform/include/port/tilt_gain.h)
//   GXV_TILT_STICK=1        (Settings > Controls > Tilt with) the left stick tilts those levels even where the motion sensor exists
//   GXV_TILT_AUTOSTICK=0    (default 1) off: no automatic switch to the left stick for a dead motion sensor in the tilt levels
//                           (platform/include/port/tilt_autostick.h; GXV_TILT_AUTOSTICK_S = seconds of frozen readings, default 4)
//   PETARI_TOUCH_A=0        a touch only moves the pointer (default: a short tap also presses A
//                           where it lands, a finger held still holds A, a drag does neither)
//   GXV_VITA_WIDE=0         (renderer) the picture unstretched between side bars; the pointer follows
// Always: on the game's 2D menus the left stick and the D-pad move the pointer; in tilt-steered
// levels "level" is the grip when the level starts steering, Select sets it again.
bool rstickPointer, touchA = true, wide = true;
bool rstickCamera;       // PETARI_RSTICK=camera or classic: classic Wii D-pad camera on the right stick (also overrides pad pointer)
bool rstickFree;         // PETARI_RSTICK=free: force analog Free Camera on the right stick (also overrides pad pointer)
int freeCamEnv = -1;     // GXV_FREE_CAM=0|1: -1 unset, 0 force Classic, 1 force Free Camera
std::atomic<bool> mouseAim{false};   // GXV_MOUSE_AIM (settingsnative: Settings > Controls > Pointer sets it while the game runs: port_pointer_quick_set)
bool mouseAimSeen;       // (the poll thread's last look at it: a flip zeroes mouseHeld there, not on the setter's thread)
float mouseHeld;         // port::aim::State::held
// The touch in progress.
bool touching, touchMoved, touchHoldingA;
int touchPrevDragMode;
unsigned touchPolls;
unsigned long long touchStartFrame, tapReadyFrame;
float touchTime, touchX0, touchY0;
float tapA, tapWaitTime; // seconds of A still to give after a tap (deferred on maps/menus until hover settles)
// GXV_TAP_CLEAN=1 (read once, default off): during a dialogue or a cutscene a touch is only ever a press of A, never a held
// A.  The game finishes a page of text when A is held for 11 updates (TalkStateEvent::talk) and the port skips the whole
// dialogue when A is held for a second (platform/src/port/cutscene_skip.cpp), and a finger resting on the screen held A for
// as long as it stayed.  With the switch a finger held still gives one 0.1 s press at the 0.2 s mark (the same edge a
// longer touch gave), and a new touch ends a press still running so two taps are two edges.  Pull Stars and the rest of
// play (no dialogue, no cutscene) keep the held A.
bool holdPulsed;
bool tapCleanOn() {
    static const bool on = [] { const char* e = getenv("GXV_TAP_CLEAN"); return e && strcmp(e, "1") == 0; }();
    return on;
}
bool talkOrDemoOnScreen() {
    if (!port_skip_context_kind) return false;
    const int kind = port_skip_context_kind();
    return kind == 4 /* PORT_SKIP_DEMO */ || kind == 5 /* PORT_SKIP_TALK */;
}
// The pointer is on screen while a finger is, for a few seconds after, and while Circle (B:
// shoot a Star Bit at the pointer) is held, when the right stick aims it. With no pointer the
// game's menus ask to "touch the screen" (the "point at the screen" text, platform/src/port/handheld_ui.cpp).
bool menuPointer; // the left stick is moving the pointer (a 2D menu is up)
std::atomic<bool> pendingReset{false}, mappingAvailable{true};
std::atomic<uint64_t> heldNormalized{0};   // settingsnative: the controller's buttons in the port's stable bits (port/control_bindings.h Button), as the poll saw them
bool tiltWasActive;
bool zoomArmed, rearToggleArmed, stickToggleArmed, reachToggleArmed;
int zoomHeldDir;
float zoomRepeat;
unsigned blockedButtons;
uint64_t blockedExtButtons;
struct StickBlock {
    bool blocked = false;
    bool latched = false;
    unsigned char x0 = 128;
    unsigned char y0 = 128;
    unsigned polls = 0;

    void arm() {
        blocked = true;
        latched = false;
        x0 = y0 = 128;
        polls = 0;
    }
    bool update(unsigned char& x, unsigned char& y, float gateX, float gateY) {
        if (!blocked) return false;
        if (!latched) {
            x0 = x;
            y0 = y;
            latched = true;
        }
        const int dx = static_cast<int>(x) - static_cast<int>(x0);
        const int dy = static_cast<int>(y) - static_cast<int>(y0);
        // Clear when inside deadzone, moved deliberately >= 28 raw counts, or ~650 ms (40 polls) elapsed.
        if ((gateX == 0.0f && gateY == 0.0f) || (dx * dx + dy * dy) >= (28 * 28) || polls >= 40u) {
            blocked = false;
            return false;
        }
        ++polls;
        x = y = 128;
        return true;
    }
};
StickBlock blockLeftStick, blockRightStick;
bool blockFront, blockRear;
int gameSource = -1;
unsigned gameType;
std::atomic<int> extMirrorPort{-1};      // 3.0.4: handheld + ds34vita paired DS3/DS4 on port[1..4] (mirrors L2/R2 + drives rumble)
unsigned extMirrorType = 0;
int rumblePort = -1;
bool rumbleActive = false;
uint64_t rawPrevious;
int rawSource = -1;
unsigned rawType;

bool supportsRumbleType(unsigned t) {
    return t == SCE_CTRL_TYPE_DS3 || t == SCE_CTRL_TYPE_DS4;
}
void stopRumbleIfActive() {
#ifdef __vita__
    if (rumbleActive && rumblePort >= 0) {
        SceCtrlActuator zero{};
        sceCtrlSetActuator(rumblePort, &zero);
    }
#endif
    rumbleActive = false;
    rumblePort = -1;
}
void updateRumble(int activeSource, unsigned activeType) {
#ifdef __vita__
    int target = -1;
    const int mirror = extMirrorPort.load(std::memory_order_relaxed);
    if (activeSource >= 0 && supportsRumbleType(activeType)) target = activeSource;
    else if (mirror >= 0 && supportsRumbleType(extMirrorType)) target = mirror;
    if (target < 0) { stopRumbleIfActive(); return; }
    if (rumblePort >= 0 && rumblePort != target && rumbleActive) stopRumbleIfActive();
    const bool want = port_input_rumble && port_input_rumble(0) != 0;
    if (want == rumbleActive && rumblePort == target) return;
    SceCtrlActuator act{};
    act.small = want ? 180 : 0;
    act.large = want ? 220 : 0;
    sceCtrlSetActuator(target, &act);
    rumbleActive = want;
    rumblePort = target;
#else
    (void)activeSource; (void)activeType;
#endif
}

void resetTransient();
bool rawFallback(SceCtrlData& data, PortVitaRawInput& out, bool* outPositive2 = nullptr);

bool settingsEnabled() {
    static const bool on = [] { const char* e = getenv("GXV_SETTINGS"); return e && strcmp(e, "1") == 0; }();
    return on;
}

uint64_t normalizeButtons(unsigned b, bool positive2) {
    using namespace port::controls;
    uint64_t out = 0;
    const struct { unsigned raw; uint64_t bit; } pairs[] = {
        {SCE_CTRL_CROSS, Cross}, {SCE_CTRL_CIRCLE, Circle}, {SCE_CTRL_SQUARE, Square}, {SCE_CTRL_TRIANGLE, Triangle},
        {positive2 ? SCE_CTRL_L1 : SCE_CTRL_LTRIGGER, L1}, {positive2 ? SCE_CTRL_R1 : SCE_CTRL_RTRIGGER, R1},
        {SCE_CTRL_L3, L3}, {SCE_CTRL_R3, R3}, {SCE_CTRL_START, Start}, {SCE_CTRL_SELECT, Select},
        {SCE_CTRL_UP, Up}, {SCE_CTRL_DOWN, Down}, {SCE_CTRL_LEFT, Left}, {SCE_CTRL_RIGHT, Right}
    };
    for (auto p : pairs) if (b & p.raw) out |= p.bit;
    if (positive2 && (b & SCE_CTRL_L2)) out |= L2;
    if (positive2 && (b & SCE_CTRL_R2)) out |= R2;
    return out;
}

// GXV_PAD_LEAN (thr24, default 0 = every poll as before; 1 = all three, else a mask): the poll thread (6 ms) and the game thread's resample ran the system's port query, the rear touch pad and the
// motion sensor on every poll (console night58 cores-5s: SMGV00001 0.7-1.3 ms a picture at priority 0x50, holding g_padMutex all the while). Bit 1: the port query is answered from the last one for up to
// kPortCachePolls polls (about half a second; a failed read of the chosen port asks again at once, so a pad that went away is seen as before); bit 2: the rear pad is not read while rear aiming is off
// (only the pointer census's "rear pad reports" count stops; an input reset still reads it once, as it blocks the contacts on the pad); bit 4: the motion sensor is not read while no tilt level is
// steering (port_input_tilt_active: the game has used the tilt in the last 0.5 s; the first poll after it starts reads it, and the calibration restarts there as before).
int padLean() {
    static const int mask = [] { const char* e = getenv("GXV_PAD_LEAN"); const int v = e && *e ? atoi(e) : 0; return v == 1 ? 7 : (v < 0 ? 0 : v & 7); }();
    return mask;
}
constexpr unsigned kPortCachePolls = 80;
struct PortCache { SceCtrlPortInfo info; unsigned age = kPortCachePolls; bool ok = false; } portCache;
unsigned leanPortQueries, leanPortHits, leanRearSkips, leanMotionSkips, leanPolls;

bool isVitaTvModel() {
#ifdef __vita__
    return sceKernelGetModelForCDialog() == SCE_KERNEL_MODEL_VITATV;
#else
    return false;
#endif
}

bool ctrlExtEnabled() {
    static const bool on = [] {
        const char* e = getenv("GXV_CTRL_EXT");
        return !(e && *e && atoi(e) == 0);
    }();
    return on;
}

bool selectRaw(SceCtrlData& data, PortVitaRawInput& out, bool poll = false, bool* outPositive2 = nullptr) {
    using namespace port::controls;
    SceCtrlPortInfo info{};
    if (poll && (padLean() & 1) && portCache.ok && portCache.age < kPortCachePolls) {
        info = portCache.info;
        ++portCache.age;
        ++leanPortHits;
    } else {
        if (sceCtrlGetControllerPortInfo(&info) < 0) { portCache.ok = false; return false; }
        ++leanPortQueries;
        if (poll) { portCache.info = info; portCache.ok = true; portCache.age = 0; }
    }
    // PSTV port 0 is a virtual alias of the first paired controller. Select exactly
    // one real port; never merge that alias or two controllers' buttons.
    // Plugin resilience (3.0.1): build a prioritized deduplicated candidate list so a sleeping/stale
    // first slot (e.g. DS4 on port[1] while handheld PHY is alive on port[2]) fails over cleanly:
    //   1. Standard handheld: port[0] == PHY.
    //   2. Standard PSTV / BT DS3/DS4: port[1..4] == DS3 || DS4.
    //   3. MiniVitaTV on handheld Vita: port[0] == VIRT, built-in Vita moved to port[1..4] == PHY.
    //   4. Plugins exposing DS3/DS4 directly on port[0].
    //   5. Third-party BT plugins (x1vita, Switch2Vita, viimote, VitaControl) reporting another real type on port[1..4].
    int cands[5];
    int candCount = 0;
    auto pushCand = [&](int idx) {
        for (int k = 0; k < candCount; ++k) if (cands[k] == idx) return;
        if (candCount < 5) cands[candCount++] = idx;
    };
    if (info.port[0] == SCE_CTRL_TYPE_PHY) pushCand(0);
    // MiniVitaTV on a handheld (port[0] is the virtual alias, the built-in Vita is PHY on port[1..4]): the built-in pad comes before a paired DS3/DS4, as the
    // handheld's own port[0] does, or P1 would lose the touch screen and the motion sensors the moment a DS3/DS4 pairs. (A real PS TV has no PHY port.)
    if (info.port[0] == SCE_CTRL_TYPE_VIRT && !isVitaTvModel())
        for (int i = 1; i < 5; ++i)
            if (info.port[i] == SCE_CTRL_TYPE_PHY) pushCand(i);
    for (int i = 1; i < 5; ++i)
        if (info.port[i] == SCE_CTRL_TYPE_DS3 || info.port[i] == SCE_CTRL_TYPE_DS4) pushCand(i);
    for (int i = 1; i < 5; ++i)
        if (info.port[i] == SCE_CTRL_TYPE_PHY) pushCand(i);
    if (info.port[0] == SCE_CTRL_TYPE_DS3 || info.port[0] == SCE_CTRL_TYPE_DS4) pushCand(0);
    for (int i = 1; i < 5; ++i)
        if (info.port[i] != SCE_CTRL_TYPE_UNPAIRED && info.port[i] != SCE_CTRL_TYPE_VIRT) pushCand(i);

    // When GXV_CTRL_EXT=0 (safe boot or plugin kill switch), avoid Positive2 / multi-port ext polling
    // and let rawFallback use basic sceCtrlPeekBufferPositive(0) instead.
    if (!ctrlExtEnabled()) return false;
    int source = -1;
    for (int k = 0; k < candCount; ++k) {
        if (sceCtrlPeekBufferPositive2(cands[k], &data, 1) > 0) {
            source = cands[k];
            break;
        }
    }
    if (source < 0) {
        if (poll && portCache.age > 0) portCache.age = kPortCachePolls;   // (thr24: the cached answer may be stale: the next poll asks the system)
        return false;
    }
    out.source = source; out.controllerType = info.port[source]; out.timestamp = data.timeStamp;
    const bool physical = info.port[source] == SCE_CTRL_TYPE_PHY;
    out.caps = NominalCaps(physical ? ProfileId::Handheld : ProfileId::PlayStation);
    // Allow ds4touch/Vita touch panels whenever sceTouch started cleanly (touchStarted/rearStarted are
    // false on bare PS TV hardware without a touch plugin).
    out.caps.frontTouch = touchStarted;
    out.caps.rearTouch = rearStarted;
    out.caps.motion = physical && motionStarted;
    out.caps.tiltFallback = !out.caps.motion;
    out.held = normalizeButtons(data.buttons, true) & out.caps.availableButtons;
    // 3.0.4 (Strikers ds34vita extPort mirroring): when a handheld Vita (port[0]==PHY) has a paired DS3/DS4 on port[1..4],
    // mirror its L2/R2 triggers onto P1 and expose its port for hardware rumble without losing Vita touch/motion.
    int nextExtPort = -1;
    unsigned nextExtType = 0;
    if (physical && !isVitaTvModel()) {   // (any PHY source: on a MiniVitaTV the built-in pad sits on port[1..4], not 0)
        for (int i = 1; i < 5; ++i) {
            if (i != source && supportsRumbleType(info.port[i])) {
                nextExtPort = i;
                nextExtType = info.port[i];
                break;
            }
        }
    }
    const int prevMirror = extMirrorPort.load(std::memory_order_relaxed);
    if (nextExtPort != prevMirror) stopRumbleIfActive();
    extMirrorPort.store(nextExtPort, std::memory_order_relaxed);
    extMirrorType = nextExtType;
    if (nextExtPort >= 0) {
        SceCtrlData extData{};
        if (sceCtrlPeekBufferPositive2(nextExtPort, &extData, 1) > 0) {
            out.caps.availableButtons |= (L2 | R2);
            if (extData.buttons & SCE_CTRL_L2) out.held |= L2;
            if (extData.buttons & SCE_CTRL_R2) out.held |= R2;
        }
    }
    if (outPositive2) *outPositive2 = true;
    return true;
}

// Rear touch aiming (an option: pause menu, Triangle; platform/src/port/perf.cpp keeps it in settings.ini). The rear pad works like a
// laptop's track pad: a finger sliding on it moves the pointer by how far it slides, it never jumps the pointer to where the finger is,
// and it never presses a button (Circle shoots a Star Bit, Cross holds a Pull Star, as without it).
// The hands that hold the console rest fingers on the rear pad, and the pad reports up to four contacts in any order; an earlier
// version followed report[0] wherever it was, so the pointer jumped between resting fingers and squiggled across the screen.
// The rules are in platform/include/port/rear_aim.h (crash33, 14 Nov: the 2 % arm distance from the landing place let every resting
// finger take the pointer in time): contacts that land in the outer grip bands are ignored, one finger at a time, a contact takes
// the pointer only by one deliberate slide (48 units within 0.35 s), lets it go after 1.5 s at rest, and the pointer then follows
// that contact by its id alone, smoothed, movements below the pad's noise adding up. Not on the game's 2D menus (the left stick
// and Cross work there) and never while a finger is on the front screen. GXV_REAR_STRICT=0: the rules before.
float clamp(float x, float lo, float hi) { return fminf(hi, fmaxf(lo, x)); }
float pointerLife;
constexpr float kPointerSeconds = 3.0f;
port::rear::Aim rearAimState;   // the rules: platform/include/port/rear_aim.h (host test tests/rear_aim.cpp)
bool rearStrict = true;         // GXV_REAR_STRICT (default 1; 0 = the rules before 14 Nov)
unsigned rearLogSamples;
float rearLogMoved;
constexpr float kRearGain = 2.0f / 1100.0f;  // pointer units (-1..1 across the picture) per panel unit: 1100 units = the whole width

// The pointer census (crash33b, 14 Nov, always on; one line every 10 s in which something happened): WHICH source moved the pointer and by
// how much, and what the two touch panels reported, used or not. The owner's pointer "was moving everywhere" with, in his words, no
// finger on the back: the next run says which of the four sources below it was. The pointer has no others: the motion sensor never
// moves it (it steers the tilt levels only), and a script (ux0:data/smg/input.txt) writes the pad after this code.
enum { kSrcRear, kSrcStick, kSrcMenu, kSrcFront, kSrcN };
struct PointerCensus {
    float t, moved[kSrcN];
    unsigned samples[kSrcN], polls, shown;
    unsigned rearSamples, rearMax, rearLandings, rearUsed, frontLandings, circle;
    float rx0, rx1, ry0, ry1, fx0, fx1, fy0, fy1;
    int rearIds[8], rearIdCount;
    bool frontWas, first;
};
PointerCensus pc;
void pcMove(int src, float x0, float y0) {
    const float d = fabsf(pointerX - x0) + fabsf(pointerY - y0);
    if (d > 0) { pc.moved[src] += d; ++pc.samples[src]; }
}
void pcRear(const SceTouchData& rear, int n, bool used) {
    if (n <= 0) { pc.rearIdCount = 0; return; }
    if (!pc.rearSamples) { pc.rx0 = pc.rx1 = float(rear.report[0].x); pc.ry0 = pc.ry1 = float(rear.report[0].y); }
    ++pc.rearSamples;
    if (used) ++pc.rearUsed;
    if (static_cast<unsigned>(n) > pc.rearMax) pc.rearMax = static_cast<unsigned>(n);
    int ids[8];
    for (int i = 0; i < n; i++) {
        ids[i] = rear.report[i].id;
        bool known = false;
        for (int k = 0; k < pc.rearIdCount; k++) known = known || pc.rearIds[k] == ids[i];
        if (!known) ++pc.rearLandings;
        pc.rx0 = fminf(pc.rx0, float(rear.report[i].x)); pc.rx1 = fmaxf(pc.rx1, float(rear.report[i].x));
        pc.ry0 = fminf(pc.ry0, float(rear.report[i].y)); pc.ry1 = fmaxf(pc.ry1, float(rear.report[i].y));
    }
    memcpy(pc.rearIds, ids, sizeof(int) * static_cast<size_t>(n));
    pc.rearIdCount = n;
}
void pcFront(bool down, float x, float y) {
    if (down) {
        if (!pc.samples[kSrcFront] && !pc.frontLandings) { pc.fx0 = pc.fx1 = x; pc.fy0 = pc.fy1 = y; }
        if (!pc.frontWas) ++pc.frontLandings;
        pc.fx0 = fminf(pc.fx0, x); pc.fx1 = fmaxf(pc.fx1, x);
        pc.fy0 = fminf(pc.fy0, y); pc.fy1 = fmaxf(pc.fy1, y);
    }
    pc.frontWas = down;
}
void pcTick(float dt) {
    ++pc.polls;
    if (pointerLife > 0) ++pc.shown;
    pc.t += dt;
    if (pc.t < 10.0f) return;
    const bool any = pc.moved[0] > 0 || pc.moved[1] > 0 || pc.moved[2] > 0 || pc.moved[3] > 0 || pc.rearSamples || pc.frontLandings || pc.samples[kSrcFront];
    if ((any || !pc.first) && port_log_summary) {
        // (moved: in percent of the picture's width, the pointer's -1..1 being 100 %)
        port_log_summary("pointer: %u polls, on screen %u; moved by: rear pad %d %% (%u polls), right stick %d %% (%u; Circle held %u), menu stick/D-pad %d %% (%u), "
                         "front touch %d %% (%u polls, %u touches, x %d..%d y %d..%d); rear pad reports (aiming %s): %u polls with a contact (%u of them given to the aim), "
                         "most at once %u, %u landings, x %d..%d y %d..%d",
                         pc.polls, pc.shown, static_cast<int>(pc.moved[kSrcRear] * 50.0f), pc.samples[kSrcRear], static_cast<int>(pc.moved[kSrcStick] * 50.0f), pc.samples[kSrcStick],
                         pc.circle, static_cast<int>(pc.moved[kSrcMenu] * 50.0f), pc.samples[kSrcMenu], static_cast<int>(pc.moved[kSrcFront] * 50.0f), pc.samples[kSrcFront],
                         pc.frontLandings, static_cast<int>(pc.fx0), static_cast<int>(pc.fx1), static_cast<int>(pc.fy0), static_cast<int>(pc.fy1),
                         port_rear_aim_enabled() ? "on" : "off", pc.rearSamples, pc.rearUsed, pc.rearMax, pc.rearLandings, static_cast<int>(pc.rx0), static_cast<int>(pc.rx1),
                         static_cast<int>(pc.ry0), static_cast<int>(pc.ry1));
    }
    const bool frontWas = pc.frontWas;
    int ids[8];
    const int idCount = pc.rearIdCount;
    memcpy(ids, pc.rearIds, sizeof ids);
    pc = PointerCensus{};
    pc.first = true;
    pc.frontWas = frontWas;
    pc.rearIdCount = idCount;
    memcpy(pc.rearIds, ids, sizeof ids);
}

PortPadState padLastState;  // (GXV_PAD_GRACE_MS) what a poll without an answer repeats
// Nothing that was held before a reset, a menu or a resume is repeated after it.
void forgetHeld() {
    padLastState = {};
    padLastState.connected = 1;
}

void resetTransient() {
    forgetHeld();
    calibrated = pointerValid = touching = touchMoved = touchHoldingA = menuPointer = tiltWasActive = false;
    touchPrevDragMode = 0;
    touchPolls = 0;
    touchStartFrame = tapReadyFrame = 0;
    neutral = right = forward = {};
    pointerX = pointerY = pointerLife = tapA = tapWaitTime = touchTime = touchX0 = touchY0 = 0;
    mouseHeld = 0;
    holdPulsed = false;
    rearAimState.Reset();
    zoomArmed = rearToggleArmed = stickToggleArmed = reachToggleArmed = false;
    zoomHeldDir = 0; zoomRepeat = 0;
    blockedButtons = ~0u;
    blockedExtButtons = ~0ull;
    blockLeftStick.arm();
    blockRightStick.arm();
    blockFront = blockRear = true;
}

void rearAim(bool frontDown, float dt) {
    if (!rearStarted) return;
    SceTouchData rear{};
    const bool enabled = !frontDown && port_rear_aim_enabled();
    if (!enabled && !blockRear && (padLean() & 2)) {   // (thr24 GXV_PAD_LEAN bit 2: the same as a poll that saw no contact; no read of the pad)
        ++leanRearSkips;
        rearAimState.Reset();
        return;
    }
    // (crash33b: the pad is read whether aiming is on or not, for the pointer census: a pad that reports contacts nobody makes shows there)
    const bool contact = sceTouchPeek(SCE_TOUCH_PORT_BACK, &rear, 1) > 0 && rear.reportNum > 0;
    const int n = contact ? (rear.reportNum < 8 ? rear.reportNum : 8) : 0;
    pcRear(rear, n, enabled && !blockRear);
    port::rear::Contact c[8];
    for (int i = 0; i < n; i++) c[i] = {rear.report[i].id, float(rear.report[i].x), float(rear.report[i].y)};
    if (blockRear) {
        // After an input reset (the Settings menu has closed) the contacts already on the pad never take the pointer; one put
        // down afterwards can. Waiting for an empty pad instead kept rear aiming off while a hand holding the console rested
        // a finger on it.
        blockRear = false;
        rearAimState.Block(c, n);
        return;
    }
    if (!enabled || !contact) {
        rearAimState.Reset();
        return;
    }
    // The pad's coordinate range (the grip bands are fractions of it); the display range where the other is not given.
    port::rear::Rect rect{float(rearPanel.minAaX), float(rearPanel.minAaY), float(rearPanel.maxAaX), float(rearPanel.maxAaY)};
    if (!(rect.x1 > rect.x0) || !(rect.y1 > rect.y0)) rect = {float(rearPanel.minDispX), float(rearPanel.minDispY), float(rearPanel.maxDispX), float(rearPanel.maxDispY)};
    float dx = 0, dy = 0;
    bool show = false, fresh = false;
    const bool keepAim = port_pointer_drag_mode && port_pointer_drag_mode() != 0;
    const bool aimed = rearAimState.Step(c, n, dt, rect, &dx, &dy, &show, &fresh, keepAim);
    // One line every 600 samples with a contact (10 s of a hand on the pad): what the rules did.
    if (++rearLogSamples >= 600) {
        const port::rear::Stats& st = rearAimState.stats();
        if (port_log_summary)
            port_log_summary("rear aim: %u samples with a contact (GXV_REAR_STRICT=%d): %u slides took the pointer, %u contacts landed in the grip bands (ignored), "
                             "%u samples with 2+ moving fingers (ignored), %u creeps set back, %u let go at rest, %u jumps not applied; pointer moved %d %% of the picture's width",
                             st.samples, rearStrict ? 1 : 0, st.arms, st.gripLandings, st.multiSamples, st.creeps, st.idleDrops, st.jumps, static_cast<int>(rearLogMoved * 50.0f));
        rearAimState.ClearStats();
        rearLogSamples = 0;
        rearLogMoved = 0;
    }
    if (!aimed) return;
    const float cx0 = pointerX, cy0 = pointerY;
    if (fresh && pointerLife <= 0) pointerX = pointerY = 0; // (a fresh pointer starts in the middle)
    // Scale gain from the active coordinate rect (fixes Vita 2000 Slim narrower Aa bounds and Aa/Disp aspect mismatch
    // while keeping Vita 1000's 1919-wide kRearGain = 2/1100 exact).
    const float panelW = rect.x1 - rect.x0, panelH = rect.y1 - rect.y0;
    const float gainX = (panelW > 0) ? (kRearGain * (1919.0f / panelW)) : kRearGain;
    const float gainY = gainX * (panelW > 0 && panelH > 0 ? (panelW / panelH) * (544.0f / 960.0f) : 1.0f);
    pointerX = clamp(pointerX + dx * gainX, -1, 1);
    pointerY = clamp(pointerY + dy * gainY, -1, 1);
    rearLogMoved += fabsf(dx * gainX);
    pcMove(kSrcRear, cx0, cy0);
    if (show) pointerLife = kPointerSeconds;
}

float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
bool normalize(Vec& v) {
    float length = sqrtf(dot(v, v));
    if (!isfinite(length) || length < 0.1f) return false;
    v = {v.x / length, v.y / length, v.z / length};
    return true;
}

void stick(unsigned char x, unsigned char y, float& outX, float& outY) {
    float sx = (x - 127.5f) / 127.5f;
    float sy = (127.5f - y) / 127.5f;
    float radius = sqrtf(sx * sx + sy * sy);
    const float deadzone = 0.14f;
    if (radius <= deadzone) { outX = outY = 0; return; }
    float scale = (fminf(radius, 1.0f) - deadzone) / ((1.0f - deadzone) * radius);
    outX = sx * scale;
    outY = sy * scale;
}

// The holding angle: the gravity direction at the moment a tilt level starts steering (or Select is pressed). false: no usable reading.
bool ensureCalibrated(const Vec& gravity) {
    if (calibrated) return true;
    neutral = gravity;
    Vec axis = fabsf(gravity.x) < 0.9f ? Vec{1, 0, 0} : Vec{0, 0, 1};
    float parallel = dot(axis, gravity);
    right = {axis.x - parallel * gravity.x, axis.y - parallel * gravity.y,
             axis.z - parallel * gravity.z};
    if (!normalize(right)) return false;
    forward = cross(right, neutral);
    calibrated = true;
    return true;
}

// GXV_TILT_AUTOSTICK: the raw sensor record (not SceMotionState: its deadband can hold the values constant on a still console) and how far
// the console leans from the grip, in degrees. leanOk false: no reading.
bool readRawAndLean(port::tilt::Sample& out, bool& leanOk) {
    leanOk = false;
    SceMotionSensorState raw{};
    out.rawValid = sceMotionGetSensorState(&raw, 1) >= 0;
    if (out.rawValid) {
        out.raw[0] = raw.accelerometer.x; out.raw[1] = raw.accelerometer.y; out.raw[2] = raw.accelerometer.z;
        out.raw[3] = raw.gyro.x; out.raw[4] = raw.gyro.y; out.raw[5] = raw.gyro.z;
    }
    SceMotionState state{};
    if (sceMotionGetState(&state) < 0) return out.rawValid;
    Vec gravity{state.acceleration.x, state.acceleration.y, state.acceleration.z};
    if (!normalize(gravity) || !ensureCalibrated(gravity)) return out.rawValid;
    out.leanDeg = acosf(clamp(dot(gravity, neutral), -1.0f, 1.0f)) * (180.0f / 3.14159265f);
    leanOk = true;
    return out.rawValid;
}

port::tilt::AutoStick autoStick;
float autoStickLimitSeconds = port::tilt::kFrozenSeconds;

void motion(PortPadState* pad) {
    SceMotionState state{};
    if (!motionStarted || sceMotionGetState(&state) < 0) return;
    Vec gravity{state.acceleration.x, state.acceleration.y, state.acceleration.z};
    if (!normalize(gravity)) return;
    if (!ensureCalibrated(gravity)) return;
    // Calibrate the holding angle, not Galaxy's level-specific neutral pitch.
    // wpad.cpp applies that pitch only when a tilt-controlled level asks for it.
    pad->tilted = 1;
    pad->downX = dot(gravity, right);
    pad->downY = -dot(gravity, neutral);
    pad->downZ = dot(gravity, forward);
    port::tilt::Scale(pad->downX, pad->downY, pad->downZ, port::tilt::Percent());
}
}

extern "C" int port_input_tilt_active(void); // platform/src/input/wpad.cpp
extern "C" int port_pointer_on_menus(void);  // platform/src/gx/vgx_galaxy.cpp
extern "C" int port_zoom_menu_active(void);  // platform/src/port/perf.cpp: the pause menu waits for a choice
extern "C" int port_zoom_adjust(int steps);
extern "C" int port_zoom_menu_session_active(void) __attribute__((weak));  // mppause: the session menu's zoom row (Triangle and Select stay the menu's)
static inline bool zoomSessionMenu() { return port_zoom_menu_session_active && port_zoom_menu_session_active(); }

// In the pause menu L lowers the camera zoom and R raises it, a step (0.1) per press and, held, one more every 0.1 s after
// 0.4 s. A shoulder button that was already down when the menu opened does nothing until it has been let go.
static void zoomButtons(unsigned buttons, float dt) {
    bool& armed = zoomArmed;
    int& heldDir = zoomHeldDir;
    float& repeat = zoomRepeat;
    if (!port_zoom_menu_active()) {
        armed = false;
        heldDir = 0;
        return;
    }
    const int dir = ((buttons & SCE_CTRL_RTRIGGER) ? 1 : 0) - ((buttons & SCE_CTRL_LTRIGGER) ? 1 : 0);
    if (dir == 0) {
        armed = true;
        heldDir = 0;
        return;
    }
    if (!armed) return;
    if (dir != heldDir) {
        heldDir = dir;
        repeat = 0.4f;
        port_zoom_adjust(dir);
    } else if ((repeat -= dt) <= 0) {
        repeat += 0.1f;
        port_zoom_adjust(dir);
    }
}

// In the pause menu Triangle asks for the native Settings (a press; held, nothing more happens), when the panel's hint says it can open
// (settingsnative: the rear touch, right stick and Star Bit reach hotkeys moved into Settings). The game does not get Select there (the Wii's
// Minus would close the menu), nor L, R and Triangle (unless the player bound them to a menu key: below).
static int openSettingsRequest(void) {
    if (port_settings_hint_visible()) port_settings_open_request();
    return 0;
}
static void toggleButton(unsigned buttons, unsigned button, bool& armed, int (*toggle)(void)) {
    if (!port_zoom_menu_active() || zoomSessionMenu()) {   // (mppause: in the session menu Triangle is Players, not Settings)
        armed = false;
        return;
    }
    const bool down = (buttons & button) != 0;
    if (!down) {
        armed = true;
        return;
    }
    if (armed) {
        armed = false;
        toggle();
    }
}

static bool setVitaCtrlSamplingMode() {
    const bool extOn = ctrlExtEnabled();
    if (extOn) {
        if (sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE) < 0) {
            if (sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG) < 0) return false;
        }
#ifdef __vita__
        if (sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG_WIDE) < 0) {
            (void)sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG);
        }
#endif
    } else {
        if (sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG) < 0) return false;
    }
    return true;
}

extern "C" int port_vita_input_init(void) {
    calibrated = false;
    pointerValid = false;
    pointerX = pointerY = 0;
    pointerLife = 0;
    rstickPointer = rstickCamera = rstickFree = false;
    freeCamEnv = -1;
    if (const char* e = getenv("PETARI_RSTICK")) {
        rstickPointer = strcmp(e, "pointer") == 0;
        rstickCamera = strcmp(e, "camera") == 0 || strcmp(e, "classic") == 0;
        rstickFree = strcmp(e, "free") == 0;
    }
    if (const char* e = getenv("GXV_FREE_CAM"); e && *e) freeCamEnv = atoi(e) != 0 ? 1 : 0;
    if (const char* e = getenv("GXV_MOUSE_AIM")) mouseAim.store(atoi(e) != 0, std::memory_order_relaxed);  // read once; the Settings menu sets it (settings_launch.cpp), default off
    if (const char* e = getenv("PETARI_TOUCH_A")) touchA = atoi(e) != 0;
    if (const char* e = getenv("GXV_VITA_WIDE")) wide = atoi(e) != 0;
    {   // rear touch aiming's rules (port/rear_aim.h): GXV_REAR_STRICT (default 1), GXV_REAR_GRIP_PCT (default 25: each side band, % of the pad's width)
        if (const char* e = getenv("GXV_REAR_STRICT")) rearStrict = !*e || atoi(e) != 0;
        const char* g = getenv("GXV_REAR_GRIP_PCT");
        port::rear::Params p = rearStrict ? port::rear::StrictParams(g && *g ? float(atof(g)) : 25.0f) : port::rear::LegacyParams();
        if (const char* e = getenv("PETARI_REAR_ACCUM")) p.accumulate = atoi(e) != 0;
        rearAimState.Configure(p);
    }
    if (!setVitaCtrlSamplingMode()) return 0;
    autoStickLimitSeconds = port::tilt::ParseFrozenSeconds(getenv("GXV_TILT_AUTOSTICK_S"));
    autoStick.Reset();
    autoStick.SetFrozenSeconds(autoStickLimitSeconds);
    motionStarted = sceMotionStartSampling() >= 0;
    touchStarted = sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &panel) >= 0 &&
        panel.maxDispX > panel.minDispX && panel.maxDispY > panel.minDispY &&
        sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START) >= 0;
    rearStarted = sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &rearPanel) >= 0 &&
        rearPanel.maxDispX > rearPanel.minDispX && rearPanel.maxDispY > rearPanel.minDispY &&
        sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START) >= 0;
    rearAimState.Reset();
    (void)settingsEnabled();
    (void)port::controls::RemapEnabled();
    if (port::controls::RemapEnabled()) {
        (void)port::controls::ActiveMapping();
        PortVitaRawInput launch{};
        SceCtrlData sample{};
        bool dummyPos2 = true;
        if (!selectRaw(sample, launch, false, &dummyPos2) && !rawFallback(sample, launch, &dummyPos2)) {
            // Never freeze all-zero ActiveCapabilities if a transient boot-time pad read fails
            // (or a controller plugin hasn't finished attaching yet): default to hardware nominal caps.
            const bool tv = isVitaTvModel();   // (a PS TV with ds4touch and no pad yet is still a TV: L2/R2/L3/R3 stay in Change Buttons)
            launch.caps = port::controls::NominalCaps(tv ? port::controls::ProfileId::PlayStation : port::controls::ProfileId::Handheld);
            launch.caps.frontTouch = touchStarted;
            launch.caps.rearTouch = rearStarted;
            launch.caps.motion = !tv && motionStarted;
            launch.caps.tiltFallback = !launch.caps.motion;
        }
        port::controls::FreezeActiveCapabilities(launch.caps);
    }
    return 1;
}

extern "C" int port_vita_input_raw_init(void) {
    (void)settingsEnabled();
    (void)port::controls::RemapEnabled();
    if (!setVitaCtrlSamplingMode()) return 0;
    return 1;
}

// bugs26 / 3.0.1: GXV_PAD_RAWFALLBACK (default 1). Used by BOTH Settings (port_vita_input_raw_poll) and
// in-game polling (port_vita_input_poll) whenever selectRaw() fails (e.g. MiniVitaTV / reVita / ds4vita /
// x1vita / Switch2Vita spoofing port[0] = VIRT, or sceCtrlPeekBufferPositive2 failing on port 0).
// Preserves real PS TV disconnected detection when all real ports are UNPAIRED on a VitaTV with no touch hardware.
namespace {
bool rawFallback(SceCtrlData& data, PortVitaRawInput& out, bool* outPositive2) {
    static const bool on = [] { const char* e = getenv("GXV_PAD_RAWFALLBACK"); return !e || !*e || atoi(e) != 0; }();
    if (!on) return false;
    using namespace port::controls;
    SceCtrlPortInfo info{};
    const int q = sceCtrlGetControllerPortInfo(&info);
    bool anyRealPaired = false;
    bool anyExtPaired = false;
    bool hasPhy = false;
    unsigned extType = 0;
    if (q >= 0) {
        for (int i = 0; i < 5; ++i) {
            const unsigned t = info.port[i];
            if (t != SCE_CTRL_TYPE_UNPAIRED && t != SCE_CTRL_TYPE_VIRT) {
                anyRealPaired = true;
                if (i >= 1) {
                    anyExtPaired = true;
                    if (!extType) extType = t;
                }
            }
            if (t == SCE_CTRL_TYPE_PHY) hasPhy = true;
        }
        // Genuine PS TV with no real paired controller (port[0] is VIRT or UNPAIRED, ports 1..4 UNPAIRED):
        // stay disconnected so controller-lost warnings work as intended.
        // On Vita hardware, isVitaTvModel() is authoritative even in boot-time Settings before touch init.
#ifdef __vita__
        const bool isTv = isVitaTvModel();
#else
        const bool isTv = (!touchStarted && !rearStarted);
#endif
        if (!anyRealPaired && isTv) return false;
    }
#ifdef __vita__
    const bool isTv = isVitaTvModel();
#else
    const bool isTv = (!touchStarted && !rearStarted);
#endif
    // Only try sceCtrlPeekBufferPositive2(0) when GXV_CTRL_EXT is enabled and selectRaw() did NOT already try Positive2
    // on port 0 or port 1..4 (e.g. port query failed, or port[0] is VIRT/custom with ports 1..4 unpaired). Never query
    // Positive2 on PS TV's virtual port 0 when an external controller on port 1..4 already failed Positive2.
    const bool tryPos2Port0 = ctrlExtEnabled() && ((q < 0) ||
        (!anyExtPaired && info.port[0] != SCE_CTRL_TYPE_PHY &&
         info.port[0] != SCE_CTRL_TYPE_DS3 && info.port[0] != SCE_CTRL_TYPE_DS4));
    bool usedPositive2 = false;
    if (tryPos2Port0 && sceCtrlPeekBufferPositive2(0, &data, 1) > 0) {
        usedPositive2 = true;
    } else if (sceCtrlPeekBufferPositive(0, &data, 1) <= 0) {
        return false;
    }
    const bool handheldHw = !isTv && (hasPhy || !anyExtPaired || touchStarted || rearStarted || q < 0);
    const unsigned fallbackExtType = extType ? extType
        : ((q >= 0 && info.port[0] != SCE_CTRL_TYPE_UNPAIRED && info.port[0] != SCE_CTRL_TYPE_VIRT) ? info.port[0] : SCE_CTRL_TYPE_DS4);
    out.source = 0;
    out.controllerType = handheldHw ? SCE_CTRL_TYPE_PHY : fallbackExtType;
    out.timestamp = data.timeStamp;
    out.caps = NominalCaps(handheldHw ? ProfileId::Handheld : ProfileId::PlayStation);
    out.caps.frontTouch = handheldHw && touchStarted;
    out.caps.rearTouch = handheldHw && rearStarted;
    out.caps.motion = handheldHw && motionStarted;
    out.caps.tiltFallback = !out.caps.motion;
    out.held = normalizeButtons(data.buttons, usedPositive2) & out.caps.availableButtons;
    if (outPositive2) *outPositive2 = usedPositive2;
    static bool logged = false;
    if (!logged && port_log_summary) {
        logged = true;
        port_log_summary("pad: selectRaw fallback active (port query %d, ports=[%u,%u,%u,%u,%u], pos2=%d, handheld=%d; GXV_PAD_RAWFALLBACK=0 disables)",
                         q, (unsigned)info.port[0], (unsigned)info.port[1], (unsigned)info.port[2], (unsigned)info.port[3], (unsigned)info.port[4],
                         usedPositive2 ? 1 : 0, handheldHw ? 1 : 0);
    }
    return true;
}
}  // namespace

bool port_vita_input_raw_poll(PortVitaRawInput& out) {
    out = {};
    SceCtrlData data{};
    if (!selectRaw(data, out) && !rawFallback(data, out)) {
        out.released = rawPrevious;
        rawPrevious = 0; rawSource = -1; rawType = 0;
        return false;
    }
    if (out.source != rawSource || out.controllerType != rawType) rawPrevious = out.held;
    out.pressed = out.held & ~rawPrevious; out.released = rawPrevious & ~out.held;
    rawPrevious = out.held; rawSource = out.source; rawType = out.controllerType;
    stick(data.lx, data.ly, out.leftX, out.leftY);
    stick(data.rx, data.ry, out.rightX, out.rightY);
    return true;
}

bool port_vita_input_mapping_available(void) { return mappingAvailable.load(std::memory_order_acquire); }
extern "C" void port_vita_input_settings_rearm(void) { pendingReset.store(true, std::memory_order_release); }

extern "C" void port_vita_input_recenter(void) { calibrated = false; }

// settingsnative, "Change Buttons" capture: the buttons held on the controller in use at the last poll, as the port's stable bits (Cross = 1 ... Right =
// 1 << 15, port/control_bindings.h), before any mapping. The menu reads it each frame (never the SDK: the game's poll owns that).
extern "C" uint64_t port_vita_input_held_buttons(void) { return heldNormalized.load(std::memory_order_relaxed); }
// settingsnative: Settings > Controls > Pointer. 0 = Steady (the stick moves the pointer at a fixed speed), 1 = Quick (mouse-style aiming).
extern "C" int port_pointer_quick_enabled(void) { return mouseAim.load(std::memory_order_relaxed) ? 1 : 0; }
extern "C" int port_pointer_quick_set(int on) { mouseAim.store(on != 0, std::memory_order_relaxed); return on != 0; }

// True when the controller in use is an external pad (a DS3 or DS4 on a PS TV) and no Vita handheld controls are present.
// Valid before port_vita_input_init: the Settings start-up uses it to choose the profile.
extern "C" int port_vita_input_external_pad(void) {
    SceCtrlPortInfo info{};
    if (sceCtrlGetControllerPortInfo(&info) < 0) return 0;
    // Check ALL ports for PHY so MiniVitaTV on a handheld Vita (port[0]=VIRT, port[1]=PHY) is not misclassified as a PS TV.
    for (int i = 0; i < 5; ++i)
        if (info.port[i] == SCE_CTRL_TYPE_PHY) return 0;
    // A PS TV has no handheld controls at all: its pad is external even when it is still asleep / pairing at start-up (the port
    // then reads as unpaired, and the Handheld profile + Free Camera right stick would be chosen and cached for the session).
    if (isVitaTvModel()) return 1;
    for (int i = 0; i < 5; ++i)
        if (info.port[i] == SCE_CTRL_TYPE_DS3 || info.port[i] == SCE_CTRL_TYPE_DS4) return 1;
    return 0;
}

// GXV_PAD_GRACE_MS (default 600; 0 = as 3.2.4): one read the system does not answer was "controller gone" at once, and the game stopped with its message
// about the interrupted communication. Now the last state is repeated for up to 100 ms, then the controller counts as there with nothing pressed, and
// only after this long without an answer is the game told (issue 36).
enum class PadSilence { None, Repeat, Neutral, Gone };
static float padSilentSeconds = 0;
static PadSilence padSilence(bool answered, float elapsedSeconds) {
    static const float grace = [] { const char* e = getenv("GXV_PAD_GRACE_MS"); return (e && *e ? static_cast<float>(atoi(e)) : 600.0f) / 1000.0f; }();
    static bool seen = false, told = false;
    static unsigned logged = 0;
    if (answered) {
        if (padSilentSeconds > 0 && logged < 16 && port_log_summary) { ++logged; port_log_summary("pad: the controller answers again after %.0f ms", padSilentSeconds * 1000.0f); }
        seen = true;
        told = false;
        padSilentSeconds = 0;
        return PadSilence::None;
    }
    const float before = padSilentSeconds;
    padSilentSeconds += elapsedSeconds > 0 ? elapsedSeconds : 0.001f;
    // (the callers cut the time at 0.1 s: a poll that comes later than that, after a sleep or a long halt, repeats nothing)
    if (seen && before < grace) return padSilentSeconds < 0.1f ? PadSilence::Repeat : PadSilence::Neutral;
    if (seen && !told && port_log_summary) { told = true; port_log_summary("pad: no answer from the controller for %.0f ms: the game is told that it is gone", padSilentSeconds * 1000.0f); }
    return PadSilence::Gone;
}

static void pollPad(float elapsedSeconds, PortPadState* pad);
extern "C" void port_vita_input_poll(float elapsedSeconds, PortPadState* pad) {
    pollPad(elapsedSeconds, pad);
    if (padSilentSeconds == 0) padLastState = *pad;
}
static void pollPad(float elapsedSeconds, PortPadState* pad) {
    // 3.0.1: Refresh pad/touch/motion sampling & tilt neutral after PS Vita system sleep/suspend or LiveArea resume.
    static unsigned seenResumeGen = 0;
    const unsigned resumeGen = port::ResumeGeneration() + port::ResumeAppGeneration();
    if (resumeGen != seenResumeGen) {
        seenResumeGen = resumeGen;
        portCache.ok = false;
        portCache.age = kPortCachePolls;
        calibrated = false;
        touching = false;
        touchMoved = false;
        touchHoldingA = false;
        touchPrevDragMode = 0;
        touchPolls = 0;
        touchStartFrame = 0;
        tapReadyFrame = 0;
        tapA = 0;
        tapWaitTime = 0;
        holdPulsed = false;
        autoStick.Reset();
        forgetHeld();
        stopRumbleIfActive();
        (void)setVitaCtrlSamplingMode();
        if (touchStarted) sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
        if (rearStarted) sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
        if (motionStarted) sceMotionStartSampling();
        if (port_log_summary) port_log_summary("input: system/app resume %u, refreshed pad/touch/motion sampling", resumeGen);
    }
    // The UI cannot consume this flag. Reset before even the first resumed SDK read.
    if (pendingReset.exchange(false, std::memory_order_acq_rel)) resetTransient();
    // settingsnative: a button swap the Settings staged (platform/src/input/control_bindings.cpp) takes effect here, between two polls, and the
    // held state starts fresh so no button carries over from the old mapping.
    if (port::controls::CommitStagedMapping()) {
        resetTransient();
        if (port_handheld_pictures_changed) port_handheld_pictures_changed();   // the buttons drawn on signs and prompts follow the new mapping
    }
    *pad = {};
    SceCtrlData control{};
    PortVitaRawInput sampled{};
    const bool remap = port::controls::RemapEnabled();
    bool usedPositive2 = true;
    bool usedSelect = remap;
    bool ok = false;
    if (remap || isVitaTvModel()) {
        ok = selectRaw(control, sampled, true, &usedPositive2);
        if (!ok && portCache.age == kPortCachePolls && (padLean() & 1)) ok = selectRaw(control, sampled, true, &usedPositive2);   // (thr24: a cached port failed: once more with a fresh query)
        if (!ok) ok = rawFallback(control, sampled, &usedPositive2);
        usedSelect = true;
    } else {
        usedPositive2 = false;
        ok = sceCtrlPeekBufferPositive(0, &control, 1) > 0;
        if (!ok) {
            ok = selectRaw(control, sampled, true, &usedPositive2);
            if (!ok && portCache.age == kPortCachePolls && (padLean() & 1)) ok = selectRaw(control, sampled, true, &usedPositive2);
            if (!ok) ok = rawFallback(control, sampled, &usedPositive2);
            usedSelect = true;
        }
    }
    const PadSilence silence = padSilence(ok, elapsedSeconds);
    if (silence == PadSilence::Repeat) { *pad = padLastState; return; }
    if (!ok) { stopRumbleIfActive(); extMirrorPort.store(-1, std::memory_order_relaxed); extMirrorType = 0; heldNormalized.store(0, std::memory_order_relaxed); resetTransient(); gameSource = -1; gameType = 0; mappingAvailable.store(false); pad->connected = silence == PadSilence::Neutral ? 1 : 0; return; }
    if (usedSelect && (sampled.source != gameSource || sampled.controllerType != gameType)) { stopRumbleIfActive(); resetTransient(); }
    gameSource = usedSelect ? sampled.source : 0; gameType = usedSelect ? sampled.controllerType : SCE_CTRL_TYPE_PHY;
    updateRumble(gameSource, gameType);
    if (!remap && usedPositive2) {
        if (control.buttons & SCE_CTRL_L1) control.buttons |= SCE_CTRL_LTRIGGER;
        if (control.buttons & SCE_CTRL_R1) control.buttons |= SCE_CTRL_RTRIGGER;
    }
    blockedButtons &= control.buttons;
    control.buttons &= ~blockedButtons;
    const uint64_t extTriggers = sampled.held & (port::controls::L2 | port::controls::R2);
    blockedExtButtons &= extTriggers;
    const uint64_t unblockedExtTriggers = extTriggers & ~blockedExtButtons;
    float gateX, gateY;
    stick(control.lx, control.ly, gateX, gateY);
    blockLeftStick.update(control.lx, control.ly, gateX, gateY);
    stick(control.rx, control.ry, gateX, gateY);
    blockRightStick.update(control.rx, control.ry, gateX, gateY);
    unsigned commandButtons = control.buttons;
    bool mappedSpin = false;
    bool padPointer = false;  // an external pad on the PlayStation profile: the right stick is the pointer
    if (remap) {
        using namespace port::controls;
        const auto& active = ActiveMapping();
        uint64_t normalized = (normalizeButtons(control.buttons, usedPositive2) | unblockedExtTriggers) & sampled.caps.availableButtons;
        heldNormalized.store(normalized, std::memory_order_relaxed);   // settingsnative: the capture hook (port_vita_input_held_buttons)
        commandButtons = 0;
        if (normalized & L1) commandButtons |= SCE_CTRL_LTRIGGER;
        if (normalized & R1) commandButtons |= SCE_CTRL_RTRIGGER;
        if (normalized & Triangle) commandButtons |= SCE_CTRL_TRIANGLE;
        if (normalized & Square) commandButtons |= SCE_CTRL_SQUARE;
        if (normalized & Select) commandButtons |= SCE_CTRL_SELECT;
        uint64_t required = 0;
        for (auto mask : active.masks) required |= mask;
        const auto& promptCaps = ActiveCapabilities();
        const bool available = (required & ~sampled.caps.availableButtons) == 0 &&
            (!promptCaps.frontTouch || sampled.caps.frontTouch) &&
            (!promptCaps.rearTouch || sampled.caps.rearTouch) &&
            (!promptCaps.motion || sampled.caps.motion);
        mappingAvailable.store(available, std::memory_order_release);
        // A saved profile that needs buttons this controller lacks (a PlayStation profile with L2 on a
        // handheld Vita, say) falls back to the default buttons of the connected controller, so the
        // game never loses all input.
        const CompiledMapping* mapping = &active;
        if (!available) {
            static CompiledMapping fallback[2];
            static int fallbackState[2] = {0, 0};  // 0 not built, 1 usable, -1 unusable
            const ProfileId kind = sampled.controllerType == SCE_CTRL_TYPE_PHY ? ProfileId::Handheld : ProfileId::PlayStation;
            int& state = fallbackState[static_cast<unsigned>(kind)];
            if (!state) {
                std::string error;
                state = Compile(GetControlApi().defaults(kind), kind, sampled.caps, fallback[static_cast<unsigned>(kind)], error) ? 1 : -1;
            }
            if (state < 0) { pad->connected = 1; return; }
            mapping = &fallback[static_cast<unsigned>(kind)];
        }
        // In the pause menu L1/R1/Triangle/Select drive zoom, rear aiming and Star Bit reach, so the game does not get them,
        // except a button the player bound to confirm, back, pause or menu movement: those always pass,
        // so a custom layout can never trap the player in the menu.
        if (port_zoom_menu_active()) {
            uint64_t menuKeys = 0;
            for (Action a : {Action::Jump, Action::StarBits, Action::Pause, Action::CameraUp, Action::CameraDown,
                             Action::CameraLeft, Action::CameraRight})
                menuKeys |= mapping->masks[static_cast<size_t>(a)];
            normalized &= ~((zoomSessionMenu() ? (L1 | R1) : (L1 | R1 | Triangle | Select)) & ~menuKeys);
            // Strip remapped menu keys from Pause overlay commandButtons so confirm/back/cursor actions
            // never fire Pause zoom or open Settings simultaneously.
            if (menuKeys & L1) commandButtons &= ~SCE_CTRL_LTRIGGER;
            if (menuKeys & R1) commandButtons &= ~SCE_CTRL_RTRIGGER;
            if (menuKeys & Triangle) commandButtons &= ~SCE_CTRL_TRIANGLE;
            if (menuKeys & Select) commandButtons &= ~SCE_CTRL_SELECT;
        }
        padPointer = port::controls::PadDefaultsEnabled() && !rstickCamera && !rstickFree && sampled.controllerType != SCE_CTRL_TYPE_PHY &&
            mapping->profile == ProfileId::PlayStation;
        const auto translated = Translate(*mapping, normalized);
        mappedSpin = translated.spin;
        control.buttons = 0;
        const struct { uint32_t wii; unsigned vita; } legacy[] = {
            {0x800, SCE_CTRL_CROSS}, {0x400, SCE_CTRL_CIRCLE}, {0x2000, SCE_CTRL_LTRIGGER},
            {0x4000, SCE_CTRL_TRIANGLE}, {0x10, SCE_CTRL_START}, {0x1000, SCE_CTRL_SELECT},
            {1, SCE_CTRL_LEFT}, {2, SCE_CTRL_RIGHT}, {4, SCE_CTRL_DOWN}, {8, SCE_CTRL_UP}
        };
        for (auto p : legacy) if (translated.buttons & p.wii) control.buttons |= p.vita;
    } else mappingAvailable.store(true, std::memory_order_release);
    pad->connected = 1;
    const struct { unsigned vita, wii; } buttons[] = {
        // Cross = A (jump), Circle = B (star bits), L = Z (crouch), Triangle = C (camera behind
        // Mario), Start = +, Select = -. Square and R shake the remote (spin): below.
        {SCE_CTRL_CROSS, 0x0800}, {SCE_CTRL_CIRCLE, 0x0400},
        {SCE_CTRL_LTRIGGER, 0x2000},
        {SCE_CTRL_TRIANGLE, 0x4000}, {SCE_CTRL_START, 0x0010},
        {SCE_CTRL_SELECT, 0x1000}, {SCE_CTRL_LEFT, 0x0001},
        {SCE_CTRL_RIGHT, 0x0002}, {SCE_CTRL_DOWN, 0x0004}, {SCE_CTRL_UP, 0x0008}
    };
    // (In the pause menu the shoulder buttons set the camera zoom: the game does not get them.)
    const bool zoomMenu = port_zoom_menu_active() != 0;
    for (auto button : buttons) {
        if (!remap && zoomMenu && (button.vita == SCE_CTRL_LTRIGGER || (!zoomSessionMenu() && (button.vita == SCE_CTRL_TRIANGLE || button.vita == SCE_CTRL_SELECT)))) continue;
        if (control.buttons & button.vita) pad->buttons |= button.wii;
    }
    stick(control.lx, control.ly, pad->stickX, pad->stickY);
    // Diagnose a controller that never reaches full deflection separately from
    // game-clock slowdown. Aggregates only, no change to input or calibration.
    static const bool rangeLog = [] { const char* e = getenv("GXV_STICK_RANGE"); return e && atoi(e) == 1; }();
    if (rangeLog && port_log_summary) {
        static float peakSquared = 0;
        static unsigned polls = 0, nearFull = 0, blocked = 0;
        const float r2 = pad->stickX * pad->stickX + pad->stickY * pad->stickY;
        if (r2 > peakSquared) peakSquared = r2;
        if (r2 >= 0.95f * 0.95f) ++nearFull;
        if (blockLeftStick.blocked) ++blocked;
        if (++polls == 300) {
            port_log_summary("stick-range: %u physical polls, left peak %.1f%%, at least 95%%: %u, rearm blocked: %u",
                             polls, 100.0 * sqrtf(peakSquared), nearFull, blocked);
            peakSquared = 0;
            polls = nearFull = blocked = 0;
        }
    }
    float rx, ry;
    stick(control.rx, control.ry, rx, ry);
    if (!isfinite(elapsedSeconds)) elapsedSeconds = 0;
    float dt = clamp(elapsedSeconds, 0, 0.05f);
    zoomButtons(commandButtons, dt);
    toggleButton(commandButtons, SCE_CTRL_TRIANGLE, rearToggleArmed, openSettingsRequest);   // settingsnative: was the rear touch hotkey (Square: stick, Select: reach, are gone)
    const bool aiming = (control.buttons & SCE_CTRL_CIRCLE) != 0;
    const bool mouseAimNow = mouseAim.load(std::memory_order_relaxed);
    if (mouseAimNow != mouseAimSeen) { mouseAimSeen = mouseAimNow; mouseHeld = 0; }   // settingsnative: a flip starts the quick pointer from rest
    // freecam31: When perf.cpp's port_right_stick_mode() is linked (real Vita), it is the single source
    // of truth for Settings + PETARI_RSTICK + GXV_FREE_CAM + PS TV defaults (eliminating input/camera desync).
    // When absent (standalone vita_controls oracle tests), fall back to legacy flags.
    const bool hasUnifiedMode = port_right_stick_mode != nullptr;
    const int unifiedMode = hasUnifiedMode ? port_right_stick_mode() : -1;
    const bool usePointer = aiming || (hasUnifiedMode ? (unifiedMode == 2)
                                                      : (rstickPointer || padPointer || (!rstickCamera && !rstickFree && port_stick_pointer_enabled())));
    if (aiming) ++pc.circle;
    const int rawDragMode = port_pointer_drag_mode ? port_pointer_drag_mode() : 0;
    const bool pointerUiActive = port_pointer_on_menus() != 0 || rawDragMode == 4;
    const bool inUiOverlay = zoomMenu || pointerUiActive ||
        (port_settings_native_menu_open && port_settings_native_menu_open()) ||
        (mp_menu_wants_no_idle_pointer && mp_menu_wants_no_idle_pointer() != 0) ||
        (mp_dialog_active && mp_dialog_active());
    if (usePointer) {
        const float cx0 = pointerX, cy0 = pointerY;
        if (aiming && pointerLife <= 0) pointerX = pointerY = 0; // (a fresh aim starts from the middle)
        if (mouseAimNow) {
            // Mouse-style: speed on a curve with acceleration while held (the raw stick: the dead zone is in aim::Step).
            const float aspect = (wide ? 960.0f : 544.0f * 4.0f / 3.0f) / 544.0f;
            port::aim::State st{pointerX, pointerY, mouseHeld};
            const bool moved = port::aim::Step(st, (control.rx - 127.5f) / 127.5f, (127.5f - control.ry) / 127.5f, dt, aspect);
            pointerX = st.x; pointerY = st.y; mouseHeld = st.held;
            if (moved) pointerLife = kPointerSeconds;
        } else if (rx != 0 || ry != 0) {
            pointerX = clamp(pointerX + rx * dt * 2.0f, -1, 1);
            pointerY = clamp(pointerY - ry * dt * 2.0f, -1, 1);
            pointerLife = kPointerSeconds;
        }
        if (aiming) pointerLife = kPointerSeconds;
        pcMove(kSrcStick, cx0, cy0);
    } else {
        mouseHeld = 0;
        const bool freeCam = hasUnifiedMode
            ? (unifiedMode == 0)
            : (!rstickCamera && (rstickFree || (freeCamEnv >= 0 ? (freeCamEnv != 0) : (port_free_camera_enabled && port_free_camera_enabled() != 0))));
        if (freeCam) {
            pad->camX = inUiOverlay ? 0.0f : rx;
            pad->camY = inUiOverlay ? 0.0f : ry;
        } else if (!inUiOverlay) {
            if (rx < -0.5f) pad->buttons |= 0x0001;
            if (rx > 0.5f) pad->buttons |= 0x0002;
            if (ry < -0.6f) pad->buttons |= 0x0004;
            if (ry > 0.6f) pad->buttons |= 0x0008;
        }
    }
    // On the game's 2D menus (file select, pause, yes/no, galaxy maps, the galaxy domes) the left stick and
    // the D-pad move the pointer too and it stays on screen: everything can be chosen with
    // the stick and Cross.
    if (pointerUiActive) {
        float mx = pad->stickX, my = pad->stickY;
        if (control.buttons & SCE_CTRL_LEFT) mx -= 0.7f;
        if (control.buttons & SCE_CTRL_RIGHT) mx += 0.7f;
        if (control.buttons & SCE_CTRL_UP) my += 0.7f;
        if (control.buttons & SCE_CTRL_DOWN) my -= 0.7f;
        const float cx0 = pointerX, cy0 = pointerY;
        if (pointerLife <= 0 && !menuPointer) pointerX = pointerY = 0; // (first shown in the middle)
        pointerX = clamp(pointerX + mx * dt * 1.5f, -1, 1);
        pointerY = clamp(pointerY - my * dt * 1.5f, -1, 1);
        pcMove(kSrcMenu, cx0, cy0);
        pointerLife = kPointerSeconds;
        menuPointer = true;
    } else {
        menuPointer = false;
    }
    SceTouchData touch{};
    const bool contact = touchStarted && (!remap || sampled.caps.frontTouch) && sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) > 0 && touch.reportNum;
    if (blockFront && !contact) blockFront = false;
    const bool down = contact && !blockFront;
    const bool tapJump = touchA && port_tap_jump_enabled();   // settingsnative: Settings > Controls > Tap to Jump (PETARI_TOUCH_A=0 still wins)
    const bool tapConfirm = tapJump || (touchA && inUiOverlay); // UI menus/Settings/dialogs still accept confirm taps when Tap to Jump is off
    pad->touched = down ? 1 : 0;
    const unsigned long long curGameFrame = port_game_frames ? port_game_frames() : 0;
    const int dragMode = (touchA && !talkOrDemoOnScreen()) ? rawDragMode : (rawDragMode == 4 ? 4 : 0);
    if (down) {
        // The pointer's -1..1 spans the game's picture: the middle 4:3 part of the screen unless
        // the picture is stretched.
        const float u = (touch.report[0].x - panel.minDispX) / float(panel.maxDispX - panel.minDispX); // 0..1 across the screen
        const float v = (touch.report[0].y - panel.minDispY) / float(panel.maxDispY - panel.minDispY);
        const float pictureWidth = wide ? 1.0f : (544.0f * 4.0f / 3.0f) / 960.0f;
        pointerLife = kPointerSeconds;
        const float cx0 = pointerX, cy0 = pointerY;
        pointerX = clamp((u - 0.5f) / (0.5f * pictureWidth), -1, 1);
        pointerY = clamp(2.0f * v - 1.0f, -1, 1);
        pcMove(kSrcFront, cx0, cy0);
        if (!touching) {
            touching = true;
            touchMoved = false;
            touchHoldingA = false;
            touchPrevDragMode = 0;
            touchPolls = 0;
            touchStartFrame = curGameFrame;
            touchTime = 0;
            touchX0 = pointerX;
            touchY0 = pointerY;
            holdPulsed = false;
            // Always clear pending tap synthesis on a fresh touch-down so rapid double-taps produce
            // distinct edges instead of merging into a continuous held A.
            tapA = 0; tapReadyFrame = 0; tapWaitTime = 0;
        }
        ++touchPolls;
        touchTime += dt;
        if (fabsf(pointerX - touchX0) > 0.08f || fabsf(pointerY - touchY0) > 0.08f) touchMoved = true;
        // Wait for at least 2 game turns (or 250 ms safety fallback) at the new touch coordinates so stale hover from the
        // previous cursor position never false-latches on the old target even at 30 FPS or brief hitches.
        const bool hoverSettled = port_game_frames
            ? (curGameFrame >= touchStartFrame + 2 || touchTime >= 0.25f)
            : (touchPolls >= 2);
        const bool needsHoverSettleNow = menuPointer || dragMode == 2 || dragMode == 3 || touchPrevDragMode == 2 || touchPrevDragMode == 3;
        // 3.0.4: mode 1 (Sling Pods, Pull Stars, Spider Webs, Bubble Breeze, aim tutorial) latches held A once hover
        // settles; mode 2 (3D Dome / File Select globe over empty space) latches held A only when dragging to spin;
        // mode 3 (hovering a planet/BackButton) never latches drag-A so dragging off a planet spins once clear instead of clicking it.
        if (dragMode == 1 && hoverSettled && (!touchMoved || touchTime <= 0.16f || touchPrevDragMode != 1)) {
            touchHoldingA = true;
        } else if (dragMode == 2 && hoverSettled && touchMoved) {
            touchHoldingA = true;
        }
        if (hoverSettled) touchPrevDragMode = dragMode;
        if (touchHoldingA) {
            pad->buttons |= 0x0800;
        } else if (tapJump && !touchMoved && touchTime >= 0.20f && (!needsHoverSettleNow || hoverSettled)) {
            if (tapCleanOn() && talkOrDemoOnScreen()) {
                if (!holdPulsed) { holdPulsed = true; tapA = 0.10f; tapReadyFrame = 0; tapWaitTime = 0; }  // one press, not a hold
            } else {
                touchHoldingA = true;
                pad->buttons |= 0x0800; // a finger held still: A held (pull stars, dome globe)
            }
        }
    } else if (touching) {
        const bool wasHoldingA = touchHoldingA;
        const bool needsHoverSettle = menuPointer || dragMode == 2 || dragMode == 3 || touchPrevDragMode == 2 || touchPrevDragMode == 3;
        touching = false;
        touchHoldingA = false;
        touchPrevDragMode = 0;
        touchPolls = 0;
        if (tapConfirm && !wasHoldingA && !touchMoved && touchTime < 0.20f) {
            tapA = 0.10f; // a tap: A where it landed
            tapReadyFrame = (needsHoverSettle && port_game_frames) ? (touchStartFrame + 3) : 0;
            tapWaitTime = 0.0f;
        }
    }
    pcFront(contact, contact ? float(touch.report[0].x) : 0.0f, contact ? float(touch.report[0].y) : 0.0f);
    // the rear pad (if chosen): in play only, never with a finger on the front screen
    rearAim(contact || menuPointer || (remap && !sampled.caps.rearTouch), dt);
    if (tapA > 0) {
        const bool ready = !port_game_frames || tapReadyFrame == 0 || curGameFrame >= tapReadyFrame || tapWaitTime >= 0.20f;
        if (ready) {
            pad->buttons |= 0x0800;
            tapA -= dt;
            if (tapA <= 0) { tapA = 0; tapReadyFrame = 0; tapWaitTime = 0; }
        } else {
            tapWaitTime += dt;
        }
    }
    pcTick(dt);
    if (pointerLife > 0) pointerLife -= dt;
    pointerValid = pointerLife > 0;
    pad->pointerValid = pointerValid;
    if (padLean() && ++leanPolls >= 1800 && port_log_summary) {   // (thr24: about every 10-20 s of polling: what GXV_PAD_LEAN saved)
        port_log_summary("pad-lean: GXV_PAD_LEAN=%d: %u polls: port queries %u (answered from the cache %u), rear pad reads skipped %u, motion sensor reads skipped %u",
                         padLean(), leanPolls, leanPortQueries, leanPortHits, leanRearSkips, leanMotionSkips);
        leanPolls = leanPortQueries = leanPortHits = leanRearSkips = leanMotionSkips = 0;
    }
    pad->pointerX = pointerX;
    pad->pointerY = pointerY;
    pad->pointerDist = 1.0f;
    // Tilt-steered levels: "level" is how the console is held when the game starts to steer
    // by tilt, and again whenever Select is pressed there (it has no other use in those levels).
    {
        const bool tiltActive = port_input_tilt_active() != 0;
        if (tiltActive && (!tiltWasActive || (control.buttons & SCE_CTRL_SELECT))) calibrated = false;
        tiltWasActive = tiltActive;
    }
    if (remap ? mappedSpin : (control.buttons & (zoomMenu ? SCE_CTRL_SQUARE : (SCE_CTRL_RTRIGGER | SCE_CTRL_SQUARE)))) {
        // A held shoulder produces shake samples; the game owns spin cooldown.
        float shake = (control.timeStamp / 16000) & 1 ? 2.5f : -2.5f;
        pad->accX = pad->accY = shake;
    }
    // Tilt from the motion sensor, or (no sensor, or "Tilt with: Left stick") from the left stick.
    // GXV_TILT_AUTOSTICK: with the setting on "Sensor", a sensor that is present but dead hands the tilt levels to the left stick (rules in
    // platform/include/port/tilt_autostick.h). The saved setting is never changed; the one-line log says when and why.
    bool autoStickNow = false;
    const bool sensorSource = remap && sampled.caps.motion && !port::tilt::UseStick();
    if (sensorSource && port::tilt::AutoStickEnabled()) {
        const bool tiltLevel = port_input_tilt_active() != 0;
        port::tilt::Sample sample;
        bool leanOk = false;
        if (tiltLevel) readRawAndLean(sample, leanOk);
        sample.stickX = pad->stickX; sample.stickY = pad->stickY;
        int event = 0;
        autoStickNow = autoStick.Step(dt, tiltLevel, true, sample, &event);
        if (event && port_log_summary) {
            if (event == 1) port_log_summary("tilt: the motion sensor's raw readings did not change for %.0f s while the left stick was moved in a tilt level: the left stick steers from now on (setting unchanged; GXV_TILT_AUTOSTICK=0 turns this off)", (double)autoStickLimitSeconds);
            else if (event == 2) port_log_summary("tilt: left stick held full for %.1f s with no response from the motion sensor: the left stick steers for this level (setting unchanged)", (double)port::tilt::kPushSeconds);
            else port_log_summary("tilt: the motion sensor answered again: the sensor steers");
        }
    }
    const bool hasMotion = usedSelect ? sampled.caps.motion : motionStarted;
    const bool hasTiltFallback = usedSelect ? sampled.caps.tiltFallback : !motionStarted;
    if ((!remap && hasMotion) || (sensorSource && !autoStickNow)) {
        if ((padLean() & 4) && !port_input_tilt_active()) ++leanMotionSkips;   // (thr24 GXV_PAD_LEAN bit 4: nothing reads the tilt outside a tilt level, see padLean)
        else motion(pad);
    }
    else if ((hasTiltFallback || hasMotion) && port_input_tilt_active()) {
        // Same gravity interface as motion; WPAD retains the level's neutral pitch.
        const float x = pad->stickX * 0.65f, z = pad->stickY * 0.65f;
        pad->tilted = 1; pad->downX = x; pad->downZ = z;
        pad->downY = -sqrtf(fmaxf(0, 1.0f - x*x - z*z));
        port::tilt::Scale(pad->downX, pad->downY, pad->downZ, port::tilt::Percent());
        pad->stickX = pad->stickY = 0;
    }
}

namespace {
constexpr unsigned kMultipadRefreshPolls = 60u;
struct MultipadSlots {
    int ports[4] = {-1, -1, -1, -1};
    unsigned types[4] = {0, 0, 0, 0};
    unsigned polls = kMultipadRefreshPolls;
    bool valid = false;
    int cachedMirrorPort = -1;
    float ptrX[4] = {0.f, 0.f, 0.f, 0.f};
    float ptrY[4] = {0.f, 0.f, 0.f, 0.f};
    float ptrLife[4] = {0.f, 0.f, 0.f, 0.f};
    uint64_t lastPollUs[4] = {0, 0, 0, 0};
    int lastPort[4] = {-1, -1, -1, -1};
};
MultipadSlots sMultipad;

void RefreshSlots(bool force) {
    const int mirrorPort = extMirrorPort.load(std::memory_order_relaxed);
    if (!force && sMultipad.valid && sMultipad.cachedMirrorPort == mirrorPort &&
        sMultipad.polls < kMultipadRefreshPolls) {
        ++sMultipad.polls;
        return;
    }
    SceCtrlPortInfo info{};
    if (sceCtrlGetControllerPortInfo(&info) < 0) {
        sMultipad.valid = false;
        sMultipad.polls = kMultipadRefreshPolls;
        return;
    }
    for (int i = 0; i < 4; ++i) {
        sMultipad.ports[i] = -1;
        sMultipad.types[i] = 0;
    }
    int used[5] = {};
    int slot = 0;
    auto takePort = [&](int portIdx) {
        if (portIdx < 0 || portIdx >= 5 || used[portIdx] || slot >= 4) return;
        // Never bind P1's handheld DS3/DS4 mirror port to a 2P/multiplayer slot.
        if (slot > 0 && portIdx == mirrorPort) return;
        used[portIdx] = 1;
        sMultipad.ports[slot] = portIdx;
        sMultipad.types[slot] = info.port[portIdx];
        ++slot;
    };
    if (info.port[0] == SCE_CTRL_TYPE_PHY) takePort(0);
    if (info.port[0] == SCE_CTRL_TYPE_VIRT && !isVitaTvModel())   // (MiniVitaTV: the built-in pad is slot 0, as in selectRaw, so a DS3/DS4 is P2)
        for (int i = 1; i < 5; ++i)
            if (info.port[i] == SCE_CTRL_TYPE_PHY) takePort(i);
    for (int i = 1; i < 5; ++i) {
        if (info.port[i] == SCE_CTRL_TYPE_DS3 || info.port[i] == SCE_CTRL_TYPE_DS4) takePort(i);
    }
    for (int i = 1; i < 5; ++i) {
        if (info.port[i] == SCE_CTRL_TYPE_PHY) takePort(i);
    }
    if (info.port[0] == SCE_CTRL_TYPE_DS3 || info.port[0] == SCE_CTRL_TYPE_DS4) takePort(0);
    for (int i = 1; i < 5; ++i) {
        if (info.port[i] != SCE_CTRL_TYPE_UNPAIRED && info.port[i] != SCE_CTRL_TYPE_VIRT) takePort(i);
    }
    sMultipad.cachedMirrorPort = mirrorPort;
    sMultipad.polls = 0;
    sMultipad.valid = true;
}
}  // namespace

extern "C" int port_vita_input_poll_slot(int slot, PortPadState* out) {
    if (!out || slot < 0 || slot >= 4) return 0;
    *out = {};
    if (slot == 0) {
        port_vita_input_poll(0.0f, out);
        return out->connected;
    }
    if (!ctrlExtEnabled()) return 0;
    RefreshSlots(false);
    int port = sMultipad.ports[slot];
    if (port < 0) {
        sMultipad.ptrLife[slot] = 0.0f;
        sMultipad.lastPollUs[slot] = 0;
        sMultipad.lastPort[slot] = -1;
        return 0;
    }
    SceCtrlData ctrl{};
    if (sceCtrlPeekBufferPositive2(port, &ctrl, 1) <= 0) {
        RefreshSlots(true);
        port = sMultipad.ports[slot];
        if (port < 0 || sceCtrlPeekBufferPositive2(port, &ctrl, 1) <= 0) {
            sMultipad.ptrLife[slot] = 0.0f;
            sMultipad.lastPollUs[slot] = 0;
            sMultipad.lastPort[slot] = -1;
            return 0;
        }
    }
    if (sMultipad.lastPort[slot] != port) {
        sMultipad.lastPort[slot] = port;
        sMultipad.ptrLife[slot] = 0.0f;
        sMultipad.lastPollUs[slot] = 0;
    }
#ifdef __vita__
    const uint64_t nowUs = sceKernelGetProcessTimeWide();
#else
    const uint64_t nowUs = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
    float slotDt = 1.0f / 60.0f;
    if (sMultipad.lastPollUs[slot] != 0 && nowUs >= sMultipad.lastPollUs[slot]) {
        slotDt = clamp(static_cast<float>(nowUs - sMultipad.lastPollUs[slot]) * 1e-6f, 0.0f, 0.05f);
    }
    sMultipad.lastPollUs[slot] = nowUs;

    out->connected = 1;
    // In VitaSDK <psp2common/ctrl.h>, SCE_CTRL_L2 == SCE_CTRL_LTRIGGER (0x100) and
    // SCE_CTRL_R2 == SCE_CTRL_RTRIGGER (0x200). On Positive2 reads, PHY handheld shoulders
    // report LTRIGGER/RTRIGGER (0x100/0x200), whereas DS3/DS4 report L1/R1 (0x400/0x800)
    // plus L2/R2 (0x100/0x200). Branch on slot type so DS3/DS4 R2 only shoots Star Bits (B)
    // and never triggers Spin (shakeActive), while PHY R shoulder triggers Spin cleanly.
    const bool slotIsPhy = (sMultipad.types[slot] == SCE_CTRL_TYPE_PHY);
    const struct { unsigned vita, wii; } buttons[] = {
        {SCE_CTRL_CROSS, 0x0800}, {SCE_CTRL_CIRCLE, 0x0400},
        {SCE_CTRL_L1, 0x2000}, {SCE_CTRL_L2, 0x2000},
        {SCE_CTRL_TRIANGLE, 0x4000}, {SCE_CTRL_START, 0x0010},
        {SCE_CTRL_SELECT, 0x1000}, {SCE_CTRL_LEFT, 0x0001},
        {SCE_CTRL_RIGHT, 0x0002}, {SCE_CTRL_DOWN, 0x0004}, {SCE_CTRL_UP, 0x0008}
    };
    for (const auto& b : buttons) {
        if (ctrl.buttons & b.vita) out->buttons |= b.wii;
    }
    if (!slotIsPhy && (ctrl.buttons & SCE_CTRL_R2)) out->buttons |= 0x0400;
    float lx = 0.0f, ly = 0.0f;
    stick(ctrl.lx, ctrl.ly, lx, ly);
    float rx = 0.0f, ry = 0.0f;
    stick(ctrl.rx, ctrl.ry, rx, ry);
    out->stickX = lx;
    out->stickY = ly;
    const float aimX = (fabsf(rx) >= fabsf(lx)) ? rx : lx;
    const float aimY = (fabsf(ry) >= fabsf(ly)) ? ry : ly;
    sMultipad.ptrX[slot] = clamp(sMultipad.ptrX[slot] + aimX * slotDt * 1.5f, -1.0f, 1.0f);
    sMultipad.ptrY[slot] = clamp(sMultipad.ptrY[slot] - aimY * slotDt * 1.5f, -1.0f, 1.0f);
    const unsigned shakeMask = slotIsPhy
        ? (SCE_CTRL_SQUARE | SCE_CTRL_RTRIGGER | SCE_CTRL_R1)
        : (SCE_CTRL_SQUARE | SCE_CTRL_R1);
    const bool shakeActive = (ctrl.buttons & shakeMask) != 0;
    if (aimX != 0.0f || aimY != 0.0f || out->buttons != 0 || shakeActive) {
        sMultipad.ptrLife[slot] = kPointerSeconds;
    } else if (sMultipad.ptrLife[slot] > 0.0f) {
        sMultipad.ptrLife[slot] = fmaxf(0.0f, sMultipad.ptrLife[slot] - slotDt);
    }
    out->pointerValid = (sMultipad.ptrLife[slot] > 0.0f) ? 1 : 0;
    out->pointerX = sMultipad.ptrX[slot];
    out->pointerY = sMultipad.ptrY[slot];
    out->pointerDist = 1.0f;
    if (shakeActive) {
        const float shake = ((ctrl.timeStamp / 16000u) & 1u) ? 2.5f : -2.5f;
        out->accX = out->accY = shake;
    }
    return 1;
}

extern "C" void port_vita_input_shutdown(void) {
    stopRumbleIfActive();
    extMirrorPort.store(-1, std::memory_order_relaxed);
    extMirrorType = 0;
    if (motionStarted) sceMotionStopSampling();
    if (touchStarted) sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_STOP);
    if (rearStarted) sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_STOP);
    motionStarted = touchStarted = rearStarted = false;
}
