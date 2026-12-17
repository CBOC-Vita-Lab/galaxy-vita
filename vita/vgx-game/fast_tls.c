// fast_tls (tls40 + 3.0.4 emutls): shorter paths for the three calls vitasdk's emulated thread-local storage is built on:
// __getreent, pte_osTlsGetValue, and libgcc's __emutls_get_address. Linked with:
//   -Wl,--wrap=__getreent -Wl,--wrap=pte_osTlsGetValue -Wl,--wrap=__emutls_get_address
// (vita/vgx-game/CMakeLists.txt, FAST_TLS=ON, the default).
//
// Safety contract (real PS Vita AND Vita3K):
//   * Every wrapper forwards to __real_* until port_fast_tls_init() passes ALL live checks on BOTH the main thread and a freshly
//     spawned probe thread:
//       - TPIDRURO != 0 and sceKernelGetTLSAddr(0x89) - TPIDRURO matches a known layout (fast_tls_delta_ok)
//       - 10 additional TLS slots agree on the exact linear formula TPIDRURO + offset + 4 * (k - 0x89)
//       - *(slot 0x89) == __real___getreent()
//       - OS key measured from the reent-8 singly linked list (fix47) matches __real_pte_osTlsGetValue() and fast walk matches
//         pthread_getspecific() for unset/set/cleared keys on both threads
//       - libgcc emutls OS key is learned live from one real call (bit-31-safe: emu_key != 0 && emu_key != 0xffffffffu) and verified
//         with 3 noinline/noipa probes covering hits, first-touch fallback allocation, and post-alloc hits
//   * Single-word atomic gate sFastWord publishes ((uintptr_t)offset | 1u) so no thread can see "on" with a stale offset.
//   * Single-word atomic gate sEmuGate publishes the learned emu_key directly (0 = off) so __wrap___emutls_get_address needs only relaxed loads.
//   * Kill switch: GXV_FAST_TLS=0 in ux0:data/smg/env.txt disables all fast paths at runtime.
//   * port_fast_tls_status(): 0 not initialised, 1 on, 2 off by env, 3 off: layout check failed.
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <psp2/kernel/threadmgr.h>
#include <sys/reent.h>
#include "fast_tls_walk.h"

extern struct _reent* __real___getreent(void);
extern void* __real_pte_osTlsGetValue(unsigned int key);
extern void* __real___emutls_get_address(void* obj);

/* Single word per decision: 0 = wraps forward; else ((uintptr_t)offset | 1u) (offset is 4-byte aligned). */
static volatile uintptr_t sFastWord = 0;
static volatile uint32_t sEmuGate = 0;
static volatile int sStatus = 0;
static volatile int sEmuOn = 0;
static const char* sReason = "";
static intptr_t sSeenDelta = 0;

static int sInitDone = 0;

/* Learning state for libgcc's emutls OS key (main thread only during port_fast_tls_init). */
static volatile uintptr_t sLearnTp = 0;
static volatile unsigned sLearnN = 0;
static volatile uint32_t sLearnKey = 0;

static inline uintptr_t read_tpidruro(void) {
    uintptr_t tp = 0;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));   /* TPIDRURO */
    return tp;
}

static inline struct _reent* fast_reent_from(uintptr_t fast_word) {
    const uintptr_t addr = read_tpidruro() + (fast_word & ~(uintptr_t)1u);
    return *(struct _reent* const*)addr;
}

struct _reent* __wrap___getreent(void) {
    const uintptr_t f = __atomic_load_n(&sFastWord, __ATOMIC_RELAXED);
    if (__builtin_expect(f != 0, 1)) {
        struct _reent* r = fast_reent_from(f);
        if (__builtin_expect(r != NULL, 1)) return r;
    }
    return __real___getreent();
}

void* __wrap_pte_osTlsGetValue(unsigned int key) {
    const uintptr_t learner = __atomic_load_n(&sLearnTp, __ATOMIC_ACQUIRE);
    if (__builtin_expect(learner != 0, 0) && learner == read_tpidruro()) {
        ++sLearnN;
        sLearnKey = key;
    }
    const uintptr_t f = __atomic_load_n(&sFastWord, __ATOMIC_RELAXED);
    if (__builtin_expect(f != 0, 1)) {
        struct _reent* r = fast_reent_from(f);
        if (__builtin_expect(r != NULL, 1)) return fast_tls_walk(r, key);
    }
    return __real_pte_osTlsGetValue(key);
}

