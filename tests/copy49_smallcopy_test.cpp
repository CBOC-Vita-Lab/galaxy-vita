// copy49: host test of platform/include/port/smallcopy.h and vita/vgx-game/smallcopy_wrap.cpp (2-instruction uncached CDRAM
// range check [0x60000000, 0x80000000), full-size NEON memcpy/memmove/memset/sceClibMemcpy, backward-overlap memmove,
// uncached-CDRAM WC burst path, and census). Build and run: tools/test_copy49.sh
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <sys/mman.h>
#include <thread>
#include <vector>
#include "port/smallcopy.h"

extern "C" {
void port_smallcopy_init(void);
int port_smallcopy_active(void);
void vgxvita_copyCensusPicture_v1(void);
void* __wrap_sceClibMemcpy(void*, const void*, size_t);
void* __wrap_memcpy(void*, const void*, size_t);
void* __wrap_memmove(void*, const void*, size_t);
void* __wrap_memset(void*, int, size_t);

// Stubs for real libc / sceClib / PSP2 kernel calls used by smallcopy_wrap.cpp.
static unsigned g_realCopy = 0, g_realMove = 0, g_realSet = 0;
static bool g_stubInterceptReal = false;
static void* g_lastRealDst = nullptr;
static const void* g_lastRealSrc = nullptr;
static size_t g_lastRealN = 0;

void* __real_sceClibMemcpy(void* d, const void* s, size_t n) {
    ++g_realCopy;
    g_lastRealDst = d;
    g_lastRealSrc = s;
    g_lastRealN = n;
    if (g_stubInterceptReal) return d;
    return std::memmove(d, s, n);
}
void* __real_memmove(void* d, const void* s, size_t n) {
    ++g_realMove;
    g_lastRealDst = d;
    g_lastRealSrc = s;
    g_lastRealN = n;
    if (g_stubInterceptReal) return d;
    return std::memmove(d, s, n);
}
void* __real_memset(void* d, int c, size_t n) {
    ++g_realSet;
    g_lastRealDst = d;
    g_lastRealSrc = nullptr;
    g_lastRealN = n;
    if (g_stubInterceptReal) return d;
    return std::memset(d, c, n);
}

uint64_t sceKernelGetProcessTimeWide(void) {
    static uint64_t t = 0;
    return t += 1000000;
}
int sceKernelGetThreadId(void) { return 0x1234; }
struct SceKernelThreadInfo;
int sceKernelGetThreadInfo(int, SceKernelThreadInfo*) { return -1; }

// sc70: newlib's first __getreent() of a thread initializes _reent with memset; wrappers must never trigger it.
static unsigned g_getreentCalls = 0, g_getreentDepthMax = 0;
static thread_local int t_getreentDepth = 0;
struct _reent* __getreent(void) {
    static char x;
    static char scratch[64];
    ++g_getreentCalls;
    if (++t_getreentDepth > static_cast<int>(g_getreentDepthMax)) {
        g_getreentDepthMax = static_cast<unsigned>(t_getreentDepth);
    }
    if (t_getreentDepth < 4) __wrap_memset(scratch, 0, sizeof scratch);
    --t_getreentDepth;
    return reinterpret_cast<struct _reent*>(&x);
}

static std::vector<std::string> g_summaryLines;
void port_log_summary(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    g_summaryLines.emplace_back(buf);
}
}  // extern "C"

namespace smallcopy {
enum Kind : unsigned { kCopy, kMove, kSet, kKinds };
constexpr unsigned kBuckets = 10;
extern std::atomic<int> g_enabled;
extern std::atomic<int> g_census;
extern std::atomic<uint32_t> g_kinds;
extern std::atomic<uint64_t> g_calls[kKinds][kBuckets];
extern std::atomic<uint64_t> g_bytes[kKinds][kBuckets];
extern std::atomic<uint32_t> g_inlined[kKinds];
extern std::atomic<uint32_t> g_refusedUncached[kKinds];
}  // namespace smallcopy

