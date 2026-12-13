// Wii remote (WPAD) and KPAD emulation fed by the port input layer.
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <mutex>

#include "port/input.h"
#include "port/port.h"
#include "port/diagnostics.h"
#include "revolution/kpad.h"
#include "revolution/wpad.h"

static std::mutex sInputMutex;
static PortPadState sPad[4];
static int sRumble[4];
static u32 sPrevHold[4];
// Buttons that went down since the game last read the pad.  The game samples the pad once per turn, and a turn can run long
// (a stage load, a first-time draw: 50-400 ms); a tap that begins and ends inside one would never be seen.  The next read
// reports such a button as held once, so the game sees the press and, on the read after, the release.
static u32 sPressedSinceRead[4];
// The same for a shake (the handhelds' Square and R press: the port sets the remote's acceleration while the button is down).
// Mario's spin is a swing the game sees as the remote's acceleration changing between two reads; a press that began and
// ended between two reads left no sample and no spin.  GXV_SHAKE_LATCH=1 (read once, default off): the next read reports the
// acceleration of a shake that started since the last read once, even if it has stopped.
static float sShakeSinceRead[4][3];
static bool sShakeLatched[4];
static bool shakeLatchOn() {
    static const bool on = [] { const char* e = getenv("GXV_SHAKE_LATCH"); return e && e[0] == '1'; }();
    return on;
}
// GXV_SHAKE_PULSE=1 (read once, default off): the host's shake (the handhelds' Square and R press, a script's SPIN, the VR gesture:
// an acceleration that is nonzero while the button is down) is turned into pulses counted in game updates (KPADReads), not in
// controller time.  The game's swing test (WPadHVSwing::updateSwing) compares the acceleration of this read with the one 20 reads
// earlier and calls it a swing from 1.0 g; Mario spins on the rising edge of that (MarioActor::updateControllerSwing), but not
// until 10 updates after the last A or B trigger (the game's cooldown, _F1C).  A press then gives:
//  - one pulse of 20 reads at full strength: the swing holds for 40 reads (20, and the 20 after, when the read 20 back is the
//    pulse), with a single rising edge and no echo of one after the pulse (a shorter pulse swung twice, 20 reads apart);
//  - its start held back until 10 reads after the last A or B (a spin asked for just after a jump or a Star Bit throw was
//    swallowed by the cooldown and came 20 reads late, from that echo), and until 41 reads after the last pulse started
//    (the swing is then quiet for a read, so that the edge exists);
//  - for as long as the button stays down, one more pulse every 84 reads (the spin interval is 79 updates).
static const int kPulseReads = 20;        // swing: acceleration differs from 20 reads back
static const int kPulseCooldownAB = 10;   // MarioActor::updateControllerSwing: _F1C = 10 at an A or B trigger
static const int kPulseQuietAfter = 41;   // a read of rest after the swing's 40 reads, then the next pulse's first read
static const int kPulseRepeat = 84;       // while held: MarioActor's spin interval (mSpinIntervalTime 45 + 34) plus a few updates
static const float kPulseMinNorm = 2.0f;  // the swing test needs 1.0 g
static bool shakePulseOn() {
    static const bool on = [] { const char* e = getenv("GXV_SHAKE_PULSE"); return e && e[0] == '1'; }();
    return on;
}
static bool sShakeRise[4];          // the host's shake began since the last read
static float sShakeAmp[4][3];       // its strength (positive), as the host last set it
static int sPulseAge[4] = {1000, 1000, 1000, 1000};   // reads since the last pulse began
static int sReadsSinceAB[4] = {1000, 1000, 1000, 1000};
static bool sPulsePending[4];
static WPADConnectCallback sConnectCb[4];
static WPADExtensionCallback sExtCb[4];
static bool sConnectedReported[4];
static int sReportedExtension[4];
static int sExtRefresh[4];                  // KPADReads since the Nunchuk was last reported
static const int kExtRefreshReads = 30;

extern "C" void port_input_request_pause(void);
extern "C" unsigned long long port_gx_recording_frame(void);
extern "C" int port_handheld(void);

