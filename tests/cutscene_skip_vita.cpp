// 3.0.3 (GitHub #48): Holding X during dialogue or in-engine cutscenes on PS Vita must NOT silently enter
// unrendered muted fast-forward (which appeared to freeze or cut off Rosalina's opening scene and NPC dialogue).
// Instead, X passes straight through to SMG's vanilla 3x text speed-up, while movies, galaxy intro cameras,
// and fly-in starters keep native hold-X skipping, and opt-in fast-forward (VR / GXV_SKIP_FASTFORWARD=1) stays intact.
// Build & run: tools/test_cutscene_skip_vita.sh
#ifdef NDEBUG
#error "needs assert()"
#endif
#include "port/compat.h"
#include "port/port.h"
#include <cassert>
#include <cstdio>
#include <cstdint>

static int64_t gNowNs = 1000000000ll;
static int gRealA = 0;
static bool gMpActive = false;
static bool gMpGroupVote = false;

namespace MpFlow {
bool skipVote(int kind) {
    if (kind < 0) return gMpGroupVote;
    return true;
}
}

extern "C" {
int64_t port_host_time_ns(void) { return gNowNs; }
int port_input_real_a(void) { return gRealA; }
int port_net_session_lockstep(void) { return gMpActive ? 1 : 0; }
bool mp_active(void) { return gMpActive; }
void port_log(const char*, ...) {}
void port_host_heap_log(const char*) {}
void port_xskip_accept(int) {}
}

static void step(int kind, int64_t dtNs = 16666667ll) {
    gNowNs += dtNs;
    port_skip_context(kind);
}

int main() {
    port_skip_set_hold_seconds(1.0f);

    // 1. Vita default (fast-forward disabled for local hold): when compiled with -D__vita__ the default
    //    is ALREADY off without calling port_skip_set_fast_forward(0); on non-Vita hosts test explicit 0.
#ifndef __vita__
    port_skip_set_fast_forward(0);
#endif
    gRealA = 0;
    step(PORT_SKIP_NONE);

    // Dialogue (PORT_SKIP_TALK = 5): hold X for 3 seconds (180 frames).
    gRealA = 1;
    step(PORT_SKIP_TALK);  // starts while A already held? Reset cleanly: enter talk first, then press X.
    gRealA = 0;
    step(PORT_SKIP_TALK);
    gRealA = 1;
    for (int i = 0; i < 180; ++i) {
        step(PORT_SKIP_TALK);
        assert(!port_skip_fast_forwarding());
        assert(port_skip_inject_a() == -1);  // X reaches SMG directly -> vanilla 3x text speed!
        assert(port_skip_context_kind() == PORT_SKIP_TALK);
    }
    float prog = -1; int ff = -1; unsigned skips = 99;
    port_skip_indicator(&prog, &ff, &skips);
    assert(prog == 0.0f && ff == 0 && skips == 0);

    // Cutscene dialogue (PORT_SKIP_DEMO = 4, e.g. Rosalina's opening scene): hold X for 3 seconds.
    gRealA = 0;
    step(PORT_SKIP_DEMO);
    gRealA = 1;
    for (int i = 0; i < 180; ++i) {
        step(PORT_SKIP_DEMO);
        assert(!port_skip_fast_forwarding());
        assert(port_skip_inject_a() == -1);
        assert(port_skip_context_kind() == PORT_SKIP_DEMO);
    }
    port_skip_indicator(&prog, &ff, &skips);
    assert(prog == 0.0f && ff == 0 && skips == 0);

    // 1b. MP groupSkip vote for PORT_SKIP_DEMO MUST NOT force Vita into unrendered fast-forward!
    //     While MP groupSkip for native skips (PORT_SKIP_OPENING) still skips cleanly.
    gMpActive = true;
    gMpGroupVote = true;
    gRealA = 0;
    step(PORT_SKIP_DEMO);
    assert(!port_skip_fast_forwarding());
    step(PORT_SKIP_OPENING);
    assert(port_skip_take(PORT_SKIP_OPENING) == 1);
    gMpActive = false;
    gMpGroupVote = false;

    // 2. Native skips (MOVIE, OPENING, STARTER) STILL work on Vita after 1.0 s hold!
    const int nativeKinds[] = {PORT_SKIP_MOVIE, PORT_SKIP_OPENING, PORT_SKIP_STARTER};
    unsigned expectedSkips = 1;  // 1 from MP OPENING groupSkip above
    for (int k : nativeKinds) {
        gRealA = 0;
        step(PORT_SKIP_NONE);
        step(k);
        gRealA = 1;
        bool took = false;
        for (int i = 0; i < 75 && !took; ++i) {
            step(k);
            if (port_skip_take(k)) took = true;
        }
        assert(took);
        assert(!port_skip_fast_forwarding());
        assert(port_skip_inject_a() == 0);  // A masked until released so Mario doesn't jump on frame 1
        gRealA = 0;
        assert(port_skip_inject_a() == -1);
        ++expectedSkips;
        port_skip_indicator(&prog, &ff, &skips);
        assert(skips == expectedSkips);
    }

    // 3. Opt-in fast-forward (VR / GXV_SKIP_FASTFORWARD=1): holding X for 1.0 s during DEMO enters fast-forward
    //    and port_skip_interrupt() stops it cleanly.
    port_skip_set_fast_forward(1);
    gRealA = 0;
    step(PORT_SKIP_NONE);
    step(PORT_SKIP_DEMO);
    gRealA = 1;
    for (int i = 0; i < 75; ++i) step(PORT_SKIP_DEMO);
    assert(port_skip_fast_forwarding());
    assert(port_skip_interrupt() == 1);
    assert(!port_skip_fast_forwarding());

    // 4. Pointer drag-hold mode bridge (GitHub #47): reports active while context is fresh, 0 when stale.
    port_pointer_set_drag_mode(1);
    assert(port_pointer_drag_mode() == 1);
    gNowNs += 500000000ll;  // > 200 ms without context update -> stale
    assert(port_pointer_drag_mode() == 0);
    step(PORT_SKIP_NONE);
    assert(port_pointer_drag_mode() == 1);
    port_pointer_set_drag_mode(0);
    assert(port_pointer_drag_mode() == 0);

    std::puts("PASS: cutscene_skip_vita (dialogue/cutscene hold-X never freezes on Vita; native skips & drag-mode bridge verified)");
    return 0;
}