void* __wrap___emutls_get_address(void* obj) {
    const uint32_t ek = __atomic_load_n(&sEmuGate, __ATOMIC_RELAXED);
    const uintptr_t f = __atomic_load_n(&sFastWord, __ATOMIC_RELAXED);
    if (__builtin_expect(ek != 0u && f != 0, 1)) {
        struct _reent* r = fast_reent_from(f);
        if (__builtin_expect(r != NULL, 1)) {
            const size_t offset = __atomic_load_n(&((const size_t*)obj)[2], __ATOMIC_RELAXED);
            void* p = fast_emutls_peek(fast_tls_walk(r, ek), offset);
            if (__builtin_expect(p != NULL, 1)) return p;
        }
    }
    return __real___emutls_get_address(obj);
}

int port_fast_tls_status(void) { return sStatus; }
const char* port_fast_tls_reason(void) { return sReason; }
int port_fast_tls_delta(void) { return (int)sSeenDelta; }
int port_fast_tls_emutls_on(void) { return sEmuOn; }

#if defined(__GNUC__) && __GNUC__ >= 8
#define FAST_TLS_NOIPA __attribute__((noinline, noipa))
#else
#define FAST_TLS_NOIPA __attribute__((noinline))
#endif
static __thread int t_probe_a = 0;
static __thread int t_probe_b = 0;
static __thread int t_probe_c = 0;
static FAST_TLS_NOIPA int* probe_a(void) { __asm__ volatile("" ::: "memory"); return &t_probe_a; }
static FAST_TLS_NOIPA int* probe_b(void) { __asm__ volatile("" ::: "memory"); return &t_probe_b; }
static FAST_TLS_NOIPA int* probe_c(void) { __asm__ volatile("" ::: "memory"); return &t_probe_c; }

static int check_thread_layout(intptr_t* delta_out, const char** why) {
    const uintptr_t tp = read_tpidruro();
    void** slot = (void**)sceKernelGetTLSAddr(FAST_TLS_REENT_SLOT);
    if (!tp || !slot) { *why = "no thread pointer or no slot address"; return 0; }
    const intptr_t delta = (intptr_t)((char*)slot - (char*)tp);
    if (!fast_tls_delta_ok(delta)) {
        *why = "the slot is at an offset from the thread pointer that is not a known layout";
        return 0;
    }
    static const int keys[] = {0, 1, 0x10, 0x20, 0x7f, 0x80, 0x88, 0x8a, 0x8b, 0xff};
    const uintptr_t diff_u = (uintptr_t)slot - tp;
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        const uintptr_t ak = (uintptr_t)sceKernelGetTLSAddr(keys[i]);
        const int ds = keys[i] - (int)FAST_TLS_REENT_SLOT;
        const uintptr_t db = ds >= 0 ? (uintptr_t)(ds * 4) : (uintptr_t)0u - (uintptr_t)((-ds) * 4);
        if (ak == 0 || ak != tp + diff_u + db) {
            *why = "TLS slots are not linear at TPIDRURO + delta + 4*key";
            return 0;
        }
    }
    struct _reent* real = __real___getreent();
    if (!real || *slot != (void*)real) {
        *why = "the slot does not hold the reent";
        return 0;
    }
    *delta_out = delta;
    return 1;
}

/* The second thread's check (sFastWord is 0 while it runs: every library call it makes takes the real path). */
struct fast_tls_probe { pthread_key_t key; uintptr_t oskey; intptr_t expect_delta; int ok; const char* why; };
static void* fast_tls_probe_thread(void* arg) {
    struct fast_tls_probe* p = (struct fast_tls_probe*)arg;
    static int mark;
    intptr_t delta = 0;
    if (!check_thread_layout(&delta, &p->why)) return NULL;
    if (delta != p->expect_delta) { p->why = "a second thread has its slot at another offset"; return NULL; }
    struct _reent* r = *(struct _reent* const*)(read_tpidruro() + (uintptr_t)delta);
    if (pthread_getspecific(p->key) != NULL || fast_tls_walk(r, p->oskey) != NULL) {
        p->why = "a second thread sees a key value before it set one"; return NULL;
    }
    if (pthread_setspecific(p->key, &mark) != 0) { p->why = "a second thread could not set the test key"; return NULL; }
    {
        void* lib = pthread_getspecific(p->key);
        void* os = __real_pte_osTlsGetValue((unsigned int)p->oskey);
        void* walk = fast_tls_walk(r, p->oskey);
        uintptr_t k2 = 0;
        if (lib != (void*)&mark) { p->why = "a second thread could not read the test key back"; return NULL; }
        if (os != lib) { p->why = "a second thread: the measured OS key is not the one the library uses"; return NULL; }
        if (walk != lib) { p->why = "a second thread's key walk differs from the library's"; return NULL; }
        if (!fast_tls_key_of_value(r, &mark, &k2) || k2 != p->oskey) { p->why = "a second thread keeps the test key under another OS key"; return NULL; }
    }
    if (pthread_setspecific(p->key, NULL) != 0 || pthread_getspecific(p->key) != NULL || fast_tls_walk(r, p->oskey) != NULL) {
        p->why = "a second thread: a cleared key still reads a value"; return NULL;
    }
    p->ok = 1;
    return NULL;
}