// Input-to-picture latency, logged for the first presses of a run on a handheld (PETARI_LATLOG=1 elsewhere): when the poll
// thread saw the press, when the game's pad read took it, and when the back end had finished the first picture drawn after
// that read.  (The display then shows it at the next refresh or two: add 17-33 ms.)
static std::atomic<int64_t> sLatPollNs{0}, sLatReadNs{0};
static std::atomic<unsigned long long> sLatFrame{0};  // the picture that carries the press: shown count that completes it
static unsigned sLatLogged;
static const u32 kLatButtons = 0x0800 | 0x0400 | 0x2000 | 0x4000 | 0x0001 | 0x0002;  // A B Z C 1 2
static bool latLogOn() {
    if (!PORT_RUNTIME_DIAGNOSTICS) return false;
    static const bool on = port_handheld() != 0 || getenv("PETARI_LATLOG") != nullptr;
    return on;
}

// GXV_LATENCY24 (latency24): when the pad state the game reads was sampled. The poll thread's sample time (port_input_set, channel 0), the sample
// time of the state the game's last KPADRead of channel 0 returned (the picture the game draws next shows what that read did; the display
// callback measures pad sample to flip from it, vgx_galaxy.cpp port_vgx_present_turn / vgx_host_galaxy_vita.cpp), the age of the sample at
// each read, and the host's resampler: a function the host registers (entry.cpp PadResample) that polls the pad once more on the game
// thread right before the read, so that the game's state is as fresh as the system's own sample (GXV_LATENCY24_PAD).
static std::atomic<int64_t> sPadSampleNs{0}, sReadSampleNs{0};
static std::atomic<void (*)(void)> sResample{nullptr};
static std::atomic<uint64_t> sAgeReads{0}, sAgeSumNs{0}, sAgeMaxNs{0}, sAgeResamples{0};
extern "C" void port_input_set_resampler(void (*fn)(void)) { sResample.store(fn, std::memory_order_release); }
extern "C" int64_t port_input_read_sample_ns(void) { return sReadSampleNs.load(std::memory_order_relaxed); }
extern "C" void port_input_note_resample(void) { sAgeResamples.fetch_add(1, std::memory_order_relaxed); }
// The reads since the last call: how many, the mean and the largest age of the state at the read (ms), how many were preceded by a resample.
extern "C" void port_input_age_take(unsigned* reads, double* meanMs, double* maxMs, unsigned* resamples) {
    const uint64_t n = sAgeReads.exchange(0, std::memory_order_relaxed), sum = sAgeSumNs.exchange(0, std::memory_order_relaxed);
    const uint64_t mx = sAgeMaxNs.exchange(0, std::memory_order_relaxed), rs = sAgeResamples.exchange(0, std::memory_order_relaxed);
    *reads = static_cast<unsigned>(n);
    *meanMs = n ? sum / 1e6 / static_cast<double>(n) : 0.0;
    *maxMs = mx / 1e6;
    *resamples = static_cast<unsigned>(rs);
}

// (firstuse24: GXV_PLAYERWARM / "first-use:" log) when the pad of channel 0 last had a button down or the stick away from the middle:
// the renderer's player-action list records the programs a draw has to link in the few seconds after that, because those are the ones
// Mario's run / jump / spin effects need (they are linked by the first draw that has them, a 20-300 ms hitch).
static std::atomic<int64_t> sLastActiveNs{0};
extern "C" int64_t port_player_input_age_ms(void) {
    const int64_t at = sLastActiveNs.load(std::memory_order_relaxed);
    if (at == 0) return -1;
    return (port_host_time_ns() - at) / 1000000;
}

