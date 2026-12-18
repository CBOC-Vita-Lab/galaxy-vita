// Galaxy 3.2.1: host test of vita/vgx-game/kubridge_guard.cpp (the link-time guard for the three kubridge imports).
// The guard source is included, so the production decoder, the state cache and the three wrappers are what runs here.
//   mode A (default)        : __real_ku* are counting functions: wrapper results and call counts for every combination of linked states
//   mode B (-DSTUBS_AS_DATA): __real_ku* are DATA holding ARM words (the first three words of a real kernel-call stub, an unlinked
//                             stub); Linked() reads them exactly as it reads the console's import stubs
// The sample words of a linked stub come from a real console core dump (SceLibKernel's own syscall stubs, galaxy-vita issue #53):
//   e300c049 movw r12,#0x49 / ef000000 svc #0 / e12fff1e bx lr
#include "../vita/vgx-game/kubridge_guard.cpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <thread>

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

#ifdef STUBS_AS_DATA
// (__real_ku*, port_log_summary and port_log are defined as data by tests/kubridge_guard_stubs_data.cpp)
#else
static int g_calls[3];
static int g_clockResult = 333;
static int g_excResult = 0;
extern "C" void __real_kuKernelFlushCaches(const void*, unsigned int) { ++g_calls[0]; }
extern "C" int __real_kuKernelRegisterExceptionHandler(unsigned int, void*, void*, void*) { ++g_calls[1]; return g_excResult; }
extern "C" int __real_kuPowerGetSysClockFrequency(void) { ++g_calls[2]; return g_clockResult; }
extern "C" void port_log_summary(const char*, ...) {}
extern "C" void port_log(const char*, ...) {}
#endif

static bool Decode(const uint32_t (&w)[3]) {
    alignas(16) static uint32_t buf[4];
    std::memcpy(buf, w, sizeof w);
    uint32_t seen[3] = {0, 0, 0};
    const bool r = SyscallStub(buf, seen);
    CHECK(seen[0] == w[0] && seen[1] == w[1] && seen[2] == w[2]);   // the words are reported for the log line
    return r;
}

static void ResetState() { for (int& s : g_state) s = -1; g_logged = 0; }

