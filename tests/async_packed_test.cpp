// tools/test_async_packed.sh: GXV_ASYNC_PACKED in the console host. A shader the package holds is neither compiled again nor counted as being written.
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
typedef int SceUID;
#define SCE_O_RDONLY 1
#define GL_TRUE 1
#define GL_FALSE 0
namespace vgx { long EnvInt(const char* n, long d) { const char* e = std::getenv(n); return e && *e ? std::atol(e) : d; } }
namespace vgx::bootwatch {
bool ShaderCachePath(char* out, size_t size, const char* root, bool fragment, uint64_t h) { return std::snprintf(out, size, "%s/%c/%02X/%llX.gxp", root, fragment ? 'f' : 'v', unsigned(h >> 56), (unsigned long long)h) > 0; }
}
static char vgl_shader_cache_path[256] = "ux0:cache/v3";
static std::set<std::string> card, pack, seed;
struct { bool Find(const char* p, const void**, size_t*) const { return pack.count(p) != 0; } } g_shaderPack;
struct { int Index(const char* p) const { return seed.count(p) ? 0 : -1; } } g_compact;
static std::atomic<bool> g_compactRejected{false}, g_shaderPackDone{true}, g_seedFallbackOn{true}, g_compactOpened{true};
static bool g_shaderPackFromSeed = true;
static std::atomic<uint32_t> g_asyncCacheWriteGen{0};
static int thread = 7;
static int sceKernelGetThreadId() { return thread; }
static bool AsyncHeapRoom() { return true; }
static bool Exists(const char* p) { return card.count(p) != 0; }
static int opened = 0;
static SceUID sceIoOpen(const char* p, int, int mode) { if (mode == 0 && !std::strcmp(p, "app0:sce_sys/param.sfo")) { ++opened; return 5; } return -1; }
static int vglCompileShaderPairToCache(const char* vs, const char* fs, int, int* compiled);
extern "C" volatile int vgxvita_asyncWorkerTid;
#include "async_packed.inc"
volatile int vgxvita_asyncWorkerTid = 7;
static std::string Path(const char* t, bool f) { char p[320]; vgx::bootwatch::ShaderCachePath(p, sizeof p, vgl_shader_cache_path, f, XXH3_64bits(t, std::strlen(t))); return p; }
static bool Has(const char* t, bool f) { return card.count(Path(t, f)) || vgxvita_openShaderCacheFallback_v1(Path(t, f).c_str(), -1) >= 0; } // (async_cache_has)
static bool flightV = false, flightF = false;
static int vglCompileShaderPairToCache(const char* vs, const char* fs, int, int* compiled) {
    flightV = g_asyncInflight[0].load() != 0; flightF = g_asyncInflight[1].load() != 0;
    const bool hv = Has(vs, false), hf = Has(fs, true);
    *compiled = !hv + !hf;
    if (!hv) card.insert(Path(vs, false));
    if (!hf) card.insert(Path(fs, true));
    return 0;
}
static int bad = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++bad; } } while (0)
static int Job(const char* vs, const char* fs) { int n = -1; CHECK(vgxvita_asyncShaderCompile_v1(vs, fs, 0, &n) == 0); CHECK(!g_asyncInflight[0].load() && !g_asyncInflight[1].load()); return n; }
int main() {
    const bool on = vgx::EnvInt("GXV_ASYNC_PACKED", 1) != 0;
    pack.insert(Path("vp", false)); seed.insert(Path("vs", false)); card.insert(Path("vc", false));
    CHECK(Job("vp", "f1") == (on ? 1 : 2)); CHECK(flightV == !on && flightF);    // the vertex shader is in the pack
    CHECK(card.count(Path("vp", false)) == (on ? 0u : 1u));                       // not written to the card
    CHECK(Job("vs", "f2") == (on ? 1 : 2)); CHECK(flightV == !on && flightF);    // ... in the compact seed
    CHECK(Job("vc", "f3") == 1); CHECK(flightV == !on && flightF);               // ... on the card
    CHECK(Job("vn", "f4") == 2); CHECK(flightV && flightF);                      // nowhere: both compiled, both in flight
    if (on) CHECK(opened == 2);
    // the package's shaders were switched off (the compiler's self-test): nothing in it counts
    pack.insert(Path("vp2", false)); seed.insert(Path("vs2", false)); g_compactRejected = true; g_seedFallbackOn = false;
    CHECK(Job("vp2", "f5") == 2); CHECK(flightV); CHECK(Job("vs2", "f6") == 2);
    g_compactRejected = false; g_seedFallbackOn = true;
    // the render thread's own open is answered as before
    pack.insert(Path("vp3", false)); thread = 1;
    CHECK(vgxvita_openShaderCacheFallback_v1(Path("vp3", false).c_str(), -1) == -1);
    std::printf("%s (GXV_ASYNC_PACKED=%d)\n", bad ? "FAILED" : "ok: async_packed_test", on);
    return bad != 0;
}