extern "C" int port_xskip_test_a(void) __attribute__((weak));  // (xskip27: platform/src/port/xskip.cpp)
extern "C" void port_input_set(int chan, const PortPadState* stateIn) {
    if (chan < 0 || chan >= 4) {
        return;
    }
    // (xskip27, PETARI_XSKIP_TEST) the harness's press of A, on top of the real pad: the rising edge and the hold are the game's own reads of it
    PortPadState testPad;
    const PortPadState* state = stateIn;
    if (chan == 0 && port_xskip_test_a && port_xskip_test_a()) {
        testPad = *stateIn;
        testPad.connected = 1;
        testPad.buttons |= 0x0800;
        state = &testPad;
    }
    if (chan == 0 && state->connected &&
        ((state->buttons & 0xFFFF) != 0 || __builtin_fabsf(state->stickX) > 0.3f || __builtin_fabsf(state->stickY) > 0.3f ||
         __builtin_fabsf(state->camX) > 0.2f || __builtin_fabsf(state->camY) > 0.2f))
        sLastActiveNs.store(port_host_time_ns(), std::memory_order_relaxed);
    if (chan == 0) sPadSampleNs.store(port_host_time_ns(), std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(sInputMutex);
    const uint32_t kPlusMinus = 0x0010 | 0x1000;
    if (chan == 0 && state->connected && (state->buttons & kPlusMinus & ~sPad[0].buttons)) {
        port_input_request_pause();
    }
    const u32 risen = state->buttons & ~sPad[chan].buttons & 0xFFFF;
    sPressedSinceRead[chan] |= risen;
    if (shakePulseOn()) {
        const bool shaking = state->accX != 0.0f || state->accY != 0.0f || state->accZ != 0.0f;
        const bool wasShaking = sPad[chan].accX != 0.0f || sPad[chan].accY != 0.0f || sPad[chan].accZ != 0.0f;
        if (shaking) {
            sShakeAmp[chan][0] = __builtin_fabsf(state->accX);
            sShakeAmp[chan][1] = __builtin_fabsf(state->accY);
            sShakeAmp[chan][2] = __builtin_fabsf(state->accZ);
        }
        if (shaking && !wasShaking) sShakeRise[chan] = true;
    } else if (shakeLatchOn()) {
        const bool shaking = state->accX != 0.0f || state->accY != 0.0f || state->accZ != 0.0f;
        const bool wasShaking = sPad[chan].accX != 0.0f || sPad[chan].accY != 0.0f || sPad[chan].accZ != 0.0f;
        if (shaking && !wasShaking) {
            sShakeSinceRead[chan][0] = state->accX;
            sShakeSinceRead[chan][1] = state->accY;
            sShakeSinceRead[chan][2] = state->accZ;
            sShakeLatched[chan] = true;
        }
    }
    if (chan == 0 && (risen & kLatButtons) && sLatFrame.load(std::memory_order_relaxed) == 0 && latLogOn()) {
        sLatPollNs.store(port_host_time_ns(), std::memory_order_relaxed);
    }
    sPad[chan] = *state;
}

extern "C" int port_input_rumble(int chan) { return (chan >= 0 && chan < 4) ? sRumble[chan] : 0; }

extern "C" int port_input_real_a(void) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    return sPad[0].connected && (sPad[0].buttons & 0x0800) ? 1 : 0;
}

// A pause request: each press of + or - on controller 0 (the VR
// controllers' Menu and X), see compat.h.
static std::atomic<int64_t> sPauseRequestAt{0};

extern "C" void port_input_request_pause(void) { sPauseRequestAt.store(port_host_time_ns()); }

extern "C" int port_input_take_pause_request(void) {
    int64_t at = sPauseRequestAt.load();
    if (at == 0 || port_host_time_ns() - at > 1500000000ll) return 0;
    return sPauseRequestAt.compare_exchange_strong(at, 0) ? 1 : 0;
}

extern "C" void port_input_discard_pause_request(void) { sPauseRequestAt.store(0); }

extern "C" void port_input_settings_rearm(void) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    const int connected = sPad[0].connected;
    sPad[0] = {};
    sPad[0].connected = connected;
    sPressedSinceRead[0] = 0;
    sShakeLatched[0] = false;
    sShakeRise[0] = false;
    sPulsePending[0] = false;
    sPulseAge[0] = sReadsSinceAB[0] = 1000;
    sPrevHold[0] = 0;
    sPauseRequestAt.store(0);
    sLatPollNs.store(0);
    sLatReadNs.store(0);
    sLatFrame.store(0);
}

