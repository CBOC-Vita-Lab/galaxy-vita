#pragma once
// even60 (GXV_HRW_EVEN60, default 1; GXV_HRW_ALLOW50=1 in env.txt restores the old pacing): the Performance picture is an even 60 or an even 30, never an
// uneven in-between rate. Single player and multiplayer share this one policy; single player starts every stage at the 60 lock, a multiplayer session at an even 30.
//
// Console 25 Nov 2026 (Play Together, Performance, 60 Assist on): in busy places the game ran plain 60 with frame skips at an even 50, and the other player's character looked jumpy; locked at 30 it was
// smooth. Owner: "In multiplayer we go 60/30 and leave 50 as an option in the settings. Multiplayer should start at 30 and then ramp up with our game logic when able." and "Make sure 50 is removed from
// sp as well, keep it as a setting. Single player should lock at 60 to start."
//
// Three pictures, nothing else: kEven30 (an even 30: the world and the picture at 30, the stage's locked 30 of GXV_HRW_STAGE), kAssist (60/30, the governor's pairs: the world at
// 30, camera and Mario at 60) and kPlain60 (every turn drawn). The policy is only the DECISION: what is drawn. Game logic, turn counts and the network never read it (the turns run
// at 60 in every one of them; an undrawn turn is a full turn in a lockstep session, the lean undrawn turns being held off by port/lockstep.h).
//
//   Begin (a stage loads, the session starts) ...... kEven30 in multiplayer, kPlain60 in single player. Nothing is judged until `settlePlay` (8) seconds of play and 2 quiet seconds (no shader
//                         compiled, no program linked: the stage's first-use work); a second with such work is never counted as a skip.
//   kPlain60 -> kAssist   plain 60 skips: the native rate under 52 in 8 of 10 seconds, at least 4 in each half of 5 (two windows in a row), and the pair fits; else -> kEven30.
//                         When `assist` is enabled and settled (`judge`), `kGovEngaged` also moves kPlain60 -> kAssist; when `!assist`, `kGovEngaged` never drops kPlain60 -> kEven30.
//   kEven30  -> kAssist   the pair fits (PairFit on the costs measured at 30) in 4 of the last 5 seconds and the governor has not blocked Assist (a block is lifted after `blockRetrySec`).
//   kEven30  -> trial     after 3 consecutive quiet headroom seconds (`holdsVerdict`, respecting `gapSec`), or after 10 s at an even 30 (any reason: pairs blocked, not fitting, multiplayer's start):
//                         plain 60 for a trial, the first second ignored; kept when the native rate is 56 or more in 3 of the next 4 seconds (measured, not the governor's verdict) and resets `trialWait_`
//                         to `trialFirst`, else back to 30 and the next trial waits twice as long capped at 30 s (10, 20, 30). A new scene resets it.
//                         Single-player Performance without Assist can recheck a close miss for up to two quiet seconds, still needing 3 of the last 4.
//                         GXV_TRIAL_STALL=1 can instead require three fresh passes after one late physical stall on the scene's first trial.
//   kAssist  -> kPlain60  when the governor itself leaves because plain 60 would hold again; -> kEven30 when it leaves for any other reason or blocks Assist (a trial follows: never stranded at 30).
// `gapSec` between two changes the policy makes itself (the governor's own changes are taken as they come).
#include <cstdint>

