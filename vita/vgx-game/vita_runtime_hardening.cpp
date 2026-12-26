// PS Vita runtime hardening helpers:
//   1. Pre-constructor-safe recursive SceKernelLwMutexWork lock wrapping newlib's
//      __sfp / __sfp_lock_acquire / __sfp_lock_release and backing fd_guard.cpp.
//   2. __wrap_pthread_create enforcing a 128 KiB minimum pthread stack size
//      (never touching FPSCR.FZ because fpbits.h requires gradual underflow).
//   3. Boot-truncated ux0:data/smg/crash.txt + optional weak kubridge exception
//      handler decoding Guest MEM1/MEM2 fault addresses with raw sceIo* calls.

#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#endif

#include <pthread.h>
#include <reent.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" void port_log_summary(const char* fmt, ...) __attribute__((weak));

#ifdef __vita__
extern "C" void port_os_mem_bounds(uintptr_t* mem1, size_t* mem1_sz,
                                   uintptr_t* mem2, size_t* mem2_sz) __attribute__((weak));
extern "C" int port_memory_region(unsigned index, void** base, void** alias,
                                  uint32_t* physical, uint32_t* size, int* kind) __attribute__((weak));

// Inline layout matching libkubridge_stub's KuKernelExceptionContext so this TU
// compiles and runs purely in userland when kubridge.skprx is absent.
struct KubridgeExceptionContext {
    SceUInt32 r0;
    SceUInt32 r1;
    SceUInt32 r2;
    SceUInt32 r3;
    SceUInt32 r4;
    SceUInt32 r5;
    SceUInt32 r6;
    SceUInt32 r7;
    SceUInt32 r8;
    SceUInt32 r9;
    SceUInt32 r10;
    SceUInt32 r11;
    SceUInt32 r12;
    SceUInt32 sp;
    SceUInt32 lr;
    SceUInt32 pc;
    SceUInt64 vfpRegisters[32];
    SceUInt32 SPSR;
    SceUInt32 FPSCR;
    SceUInt32 FPEXC;
    SceUInt32 FSR;
    SceUInt32 FAR;
    SceUInt32 exceptionType;
};
using KubridgeExceptionHandler = void (*)(KubridgeExceptionContext*);
struct KubridgeExceptionHandlerOpt {
    SceSize size;
};

extern "C" {
int kuKernelRegisterExceptionHandler(SceUInt32 type, KubridgeExceptionHandler handler,
                                     KubridgeExceptionHandler* oldHandler,
                                     KubridgeExceptionHandlerOpt* opt) __attribute__((weak));
int kuPowerGetSysClockFrequency(void) __attribute__((weak));
int __real_sceKernelExitProcess(int res) __attribute__((weak));
}