// The camera's turns swapped (the invert_camera setting), see compat.h.
// Mask bits (freecam31): bit 0 = invert X (Left/Right, 3.0 compatible), bit 1 = invert Y (Up/Down).
static std::atomic<int> sCameraInverted{0};
static std::atomic<int> sCameraInvertMask{0};

extern "C" void port_input_set_camera_inverted(int inverted) {
    const int on = inverted ? 1 : 0;
    sCameraInverted.store(on, std::memory_order_relaxed);
    sCameraInvertMask.store(on ? 1 : 0, std::memory_order_relaxed);
}

extern "C" int port_input_camera_inverted(void) { return sCameraInverted.load(std::memory_order_relaxed); }

extern "C" void port_input_set_camera_invert_mask(int mask) {
    const int m = mask & 3;
    sCameraInvertMask.store(m, std::memory_order_relaxed);
    sCameraInverted.store((m & 1) ? 1 : 0, std::memory_order_relaxed);
}

extern "C" int port_input_camera_invert_mask(void) { return sCameraInvertMask.load(std::memory_order_relaxed); }

extern "C" void port_input_cam_stick(float* outX, float* outY) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    const bool ok = sPad[0].connected != 0;
    if (outX) *outX = ok ? sPad[0].camX : 0.0f;
    if (outY) *outY = ok ? sPad[0].camY : 0.0f;
}

static std::atomic<int64_t> sTiltUsedAt{0};
static std::atomic<float> sTiltNeutralPitch{0.0f};

extern "C" void port_input_use_tilt(float neutralPitchDeg) {
    sTiltNeutralPitch.store(neutralPitchDeg);
    sTiltUsedAt.store(port_host_time_ns());
}

// Is the game steering by tilt at the moment (a rolling ball, a ray, a bubble...)? For a host
// whose tilt sensor has no fixed "level": it takes the grip at that moment as level.
// The title screen's "press A and B": START (+) or a finger on the touch screen also starts the game
// (TitleSequenceProduct::exeLogoDisplay). Only the first controller counts.
extern "C" int port_title_confirm(void) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    return sPad[0].connected && ((sPad[0].buttons & 0x0010) || sPad[0].touched) ? 1 : 0;
}

// MP3 vitabtn: a finger is on the front screen right now (the multiplayer menus choose rows and heads by touch, and a touch shows your pointer to the others).
extern "C" int port_input_touched(void) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    return sPad[0].connected && sPad[0].touched ? 1 : 0;
}

extern "C" int port_input_tilt_active(void) {
    const int64_t at = sTiltUsedAt.load();
    return at != 0 && port_host_time_ns() - at < 500000000;
}

// Gravity as the remote's accelerometer reads it, in g.  KPAD's axes: x left,
// y out of the button face, z where the remote points; held level, (0, -1, 0)
// (KPADReset).  The game turns these into its own (WPadAcceleration::update:
// x = -acc.x, y = acc.z, z = -acc.y).  While the game steers by tilt the
// remote is the right controller pitched up by the neutral angle, so holding
// the controller level gives the grip the game asks for; otherwise the remote
// is held level, and aiming the laser never moves it.
static Vec remoteGravity(const PortPadState& s) {
    Vec g = {0.0f, -1.0f, 0.0f};
    if (port_host_time_ns() - sTiltUsedAt.load() >= 500000000) {  // 0.5 s
        return g;
    }
    // A controller whose orientation is unknown counts as held level.
    Vec down = s.tilted ? Vec{s.downX, s.downY, s.downZ} : Vec{0.0f, -1.0f, 0.0f};
    float p = sTiltNeutralPitch.load() * (3.14159265f / 180.0f);
    float c = __builtin_cosf(p), sn = __builtin_sinf(p);
    g.x = -down.x;
    g.y = down.y * c - down.z * sn;
    g.z = down.z * c + down.y * sn;
    return g;
}

static PortPadState snapshot(int chan) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    return sPad[chan];
}