namespace port {
namespace hrwmp {

enum Mode : int { kEven30 = 0, kAssist = 1, kPlain60 = 2 };
inline const char* ModeName(int m) {
    static const char* const n[3] = {"even 30 (world and picture at 30)", "60/30 (60 Assist: the world at 30, camera and Mario at 60)", "plain 60 (every picture real)"};
    return m >= 0 && m < 3 ? n[m] : "?";
}
// GXV_HRW_EVEN60 (default 1) and GXV_HRW_ALLOW50 (default 0; the Settings row "Allow in-between frame rates (50 fps)" sets it at start-up): the policy is available unless one says no.
inline bool Enabled(long even60, long allow50) { return even60 != 0 && allow50 == 0; }
// In force only with mode 5 under the governor (60 Assist on, Performance), outside Quality mode, in a stage whose row says nothing (GXV_HRW_STAGE 0).
// Single player and multiplayer alike (owner, 25 Nov: no uneven in-between rate anywhere); the setting "Allow in-between frame rates" (enabled false) leaves every path of vgx_galaxy.cpp as it was.
inline bool InForce(bool enabled, bool gov5, bool quality, long stageKnob) { return enabled && gov5 && !quality && stageKnob == 0; }
// even60 with 60 Assist OFF (GXV_HRW=0, Performance, single player, GXV_HRW_EVEN60_NOASSIST default 1):
// plain 60 <-> even 30 only (never pairs, never in Quality, never when a fixed cap or another steady-30 controller owns pacing).
inline bool InForceNoAssist(bool enabled, bool noAssistSwitch, int hrwMode, bool quality, long stageKnob, bool fixedCap, bool steady30) {
    return enabled && noAssistSwitch && hrwMode == 0 && !quality && stageKnob == 0 && !fixedCap && !steady30;
}
// True only during real gameplay that even60 may judge: live scene (hrwPlay), not loading, no opening camera / starter fly-in / movie / demo
// (cutscene_skip.cpp PORT_SKIP_MOVIE=1, _OPENING=2, _STARTER=3, _DEMO=4; LodCtrl.cpp kFlightOpening=1..kFlightDemo=4), and if PETARI_FLOW is in a leg,
// play turns > 0 (flowPlayTurns == 0 means the leg is still in its opening camera / demo; -2 = no flow, -1 = outside a leg).
inline bool PlayActive(bool hrwPlay, bool loading, int skipKind, int popinFlight, int flowPlayTurns) {
    if (!hrwPlay || loading) return false;
    if (flowPlayTurns == 0) return false;
    if (skipKind >= 1 && skipKind <= 4) return false;
    if (popinFlight >= 1 && popinFlight <= 4) return false;
    return true;
}
// flight30 (GXV_FLIGHT30, vgx_galaxy.cpp): a NON-INTERACTIVE flight is running: the stage's opening camera tour, the scenario starter's fly-in, an in-engine demo or the power-star demo
// (cutscene_skip.cpp kinds 2..4; LodCtrl.cpp kFlightOpening..kFlightStarGet = 1..4). Not a movie (1: no game picture), not a talk (5), not the far fast camera (5: the player may steer), not a load.
// PlayActive is false in exactly these seconds, so the policy is not judging them at all; this is the second test of the same two signals.
inline bool FlightActive(bool hrwPlay, bool loading, int skipKind, int popinFlight) {
    if (!hrwPlay || loading) return false;
    return (skipKind >= 2 && skipKind <= 4) || (popinFlight >= 1 && popinFlight <= 4);
}
// flight30's level for this tick: GXV_FLIGHT30 (0 off, 1 on, 2 census only), and never in Quality mode or in a lockstep (multiplayer) session.
inline int Flight30Level(long wanted, bool lockstep, bool quality) { return (lockstep || quality || wanted < 1) ? 0 : (wanted > 1 ? 2 : 1); }
// A second is shader-quiet only when zero shaders were compiled, zero programs were linked, AND < 1.0 ms of shader work ran (cached/binary program loads
// still add to shaderWorkMs with 0 compiles and 0 links, e.g. 366 ms in night82/01-E-BBS.log; < 1.0 ms tolerates sub-millisecond timer/slice overhead).
// pace31: one or two links of programs whose shaders were already compiled (cached binaries, about 1 ms) are not first-use work: such a
// second used to reset the quiet run and was never counted as a skip, so a stage could sit at an uneven 37-43 fps for good (Beach Bowl,
// console 8 Dec: a 1 ms link every few seconds blocked 8 of 10 drop windows). A compile, a third link or 2 ms of shader work still count.
inline bool ShaderQuiet(uint32_t compiles, uint32_t lastCompiles, uint32_t links, uint32_t lastLinks, double shaderWorkMs, double lastShaderWorkMs) {
    return compiles == lastCompiles && links - lastLinks <= 2u && (shaderWorkMs - lastShaderWorkMs) < 2.0;
}
// Measured single-picture costs fit a 60 fps budget with headroom (used at kEven30 where every drawn picture is full-cost and the governor is paused).
// Any unmeasured core figure (<= 0) never claims headroom; when pipeMs > 0 (max(pipeGpu, backend, front)), it must also fit limitMs.
inline bool PlainCostsHold60(double gameDrawnMs, double feMs, double gpuMs, double pipeMs = 0.0, double limitMs = 15.5) {
    return gameDrawnMs > 0.0 && gameDrawnMs <= limitMs && feMs > 0.0 && feMs <= limitMs && gpuMs > 0.0 && gpuMs <= limitMs && (pipeMs <= 0.0 || pipeMs <= limitMs);
}
// pace31: measured single-picture costs that cannot reach 60 at all. The game thread and the front end are serial CPU work: over 20 ms
// (a fifth over the 16.7 ms budget) a picture cannot come every vblank. The GPU figure overlaps the next picture's CPU work (a trial was
// kept at 57.9 fps with GPU 18.5 ms), so only over 26 ms does it rule 60 out. At an even 30 a timed trial against such costs only shows
// 5 s of 23-40 fps judder (console 8 Dec: trials at a native 22.8 fps with the front end at 35.8 ms). Unmeasured figures (<= 0) are never
// hopeless, so the trial is never lost for good; pipeMs is not used (it is the larger of these same stages).
inline bool PlainCostsHopeless(double gameDrawnMs, double feMs, double gpuMs, double pipeMs = 0.0, double cpuLimitMs = 20.0, double gpuLimitMs = 26.0) {
    (void)pipeMs;
    return gameDrawnMs > cpuLimitMs || feMs > cpuLimitMs || gpuMs > gpuLimitMs;
}
// pace312b, the deadline model (GXV_EVEN60_DEADLINE, default 0 = the rules above, tick for tick; Params::deadline). The rules above react to MISSES: ten seconds of a skipping plain 60
// before the even 30 (console 12 Dec, Beach Bowl: 24 s at an uneven 38.8 fps with the game thread at 20.3 ms, the front end at 21.0 and the GPU at 22.5 ms a picture, costs that could
// never hold 60), ten more at the even 30 before the first timed trial although the costs measured there fitted (kept at once: 60.2 fps, game 13.1 / front end 10.7 / GPU 16.9 ms; the
// fast return wanted every stage, the GPU too, under 15.5 ms), and one first-use second inside a trial is a failed vote (two fail it: 20 s more at 30). With the model the measured
// stage costs of each second decide, and a second with an isolated event in it is no evidence either way:
//   EVENT        IsolatedEvent: first-use work (a shader compiled, a program linked, a texture burst: Sec::quiet false / Sec::firstUse), a stall the skip rule forgave, or ONE long game
//                turn (dlSpikeMs, 40) in a second whose other drawn turns fit a refresh. Such a second is not a skipping second, does not break the run of fitting seconds at the
//                even 30, and is not judged in a trial (the trial is extended by it, by at most dlTrialExtra seconds). Sustained overload is none of these: its seconds are judged.
//   DROP         plain 60 -> the even 30 after dlDropSecs (4) quiet, event-free seconds in a row that skip (under dropBelowFps) AND whose costs cannot hold 60 (PlainCostsHopeless: the
//                game thread or the front end over 20 ms, the GPU over 26). The ten-second rule stays for everything else.
//   RETURN       the even 30 -> a trial of plain 60 after holdsFastReturn (3) seconds whose costs fit the DEADLINE (DeadlineFits60: game thread and front end within dlCpuFitMs 15.5,
//                the GPU within dlGpuFitMs 18.5: its time overlaps the next picture's CPU work, trials were kept at 57.9-60.2 fps with the GPU at 16.9-18.5 ms). A failed trial
//                disarms it as before (the backed-off timed trial remains).
// Quality mode and a lockstep session never see it (vgx_galaxy.cpp TickPacing; InForce already excludes Quality). It decides only which turns draw.
inline bool DeadlineFits60(double gameDrawnMs, double feMs, double gpuMs, double cpuLimitMs = 15.5, double gpuLimitMs = 18.5) {
    return gameDrawnMs > 0.0 && gameDrawnMs <= cpuLimitMs && feMs > 0.0 && feMs <= cpuLimitMs && gpuMs > 0.0 && gpuMs <= gpuLimitMs;
}
// What the governor did in the second the policy looks at.
enum GovEvent : int { kGovNothing = 0, kGovEngaged = 1, kGovLeftPlainHolds = 2, kGovLeftOther = 3 };

struct Params {
    bool on = true;                  // GXV_HRW_EVEN60 (and not GXV_HRW_ALLOW50)
    int settlePlay = 8;              // seconds of play after a scene starts before anything is judged, and the last `settleQuiet` seconds must be quiet (no shaders prepared, no program links)
    int settleQuiet = 2;
    double gapSec = 6.0;             // between two changes the policy makes itself (ticks)
    int win = 10;                    // the drop window, seconds: two halves of 5
    int needDrop = 8;                // plain 60 skips (native under dropBelowFps, in a quiet second) in this many of the 10 seconds, at least 4 in each half
    int needUp = 4;                  // kEven30 -> kAssist: the pair fits in this many of the last 5 seconds
    double dropBelowFps = 52.0;      // a second under this native rate (pictures drawn a second) is a skipping second
    int trialFirst = 10;             // seconds at an even 30 before the first trial of plain 60; doubles on each failed trial up to trialCap (10, 20, 30)
    int trialCap = 30;
    int trialSecs = 5;               // the trial: the first second is ignored, the other 4 judged
    double trialFps = 56.0;          // a trial second at or over this holds
    int trialNeed = 3;               // ... in this many of the 4 (measured native rate only)
    int holdsFastReturn = 3;         // consecutive quiet play seconds in kEven30 with holdsVerdict true -> immediately trial plain 60 (respecting gapSec); 0 disables
    double blockRetrySec = 30.0;     // seconds of play in kEven30 with Assist blocked before the block is lifted for one more try; 0 = never
    bool deadline = false;           // pace312b: GXV_EVEN60_DEADLINE (see DeadlineFits60 above); false = every rule as before
    double dlCpuFitMs = 15.5, dlGpuFitMs = 18.5;   // the deadline a picture's stages must fit for the return to 60
    double dlSpikeMs = 40.0;         // one game turn this long in a second whose other drawn turns fit a refresh is an isolated spike
    int dlDropSecs = 4;              // skipping seconds in a row with costs that cannot hold 60 before the even 30 (0 = only the ten-second rule)
    double trialMeanFps = 0;         // GXV_EVEN60_TRIAL_MEAN (the game: 54 with the deadline model; 0 = off): a trial that would fail is kept when its judged seconds together ran at this rate or
                                     // more. Two seconds at 55 among two at 60 failed the vote, and the stage went back to 30 (console 21 Dec, Beach Bowl: ten seconds at 58.5 fps thrown away)
    int trialRecover = 0;            // GXV_EVEN60_TRIAL_RECOVER (the game: 3 with the deadline model; 0 = off): a trial that would fail while its last second already runs at dropBelowFps or
                                     // more is judged by its latest three seconds instead of all four, and goes on for at most this many seconds. A trial often starts in the last seconds of
                                     // a heavy stretch: 8 of 14 first trials at Beach Bowl failed (console 22 Dec), 6 of them at 59-61 fps in their last second, and each cost 20 s more at 30.
    int dlTrialExtra = 2;            // a trial is extended by at most this many event seconds
    int flight30 = 0;                // flight30 (GXV_FLIGHT30; set per tick): 0 = off (every rule as before, tick for tick), 1 = on, 2 = census only (log, change nothing)
    int flightNeed = 2;              // flight seconds in a row (quiet, no event) whose costs cannot hold plain 60 (PlainCostsHopeless) before the even 30 for the rest of the flight
    int flightCredit = 3;            // after a flight held at the even 30: the first judgement of the return comes after this many seconds of control (instead of settlePlay)
    bool assist = true;              // mp31 (night81 console): 60/30 may be chosen; GXV_HRW_EVEN60_ASSIST (the game's default 0: on the console the pairs were blocked again within
                                     // 6-27 s on Beach Bowl, Honeyhive, Good Egg, Gusty Garden and Dreadnought, uneven meanwhile; so the policy goes plain 60 <-> even 30 only)
};

// One second of the game's figures, from the 1 Hz census (vgx_galaxy.cpp).
struct Sec {
    bool play = false;               // a stage in play (not a load, a menu, a pause, a wipe)
    double nativeFps = 0;            // pictures drawn a second
    bool fits = false;               // the pair fits on the costs of this second (vgx::hrw::PairFit(...).All(); unknown figures: false)
    bool holdsVerdict = false;       // the governor's own verdict is "plain 60 holds" (Governor::kVHolds)
    bool blocked = false;            // the governor has blocked Assist for the stage
    bool quiet = true;               // no shader compiled, no program linked in this second (first-use work: such a second is never counted as a skip)
    bool hopeless = false;           // pace31: at an even 30, this second's single-picture costs cannot hold 60 (PlainCostsHopeless): no timed trial
    GovEvent ev = kGovNothing;       // the governor's decision of this second
    bool recheck = false;            // single-player Performance only; never a qualifying vote itself
    bool stallRecheck = false;       // opt-in only, requires recheck and no Assist
    uint32_t forgiven = 0;           // legacy pacer's real stall events since the previous census
    // pace312b (read only with Params::deadline): the second's measured costs a picture (0: not measured), the longest game turn, the drawn turns, first-use work besides shaders
    double gameMs = 0, feMs = 0, gpuMs = 0, maxTurnMs = 0;
    int drawnN = 0;
    bool flight = false;             // flight30: every turn of this second was in a non-interactive flight (FlightActive); only read with Params::flight30, and only when play is false
    bool firstUse = false;           // a texture-upload burst (or other first-use work the caller saw) in this second
};
// pace312b: this second holds an isolated event (first use, a forgiven stall, one long turn among turns that fit): no evidence about what the stage can hold.
inline bool IsolatedEvent(const Sec& s, double spikeMs = 40.0) {
    if (!s.quiet || s.firstUse || s.forgiven) return true;
    if (s.maxTurnMs >= spikeMs && s.drawnN >= 2 && s.gameMs > 0.0) {
        const double rest = (s.gameMs * s.drawnN - s.maxTurnMs) / (s.drawnN - 1);   // (the other drawn turns' mean)
        return rest <= 16.7;
    }
    return false;
}

struct Out {
    bool changed = false;
    int mode = kEven30;
    bool byGovernor = false;         // the governor made the change itself (nothing to hand it): only the stage's choice and the log follow
    bool unblock = false;            // lift the governor's block (blockRetrySec)
    int trial = 0;                   // 1: begins, 2: kept, 3: failed, 4: borderline, sampling the next quiet second
    int nextTrialSec = 0;            // with trial 3: the wait before the next trial
    const char* why = "";
};

// flight30: what the policy tells the caller to log (TakeFlightNote, after a Tick). kind: 1 = the even 30 for the rest of the flight (costs that cannot hold 60), 2 = control began after a held flight,
// 3 = back to plain 60 (after ctrlSecs seconds of control), 4 = census (GXV_FLIGHT30=2): it would have chosen the even 30 now, 5 = census: the flight ended, 6 = the held flight's stage ended before the return.
struct FlightNote {
    int kind = 0;
    int flightSecs = 0;              // the flight's seconds seen so far (kind 1, 2, 4, 5), the seconds held at the even 30 (kind 3)
    int heldSecs = 0;                // seconds of the flight at the even 30 (or, in the census, the seconds it would have been)
    int ctrlSecs = 0;                // seconds of control since the flight ended (kind 3)
    double gameMs = 0, feMs = 0, gpuMs = 0;   // the costs: at the decision (kind 1, 4), the mean over the held seconds (kind 2, 3, 5, 6)
};

// Even 30 -> trial of plain 60 (fast return after 3 quiet headroom seconds, or from 10 s backed off 10/20/30 on failures, reset by a succeeded trial or new scene) -> kept, or back to 30. A blocked 60/30 never strands a stage at 30: the trial runs from an even 30 either way.
class Policy {
public:
    void Configure(const Params& p) {
        p_ = p;
        if (p_.win < 2) p_.win = 2;
        if (p_.win > kMax) p_.win = kMax;
        if (p_.trialFirst < 1) p_.trialFirst = 1;
        if (p_.trialCap < p_.trialFirst) p_.trialCap = p_.trialFirst;
    }
    bool On() const { return p_.on; }
    void SetDeadline(bool on) { p_.deadline = on; }   // (pace312b: per tick; off in Quality mode and in a lockstep session)
    bool Deadline() const { return p_.deadline; }
    void SetFlight30(int level) { p_.flight30 = level < 0 ? 0 : level > 2 ? 2 : level; }   // (flight30: per tick; 0 in Quality mode and in a lockstep session)
    void SetFlightParams(int need, int credit) { p_.flightNeed = need < 1 ? 1 : need; p_.flightCredit = credit < 0 ? 0 : credit; }
    int Flight30() const { return p_.flight30; }
    bool FlightHeld() const { return flightHeld_; }
    // The note the last Tick (or Begin) left, once; kind 0 = none.
    FlightNote TakeFlightNote() { FlightNote n = note_; note_ = FlightNote(); return n; }
    int Mode() const { return mode_; }
    bool Trialing() const { return trial_; }
    bool AssistEnabled() const { return p_.assist; }
    int TrialTickCount() const { return trialTick_; }
    unsigned RecentPasses() const { return recentPass_; }
    bool Settled() const { return playSec_ >= p_.settlePlay && quietRun_ >= p_.settleQuiet; }
    // The session starts or a new scene loads. start: kEven30 in a multiplayer session, kPlain60 in single player (a stage starts at the 60 lock; it falls only on sustained misses).
    void Begin(double nowSec, int start = kEven30) {
        mode_ = start; Enter(nowSec); lastChange_ = -1e9; blockedSec_ = 0; playSec_ = quietRun_ = 0;
        trialWait_ = p_.trialFirst; trial_ = false; evenSec_ = 0; holdsRun_ = 0; holdsOffRun_ = 0;
        fastArmed_ = true; retryMul_ = 1; okRun_ = 0;
        firstTrial_ = true; stall_ = Stall::Off; recentPass_ = 0;
        overRun_ = 0; trialExtra_ = 0; events_ = 0; fastDrops_ = 0; fastReturns_ = 0;
        if (flightHeld_ && p_.flight30 != 0) { note_ = MakeNote(6); }   // (the stage ended before the return; the caller logs it right after Begin)
        flightHeld_ = flightWould_ = flightSeen_ = false; flightSecs_ = flightOver_ = heldSecs_ = ctrlSec_ = 0; heldGame_ = heldFe_ = heldGpu_ = 0; heldN_ = 0;
    }
    // pace312b census (since Begin): seconds classed as an isolated event, drops and trials the deadline model made
    unsigned Events() const { return events_; }
    unsigned DeadlineDrops() const { return fastDrops_; }
    unsigned DeadlineReturns() const { return fastReturns_; }
    Out Tick(double nowSec, const Sec& s) {
        Out o;
        o.mode = mode_;
        if (!p_.on) return o;
        if (!s.play) {   // (a load, a pause, a wipe: the windows start again)
            n_ = 0; quietRun_ = 0; holdsRun_ = 0; holdsOffRun_ = 0; recentPass_ = 0; stall_ = Stall::Off; overRun_ = 0;
            if (p_.flight30 != 0) {
                if (s.flight) return FlightTick(nowSec, s);
                flightSecs_ = flightOver_ = 0;
            }
            return o;
        }
        if (p_.flight30 != 0 && flightSeen_) FlightEnded();   // (first second of play after a flight)
        if (flightHeld_) ++ctrlSec_;
        const bool dl = p_.deadline;
        const bool event = dl && IsolatedEvent(s, p_.dlSpikeMs);
        if (event) ++events_;
        ++playSec_;
        quietRun_ = s.quiet ? quietRun_ + 1 : 0;
        ++modeSec_;
        okRun_ = s.hopeless ? 0 : okRun_ + 1;
        if (mode_ == kEven30) {
            ++evenSec_;   // (seconds at an even 30 in this scene: an excursion to 60/30 does not zero it, or a backed-off trial would never come)
            const bool holds = dl ? DeadlineFits60(s.gameMs, s.feMs, s.gpuMs, p_.dlCpuFitMs, p_.dlGpuFitMs) : s.holdsVerdict;
            if (dl && event) {
                // (pace312b: an event second neither counts nor breaks the run of fitting seconds)
            } else if (s.quiet && holds) {
                ++holdsRun_;
                holdsOffRun_ = 0;
            } else {
                holdsRun_ = 0;
                if (s.quiet && !holds) {
                    ++holdsOffRun_;
                    if (!fastArmed_ && holdsOffRun_ >= 3) fastArmed_ = true;
                } else {
                    holdsOffRun_ = 0;
                }
            }
        } else {
            holdsRun_ = 0;
            holdsOffRun_ = 0;
        }
        if (!trial_ && mode_ == kPlain60 && modeSec_ == 60) trialWait_ = p_.trialFirst;   // (plain 60 has stood a minute: the backoff is forgotten)
        Push(s, event);
        if (trial_) {
            if (event && trialTick_ >= 1 && trialExtra_ < p_.dlTrialExtra) {   // (pace312b: not judged; the trial is that much longer)
                ++trialExtra_;
                o.mode = kPlain60; o.trial = 4; o.why = "an isolated event (first use, a stall or one long turn) in this second: not judged, the trial is a second longer";
                return o;
            }
            return TrialTick(nowSec, s);
        }
        // the governor's own changes first
        if (mode_ == kAssist) {
            if (s.ev == kGovLeftPlainHolds) return Move(kPlain60, nowSec, "the governor leaves 60/30: plain 60 would hold again", true);
            if (s.ev == kGovLeftOther || s.blocked) return Move(kEven30, nowSec, s.blocked ? "60/30 is blocked for the stage (it lost its second pictures or went over the GPU's budget): an even 30, a trial of plain 60 follows" : "the governor leaves 60/30 (the pair stopped fitting or its second pictures were lost): an even 30, a trial of plain 60 follows", true);
            return o;
        }
        const bool judge = playSec_ >= p_.settlePlay && quietRun_ >= p_.settleQuiet;   // (the stage's first seconds and its shader preparation judge nothing)
        const bool gap = nowSec - lastChange_ >= p_.gapSec;
        if (mode_ == kPlain60 && s.ev == kGovEngaged) {
            // When !p_.assist, kGovEngaged must not drop kPlain60 -> kEven30 (only the sustained 2-window drop rule below may drop).
            // When p_.assist is enabled, gate on judge so unsettled opening / shader-load seconds never trigger a premature switch.
            if (p_.assist && judge) return Move(kAssist, nowSec, "the governor engages 60/30: plain 60 does not hold", true);
        }
        if (mode_ == kEven30) {
            if (s.blocked) {
                blockedSec_ += 1;
                if (p_.blockRetrySec > 0 && blockedSec_ >= p_.blockRetrySec * retryMul_) { blockedSec_ = 0; if (retryMul_ < 8) retryMul_ *= 2; Out r = Move(kEven30, nowSec, "Assist was blocked for this stage: tried again", false); r.unblock = true; r.changed = false; return r; }
            } else {
                blockedSec_ = 0;
                if (judge && gap && n_ >= 5) {
                    int ok = 0;
                    for (int i = n_ - 5; i < n_; ++i) ok += fit_[i] ? 1 : 0;
                    if (p_.assist && ok >= p_.needUp) return Move(kAssist, nowSec, "the pair fits: 60/30", false);
                }
            }
            if (judge && gap && fastArmed_ && p_.holdsFastReturn > 0 && holdsRun_ >= p_.holdsFastReturn) {
                if (dl) ++fastReturns_;
                return StartTrial(nowSec, dl ? "the measured costs fit the 60 deadline at the even 30: trial of plain 60" : "fast headroom trial of plain 60 from the even 30");
            }
            // pace31: the timed trial waits for two seconds in a row whose measured costs could hold 60 (the backoff still applies on top)
            if (judge && evenSec_ >= trialWait_ && okRun_ >= 2) return StartTrial(nowSec);
            return o;
        }
        // kPlain60: a skipping plain 60 never stays: sustained, on two windows in a row, not in a first-use second
        if (dl) {   // (pace312b: the costs say 60 is out of reach: seconds, not two windows, of an uneven rate)
            const bool over = !event && s.quiet && s.nativeFps < p_.dropBelowFps && PlainCostsHopeless(s.gameMs, s.feMs, s.gpuMs);
            overRun_ = over ? overRun_ + 1 : (event ? overRun_ : 0);
            if (judge && gap && p_.dlDropSecs > 0 && overRun_ >= p_.dlDropSecs) {
                overRun_ = 0;
                ++fastDrops_;
                if (p_.assist && s.fits && !s.blocked) return Move(kAssist, nowSec, "plain 60 skips and the measured costs cannot hold 60 (deadline model): 60/30", false);
                return Move(kEven30, nowSec, "plain 60 skips and the measured costs cannot hold 60 (deadline model): an even 30", false);
            }
        }
        if (judge && gap && n_ >= p_.win) {
            const int half = p_.win / 2;
            int bad1 = 0, bad2 = 0;
            for (int i = 0; i < n_; ++i) (i < half ? bad1 : bad2) += bad_[i] ? 1 : 0;
            // pace31: and the second that decides is itself a skipping one (a stage that has just recovered to 55+ is not dropped on old seconds)
            if (bad1 + bad2 >= p_.needDrop && bad1 >= 4 && bad2 >= 4 && bad_[n_ - 1]) {
                if (p_.assist && s.fits && !s.blocked) return Move(kAssist, nowSec, "plain 60 skips (the native rate under the limit in two windows in a row): 60/30", false);
                return Move(kEven30, nowSec,
                    !p_.assist ? "plain 60 skips (two windows in a row; 60 Assist off): an even 30"
                               : "plain 60 skips (two windows in a row) and the pair does not fit: an even 30",
                    false);
            }
        }
        return o;
    }

private:
    enum class Stall { Off, Armed, LateGap, Proving };
    static constexpr int kMax = 16;
    void Enter(double nowSec) { entered_ = nowSec; n_ = 0; modeSec_ = 0; holdsRun_ = 0; holdsOffRun_ = 0; }
    void Push(const Sec& s, bool event = false) {
        if (n_ == p_.win) { for (int i = 1; i < n_; ++i) { fit_[i - 1] = fit_[i]; bad_[i - 1] = bad_[i]; } n_ = p_.win - 1; }
        fit_[n_] = s.fits;
        bad_[n_] = s.quiet && s.nativeFps < p_.dropBelowFps && !event;   // (pace312b: event is false unless the deadline model is on)
        ++n_;
    }
    Out StartTrial(double nowSec, const char* why = "trial of plain 60 from the even 30") {
        const int waited = evenSec_;
        trialFit_ = holdsRun_ >= 1;   // (pace312b: the costs fitted when the trial began; Move below clears the run)
        Out o = Move(kPlain60, nowSec, why, false);
        trial_ = true; trialTick_ = 0; trialGood_ = 0; recentPass_ = 0; evenSec_ = 0; trialExtra_ = 0; overRun_ = 0;
        stall_ = firstTrial_ ? Stall::Armed : Stall::Off;
        firstTrial_ = false;
        o.trial = 1;
        o.nextTrialSec = waited;
        return o;
    }
    Out TrialTick(double nowSec, const Sec& s) {
        Out o;
        o.mode = kPlain60;
        ++trialTick_;
        const bool good = s.nativeFps >= p_.trialFps;
        const bool recheck = s.recheck && !p_.assist && p_.trialSecs == 5 && p_.trialNeed == 3;
        const bool stallEnabled = recheck && s.stallRecheck;
        const bool clean = s.quiet && !(stallEnabled && s.forgiven);
        const bool pass = good && clean;
        if (stall_ == Stall::Proving) {
            if (!stallEnabled || !pass) return FailTrial(nowSec);
        } else if (!stallEnabled || (!s.quiet && !s.forgiven)) {
            stall_ = Stall::Off;
        } else if (s.forgiven) {
            // First use may also make the gap's own tick shader-noisy.
            // It can request a fresh proof, never supply a passing vote.
            stall_ = stall_ == Stall::Armed && s.forgiven == 1 && trialTick_ >= 4 &&
                     trialTick_ <= 5 && recentPass_ ? Stall::LateGap : Stall::Off;
        }
        if (trialTick_ == 1) { trialSum_ = 0; trialN_ = 0; return o; }   // (the first second after the switch is ignored)
        trialSum_ += s.nativeFps; ++trialN_;
        trialLast_[2] = trialLast_[1]; trialLast_[1] = trialLast_[0]; trialLast_[0] = s.nativeFps;
        recentPass_ = ((recentPass_ << 1u) | unsigned(pass)) & 15u;
        if (trialTick_ <= p_.trialSecs) {
            // A pause clears the rolling mask. Do not resurrect earlier
            // votes or count shader work on the initial SP proof either.
            if (recheck) trialGood_ = __builtin_popcount(recentPass_);
            else if (good) ++trialGood_;
        } else {
            // Never accumulate votes across a longer interval. A recheck
            // must itself be good and earn three of the latest four.
            trialGood_ = recheck && pass ? __builtin_popcount(recentPass_) : 0;
        }
        if (trialGood_ >= p_.trialNeed) {   // (measured native rate only: a stale verdict is no evidence)
            trial_ = false; trialWait_ = p_.trialFirst; fastArmed_ = true; holdsOffRun_ = 0; n_ = 0;   // (kept: reset backoff so a later heavy section recovers promptly)
            o.trial = 2; o.why = "plain 60 holds in the trial: kept";
            return o;
        }
        if (trialTick_ >= p_.trialSecs) {
            if (trialTick_ == p_.trialSecs && stall_ == Stall::LateGap) {
                stall_ = Stall::Proving;
                recentPass_ = 0;
            }
            if (stall_ == Stall::Proving && trialTick_ < p_.trialSecs + 3) {
                o.trial = 4;
                o.why = "post-stall recovery: requiring three fresh quiet passes";
                return o;
            }
            // Beach Bowl can recover during a trial. A close final second
            // may earn up to two more samples, not a lower pass threshold.
            // Require enough surviving good samples to make success possible.
            const int remaining = p_.trialSecs + 2 - trialTick_;
            if (recheck && clean && remaining > 0 &&
                (trialTick_ == p_.trialSecs ? s.nativeFps >= p_.trialFps - 1.0 : good) &&
                (__builtin_popcount(recentPass_ & 7u) >= 2 || (remaining == 2 && (recentPass_ & 3u)))) {
                o.trial = 4;
                o.why = "borderline recovery: rechecking the last four seconds";
                return o;
            }
            if (p_.deadline && p_.trialMeanFps > 0 && trialN_ >= 3 && trialSum_ / trialN_ >= p_.trialMeanFps && s.nativeFps >= p_.dropBelowFps) {
                trial_ = false; trialWait_ = p_.trialFirst; fastArmed_ = true; holdsOffRun_ = 0; n_ = 0;
                o.trial = 2; o.why = "plain 60 holds in the trial by its mean rate: kept";
                return o;
            }
            if (p_.deadline && p_.trialRecover > 0 && p_.trialMeanFps > 0 && stall_ != Stall::Proving && clean && s.nativeFps >= p_.dropBelowFps) {
                if (trialN_ >= 3 && (trialLast_[0] + trialLast_[1] + trialLast_[2]) / 3.0 >= p_.trialMeanFps) {
                    trial_ = false; trialWait_ = p_.trialFirst; fastArmed_ = true; holdsOffRun_ = 0; n_ = 0;
                    o.trial = 2; o.why = "plain 60 holds in the trial's latest three seconds: kept";
                    return o;
                }
                if (trialTick_ < p_.trialSecs + p_.trialRecover) {
                    o.trial = 4; o.why = "the trial is recovering: its latest three seconds are judged, one second more";
                    return o;
                }
            }
            return FailTrial(nowSec);
        }
        return o;
    }
    Out FailTrial(double nowSec) {
        trial_ = false;
        const int next = trialWait_ > p_.trialCap / 2 ? p_.trialCap : trialWait_ * 2;
        trialWait_ = next;
        // (do not let optimistic holdsVerdict bypass trialWait_ backoff; re-arm only after 3 quiet !holdsVerdict seconds or a passing trial)
        // (pace312b: a timed trial that began while the costs did NOT fit and failed says nothing against the costs' verdict: the deadline's return stays armed for when they do fit)
        if (!(p_.deadline && !trialFit_)) fastArmed_ = false;
        holdsOffRun_ = 0;
        Out r = Move(kEven30, nowSec, "plain 60 does not hold in the trial: back to an even 30", false);
        r.trial = 3; r.nextTrialSec = next;
        return r;
    }
    Out Move(int m, double nowSec, const char* why, bool byGovernor) {
        Out o;
        o.changed = m != mode_;
        o.mode = m;
        o.byGovernor = byGovernor;
        o.why = why;
        if (flightHeld_ && m != kEven30) { note_ = MakeNote(3); flightHeld_ = false; }   // (flight30: the way back to 60)
        if (m != mode_) { mode_ = m; lastChange_ = nowSec; Enter(nowSec); }
        return o;
    }
    // flight30: a second of a non-interactive flight (the policy is otherwise not ticked: play is false). At plain 60 (not in a trial), after flightNeed seconds in a row whose costs
    // cannot hold 60 (a first-use / forgiven-stall second neither counts nor breaks the run), and the gap rule: the even 30 for the rest of the flight. Level 2 only notes it.
    Out FlightTick(double nowSec, const Sec& s) {
        Out o;
        o.mode = mode_;
        flightSeen_ = true;
        ++flightSecs_;
        if (flightHeld_ || flightWould_) {
            ++heldSecs_; ++heldN_;
            heldGame_ += s.gameMs; heldFe_ += s.feMs; heldGpu_ += s.gpuMs;
            return o;
        }
        if (mode_ != kPlain60 || trial_) return o;
        const bool clean = s.quiet && !s.firstUse && !s.forgiven;
        const bool hopeless = clean && PlainCostsHopeless(s.gameMs, s.feMs, s.gpuMs);
        flightOver_ = hopeless ? flightOver_ + 1 : (clean ? 0 : flightOver_);
        if (flightOver_ < p_.flightNeed || nowSec - lastChange_ < p_.gapSec) return o;
        flightOver_ = 0;
        heldSecs_ = 1; heldN_ = 1; heldGame_ = s.gameMs; heldFe_ = s.feMs; heldGpu_ = s.gpuMs;
        if (p_.flight30 == 2) {
            flightWould_ = true;
            note_ = MakeNote(4);
            return o;
        }
        flightHeld_ = true;
        note_ = MakeNote(1);
        Out m = Move(kEven30, nowSec, "a flight whose measured costs cannot hold plain 60: the even 30 for the rest of the flight", false);
        return m;
    }
    // flight30: the first second of play after a flight. A held flight gives the return its credit: the first judgement after flightCredit seconds of control instead of settlePlay.
    void FlightEnded() {
        flightSeen_ = false;
        if (flightHeld_) {
            ctrlSec_ = 0;
            const int need = p_.settlePlay - p_.flightCredit;
            if (playSec_ < need) playSec_ = need;
            note_ = MakeNote(2);
        } else if (flightWould_) {
            note_ = MakeNote(5);
            flightWould_ = false;
        }
        flightSecs_ = flightOver_ = 0;
    }
    FlightNote MakeNote(int kind) const {
        FlightNote n;
        n.kind = kind; n.flightSecs = kind == 3 ? heldSecs_ : flightSecs_; n.heldSecs = heldSecs_; n.ctrlSecs = ctrlSec_;
        if (kind == 1 || kind == 4) { n.gameMs = heldGame_; n.feMs = heldFe_; n.gpuMs = heldGpu_; }
        else if (heldN_ > 0) { n.gameMs = heldGame_ / heldN_; n.feMs = heldFe_ / heldN_; n.gpuMs = heldGpu_ / heldN_; }
        return n;
    }
    Params p_;
    Stall stall_ = Stall::Off;
    bool firstTrial_ = true;
    unsigned recentPass_ = 0;
    int mode_ = kEven30;
    int n_ = 0;
    bool fit_[kMax] = {}, bad_[kMax] = {};
    double entered_ = 0, lastChange_ = -1e9, blockedSec_ = 0;
    int playSec_ = 0, quietRun_ = 0, modeSec_ = 0, evenSec_ = 0, holdsRun_ = 0, holdsOffRun_ = 0, retryMul_ = 1, trialWait_ = 10, trialTick_ = 0, trialGood_ = 0, okRun_ = 0;
    double trialSum_ = 0;   // (GXV_EVEN60_TRIAL_MEAN: the judged seconds of the trial)
    int trialN_ = 0;
    double trialLast_[3] = {};   // (GXV_EVEN60_TRIAL_RECOVER: the latest three judged seconds)
    bool trial_ = false, fastArmed_ = true;
    int overRun_ = 0, trialExtra_ = 0;                       // (pace312b)
    bool trialFit_ = false;
    bool flightHeld_ = false, flightWould_ = false, flightSeen_ = false;   // (flight30)
    int flightSecs_ = 0, flightOver_ = 0, heldSecs_ = 0, heldN_ = 0, ctrlSec_ = 0;
    double heldGame_ = 0, heldFe_ = 0, heldGpu_ = 0;
    FlightNote note_;
    unsigned events_ = 0, fastDrops_ = 0, fastReturns_ = 0;
};

}  // namespace hrwmp
}  // namespace port