int main() {
    // ---- the decoder: linked stubs
    CHECK(Decode({0xE300C049u, 0xEF000000u, 0xE12FFF1Eu}));   // the real console sample
    CHECK(Decode({0xE300C25Cu, 0xEF000000u, 0xE12FFF1Eu}));   // another real one (syscall 0x25c)
    CHECK(Decode({0xE301C234u, 0xEF000000u, 0xE12FFF1Eu}));   // movw with a non-zero imm4 (syscall number >= 0x1000)
    CHECK(Decode({0xE30FCFFFu, 0xEF000000u, 0xE12FFF1Eu}));   // largest 16-bit number
    CHECK(Decode({0xE3A0C0FFu, 0xEF000000u, 0xE12FFF1Eu}));   // the mov r12,#imm form
    // ---- unlinked or foreign stubs (every one of them must read as "not linked")
    CHECK(!Decode({0x00000000u, 0x00000000u, 0x00000000u}));  // zero page: jumping here ended at pc 0 in 3.2
    CHECK(!Decode({0x00010008u, 0x6DB9389Bu, 0x13371337u}));  // the import record as the linker writes it (never patched)
    CHECK(!Decode({0xE3E00000u, 0xE12FFF1Eu, 0xE320F000u}));  // mvn r0,#0 / bx lr: a fallback that answers -1 by itself
    CHECK(!Decode({0xE3A00000u, 0xE12FFF1Eu, 0xE320F000u}));  // mov r0,#0 / bx lr
    CHECK(!Decode({0xE300B049u, 0xEF000000u, 0xE12FFF1Eu}));  // movw r11 (not r12)
    CHECK(!Decode({0xE340C000u, 0xEF000000u, 0xE12FFF1Eu}));  // movt r12 first
    CHECK(!Decode({0xE300C049u, 0xEF000001u, 0xE12FFF1Eu}));  // svc #1
    CHECK(!Decode({0xE300C049u, 0xEF000000u, 0xE12FFF1Cu}));  // bx r12 instead of bx lr
    CHECK(!Decode({0xE300C049u, 0xE12FFF1Eu, 0xEF000000u}));  // wrong order
    CHECK(!Decode({0x0300C049u, 0xEF000000u, 0xE12FFF1Eu}));  // movweq (condition not AL)
    CHECK(!Decode({0xE300C049u, 0x0F000000u, 0xE12FFF1Eu}));  // svceq
    {   // null address, and a Thumb-bit address (the stub is ARM code: bit 0 must not move the read)
        uint32_t seen[3];
        CHECK(!SyscallStub(nullptr, seen));
        CHECK(!SyscallStub(reinterpret_cast<const void*>(uintptr_t(3)), seen));            // rounds down to 0: refused, not read
        alignas(16) static uint32_t buf[4] = {0xE300C049u, 0xEF000000u, 0xE12FFF1Eu, 0};
        CHECK(SyscallStub(reinterpret_cast<const char*>(buf) + 1, seen));
    }

#ifdef STUBS_AS_DATA
    // ---- Linked() against data standing in for the import stubs: Flush linked, Exception handler NOT linked, Clock linked
    ResetState();
    unsetenv("GXV_KUBRIDGE_OFF");
    CHECK(Linked(kFlush));
    CHECK(!Linked(kExc));
    CHECK(Linked(kClock));
    CHECK(g_state[kFlush] == 1 && g_state[kExc] == 0 && g_state[kClock] == 1);   // the answers are cached
    CHECK(g_logged == 7);                                                       // one log line per function
    // an unlinked exception-handler import is refused without calling anything (the stub is data here: a call would crash)
    CHECK(__wrap_kuKernelRegisterExceptionHandler(0, nullptr, nullptr, nullptr) == -1);
    // the test switch: kubridge "answers nothing"
    ResetState();
    setenv("GXV_KUBRIDGE_OFF", "1", 1);
    CHECK(!Linked(kFlush) && !Linked(kExc) && !Linked(kClock));
    ResetState();
    setenv("GXV_KUBRIDGE_OFF", "0", 1);
    CHECK(Linked(kFlush) && Linked(kClock));
    setenv("GXV_KUBRIDGE_OFF", "", 1);
    ResetState();
    CHECK(Linked(kFlush) && Linked(kClock));
#else
    // ---- the wrappers, for every combination of the three states (the real calls are counting functions here)
    for (int mask = 0; mask < 8; ++mask) {
        const bool flush = mask & 1, exc = mask & 2, clock = mask & 4;
        ResetState();
        g_state[kFlush] = flush; g_state[kExc] = exc; g_state[kClock] = clock;
        std::memset(g_calls, 0, sizeof g_calls);
        g_clockResult = 333; g_excResult = 0;

        // the clock probe says "usable kubridge" only when the clock AND the cache flush answer (vitaGL flushes after the probe)
        const int clk = __wrap_kuPowerGetSysClockFrequency();
        if (clock && flush) { CHECK(clk == 333); CHECK(g_calls[2] == 1); }
        else { CHECK(clk == -1); CHECK(g_calls[2] == 0); }
        CHECK(clk > 0 || clk == -1);   // every caller tests > 0 or >= 0 or == -1: no other value may leak out

        __wrap_kuKernelFlushCaches(nullptr, 0);
        CHECK(g_calls[0] == (flush ? 1 : 0));

        const int ex = __wrap_kuKernelRegisterExceptionHandler(1, nullptr, nullptr, nullptr);
        if (exc) { CHECK(ex == 0); CHECK(g_calls[1] == 1); }
        else { CHECK(ex == -1); CHECK(g_calls[1] == 0); }
        // the callers test `>= 0` for success, so -1 is a refusal and the real call's own error codes pass through
        if (exc) { g_excResult = int(0x80010016u); CHECK(__wrap_kuKernelRegisterExceptionHandler(1, nullptr, nullptr, nullptr) < 0); }
        // a console whose kubridge answers a clock of 0 or less keeps the "not usable" meaning
        if (clock && flush) { g_clockResult = 0; CHECK(__wrap_kuPowerGetSysClockFrequency() == 0); g_clockResult = -1; CHECK(__wrap_kuPowerGetSysClockFrequency() == -1); }
    }
    // ---- unlooked-at state on the host: the first look reads this machine's own code, which is no kernel-call stub
    ResetState();
    unsetenv("GXV_KUBRIDGE_OFF");
    CHECK(__wrap_kuPowerGetSysClockFrequency() == -1);
    CHECK(g_state[kClock] == 0);
    // concurrent first calls (the render thread and the main thread both probe at start-up): the same cached answer, one log claim each
    for (int round = 0; round < 200; ++round) {
        ResetState();
        g_logged = 0;
        std::atomic<int> go{0};
        std::atomic<int> bad{0};
        std::thread t[4];
        for (auto& th : t) th = std::thread([&] {
            while (!go.load()) {}
            if (__wrap_kuPowerGetSysClockFrequency() != -1) ++bad;
            __wrap_kuKernelFlushCaches(nullptr, 0);
            if (__wrap_kuKernelRegisterExceptionHandler(1, nullptr, nullptr, nullptr) != -1) ++bad;
        });
        go = 1;
        for (auto& th : t) th.join();
        CHECK(bad == 0);
        CHECK(g_state[kFlush] == 0 && g_state[kExc] == 0 && g_state[kClock] == 0);
        CHECK(g_logged == 7);
    }
#endif
    std::printf("kubridge_guard_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