// The state for a KPADRead: the current one, plus the buttons pressed (and maybe released) since the last read.
static PortPadState snapshotForRead(int chan, u32* pressedSince) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    *pressedSince = sPressedSinceRead[chan];
    sPressedSinceRead[chan] = 0;
    PortPadState s = sPad[chan];
    if (sShakeLatched[chan]) {
        sShakeLatched[chan] = false;
        if (s.accX == 0.0f && s.accY == 0.0f && s.accZ == 0.0f) {  // (it began and ended between two reads)
            s.accX = sShakeSinceRead[chan][0];
            s.accY = sShakeSinceRead[chan][1];
            s.accZ = sShakeSinceRead[chan][2];
        }
    }
    return s;
}

// GXV_SHAKE_PULSE: the acceleration this read reports for the host's shake `held` (rise: it began since the last read), given
// whether the read carries an A or B trigger.  Returns true and fills `acc` (the offset to the resting acceleration) while a
// pulse's reads go by.
static bool shakePulseRead(int chan, bool held, bool abTrigger, float acc[3]) {
    std::lock_guard<std::mutex> lk(sInputMutex);
    const bool rise = sShakeRise[chan];
    sShakeRise[chan] = false;
    sReadsSinceAB[chan] = abTrigger ? 0 : (sReadsSinceAB[chan] < 1000 ? sReadsSinceAB[chan] + 1 : 1000);
    if (rise) sPulsePending[chan] = true;
    if (sPulseAge[chan] < 1000) ++sPulseAge[chan];  // (this read's place in the pulse: 0 is its first)
    const bool want = sPulsePending[chan] || (held && sPulseAge[chan] >= kPulseRepeat);
    if (want && sReadsSinceAB[chan] >= kPulseCooldownAB && sPulseAge[chan] >= kPulseQuietAfter) {
        sPulseAge[chan] = 0;
        sPulsePending[chan] = false;
    }
    if (sPulseAge[chan] >= kPulseReads) return false;
    float norm = __builtin_sqrtf(sShakeAmp[chan][0] * sShakeAmp[chan][0] + sShakeAmp[chan][1] * sShakeAmp[chan][1] + sShakeAmp[chan][2] * sShakeAmp[chan][2]);
    float scale = 1.0f;
    if (norm <= 0.0f) { acc[0] = acc[1] = 2.5f; acc[2] = 0.0f; return true; }
    if (norm < kPulseMinNorm) scale = kPulseMinNorm / norm;
    for (int i = 0; i < 3; ++i) acc[i] = sShakeAmp[chan][i] * scale;
    return true;
}

static u32 wpadDevType(int chan) {
    // Channel 1 (Co-Star Luma) is a bare Wii Remote (no Nunchuk required).
    return chan == 1 ? WPAD_DEV_CORE : WPAD_DEV_FREESTYLE;
}