static int g_fail = 0;
#define CHECK(c, ...)                                                               \
    do {                                                                            \
        if (!(c)) {                                                                 \
            if (g_fail++ < 25) {                                                    \
                std::printf("FAIL %s:%d ", __FILE__, __LINE__);                     \
                std::printf(__VA_ARGS__);                                           \
                std::printf("\n");                                                  \
            }                                                                       \
        }                                                                           \
    } while (0)

static std::mt19937 rng(12345);

static void TestCopyDistinct(bool viaWrapper, bool useMemcpyWrapper) {
    std::vector<size_t> sizes;
    for (size_t n = 0; n <= 1100; ++n) sizes.push_back(n);
    sizes.push_back(1500);
    sizes.push_back(2048);
    sizes.push_back(4099);

    for (size_t n : sizes) {
        for (unsigned so = 0; so < 32; so += (n < 40 ? 1 : 7)) {
            for (unsigned dop = 0; dop < 32; dop += (n < 40 ? 1 : 5)) {
                uint8_t* sblk = static_cast<uint8_t*>(std::malloc(n + so ? n + so : 1));
                uint8_t* dblk = static_cast<uint8_t*>(std::malloc(n + dop ? n + dop : 1));
                uint8_t* s = sblk + so;
                uint8_t* d = dblk + dop;
                for (size_t i = 0; i < n; ++i) s[i] = static_cast<uint8_t>(rng());
                for (size_t i = 0; i < dop; ++i) dblk[i] = static_cast<uint8_t>(rng());
                std::vector<uint8_t> before(dblk, dblk + dop);
                std::vector<uint8_t> ref(s, s + n);
                void* r = nullptr;
                bool did = true;
                if (viaWrapper) {
                    r = useMemcpyWrapper ? __wrap_memcpy(d, s, n) : __wrap_sceClibMemcpy(d, s, n);
                } else {
                    if (n >= 1) did = portsc::Copy(d, s, n);
                    r = d;
                }
                CHECK(did && r == d, "copy n=%lu so=%u do=%u did=%d", static_cast<unsigned long>(n), so, dop, did);
                CHECK(n == 0 || std::memcmp(d, ref.data(), n) == 0, "copy content n=%lu so=%u do=%u", static_cast<unsigned long>(n), so, dop);
                CHECK(dop == 0 || std::memcmp(dblk, before.data(), dop) == 0, "copy wrote before dst n=%lu", static_cast<unsigned long>(n));
                CHECK(n == 0 || std::memcmp(s, ref.data(), n) == 0, "copy changed src n=%lu", static_cast<unsigned long>(n));
                std::free(sblk);
                std::free(dblk);
            }
        }
    }
}