namespace {

[[noreturn]] void HardCrashExit(int code) noexcept {
    if (__real_sceKernelExitProcess) {
        __real_sceKernelExitProcess(code);
    }
    sceKernelExitProcess(code);
    __builtin_trap();
}

constexpr const char* kCrashPath = "ux0:data/smg/crash.txt";
constexpr const char* kCrashPrevPath = "ux0:data/smg/crash.prev.txt";
constexpr size_t kMinPthreadStackBytes = 128u * 1024u;
constexpr SceUInt kStdioLockTimeoutUs = 3000000u;
constexpr uint64_t kStdioLockLimitUs = 60000000u;  // (longer than a memory card takes to come back after sleep: dvd.cpp waits 25 s for it)

alignas(8) SceKernelLwMutexWork sSfpMutex{};
int sSfpGate = 0;   // 0 = uninit, 1 = initializing, 2 = ready, 3 = failed
int sSfpOwner = 0;
int sSfpDepth = 0;
bool sSfpKernelLocked = false;  // only the owner accesses sSfpDepth and sSfpKernelLocked
int sCrashEntered = 0;
int sHardeningInit = 0;
KubridgeExceptionHandler sOldHandlers[2] = {nullptr, nullptr};

bool SfpLockReady() noexcept {
    const int s = __atomic_load_n(&sSfpGate, __ATOMIC_ACQUIRE);
    if (s == 2) return true;
    if (s == 3) return false;
    int zero = 0;
    if (s == 0 && __atomic_compare_exchange_n(&sSfpGate, &zero, 1, false,
                                              __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        // SCE_KERNEL_ATTR_THREAD_PRIO (0x2000): wake highest-priority waiter first to avoid FIFO priority inversion.
        int rc = sceKernelCreateLwMutex(&sSfpMutex, "gxv_sfp", SCE_KERNEL_ATTR_THREAD_PRIO, 0, nullptr);
        if (rc < 0) rc = sceKernelCreateLwMutex(&sSfpMutex, "gxv_sfp", 0, 0, nullptr);
        __atomic_store_n(&sSfpGate, rc >= 0 ? 2 : 3, __ATOMIC_RELEASE);
        return rc >= 0;
    }
    const uint64_t gateDeadline = sceKernelGetProcessTimeWide() + static_cast<uint64_t>(kStdioLockTimeoutUs);
    while (__atomic_load_n(&sSfpGate, __ATOMIC_ACQUIRE) == 1) {
        if (sceKernelGetProcessTimeWide() >= gateDeadline) return false;
        sceKernelDelayThread(100);
    }
    return __atomic_load_n(&sSfpGate, __ATOMIC_ACQUIRE) == 2;
}

// fopen and fclose hold this lock through the card's own work (fd_guard.cpp), and a card that comes back after sleep can take longer than 3 s. Giving up then
// put two threads in newlib's FILE table at once: the crash the lock is there for. So 3 s is the limit only while a crash is being written down (the thread that
// holds the lock may be the one that crashed); otherwise a thread waits, up to kStdioLockLimitUs.
bool SfpMayGiveUp(uint64_t start) noexcept {
    const uint64_t waited = sceKernelGetProcessTimeWide() - start;
    return waited >= (__atomic_load_n(&sCrashEntered, __ATOMIC_ACQUIRE) != 0 ? static_cast<uint64_t>(kStdioLockTimeoutUs) : kStdioLockLimitUs);
}

void SfpLock() noexcept {
    const int me = sceKernelGetThreadId();
    if (__atomic_load_n(&sSfpOwner, __ATOMIC_ACQUIRE) == me) {
        ++sSfpDepth;
        return;
    }
    // Always claim the single atomic owner CAS word so a failed kernel lock
    // still serializes against successful waiters instead of entering newlib unlocked.
    // Share one limit (SfpMayGiveUp) across both the LwMutex wait and the CAS spin so crash logging can never deadlock.
    const uint64_t start = sceKernelGetProcessTimeWide();
    bool locked = false;
    if (SfpLockReady()) {
        int rc = 0;
        do {
            SceUInt timeout = kStdioLockTimeoutUs / 4;  // (short waits: a crash that begins meanwhile ends the wait at its own limit)
            rc = sceKernelLockLwMutex(&sSfpMutex, 1, &timeout);
        } while (rc == static_cast<int>(0x80028005u) /* SCE_KERNEL_ERROR_WAIT_TIMEOUT */ && !SfpMayGiveUp(start));
        locked = rc >= 0;
    }
    int none = 0;
    while (!__atomic_compare_exchange_n(&sSfpOwner, &none, me, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        if (SfpMayGiveUp(start)) {
            if (locked) sceKernelUnlockLwMutex(&sSfpMutex, 1);
            return;
        }
        none = 0;
        sceKernelDelayThread(50);
    }
    sSfpKernelLocked = locked;
    sSfpDepth = 1;
}

void SfpUnlock() noexcept {
    if (__atomic_load_n(&sSfpOwner, __ATOMIC_RELAXED) != sceKernelGetThreadId()) return;
    if (--sSfpDepth > 0) return;
    const bool locked = sSfpKernelLocked;
    __atomic_store_n(&sSfpOwner, 0, __ATOMIC_RELEASE);
    if (locked) sceKernelUnlockLwMutex(&sSfpMutex, 1);
}

void QueryGuestBounds(uintptr_t* m1Base, size_t* m1Size,
                      uintptr_t* m2Base, size_t* m2Size) noexcept {
    *m1Base = 0u;
    *m1Size = 0u;
    *m2Base = 0u;
    *m2Size = 0u;
    if (port_os_mem_bounds) {
        port_os_mem_bounds(m1Base, m1Size, m2Base, m2Size);
    }
    if ((*m1Size == 0u || *m2Size == 0u) && port_memory_region) {
        void* base = nullptr;
        void* alias = nullptr;
        uint32_t phys = 0u, sz = 0u;
        int kind = 0;
        for (unsigned i = 0u; port_memory_region(i, &base, &alias, &phys, &sz, &kind) != 0; ++i) {
            if (phys == 0x00000000u && *m1Size == 0u) {
                *m1Base = reinterpret_cast<uintptr_t>(base);
                *m1Size = static_cast<size_t>(sz);
            } else if (phys >= 0x10000000u && *m2Size == 0u) {
                *m2Base = reinterpret_cast<uintptr_t>(base);
                *m2Size = static_cast<size_t>(sz);
            }
        }
    }
}

struct StackBuf {
    char* dst;
    size_t cap;
    size_t len;

    void AppendChar(char c) noexcept {
        if (len + 1u < cap) {
            dst[len++] = c;
        }
    }
    void AppendStr(const char* s) noexcept {
        if (!s) return;
        while (*s && len + 1u < cap) {
            dst[len++] = *s++;
        }
    }
    void AppendHex32(uint32_t v) noexcept {
        static constexpr char kHex[] = "0123456789abcdef";
        for (int shift = 28; shift >= 0; shift -= 4) {
            AppendChar(kHex[(v >> shift) & 0xFu]);
        }
    }
    void AppendDec32(uint32_t v) noexcept {
        char tmp[10];
        int n = 0;
        do {
            tmp[n++] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        } while (v != 0u);
        while (n > 0) {
            AppendChar(tmp[--n]);
        }
    }
    void Finish() noexcept {
        if (cap > 0u) {
            dst[len < cap ? len : (cap - 1u)] = '\0';
        }
    }
};

void FormatGuestFar(StackBuf& buf, uint32_t far) noexcept {
    uintptr_t m1Base = 0u, m2Base = 0u;
    size_t m1Size = 0u, m2Size = 0u;
    QueryGuestBounds(&m1Base, &m1Size, &m2Base, &m2Size);
    if (m1Size != 0u && far >= m1Base && static_cast<size_t>(far - m1Base) < m1Size) {
        const uint32_t guest = 0x80000000u + static_cast<uint32_t>(far - m1Base);
        buf.AppendStr("MEM1 guest=0x");
        buf.AppendHex32(guest);
        return;
    }
    if (m2Size != 0u && far >= m2Base && static_cast<size_t>(far - m2Base) < m2Size) {
        const uint32_t guest = 0x90000000u + static_cast<uint32_t>(far - m2Base);
        buf.AppendStr("MEM2 guest=0x");
        buf.AppendHex32(guest);
        return;
    }
    buf.AppendStr("non-guest");
}

void CrashExceptionHandler(KubridgeExceptionContext* ctx) {
    if (__atomic_exchange_n(&sCrashEntered, 1, __ATOMIC_ACQ_REL) != 0) {
        if (ctx && ctx->exceptionType < 2u) {
            if (sOldHandlers[ctx->exceptionType]) {
                sOldHandlers[ctx->exceptionType](ctx);
                return;
            }
            if (kuKernelRegisterExceptionHandler &&
                kuKernelRegisterExceptionHandler(ctx->exceptionType, nullptr, nullptr, nullptr) >= 0) {
                return;
            }
        }
        HardCrashExit(1);
    }
    static const char* const kKinds[3] = {"data abort", "prefetch abort", "undefined instruction"};
    const char* kind = (ctx && ctx->exceptionType < 3u) ? kKinds[ctx->exceptionType] : "exception";
    if (ctx) {
        char msg[384];
        StackBuf buf{msg, sizeof(msg), 0u};
        buf.AppendStr(kind);
        buf.AppendStr(" (type=");
        buf.AppendDec32(ctx->exceptionType);
        buf.AppendStr(") pc=0x");
        buf.AppendHex32(ctx->pc);
        buf.AppendStr(" lr=0x");
        buf.AppendHex32(ctx->lr);
        buf.AppendStr(" sp=0x");
        buf.AppendHex32(ctx->sp);
        buf.AppendStr(" cpsr=0x");
        buf.AppendHex32(ctx->SPSR);
        buf.AppendStr("\nFAR=0x");
        buf.AppendHex32(ctx->FAR);
        buf.AppendStr(" (");
        FormatGuestFar(buf, ctx->FAR);
        buf.AppendStr(") FSR=0x");
        buf.AppendHex32(ctx->FSR);
        buf.AppendStr(" tid=0x");
        buf.AppendHex32(static_cast<uint32_t>(sceKernelGetThreadId()));
        buf.AppendStr(" self=0x");
        buf.AppendHex32(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&CrashExceptionHandler)));
        buf.AppendStr("\nr0=");
        buf.AppendHex32(ctx->r0);
        buf.AppendStr(" r1=");
        buf.AppendHex32(ctx->r1);
        buf.AppendStr(" r2=");
        buf.AppendHex32(ctx->r2);
        buf.AppendStr(" r3=");
        buf.AppendHex32(ctx->r3);
        buf.AppendStr("\nr4=");
        buf.AppendHex32(ctx->r4);
        buf.AppendStr(" r5=");
        buf.AppendHex32(ctx->r5);
        buf.AppendStr(" r6=");
        buf.AppendHex32(ctx->r6);
        buf.AppendStr(" r7=");
        buf.AppendHex32(ctx->r7);
        buf.AppendStr("\nr8=");
        buf.AppendHex32(ctx->r8);
        buf.AppendStr(" r9=");
        buf.AppendHex32(ctx->r9);
        buf.AppendStr(" r10=");
        buf.AppendHex32(ctx->r10);
        buf.AppendStr(" r11=");
        buf.AppendHex32(ctx->r11);
        buf.AppendStr(" r12=");
        buf.AppendHex32(ctx->r12);
        buf.AppendChar('\n');
        buf.Finish();
        if (buf.len > 0u) {
            const SceUID fd = sceIoOpen(kCrashPath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
            if (fd >= 0) {
                sceIoWrite(fd, msg, static_cast<SceSize>(buf.len));
                sceIoSyncByFd(fd, 0);
                sceIoClose(fd);
            }
        }
        // Chain to any previously registered handler; when no prior handler existed, unregister
        // ourselves before returning so resuming ctx->pc hands the re-fault directly to VitaOS
        // SceExcpmgr for a native psp2core dump instead of spinning back into this handler.
        if (ctx->exceptionType < 2u) {
            if (sOldHandlers[ctx->exceptionType]) {
                sOldHandlers[ctx->exceptionType](ctx);
                return;
            }
            if (kuKernelRegisterExceptionHandler &&
                kuKernelRegisterExceptionHandler(ctx->exceptionType, nullptr, nullptr, nullptr) >= 0) {
                return;
            }
        }
    }
    HardCrashExit(1);
}

void CopyPthreadAttr(const pthread_attr_t* src, pthread_attr_t* dst) noexcept {
    int val = 0;
    if constexpr (requires { pthread_attr_getdetachstate(src, &val); pthread_attr_setdetachstate(dst, val); }) {
        if (pthread_attr_getdetachstate(src, &val) == 0) pthread_attr_setdetachstate(dst, val);
    }
    sched_param sp{};
    if constexpr (requires { pthread_attr_getschedparam(src, &sp); pthread_attr_setschedparam(dst, &sp); }) {
        if (pthread_attr_getschedparam(src, &sp) == 0) pthread_attr_setschedparam(dst, &sp);
    }
    pthread_attr_t* mutSrc = const_cast<pthread_attr_t*>(src);
    if constexpr (requires { pthread_attr_getschedpolicy(mutSrc, &val); pthread_attr_setschedpolicy(dst, val); }) {
        if (pthread_attr_getschedpolicy(mutSrc, &val) == 0) pthread_attr_setschedpolicy(dst, val);
    }
    if constexpr (requires { pthread_attr_getinheritsched(mutSrc, &val); pthread_attr_setinheritsched(dst, val); }) {
        if (pthread_attr_getinheritsched(mutSrc, &val) == 0) pthread_attr_setinheritsched(dst, val);
    }
    if constexpr (requires { pthread_attr_getscope(src, &val); pthread_attr_setscope(dst, val); }) {
        if (pthread_attr_getscope(src, &val) == 0) pthread_attr_setscope(dst, val);
    }
}

}  // namespace

extern "C" {

FILE* __real___sfp(struct _reent* r);
int __real_pthread_create(pthread_t* thread, const pthread_attr_t* attr,
                          void* (*start_routine)(void*), void* arg);

void port_stdio_lock_acquire(void) {
    SfpLock();
}

void port_stdio_lock_release(void) {
    SfpUnlock();
}

void __wrap___sfp_lock_acquire(void) {
    port_stdio_lock_acquire();
}

void __wrap___sfp_lock_release(void) {
    port_stdio_lock_release();
}

FILE* __wrap___sfp(struct _reent* r) {
    port_stdio_lock_acquire();
    FILE* fp = __real___sfp(r);
    port_stdio_lock_release();
    return fp;
}

int __wrap_pthread_create(pthread_t* thread, const pthread_attr_t* attr,
                          void* (*start_routine)(void*), void* arg) {
    // Enforce >= 128 KiB pthread stack without altering FPSCR.FZ (gradual underflow required).
    bool needOverride = (attr == nullptr);
    size_t stackSz = 0u;
    if (attr != nullptr) {
        void* customAddr = nullptr;
        bool hasCustomStack = false;
        if constexpr (requires { pthread_attr_getstack(attr, &customAddr, &stackSz); }) {
            if (pthread_attr_getstack(attr, &customAddr, &stackSz) == 0 && customAddr != nullptr) {
                hasCustomStack = true;
            }
        }
        if (!hasCustomStack) {
            if (pthread_attr_getstacksize(attr, &stackSz) != 0 || stackSz < kMinPthreadStackBytes) {
                needOverride = true;
            }
        }
    }
    int rc = 0;
    size_t logStack = kMinPthreadStackBytes;
    if (!needOverride) {
        if (stackSz != 0u) logStack = stackSz;
        rc = __real_pthread_create(thread, attr, start_routine, arg);
    } else {
        pthread_attr_t localAttr;
        if (pthread_attr_init(&localAttr) != 0) {
            if (attr != nullptr && pthread_attr_getstacksize(attr, &stackSz) == 0 && stackSz != 0u) {
                logStack = stackSz;
            }
            rc = __real_pthread_create(thread, attr, start_routine, arg);
        } else {
            if (attr != nullptr) {
                CopyPthreadAttr(attr, &localAttr);
            }
            pthread_attr_setstacksize(&localAttr, kMinPthreadStackBytes);
            rc = __real_pthread_create(thread, &localAttr, start_routine, arg);
            pthread_attr_destroy(&localAttr);
        }
    }
    if (rc != 0) {
        SceKernelFreeMemorySizeInfo fm{};
        fm.size = sizeof(fm);
        const int krc = sceKernelGetFreeMemorySize(&fm);
        const unsigned userKib = krc >= 0 ? static_cast<unsigned>(fm.size_user >> 10) : 0u;
        const unsigned cdramKib = krc >= 0 ? static_cast<unsigned>(fm.size_cdram >> 10) : 0u;
        if (port_log_summary) {
            port_log_summary("[pthread] create failed r=%d stack=%u kfree(rc=%d u=%uKiB c=%uKiB)",
                             rc, static_cast<unsigned>(logStack), krc, userKib, cdramKib);
        } else {
            sceClibPrintf("[pthread] create failed r=%d stack=%u kfree(rc=%d u=%uKiB c=%uKiB)\n",
                          rc, static_cast<unsigned>(logStack), krc, userKib, cdramKib);
        }
    }
    return rc;
}

void port_vita_runtime_hardening_init(void) {
    if (__atomic_exchange_n(&sHardeningInit, 1, __ATOMIC_ACQ_REL) != 0) return;

    const char* env = std::getenv("GXV_CRASH_HANDLER");
    const bool wantHandler = (env && *env && std::atoi(env) != 0);
    int installed = 0;
    const char* handlerNote = (env && *env) ? "off (GXV_CRASH_HANDLER=0)" : "off (GXV_CRASH_HANDLER unset)";
    if (wantHandler) {
        SceIoStat st{};
        if (sceIoGetstat(kCrashPath, &st) >= 0 && st.st_size > 0) {
            sceIoRemove(kCrashPrevPath);
            if (sceIoRename(kCrashPath, kCrashPrevPath) >= 0 && port_log_summary) {
                port_log_summary("hardening: previous crash report: crash.prev.txt (%llu bytes)",
                                 static_cast<unsigned long long>(st.st_size));
            }
        }
        const SceUID fd = sceIoOpen(kCrashPath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (fd >= 0) {
            sceIoClose(fd);
        }
        // Require kubridge >= 0.3.1 (kuPowerGetSysClockFrequency > 0) so kubridge 0.3's
        // IRQ-spinlock deadlock in kuKernelRegisterExceptionHandler can never trigger.
        // Only register Data Abort (0) and Prefetch Abort (1); leave Undefined Instruction (2)
        // unhandled so __wrap_abort() / __builtin_trap() always yields a native psp2core dump.
        const bool kuModern = (kuPowerGetSysClockFrequency != nullptr) &&
                              (kuPowerGetSysClockFrequency() > 0);
        if (kuModern && kuKernelRegisterExceptionHandler) {
            for (SceUInt32 type = 0u; type < 2u; ++type) {
                if (kuKernelRegisterExceptionHandler(type, CrashExceptionHandler, &sOldHandlers[type], nullptr) >= 0) {
                    ++installed;
                } else if (type == 0u) {
                    break;
                }
            }
            handlerNote = installed > 0 ? "opt-in active (DA/PA, chaining to psp2core)" : "opt-in requested, kubridge refused";
        } else {
            handlerNote = "opt-in skipped (kubridge < 0.3.1 or absent)";
        }
    }
    if (port_log_summary) {
        port_log_summary("hardening: sfp lwmutex ready, pthread min stack %u KiB, crash handlers %d/2 (%s)",
                         static_cast<unsigned>(kMinPthreadStackBytes >> 10), installed, handlerNote);
    }
}

#ifdef VGX_COLDTRACE_WRAPPERS
void port_shader_sentinel_init(const char* /*cacheDir*/) {}
#endif

}  // extern "C"

#else  // !__vita__

extern "C" {
void port_stdio_lock_acquire(void) {}
void port_stdio_lock_release(void) {}
void port_vita_runtime_hardening_init(void) {}
#ifdef VGX_COLDTRACE_WRAPPERS
void port_shader_sentinel_init(const char* /*cacheDir*/) {}
#endif
}

#endif