void port_fast_tls_init(void) {
    if (__atomic_exchange_n(&sInitDone, 1, __ATOMIC_ACQ_REL)) return;

    intptr_t delta = 0;
    const char* why = "";
    if (!check_thread_layout(&delta, &why)) {
        const uintptr_t tp = read_tpidruro();
        void** slot = (void**)sceKernelGetTLSAddr(FAST_TLS_REENT_SLOT);
        if (tp && slot) sSeenDelta = (intptr_t)((char*)slot - (char*)tp);
        sStatus = 3; sReason = why;
        return;
    }
    sSeenDelta = delta;
    struct _reent* real = __real___getreent();
    pthread_key_t k;
    if (pthread_key_create(&k, NULL) != 0) { sStatus = 3; sReason = "no test key"; return; }
    static int probe;
    uintptr_t oskey = 0;
    int ok = pthread_setspecific(k, &probe) == 0;
    if (ok && !(fast_tls_key_of_value(real, &probe, &oskey) && __real_pte_osTlsGetValue((unsigned int)oskey) == (void*)&probe)) {
        pthread_key_delete(k); sStatus = 3; sReason = "the test key's OS key could not be measured"; return;
    }
    const uintptr_t word = ((uintptr_t)delta) | (uintptr_t)1u;
    if (ok) {
        __atomic_store_n(&sFastWord, 0, __ATOMIC_RELEASE);
        void* a = pthread_getspecific(k);   /* real path */
        __atomic_store_n(&sFastWord, word, __ATOMIC_RELEASE);
        void* b = pthread_getspecific(k);   /* fast path */
        __atomic_store_n(&sFastWord, 0, __ATOMIC_RELEASE);
        ok = a == (void*)&probe && b == a;
        if (ok) {
            pthread_setspecific(k, NULL);
            __atomic_store_n(&sFastWord, word, __ATOMIC_RELEASE);
            ok = pthread_getspecific(k) == NULL;
            __atomic_store_n(&sFastWord, 0, __ATOMIC_RELEASE);
        }
    }
    if (!ok) { pthread_key_delete(k); sStatus = 3; sReason = "the key walk differs from the library's"; return; }
    {
        struct fast_tls_probe p = {k, oskey, delta, 0, "a second thread could not be made for the check"};
        pthread_t t;
        if (pthread_create(&t, NULL, fast_tls_probe_thread, &p) == 0) pthread_join(t, NULL);
        pthread_key_delete(k);
        if (!p.ok) { sStatus = 3; sReason = p.why; return; }
    }

    /* Discover & verify libgcc emutls OS key while wraps still forward to library. */
    int* const real_a = probe_a();
    int* const real_b = probe_b();
    *real_a = 11;
    *real_b = 22;
    sLearnN = 0;
    sLearnKey = 0;
    __atomic_store_n(&sLearnTp, read_tpidruro(), __ATOMIC_RELEASE);
    int* const again_b = probe_b();
    __atomic_store_n(&sLearnTp, 0, __ATOMIC_RELEASE);
    const unsigned seen = sLearnN;
    const uint32_t emu_key = sLearnKey;

    /* Publish __getreent + pte_osTlsGetValue fast path. */
    __atomic_store_n(&sFastWord, word, __ATOMIC_RELEASE);

    int emu_ok = 0;
    if (seen == 1u && again_b == real_b && emu_key != 0u && emu_key != 0xffffffffu) {
        __atomic_store_n(&sEmuGate, emu_key, __ATOMIC_RELEASE);
        int* const c1 = probe_c();  /* tests first-touch fallback allocation */
        *c1 = 33;
        int* const c2 = probe_c();  /* tests fast path hit on newly allocated entry */
        if (probe_a() == real_a && probe_b() == real_b &&
            *probe_a() == 11 && *probe_b() == 22 &&
            c1 != NULL && c1 == c2 && c1 != real_a && c1 != real_b && *c2 == 33) {
            emu_ok = 1;
        } else {
            __atomic_store_n(&sEmuGate, 0u, __ATOMIC_RELEASE);
        }
    }
    sEmuOn = emu_ok;
    sStatus = 1;
}

/* After env.txt is loaded (entry.cpp): GXV_FAST_TLS=0 switches all fast paths off atomically. */
void port_fast_tls_env(void) {
    const char* e = getenv("GXV_FAST_TLS");
    if (e && e[0] == '0' && sStatus == 1) {
        __atomic_store_n(&sEmuGate, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&sFastWord, 0, __ATOMIC_RELEASE);
        sEmuOn = 0;
        sStatus = 2;
    }
}