static void TestMove(bool viaWrapper) {
    for (size_t n = 1; n <= 1100; n += (n < 140 ? 1 : 13)) {
        for (int shift = -140; shift <= 140; shift += (std::abs(shift) < 20 || n < 40 ? 1 : 7)) {
            const size_t total = n + 300;
            uint8_t* blk = static_cast<uint8_t*>(std::malloc(total));
            for (size_t i = 0; i < total; ++i) blk[i] = static_cast<uint8_t>(rng());
            std::vector<uint8_t> ref(blk, blk + total);
            const size_t so = 150;
            const size_t dop = static_cast<size_t>(static_cast<ptrdiff_t>(so) + shift);
            std::memmove(ref.data() + dop, ref.data() + so, n);
            if (viaWrapper) {
                void* r = __wrap_memmove(blk + dop, blk + so, n);
                CHECK(r == blk + dop, "memmove ret n=%lu shift=%d", static_cast<unsigned long>(n), shift);
            } else {
                if (!portsc::Copy(blk + dop, blk + so, n)) std::memmove(blk + dop, blk + so, n);
            }
            CHECK(std::memcmp(blk, ref.data(), total) == 0, "move n=%lu shift=%d", static_cast<unsigned long>(n), shift);
            std::free(blk);
        }
    }
    if (viaWrapper) {
        // Exercise larger CopyBackward & non-overlapping memmove across alignments.
        const size_t largeSizes[] = {257, 512, 1025, 2051};
        const int largeShifts[] = {1, 15, 16, 63, 64, 127, -127, -300, 3000};
        for (size_t n : largeSizes) {
            for (int shift : largeShifts) {
                const size_t pad = 3200;
                const size_t total = n + pad * 2;
                uint8_t* blk = static_cast<uint8_t*>(std::malloc(total));
                for (size_t i = 0; i < total; ++i) blk[i] = static_cast<uint8_t>(rng());
                std::vector<uint8_t> ref(blk, blk + total);
                const size_t so = pad;
                const size_t dop = static_cast<size_t>(static_cast<ptrdiff_t>(so) + shift);
                std::memmove(ref.data() + dop, ref.data() + so, n);
                __wrap_memmove(blk + dop, blk + so, n);
                CHECK(std::memcmp(blk, ref.data(), total) == 0, "large move n=%lu shift=%d", static_cast<unsigned long>(n), shift);
                std::free(blk);
            }
        }
    }
}

static void TestFill(bool viaWrapper) {
    std::vector<size_t> sizes;
    for (size_t n = 0; n <= 1100; ++n) sizes.push_back(n);
    sizes.push_back(2049);
    sizes.push_back(4099);

    for (size_t n : sizes) {
        for (unsigned dop = 0; dop < 32; dop += (n < 40 ? 1 : 3)) {
            const int c = static_cast<int>(rng() & 0x1FF);
            uint8_t* blk = static_cast<uint8_t*>(std::malloc(n + dop + 40));
            for (size_t i = 0; i < n + dop + 40; ++i) blk[i] = static_cast<uint8_t>(rng());
            std::vector<uint8_t> ref(blk, blk + n + dop + 40);
            std::memset(ref.data() + dop, c, n);
            if (viaWrapper) {
                void* r = __wrap_memset(blk + dop, c, n);
                CHECK(r == blk + dop, "memset ret n=%lu", static_cast<unsigned long>(n));
            } else if (n >= 1) {
                portsc::Fill(blk + dop, c, n);
            }
            CHECK(std::memcmp(blk, ref.data(), n + dop + 40) == 0, "fill n=%lu do=%u c=%d", static_cast<unsigned long>(n), dop, c);
            std::free(blk);

            uint8_t* e = static_cast<uint8_t*>(std::malloc(n ? n : 1));
            if (viaWrapper) __wrap_memset(e, c, n);
            else if (n >= 1) portsc::Fill(e, c, n);
            for (size_t i = 0; i < n; ++i) {
                if (e[i] != static_cast<uint8_t>(c)) {
                    CHECK(false, "fill exact n=%lu", static_cast<unsigned long>(n));
                    break;
                }
            }
            std::free(e);
        }
    }
}