// Synchronizes hotplug connect/disconnect transitions across all 4 channels so a newly
// connected pad (e.g. chan 1 Co-Star Luma) fires its connect callback even if only chan 0 is polled.
static void sync_hotplug() {
    struct Pending {
        WPADConnectCallback cb = nullptr;
        s32 err = WPAD_ERR_NONE;
    } events[4];
    {
        std::lock_guard<std::mutex> lk(sInputMutex);
        for (int i = 0; i < 4; ++i) {
            const bool connected = sPad[i].connected != 0;
            if (connected != sConnectedReported[i]) {
                // A change nobody has been told about stays pending until the game has registered its callback (issue 36).
                if (sConnectCb[i] || !connected) {
                    sConnectedReported[i] = connected;
                    if (!connected) {
                        sReportedExtension[i] = 0;
                    }
                    if (sConnectCb[i]) {
                        events[i].cb = sConnectCb[i];
                        events[i].err = connected ? WPAD_ERR_NONE : WPAD_ERR_NO_CONTROLLER;
                    }
                }
            }
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (events[i].cb) {
            events[i].cb(i, events[i].err);
        }
    }
}

// Reports connection and Nunchuk changes through the registered callbacks,
// as the Bluetooth stack does.  Runs on the game thread from KPADRead.
static void pollConnection(int chan, const PortPadState& s) {
    const bool connected = s.connected != 0;
    if (chan == 0 || connected != sConnectedReported[chan]) {
        sync_hotplug();
    }
    if (connected && sConnectedReported[chan] && sExtCb[chan]) {
        // The Nunchuk is the handheld's own stick: always there while the pad is.  The game keeps "Nunchuk present" only from the
        // last callback and clears it when it handles a disconnect, so the report is repeated about every half second.  The callback
        // only sets that flag, so repeating it is harmless, and a state lost any other way heals itself.
        if (!sReportedExtension[chan] || ++sExtRefresh[chan] >= kExtRefreshReads) {
            sReportedExtension[chan] = 1;
            sExtRefresh[chan] = 0;
            sExtCb[chan](chan, static_cast<s32>(wpadDevType(chan)));
        }
    }
}

extern "C" {

// ---------------------------------------------------------------------------
// WPAD
// ---------------------------------------------------------------------------
s32 WPADProbe(s32 chan, u32* type) {
    if (chan < 0 || chan >= 4) {
        if (type) *type = WPAD_DEV_NOT_FOUND;
        return WPAD_ERR_NO_CONTROLLER;
    }
    sync_hotplug();
    PortPadState s = snapshot(chan);
    if (!s.connected) {
        if (type) *type = WPAD_DEV_NOT_FOUND;
        return WPAD_ERR_NO_CONTROLLER;
    }
    if (type) *type = wpadDevType(chan);
    return WPAD_ERR_NONE;
}

void WPADControlMotor(s32 chan, u32 command) {
    if (chan >= 0 && chan < 4) {
        sRumble[chan] = command == WPAD_MOTOR_RUMBLE;
    }
}

s32 WPADControlSpeaker(s32 chan, u32, WPADCallback cb) {
    if (cb) cb(chan, WPAD_ERR_NONE);
    return WPAD_ERR_NONE;
}
// The remote speaker is emulated: the game's speaker PCM is captured at the
// encoder (WENCGetEncodeData) and mixed into the main audio output.
//
// It stays on everywhere by default: some sounds exist only as remote-speaker sounds (no TV-side fallback), and the maintainer wants
// them through the console's own speakers, not lost.  PETARI_REMOTE_SPEAKER=0 turns it off (reported at volume 0, the state
// of a Wii whose remote speaker is turned all the way down: MR::startCSSound then plays the TV-side fallback SE, e.g.
// SE_SY_CS_FEED_PIECE, at full quality through the DSP mix, and the sounds without one are silent); =1 forces it on.  What is
// mixed in is cleaned up in aaudio_out.cpp (jitter buffer, fades, Catmull-Rom, 2.8 kHz low-pass), since the raw 6 kHz PCM with
// its bursts and gaps sat on the music as a lo-fi, aliased copy.
extern "C" int port_remote_speaker_enabled(void) {
    static const int on = [] {
        const char* e = getenv("PETARI_REMOTE_SPEAKER");
        if (e && *e) return e[0] != '0' ? 1 : 0;
        return 1;
    }();
    return on;
}
BOOL WPADCanSendStreamData(s32 chan) { return chan == 0 && snapshot(0).connected; }
s32 WPADSendStreamData(s32, void*, u16) { return WPAD_ERR_NONE; }
BOOL WPADIsSpeakerEnabled(s32 chan) { return chan == 0 && snapshot(0).connected; }
u8 WPADGetSpeakerVolume(void) { return port_remote_speaker_enabled() ? 0x60 : 0; }
void WPADDisconnect(s32) {}

s32 WPADGetInfoAsync(s32 chan, WPADInfo* info, WPADCallback cb) {
    if (chan < 0 || chan >= 4) {
        if (cb) cb(chan, WPAD_ERR_NO_CONTROLLER);
        return WPAD_ERR_NO_CONTROLLER;
    }
    if (info) {
        memset(info, 0, sizeof(*info));
        info->battery = 4;
        info->led = 1u << chan;
        info->nearempty = 0;
    }
    if (cb) cb(chan, snapshot(chan).connected ? WPAD_ERR_NONE : WPAD_ERR_NO_CONTROLLER);
    return WPAD_ERR_NONE;
}

u8 WPADGetSensorBarPosition(void) { return 0; }  // above the screen
u32 WPADGetWorkMemorySize(void) { return 0x10000; }
void WPADRegisterAllocator(WPADAlloc, WPADFree) {}
void WPADSetAutoSleepTime(u8) {}

WPADConnectCallback WPADSetConnectCallback(s32 chan, WPADConnectCallback cb) {
    if (chan < 0 || chan >= 4) return nullptr;
    std::lock_guard<std::mutex> lk(sInputMutex);
    WPADConnectCallback old = sConnectCb[chan];
    sConnectCb[chan] = cb;
    // Never invoke `cb` synchronously here: WPadHolder::WPadHolder() registers WPad::connectCallback
    // before GameSystemObjHolder::mWPadHolder is assigned, so calling cb synchronously dereferences
    // a NULL WPadHolder*. Reset sConnectedReported[chan] so the next KPADRead / WPADProbe fires
    // sync_hotplug() safely once WPadHolder construction completes.
    sConnectedReported[chan] = false;
    sReportedExtension[chan] = 0;
    return old;
}

WPADExtensionCallback WPADSetExtensionCallback(s32 chan, WPADExtensionCallback cb) {
    if (chan < 0 || chan >= 4) return nullptr;
    std::lock_guard<std::mutex> lk(sInputMutex);
    WPADExtensionCallback old = sExtCb[chan];
    sExtCb[chan] = cb;
    return old;
}

// ---------------------------------------------------------------------------
// KPAD
// ---------------------------------------------------------------------------
void KPADInit(void) {}
void KPADReset(void) { memset(sPrevHold, 0, sizeof(sPrevHold)); }
void KPADSetAccParam(s32, f32, f32) {}
void KPADSetBtnRepeat(s32, f32, f32) {}
void KPADSetDistParam(s32, f32, f32) {}
void KPADSetHoriParam(s32, f32, f32) {}
void KPADSetPosParam(s32, f32, f32) {}
void KPADSetSensorHeight(s32, f32) {}

s32 KPADRead(s32 chan, KPADStatus samples[], u32 length) {
    if (chan < 0 || chan >= 4 || length == 0) {
        return 0;
    }
    u32 pressedSince = 0;
    if (chan == 0) {
        if (void (*resample)(void) = sResample.load(std::memory_order_acquire)) resample();  // (GXV_LATENCY24_PAD: the freshest sample)
    }
    PortPadState s = snapshotForRead(chan, &pressedSince);
    if (chan == 0) {
        const int64_t sampled = sPadSampleNs.load(std::memory_order_relaxed), now = port_host_time_ns();
        sReadSampleNs.store(sampled, std::memory_order_relaxed);
        if (sampled > 0 && now >= sampled) {
            const uint64_t age = static_cast<uint64_t>(now - sampled);
            sAgeReads.fetch_add(1, std::memory_order_relaxed);
            sAgeSumNs.fetch_add(age, std::memory_order_relaxed);
            uint64_t seen = sAgeMaxNs.load(std::memory_order_relaxed);
            while (age > seen && !sAgeMaxNs.compare_exchange_weak(seen, age, std::memory_order_relaxed)) {}
        }
    }
    pollConnection(chan, s);
    KPADStatus* k = &samples[0];
    memset(k, 0, sizeof(*k));
    if (!s.connected) {
        k->wpad_err = WPAD_ERR_NO_CONTROLLER;
        k->dev_type = WPAD_DEV_NOT_FOUND;
        sPrevHold[chan] = 0;
        return 0;
    }
    u32 hold = (s.buttons | pressedSince) & 0xFFFF;
    if (chan == 0) {
        // While a cutscene is skipped the port presses A for the game, and
        // after a skip A reads as released until the player lets go
        // (cutscene_skip.cpp).
        int injected = port_skip_inject_a();
        if (injected >= 0) {
            hold = (hold & ~0x0800u) | (injected ? 0x0800u : 0u);
        }
    }
    k->hold = hold;
    k->trig = hold & ~sPrevHold[chan];
    if (chan == 0 && (k->trig & kLatButtons) && sLatFrame.load(std::memory_order_relaxed) == 0 && sLatPollNs.load(std::memory_order_relaxed) != 0) {
        sLatReadNs.store(port_host_time_ns(), std::memory_order_relaxed);
        sLatFrame.store(port_gx_recording_frame() + 1, std::memory_order_release);  // (the picture this turn ends with)
    }
    k->release = sPrevHold[chan] & ~hold;
    sPrevHold[chan] = hold;
    if (shakePulseOn()) {
        float pulse[3] = {0.0f, 0.0f, 0.0f};
        const bool held = s.accX != 0.0f || s.accY != 0.0f || s.accZ != 0.0f;
        const bool on = shakePulseRead(chan, held, (k->trig & 0x0C00) != 0, pulse);  // (A 0x0800, B 0x0400)
        s.accX = on ? pulse[0] : 0.0f;
        s.accY = on ? pulse[1] : 0.0f;
        s.accZ = on ? pulse[2] : 0.0f;
    }

    Vec g = remoteGravity(s);
    k->acc.x = g.x + s.accX;
    k->acc.y = g.y + s.accY;
    k->acc.z = g.z + s.accZ;
    k->acc_value = __builtin_sqrtf(k->acc.x * k->acc.x + k->acc.y * k->acc.y + k->acc.z * k->acc.z);
    // The remote's pitch, as KPAD works it out (calc_acc_vertical, unsmoothed).
    float side = __builtin_sqrtf(k->acc.x * k->acc.x + k->acc.y * k->acc.y);
    float len = __builtin_sqrtf(side * side + k->acc.z * k->acc.z);
    k->acc_vertical.x = len > 0.0f ? side / len : 1.0f;
    k->acc_vertical.y = len > 0.0f ? -k->acc.z / len : 0.0f;
    k->pos.x = s.pointerX;
    k->pos.y = s.pointerY;
    k->horizon.x = 1.0f;
    k->horizon.y = 0.0f;
    k->dist = s.pointerDist > 0.0f ? s.pointerDist : 2.0f;
    k->dpd_valid_fg = s.pointerValid ? 2 : 0;
    k->dev_type = wpadDevType(chan);
    k->wpad_err = WPAD_ERR_NONE;
    k->data_format = WPAD_FMT_FREESTYLE_ACC_DPD;
    auto& fs = k->ex_status.fs;
    fs.stick.x = s.stickX;
    fs.stick.y = s.stickY;
    // The Nunchuk is held level (same axes as the remote's).
    fs.acc.x = s.nunAccX;
    fs.acc.y = s.nunAccY - 1.0f;
    fs.acc.z = s.nunAccZ;
    fs.acc_value = __builtin_sqrtf(fs.acc.x * fs.acc.x + fs.acc.y * fs.acc.y + fs.acc.z * fs.acc.z);
    return 1;
}

}  // extern "C"

// Called by the renderer when it has finished the picture number `shown` (counting from 1).
extern "C" void port_input_latency_frame_done(unsigned long long shown) {
    if (!PORT_RUNTIME_DIAGNOSTICS) return;
    const unsigned long long want = sLatFrame.load(std::memory_order_acquire);
    if (want == 0 || shown < want) return;
    const int64_t now = port_host_time_ns();
    const int64_t poll = sLatPollNs.load(), read = sLatReadNs.load();
    if (sLatLogged < 60) {
        ++sLatLogged;
        port_log("latency: press seen by the poll -> read by the game %.1f ms, -> picture finished in the back end %.1f ms later (%.1f ms from the press; the display adds 17-33 ms); picture %llu",
                 (read - poll) / 1e6, (now - read) / 1e6, (now - poll) / 1e6, shown);
    }
    sLatFrame.store(0, std::memory_order_relaxed);
    sLatPollNs.store(0, std::memory_order_relaxed);
}
