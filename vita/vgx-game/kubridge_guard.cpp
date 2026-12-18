// kubridge calls must not run when the console's kubridge cannot answer them.
//
// The game links kubridge through its weak stub library, so a console without kubridge still starts. A console WITH an older
// kubridge is different: the plug-in is loaded, but a function it does not export (kuPowerGetSysClockFrequency is new in 0.3.1)
// leaves that import unlinked, and calling it jumps to address 0 (3.2 start-up crash, issue #53: prefetch abort at PC 0 on the
// render thread, in StartGl's kubridge probe). Checking the function's address does not help: the stub is always there.
// vitaGL's own cache-flush helper (vgl_dcache_flush) makes the same probe on its first buffer update.
//
// Every reference to these three functions (the port's and vitaGL's) is wrapped at link time (-Wl,--wrap, CMakeLists.txt).
// A wrapper calls kubridge only after reading the import stub and finding the code the system writes there for a kernel
// call (mov r12, #number / svc #0 / bx lr). Anything else counts as not linked: the clock probe answers -1, which every
// caller already treats as "no usable kubridge" (no cached stream arena, no exception handler: the 3.0.4 paths).
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#if defined(__vita__)
#include <psp2/kernel/sysmem.h>
#endif

extern "C" {
void __real_kuKernelFlushCaches(const void* ptr, unsigned int len);
int __real_kuPowerGetSysClockFrequency(void);
int __real_kuKernelRegisterExceptionHandler(unsigned int type, void* handler, void* old_handler, void* opt);
void port_log_summary(const char* fmt, ...) __attribute__((weak, format(printf, 1, 2)));
void port_log(const char* fmt, ...) __attribute__((weak, format(printf, 1, 2)));
}

namespace {

enum Fn { kFlush = 0, kExc = 1, kClock = 2, kCount = 3 };
const char* const kNames[kCount] = {"kuKernelFlushCaches", "kuKernelRegisterExceptionHandler", "kuPowerGetSysClockFrequency"};
int g_state[kCount] = {-1, -1, -1};   // -1 not looked at yet, 0 not linked, 1 linked
int g_logged = 0;

const void* StubOf(int fn) {
    // volatile: the addresses are link-time constants, and the compiler must still read the code behind them
    const void* volatile stubs[kCount] = {reinterpret_cast<const void*>(&__real_kuKernelFlushCaches),
                                          reinterpret_cast<const void*>(&__real_kuKernelRegisterExceptionHandler),
                                          reinterpret_cast<const void*>(&__real_kuPowerGetSysClockFrequency)};
    return stubs[fn];
}

bool SyscallStub(const void* fn, uint32_t w[3]) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(fn) & ~uintptr_t(3);
    if (p == 0) return false;
    const volatile uint32_t* code = reinterpret_cast<const volatile uint32_t*>(p);
    w[0] = code[0];
    w[1] = code[1];
    w[2] = code[2];
    const bool movw = (w[0] & 0xFFF0F000u) == 0xE300C000u;   // movw r12, #imm16
    const bool mov = (w[0] & 0xFFFFF000u) == 0xE3A0C000u;    // mov r12, #imm
    return (movw || mov) && w[1] == 0xEF000000u /* svc #0 */ && w[2] == 0xE12FFF1Eu /* bx lr */;
}

void Log(const char* fmt, int a, const char* b, unsigned c, unsigned d, unsigned e) {
    if (port_log_summary) port_log_summary(fmt, a, b, c, d, e);
    else if (port_log) port_log(fmt, a, b, c, d, e);
}

bool Linked(int fn) {
    int s = __atomic_load_n(&g_state[fn], __ATOMIC_ACQUIRE);
    if (s >= 0) return s != 0;
    uint32_t w[3] = {0, 0, 0};
    bool ok = SyscallStub(StubOf(fn), w);
    const char* off = getenv("GXV_KUBRIDGE_OFF");   // test switch: 1 = behave as if kubridge could answer nothing
    if (off && *off && atoi(off) != 0) ok = false;
    __atomic_store_n(&g_state[fn], ok ? 1 : 0, __ATOMIC_RELEASE);
    if (__atomic_fetch_or(&g_logged, 1 << fn, __ATOMIC_ACQ_REL) & (1 << fn)) return ok;
    Log("kubridge: %d %s (import stub %08x %08x %08x)", ok ? 1 : 0, kNames[fn], w[0], w[1], w[2]);
    return ok;
}

}  // namespace

// One line in the player's log at the first probe (just before vitaGL's pools are made): the free memory the process starts with, which of the
// two pool plans (cached stream arena: 48 MiB RAM pool; without kubridge or in Safe Mode's probe-free path: 64 MiB) follows, and the RAM pool
// StartGl will ask for with its default numbers (free main minus the 40 MiB it leaves to the system, capped, 16 MiB at least). Log only: nothing
// here changes a size. A start-up report that stops before vitaGL then still says how much memory the console gave the game.
static void LogStartMemory(bool usable) {
#if defined(__vita__)
    static int done = 0;
    if (__atomic_exchange_n(&done, 1, __ATOMIC_ACQ_REL)) return;
    SceKernelFreeMemorySizeInfo fi;
    memset(&fi, 0, sizeof(fi));
    fi.size = sizeof(fi);
    if (sceKernelGetFreeMemorySize(&fi) < 0) return;
    const unsigned capKib = usable ? 48u * 1024u : 64u * 1024u;
    const unsigned freeKib = static_cast<unsigned>(fi.size_user / 1024u);
    unsigned ramKib = freeKib > 40u * 1024u ? freeKib - 40u * 1024u : 0u;
    if (ramKib > capKib) ramKib = capKib;
    if (ramKib < 16u * 1024u) ramKib = 16u * 1024u;
    const char* const how = usable ? "kubridge path" : "no usable kubridge";
    const char* const note = freeKib < 40u * 1024u + capKib ? " - SHORT: less than the 40 MiB reserve plus the pool is free, the pool is cut" : "";
    if (port_log_summary)
        port_log_summary("memory at start-up: free main %u KiB, cdram %u KiB, phycont %u KiB; default vitaGL RAM pool %u KiB (%s)%s", freeKib,
                         static_cast<unsigned>(fi.size_cdram / 1024u), static_cast<unsigned>(fi.size_phycont / 1024u), ramKib, how, note);
    else if (port_log)
        port_log("memory at start-up: free main %u KiB, cdram %u KiB, phycont %u KiB; default vitaGL RAM pool %u KiB (%s)%s", freeKib,
                 static_cast<unsigned>(fi.size_cdram / 1024u), static_cast<unsigned>(fi.size_phycont / 1024u), ramKib, how, note);
#else
    (void) usable;   // (host tests: no Vita memory query)
#endif
}

extern "C" int __wrap_kuPowerGetSysClockFrequency(void) {
    // "Usable kubridge" for every caller means the clock AND the cache flush answer (vitaGL flushes through kubridge after this
    // probe says yes), so the probe says no unless both are linked.
    const bool usable = Linked(kClock) && Linked(kFlush);
    LogStartMemory(usable);
    if (!usable) return -1;
    return __real_kuPowerGetSysClockFrequency();
}

extern "C" void __wrap_kuKernelFlushCaches(const void* ptr, unsigned int len) {
    if (Linked(kFlush)) __real_kuKernelFlushCaches(ptr, len);
}

extern "C" int __wrap_kuKernelRegisterExceptionHandler(unsigned int type, void* handler, void* old_handler, void* opt) {
    if (!Linked(kExc)) return -1;
    return __real_kuKernelRegisterExceptionHandler(type, handler, old_handler, opt);
}
