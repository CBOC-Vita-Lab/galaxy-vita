// Internal interface of the port platform layer (not seen by decomp code).
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------
void port_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void port_fatal(const char* fmt, ...) __attribute__((format(printf, 1, 2), noreturn));
// Also write the log to this file, keeping the previous one as <path>.prev.
void port_log_file(const char* path);
void port_log_flush(void);  // (Vita: the log is written in batches by a helper thread; call this before the process ends on purpose)
#define PORT_LOG(...) port_log(__VA_ARGS__)

// ---------------------------------------------------------------------------
// Logical console windows. Desktop defaults keep the original mappings;
// Vita and PETARI_NATIVE_ADDRESSES use native pointers and translated offsets.
//   MEM1 cached 0x80000000 (uncached mirror 0xC0000000)
//   MEM2 cached 0x90000000 (uncached mirror 0xD0000000)
//   game library image loaded at 0x98000000 by the launcher
//   low pool (thread stacks etc) at 0xA0000000
// ---------------------------------------------------------------------------
#define PORT_MEM1_BASE 0x80000000u
#define PORT_MEM2_BASE 0x90000000u
#if defined(__vita__) || defined(PORT_ARMHF_HARNESS)
// Preserve the original Wii banks, leaving user RAM for native heaps/stacks.
// (PORT_ARMHF_HARNESS: the 32-bit armhf Linux build that runs under qemu to count instructions; it takes
// the Vita's sizes so that the game's heaps, and so its code paths, are the Vita's.)
#ifndef PORT_MEM1_SIZE
#define PORT_MEM1_SIZE 0x01800000u /* 24 MiB */
#endif
#ifndef PORT_MEM2_SIZE /* overridable with -DPORT_MEM2_SIZE=... (build-vita-vgx.sh: VITA_MEM2_MIB) */
#define PORT_MEM2_SIZE 0x04000000u /* 64 MiB */
#endif
#else
#define PORT_MEM1_SIZE 0x08000000u /* 128 MiB (Wii: 24 MiB) */
#define PORT_MEM2_SIZE 0x08000000u /* 128 MiB (Wii: 64 MiB) */
#endif
#define PORT_MEM1_UNCACHED 0xC0000000u
#define PORT_MEM2_UNCACHED 0xD0000000u
#define PORT_LIB_BASE 0x98000000u
#define PORT_LIB_SIZE 0x08000000u
#define PORT_LOWPOOL_BASE 0xA0000000u
#define PORT_LOWPOOL_SIZE 0x10000000u
#define PORT_LOCKED_CACHE 0xE0000000u

int port_mem_init(void);
// The disc's ID (game code + maker, 6 characters), which the console's
// loader leaves at the start of memory.
void port_mem_set_disc_id(const char* id);
// Page-granular allocations below 4 GiB (never freed individually).
void* port_low_alloc(size_t size);
int port_is_game_memory(const void* p);
int port_is_mem1(const void* p);
int port_is_mem2(const void* p);
int port_is_native_range(const void* p, size_t size);

// Translation between game "physical" addresses (as programmed into GPU/DSP
// registers) and host pointers.
void* port_phys_to_host(uint32_t phys);
void* port_phys_to_uncached(uint32_t phys);
uint32_t port_host_to_phys(const void* p);
void* port_resolve_gpu_address(uint32_t address);
// Actual immutable registered region containing an original physical address.
// Does not join disjoint banks, invent a window or allocate. Failure clears all
// supplied outputs. Caller retains guest CPU ownership throughout borrowed reads.
int port_physical_window(uint32_t address, void** data, uint32_t* base, size_t* bytes);

// ---------------------------------------------------------------------------
// The disc the game's files come from (platform/src/dvd/dvd.cpp)
// ---------------------------------------------------------------------------
typedef struct PortLanguage {
    const char* name;    // as the `language` setting spells it: "english", "french"...
    const char* folder;  // the folder the game reads that language's texts from
    int code;            // the language as the console's setting (SC_LANG_*)
} PortLanguage;
#define PORT_DISC_MAX_LANGUAGES 6
typedef struct PortDisc {
    const char* id;      // game code + maker: "RMGP01", "RMGE01"...
    const char* region;  // for the log
    // The languages the disc has texts in, its own first.
    PortLanguage languages[PORT_DISC_MAX_LANGUAGES];
    int languageCount;
} PortDisc;
// The disc whose converted files are in `root`, told by the language folders
// in its file table (sys/fst.bin); null when they are those of no region the
// port knows, or the texts are not there.
const PortDisc* port_dvd_identify(const char* root);
// The disc of the running game.
const PortDisc* port_dvd_disc(void);
// The game's language.  The running disc's languages (those whose texts the
// copy has; index 0 is the disc's own), the one asked for by name
// (port_language_set, at any time: the game reads it once, when it starts)
// as an index into them (0 when the disc lacks it), and the one the game
// started in (-1 before it has).  port_language_start is the game's read:
// the console's setting (SC_LANG_*) for the language asked for.
int port_language_count(void);
void port_dvd_set_root(const char* root);
const char* port_language_name(int index);
void port_language_set(const char* name);
int port_language_wanted(void);
int port_language_running(void);
int port_language_start(void);