static int CdramTest() {
    port_smallcopy_init();
    vgxvita_copyCensusPicture_v1();
    CHECK(port_smallcopy_active() == 1, "smallcopy should be active");

    // 1. Verify the 2-instruction IsUncachedCdram range check [0x60000000, 0x80000000) via refusal fallbacks.
    g_stubInterceptReal = true;
    uint8_t cached[512];
    for (size_t i = 0; i < sizeof cached; ++i) cached[i] = static_cast<uint8_t>(i * 13 + 5);

    const uintptr_t cdramAddrs[] = {0x60000000u, 0x60000001u, 0x68001234u, 0x7FFFFF00u};
    for (uintptr_t addr : cdramAddrs) {
        void* cdramPtr = reinterpret_cast<void*>(addr);

        // Source in uncached CDRAM -> always refused for memcpy, sceClibMemcpy, memmove.
        g_realCopy = 0;
        __wrap_sceClibMemcpy(cached, cdramPtr, 16);
        CHECK(g_realCopy == 1 && g_lastRealSrc == cdramPtr, "sceClibMemcpy src CDRAM refused at 0x%lx", static_cast<unsigned long>(addr));
        __wrap_memcpy(cached, cdramPtr, 256);
        CHECK(g_realCopy == 2 && g_lastRealSrc == cdramPtr, "memcpy src CDRAM refused at 0x%lx", static_cast<unsigned long>(addr));

        g_realMove = 0;
        __wrap_memmove(cached, cdramPtr, 256);
        CHECK(g_realMove == 1 && g_lastRealSrc == cdramPtr, "memmove src CDRAM refused at 0x%lx", static_cast<unsigned long>(addr));

        // Destination in uncached CDRAM with n < 64 -> refused for memcpy/sceClibMemcpy/memmove.
        g_realCopy = 0;
        __wrap_sceClibMemcpy(cdramPtr, cached, 63);
        CHECK(g_realCopy == 1 && g_lastRealDst == cdramPtr, "sceClibMemcpy dst CDRAM n=63 refused at 0x%lx", static_cast<unsigned long>(addr));
        __wrap_memcpy(cdramPtr, cached, 1);
        CHECK(g_realCopy == 2 && g_lastRealDst == cdramPtr, "memcpy dst CDRAM n=1 refused at 0x%lx", static_cast<unsigned long>(addr));

        g_realMove = 0;
        __wrap_memmove(cdramPtr, cached, 63);
        CHECK(g_realMove == 1 && g_lastRealDst == cdramPtr, "memmove dst CDRAM n=63 refused at 0x%lx", static_cast<unsigned long>(addr));

        // Overlapping memmove with dst in uncached CDRAM -> refused regardless of size.
        g_realMove = 0;
        __wrap_memmove(reinterpret_cast<void*>(addr + 16), reinterpret_cast<void*>(addr), 128);
        CHECK(g_realMove == 1, "overlapping memmove in CDRAM refused");

        // Destination in uncached CDRAM -> always refused for memset.
        g_realSet = 0;
        __wrap_memset(cdramPtr, 0x5A, 64);
        CHECK(g_realSet == 1 && g_lastRealDst == cdramPtr, "memset dst CDRAM refused at 0x%lx", static_cast<unsigned long>(addr));
    }
    CHECK(smallcopy::g_refusedUncached[smallcopy::kCopy].load() >= 16, "census counted refused copies");
    CHECK(smallcopy::g_refusedUncached[smallcopy::kMove].load() >= 12, "census counted refused moves");
    CHECK(smallcopy::g_refusedUncached[smallcopy::kSet].load() >= 4, "census counted refused sets");

    // 2. If host VA layout allows mapping inside [0x60000000, 0x80000000), exercise CopyToUncachedCdramWC live.
    g_stubInterceptReal = false;
    const size_t mapLen = 1u << 20;
    void* mapped = mmap(reinterpret_cast<void*>(0x60000000u), mapLen, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    const uintptr_t mappedAddr = reinterpret_cast<uintptr_t>(mapped);
    if (mapped != MAP_FAILED && mappedAddr >= 0x60000000u && mappedAddr + mapLen <= 0x80000000u) {
        uint8_t* cdram = static_cast<uint8_t*>(mapped);
        for (size_t n : {size_t(64), size_t(65), size_t(95), size_t(128), size_t(255), size_t(512)}) {
            for (unsigned mis = 0; mis < 32; mis += 7) {
                for (unsigned soff = 0; soff < 16; soff += 5) {
                    std::vector<uint8_t> src(n + soff + 16);
                    for (size_t i = 0; i < src.size(); ++i) src[i] = static_cast<uint8_t>(rng());
                    std::memset(cdram, 0xCC, n + mis + 64);

                    g_realCopy = 0;
                    __wrap_sceClibMemcpy(cdram + mis, src.data() + soff, n);
                    CHECK(g_realCopy == 0, "WC burst memcpy n=%lu mis=%u should not call real", static_cast<unsigned long>(n), mis);
                    CHECK(std::memcmp(cdram + mis, src.data() + soff, n) == 0, "WC burst memcpy data mismatch");
                    for (unsigned i = 0; i < mis; ++i) CHECK(cdram[i] == 0xCC, "WC burst pre-guard overwritten");
                    for (unsigned i = 0; i < 32; ++i) CHECK(cdram[mis + n + i] == 0xCC, "WC burst post-guard overwritten");

                    std::memset(cdram, 0xDD, n + mis + 64);
                    g_realMove = 0;
                    __wrap_memmove(cdram + mis, src.data() + soff, n);
                    CHECK(g_realMove == 0, "WC burst memmove n=%lu mis=%u should not call real", static_cast<unsigned long>(n), mis);
                    CHECK(std::memcmp(cdram + mis, src.data() + soff, n) == 0, "WC burst memmove data mismatch");
                }
            }
        }
        std::printf("cdram test (live WC burst + range refusals): %s (%d)\n", g_fail ? "FAILED" : "PASS", g_fail);
    } else {
        std::printf("cdram test (range refusals; live <4GiB mmap unavailable on host VA): %s (%d)\n", g_fail ? "FAILED" : "PASS", g_fail);
    }
    if (mapped != MAP_FAILED) munmap(mapped, mapLen);
    return g_fail ? 1 : 0;
}

static int OffTest() {
    port_smallcopy_init();
    vgxvita_copyCensusPicture_v1();
    CHECK(port_smallcopy_active() == 0, "GXV_SMALLCOPY=0 should disable smallcopy");
    uint8_t a[300] = {}, b[300];
    for (size_t i = 0; i < sizeof b; ++i) b[i] = static_cast<uint8_t>(i);
    g_realCopy = g_realMove = g_realSet = 0;
    __wrap_sceClibMemcpy(a, b, 32);
    __wrap_memcpy(a + 32, b + 32, 256);
    __wrap_memmove(a + 8, a, 64);
    __wrap_memset(a + 128, 0x77, 48);
    CHECK(g_realCopy == 2 && g_realMove == 1 && g_realSet == 1, "off mode must forward all calls");
    CHECK(smallcopy::g_inlined[smallcopy::kCopy].load() == 0, "off mode must not inline copy");
    CHECK(smallcopy::g_inlined[smallcopy::kMove].load() == 0, "off mode must not inline move");
    CHECK(smallcopy::g_inlined[smallcopy::kSet].load() == 0, "off mode must not inline set");
    std::printf("off test: %s (%d)\n", g_fail ? "FAILED" : "PASS", g_fail);
    return g_fail ? 1 : 0;
}

static int KindsTest() {
    port_smallcopy_init();
    vgxvita_copyCensusPicture_v1();
    uint8_t a[128] = {}, b[128];
    for (size_t i = 0; i < sizeof b; ++i) b[i] = static_cast<uint8_t>(i + 1);
    g_realCopy = g_realMove = g_realSet = 0;
    __wrap_sceClibMemcpy(a, b, 32);
    __wrap_memcpy(a + 32, b + 32, 32);
    __wrap_memmove(a + 10, a, 32);
    __wrap_memset(a + 80, 0x33, 32);
    CHECK(g_realCopy == 2, "GXV_SMALLCOPY_KINDS=2 disables copy wrappers");
    CHECK(g_realMove == 0, "GXV_SMALLCOPY_KINDS=2 enables memmove wrapper");
    CHECK(g_realSet == 1, "GXV_SMALLCOPY_KINDS=2 disables memset wrapper");
    std::printf("kinds test: %s (%d)\n", g_fail ? "FAILED" : "PASS", g_fail);
    return g_fail ? 1 : 0;
}

// sc70: GXV_SMALLCOPY=1 GXV_COPY_CENSUS=1: counting from several threads must never ask newlib for _reent.
static void CensusThreadBody() {
    uint8_t a[64], b[64];
    __wrap_memset(a, 1, sizeof a);
    __wrap_sceClibMemcpy(b, a, 40);
    __wrap_memcpy(b, a, 40);
    __wrap_memmove(b + 3, b, 30);
    CHECK(b[5] == 1, "census thread copy");
}

static int CensusReentTest() {
    vgxvita_copyCensusPicture_v1();
    g_getreentCalls = 0;
    CensusThreadBody();
    std::thread t1(CensusThreadBody), t2(CensusThreadBody);
    t1.join();
    t2.join();
    CHECK(g_getreentCalls == 0, "census asked newlib for _reent %u times (depth %u)", g_getreentCalls, g_getreentDepthMax);
    std::printf("-- census without __getreent: %u calls, depth %u: %s\n", g_getreentCalls, g_getreentDepthMax, g_fail ? "FAILED" : "PASS");
    return g_fail ? 1 : 0;
}

static void TestAligned32Boundaries() {
    uint8_t* rawS = nullptr;
    uint8_t* rawD = nullptr;
    uint8_t* rawM = nullptr;
    if (posix_memalign(reinterpret_cast<void**>(&rawS), 32, 4096) != 0 ||
        posix_memalign(reinterpret_cast<void**>(&rawD), 32, 4096) != 0 ||
        posix_memalign(reinterpret_cast<void**>(&rawM), 32, 4096) != 0) {
        CHECK(false, "posix_memalign failed");
        std::free(rawS);
        std::free(rawD);
        std::free(rawM);
        return;
    }
    const size_t sizes[] = {64, 65, 96, 127, 128, 129, 159, 160, 161, 191, 192, 255, 256, 288, 319, 320, 321, 384, 512, 1025};
    const unsigned aligns[] = {0, 1, 15, 16, 17, 31};
    for (size_t n : sizes) {
        for (unsigned doff : aligns) {
            for (unsigned soff : aligns) {
                for (size_t i = 0; i < 4096; ++i) {
                    rawS[i] = static_cast<uint8_t>(rng());
                    rawD[i] = 0xA5;
                    rawM[i] = rawS[i];
                }
                std::vector<uint8_t> ref(rawS + soff, rawS + soff + n);
                __wrap_memcpy(rawD + doff, rawS + soff, n);
                CHECK(std::memcmp(rawD + doff, ref.data(), n) == 0, "aligned32 memcpy n=%lu do=%u so=%u", static_cast<unsigned long>(n), doff, soff);
                CHECK(doff == 0 || rawD[doff - 1] == 0xA5, "aligned32 memcpy pre-guard n=%lu do=%u", static_cast<unsigned long>(n), doff);
                CHECK(rawD[doff + n] == 0xA5, "aligned32 memcpy post-guard n=%lu do=%u", static_cast<unsigned long>(n), doff);

                const int c = static_cast<int>(rng() & 0xFF);
                __wrap_memset(rawD + doff, c, n);
                for (size_t i = 0; i < n; ++i) {
                    if (rawD[doff + i] != static_cast<uint8_t>(c)) {
                        CHECK(false, "aligned32 memset n=%lu do=%u i=%lu", static_cast<unsigned long>(n), doff, static_cast<unsigned long>(i));
                        break;
                    }
                }
                CHECK(doff == 0 || rawD[doff - 1] == 0xA5, "aligned32 memset pre-guard n=%lu do=%u", static_cast<unsigned long>(n), doff);
                CHECK(rawD[doff + n] == 0xA5, "aligned32 memset post-guard n=%lu do=%u", static_cast<unsigned long>(n), doff);

                // Overlapping d < s memmove across 32B alignment boundaries
                std::vector<uint8_t> mref(rawM, rawM + 4096);
                std::memmove(mref.data() + doff, mref.data() + doff + 13, n);
                __wrap_memmove(rawM + doff, rawM + doff + 13, n);
                CHECK(std::memcmp(rawM, mref.data(), 4096) == 0, "aligned32 memmove d<s n=%lu do=%u", static_cast<unsigned long>(n), doff);
            }
        }
    }
    std::free(rawS);
    std::free(rawD);
    std::free(rawM);
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "censusreent")) {
        setenv("GXV_SMALLCOPY", "1", 1);
        setenv("GXV_COPY_CENSUS", "1", 1);
        return CensusReentTest();
    }
    if (argc > 1 && !std::strcmp(argv[1], "off")) {
        setenv("GXV_SMALLCOPY", "0", 1);
        unsetenv("GXV_COPY_CENSUS");
        return OffTest();
    }
    if (argc > 1 && !std::strcmp(argv[1], "kinds")) {
        setenv("GXV_SMALLCOPY", "1", 1);
        setenv("GXV_SMALLCOPY_KINDS", "2", 1);
        unsetenv("GXV_COPY_CENSUS");
        return KindsTest();
    }
    if (argc > 1 && !std::strcmp(argv[1], "cdram")) {
        setenv("GXV_SMALLCOPY", "1", 1);
        setenv("GXV_COPY_CENSUS", "1", 1);
        return CdramTest();
    }

    std::printf("-- the header alone\n");
    TestCopyDistinct(false, false);
    TestMove(false);
    TestFill(false);
    std::printf("   failures so far: %d\n", g_fail);

    std::printf("-- the wrappers, GXV_SMALLCOPY=1 GXV_COPY_CENSUS=1\n");
    setenv("GXV_SMALLCOPY", "1", 1);
    setenv("GXV_COPY_CENSUS", "1", 1);
    port_smallcopy_init();
    CHECK(port_smallcopy_active() == 1, "port_smallcopy_active()");
    g_realCopy = g_realMove = g_realSet = 0;
    TestCopyDistinct(true, false);
    TestCopyDistinct(true, true);
    TestMove(true);
    TestFill(true);
    TestAligned32Boundaries();
    CHECK(smallcopy::g_inlined[smallcopy::kCopy].load() > 0, "expected inlined memcpy/sceClibMemcpy calls");
    CHECK(smallcopy::g_inlined[smallcopy::kMove].load() > 0, "expected inlined memmove calls");
    CHECK(smallcopy::g_inlined[smallcopy::kSet].load() > 0, "expected inlined memset calls");
    CHECK(smallcopy::g_refusedUncached[smallcopy::kCopy].load() == 0, "unexpected refused copy on cached RAM");
    CHECK(smallcopy::g_refusedUncached[smallcopy::kMove].load() == 0, "unexpected refused move on cached RAM");
    CHECK(smallcopy::g_refusedUncached[smallcopy::kSet].load() == 0, "unexpected refused set on cached RAM");
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    CHECK(g_realCopy == 0 && g_realMove == 0 && g_realSet == 0, "NEON build must not fall back on cached RAM (copy=%u move=%u set=%u)", g_realCopy, g_realMove, g_realSet);
#endif
    for (int i = 0; i < 8; ++i) vgxvita_copyCensusPicture_v1();
    bool sawCensus = false;
    for (const std::string& line : g_summaryLines) {
        if (line.find("copy-census:") == 0) sawCensus = true;
    }
    CHECK(sawCensus, "expected copy-census summary line");
    std::printf("   failures so far: %d (real copy=%u move=%u set=%u)\n", g_fail, g_realCopy, g_realMove, g_realSet);
    std::printf("%s\n", g_fail ? "FAILED" : "PASS");
    return g_fail ? 1 : 0;
}
