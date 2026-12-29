// GXV_AUDIO_LOADQ_MS (#56): the deeper device queue during a stage change. Links platform/src/audio/ai_dsp.cpp with a device that drains in
// real time and a game that answers each AI interrupt, runs a 7 sub-frame DSP frame, and, while "loading", stops dead for STALL ms every
// 400 ms. Usage: <binary> [stall ms [select [wait ms]]]. Prints: late blocks (silence), underruns, early interrupts (the next block asked for above the normal
// depth with the DSP frame unfinished), peak queue while loading, queue 1 s after the load, interrupts per second in play after it.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "port/audio_load_scene.h"
#include "port/port.h"

typedef void (*AIDCallback)(void);
extern "C" {
void AIInit(uint8_t*);
AIDCallback AIRegisterDMACallback(AIDCallback);
void AIInitDMA(uint32_t, uint32_t);
void AIStartDMA(void);
void DSPSendMailToDSP(uint32_t);
void port_audio_load_hint(void);
}

static int64_t Now() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void SleepMs(double ms) { usleep(static_cast<useconds_t>(ms * 1000)); }
static PortIrqHandler sHandlers[PORT_IRQ_COUNT];
static std::atomic<int64_t> sQueueEnd{0};
static std::atomic<int> sPending{0}, sBlocks{0}, sUnder{0}, sSilent{0}, sEarly{0}, sFrameBusy{0};

extern "C" {
void port_irq_set_handler(int irq, PortIrqHandler handler) { sHandlers[irq] = handler; }
void port_irq_raise(int irq) { if (irq == PORT_IRQ_AI && sHandlers[irq]) sHandlers[irq](); }
void port_log(const char*, ...) {}
void port_log_summary(const char*, ...) {}
int64_t port_host_time_ns(void) { return Now(); }
int64_t port_thread_cpu_us(void) { return 0; }
void port_vita_audio_clock_boost(void) {}
void port_vita_audio_mixer_boost(void) {}
void port_audio_irq_urgent(int) {}
void port_host_sleep_ns(int64_t ns) { usleep(static_cast<useconds_t>(ns / 1000)); }
int port_is_paused(void) { return 0; }
int port_handheld(void) { return 0; }
void port_host_alloc_scope_enter(void) {}
void port_host_alloc_scope_leave(void) {}
int64_t port_audio_queued_ns(void) { const int64_t q = sQueueEnd.load() - Now(); return q < 0 ? 0 : q; }
void port_audio_submit(const int16_t* block, uint32_t frames, uint32_t rate) {
    const int64_t now = Now();
    int64_t end = sQueueEnd.load();
    if (end < now) { if (sBlocks.load() > 4) sUnder++; end = now; }
    sQueueEnd.store(end + static_cast<int64_t>(frames) * 1000000000ll / rate);
    if (block[frames] != 0x7777 && sBlocks.load() > 20) sSilent++;  // (a late block: the ramp and then zeros)
    sBlocks++;
}
struct OSContext;
OSContext* OSGetCurrentContext(void) { return nullptr; }
void __DSPHandler(int, void*) {}
void port_heap_guard_register(const char*, const void* (*)(void*), void*) {}
int port_audio_underruns(void) { return sUnder.load(); }
int port_audio_take_peak(void) { return 0; }
int port_audio_take_speaker_stats(unsigned*, unsigned*) { return 0; }
}

static void OnAiIrq() {
    if (sFrameBusy.load() && port_audio_queued_ns() > 32000000 + 17500000) sEarly++;
    sPending.store(1);
}

int main(int argc, char** argv) {
    const double stall = argc > 1 ? atof(argv[1]) : 120.0;
    // "select": the load runs under the star select, before the player is asked (the hint GameSystemSceneController gives then).
    // With a wait: 1.2 s of load, the menu waits that long with the load suspended, the rest of the load runs ("menuMs": queue at its end).
    const bool select = argc > 2;
    const int64_t waitMs = argc > 3 ? atoll(argv[3]) : 0;
    const char* fixEnv = getenv("GXV_AUDIO_LOADQ_SELECT");
    const bool selectFix = !(fixEnv && fixEnv[0] == '0');
    static int16_t block[560 * 2];
    for (auto& s : block) s = 0x7777;
    const uint32_t addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(block));  // (built -no-pie: static data is below 4 GiB)
    AIRegisterDMACallback(OnAiIrq);
    AIInitDMA(addr, sizeof block);
    AIStartDMA();
    AIInit(nullptr);
    std::atomic<int> phase{0};  // 0 play, 1 loading, 2 end
    std::atomic<int64_t> menuQueue{0};
    std::thread game([&] {
        int64_t nextStall = 0, loadFrom = 0;
        while (phase.load() != 2) {
            if (phase.load() == 1) {
                if (!loadFrom) loadFrom = Now();
                const int64_t t = (Now() - loadFrom) / 1000000;
                const bool holding = waitMs && t >= 1200 && t < 1200 + waitMs;
                if (port::SceneLoadDeepQueue(true, select, holding, selectFix)) port_audio_load_hint();
                if (holding) {
                    menuQueue = port_audio_queued_ns();
                    nextStall = 0;
                } else if (!nextStall) {
                    nextStall = Now() + 250000000;
                }
                if (!holding && Now() >= nextStall) {
                    SleepMs(stall);
                    nextStall = Now() + 400000000;
                }
            }
            if (sPending.exchange(0)) {
                AIInitDMA(addr, sizeof block);
                sFrameBusy.store(1);
                for (uint32_t m : {3u, 0x82070000u, 0u, 0u}) DSPSendMailToDSP(m);
                for (int i = 0; i < 7; i++) {
                    SleepMs(0.3);
                    if (i == 6) sFrameBusy.store(0);
                    DSPSendMailToDSP(1);
                    DSPSendMailToDSP(0x00030000);
                }
            }
            SleepMs(0.5);
        }
    });
    SleepMs(1000);
    const int silent0 = sSilent.load(), under0 = sUnder.load();
    phase = 1;
    int64_t peak = 0;
    for (int i = 0; i < 1400; i++) {
        SleepMs(2);
        if (port_audio_queued_ns() > peak) peak = port_audio_queued_ns();
    }
    phase = 0;
    SleepMs(1500);
    const int64_t after = port_audio_queued_ns();
    const int b0 = sBlocks.load();
    SleepMs(1000);
    printf("late %d underruns %d early %d peakMs %d afterMs %d playBlocksPerS %d menuMs %d\n", sSilent.load() - silent0, sUnder.load() - under0, sEarly.load(),
           static_cast<int>(peak / 1000000), static_cast<int>(after / 1000000), sBlocks.load() - b0, static_cast<int>(menuQueue.load() / 1000000));
    phase = 2;
    game.join();
    fflush(stdout);
    _exit(0);
}