// ---------------------------------------------------------------------------
// Virtual CPU: interrupts
// Hardware-like host threads raise interrupt bits; they are delivered on the
// game "CPU" at safe points (OS calls, GX flushes) or when the CPU is idle.
// ---------------------------------------------------------------------------
enum PortIrq {
    PORT_IRQ_ALARM = 0,
    PORT_IRQ_VI,
    PORT_IRQ_DVD,
    PORT_IRQ_AI,
    PORT_IRQ_DSP,
    PORT_IRQ_PE_TOKEN,
    PORT_IRQ_PE_FINISH,
    PORT_IRQ_NAND,
    PORT_IRQ_WPAD,
    PORT_IRQ_COUNT
};
typedef void (*PortIrqHandler)(void);
void port_irq_set_handler(int irq, PortIrqHandler handler);
void port_irq_raise(int irq);  // thread-safe, from any host thread
void port_irq_poll(void);      // safe point; only from the thread owning the CPU
void port_irq_poll_at(void* site);  // the same, naming the code to blame in the PETARI_GAPLOG report (operator new passes its caller)

// ---------------------------------------------------------------------------
// Threads
// ---------------------------------------------------------------------------
// Boots the OS layer and runs `entry` as the Wii default thread (priority 16).
void port_os_boot(void (*entry)(void));
int port_is_game_thread(void);
int port_lc_mutex_fast(void); /* GXV_LC_MUTEX_FAST (os_thread.cpp): 1 = OSMutex.c skips its diagnostic caller check */
// Stronger than TLS membership: a parked guest thread does not own the CPU.
int port_owns_game_cpu(void);
int64_t port_host_time_ns(void);  // monotonic
void port_host_sleep_ns(int64_t ns);

// PS Vita only (vita/runtime/memory.cpp; absent elsewhere, where port_thread_class does nothing): sets the calling thread's
// scheduling priority by role. 1 clocks, 2 disc reader, 3 game and renderer threads, 4 background work (movie decoders).
int port_vita_thread_class(int cls) __attribute__((weak));
static inline void port_thread_class(int cls) {
    if (port_vita_thread_class) port_vita_thread_class(cls);
}
// Thread layout (PS Vita only; port/core_layout.h): a helper thread that has no class (log writer, watchdog) calls port_thread_helper();
// with GXV_CORE0_ALONE=1 it moves off the game's core 0. The disc read-ahead worker and a movie decoder call port_thread_io(): with
// GXV_CORE3_IO=1 they try the system core and keep it only when the kernel grants it. Both do nothing elsewhere and with the switches off.
int port_vita_thread_helper(void) __attribute__((weak));
int port_vita_thread_io(int kind, int index) __attribute__((weak));
static inline int port_thread_helper(void) {
    return port_vita_thread_helper ? port_vita_thread_helper() : 0;  // the mask applied; 0: nothing changed (switch off, or not Vita)
}
static inline void port_thread_io(int kind, int index) {
    if (port_vita_thread_io) port_vita_thread_io(kind, index);
}

// Freezes the game: the video retrace and audio DMA clocks stop, so the game
// thread waits in VIWaitForRetrace and no new audio is mixed.  Used while the
// headset session does not have input focus (system menu, headset removed).
void port_set_paused(int paused);
int port_is_paused(void);

// A video retrace timed by the headset's display (vi.cpp).  While these keep
// coming, the free-running 59.94 Hz clock stays quiet, so every game frame
// stays on screen for the same whole number of display refreshes.
void port_vi_retrace(void);

// Cutscene skipping (platform/src/port/cutscene_skip.cpp; the game's side is
// in port/compat.h).
void port_skip_set_hold_seconds(float seconds);  // 0 turns skipping off
void port_skip_set_fast_forward(int allow);      // 0 disables unrendered fast-forward for DEMO/TALK (-1 = env/platform default)
int port_skip_inject_a(void);                    // A as the game should read it, -1: as pressed
void port_skip_indicator(float* progress, int* forwarding, unsigned* skips);
int port_skip_context_kind(void);                // PORT_SKIP_* of the dialogue or cutscene on screen, 0 none (cutscene_skip.cpp)
void port_pointer_set_drag_mode(int active);     // 1 while a Sling Pod, Pull Star, Spider Web, or Bubble wants touch-and-drag A hold
int port_pointer_drag_mode(void);
int port_input_real_a(void);  // controller 0's A button as the player presses it (wpad.cpp)
// The camera's left and right turns swapped (the invert_camera setting; the
// game's side is port_input_camera_inverted in port/compat.h).
void port_input_set_camera_inverted(int inverted);
int port_input_camera_inverted(void);
void port_input_set_camera_invert_mask(int mask);
int port_input_camera_invert_mask(void);
void port_input_cam_stick(float* outX, float* outY);

// Frame-time statistics (platform/src/port/perf.cpp), logged every 10 s.
void port_perf_frame_begin(void);      // the game thread starts a frame
void port_perf_frame_work_done(void);  // ... and waits for the retrace
void port_perf_record(int64_t ns);     // GX command recording, game thread
void port_perf_prepare(int64_t ns);    // a frame prepared for the renderer
void port_perf_render(int64_t cpuNs, int64_t uploadNs);  // a displayed frame
void port_perf_gpu_wait(int64_t ns);   // GPU time after submission (simulation)

#ifdef __cplusplus
}
#endif
