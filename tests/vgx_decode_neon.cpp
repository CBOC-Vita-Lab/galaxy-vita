// GXV_DECODE_NEON: the real planner and decoders; the NEON loops for 16- and 8-bit fixed-point attributes (and the fused position defaults)
// against the general loops with nothing specialised (DecodeVerticesGeneral, spec = false), byte for byte, guards included.
// Meant for ARM (qemu-arm, cortex-a9, flush-to-zero in NEON as on the console); on x86 it runs but only exercises the scalar loops.
#include "../platform/vgx/src/vgx_state.cpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <sys/mman.h>
#include <unistd.h>

using namespace vgx;
extern "C" int64_t port_host_time_ns() { return 0; }
extern "C" int64_t port_thread_cpu_us() { return 0; }
extern "C" void port_log(const char*, ...) {}
namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}

namespace {
unsigned failures = 0, cases = 0;
uint64_t vertices = 0, fusedPlans = 0;
uint32_t rnd = 0x1234567u;
uint32_t Rand() { rnd = rnd * 1664525u + 1013904223u; return rnd >> 8; }
void Require(bool ok, const char* what, unsigned type, unsigned comps, unsigned frac, unsigned extras, unsigned count, unsigned ss) {
    if (!ok) {
        if (failures < 12) std::fprintf(stderr, "FAIL: %s (type %u comps %u frac %u extras %u count %u stride %u)\n", what, type, comps, frac, extras, count, ss);
        ++failures;
    }
}
// The stream ends exactly at the end of a page followed by a page nobody may read: any over-read of the source faults.
struct Guarded {
    uint8_t* base = nullptr; size_t map = 0; uint8_t* data = nullptr;
    explicit Guarded(size_t bytes, unsigned misalign) {
        const size_t pg = static_cast<size_t>(sysconf(_SC_PAGESIZE));
        const size_t pages = (bytes + misalign + pg - 1) / pg + 1;
        map = (pages + 1) * pg;
        base = static_cast<uint8_t*>(mmap(nullptr, map, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        mprotect(base + pages * pg, pg, PROT_NONE);
        data = base + pages * pg - bytes;
    }
    ~Guarded() { munmap(base, map); }
};
void Fill(uint8_t* b, size_t n, unsigned flavour) {
    static const uint8_t edge[] = {0x00, 0xFF, 0x80, 0x7F, 0x01, 0xFE, 0x00, 0x00};
    for (size_t i = 0; i < n; ++i) {
        switch (flavour & 3) {
        case 0: b[i] = static_cast<uint8_t>(Rand()); break;
        case 1: b[i] = edge[Rand() & 7]; break; // -32768 = 80 00, 32767 = 7F FF, 0, 255 ...
        case 2: b[i] = (i & 1) ? 0xFF : 0x7F; break;
        default: b[i] = (i & 1) ? 0x00 : 0x80; break;
        }
    }
}

// extras: 1 PNMTXIDX, 2 TEX0MTXIDX, 4 colour, 8 TEX0 (type texType, frac texFrac), 16 NRM (S16 or S8), 32 TEX0 indexed (the plan is then not direct)
void Case(unsigned type, unsigned comps, unsigned frac, unsigned extras, unsigned count, unsigned texType, unsigned texFrac, unsigned flavour, unsigned misalign) {
    using namespace vgx;
    PlanCache cache{};
    uint8_t vcd[26] = {};
    VtxAttrFmt vat[8][26] = {};
    vcd[A_POS] = T_DIRECT;
    vcd[A_PNMTXIDX] = (extras & 1) ? T_DIRECT : T_NONE;
    vcd[A_TEX0MTXIDX] = (extras & 2) ? T_DIRECT : T_NONE;
    vcd[A_CLR0] = (extras & 4) ? T_DIRECT : T_NONE;
    vcd[A_TEX0] = (extras & 32) ? T_INDEX8 : ((extras & 8) ? T_DIRECT : T_NONE);
    vcd[A_NRM] = (extras & 16) ? T_DIRECT : T_NONE;
    vat[0][A_POS] = {static_cast<uint8_t>(comps == 3), static_cast<uint8_t>(type), static_cast<uint8_t>(frac)};
    vat[0][A_CLR0] = {1, 5, 0};
    vat[0][A_TEX0] = {1, static_cast<uint8_t>(texType), static_cast<uint8_t>(texFrac)};
    vat[0][A_NRM] = {0, static_cast<uint8_t>(texType == C_S8 ? C_S8 : C_S16), 0};
    bool dirty = true;
    const Plan& p = GetPlanIn(cache, dirty, vcd, vat, 0, false);
    if (!p.valid) return;
    const uint32_t ss = p.streamSize;
    Guarded src(static_cast<size_t>(count) * ss, misalign);
    Fill(src.data, static_cast<size_t>(count) * ss, flavour);
    if (extras & 32) // the array indices of the indexed texture coordinate: in range
        for (const AttrPlan* a = p.a; a < p.a + p.n; ++a) if (a->attr == A_TEX0)
            for (unsigned v = 0; v < count; ++v) src.data[v * ss + a->srcOff] = static_cast<uint8_t>(Rand() % 32);
    std::vector<uint8_t> array(32 * 8);
    Fill(array.data(), array.size(), flavour);
    g.arrays[A_TEX0] = {array.data(), static_cast<uint32_t>(array.size()), 8, false};
    const size_t bytes = static_cast<size_t>(count) * p.layout.stride;
    std::vector<uint8_t> fast(bytes + 32, 0xA5), gen(bytes + 32, 0xA5), ref(bytes + 32, 0xA5);
    DecodeVertices(p, src.data, count, fast.data() + 16, nullptr); // (GXV_DECODE=1: the fast form; =2: it and the check)
    const uint32_t mxFast = LastDecodedPosMtxMax();
    DecodeVerticesGeneral(p, src.data, count, gen.data() + 16, nullptr, true);
    DecodeVerticesGeneral(p, src.data, count, ref.data() + 16, nullptr, false);
    const uint32_t mxRef = LastDecodedPosMtxMax();
    Require(fast == ref, "fast decode differs from the general loops", type, comps, frac, extras, count, ss);
    Require(gen == ref, "specialised general decode differs from the general loops", type, comps, frac, extras, count, ss);
    Require(mxFast == mxRef, "highest matrix row", type, comps, frac, extras, count, ss);
    if (p.directDefaults == 0) ++fusedPlans;
    ++cases; vertices += count;
}

// DecodeAttr itself, NEON on or off, any scale (a power of two or not), plain and with the position defaults: the same bytes.
template <int TYPE, int N, bool DEF>
void Kernel(float scale, unsigned count, unsigned ss, unsigned flavour, unsigned misalign) {
    const unsigned es = (TYPE == C_S16 || TYPE == C_U16 ? 2u : 1u) * N;
    if (ss < es) return;
    Guarded src(static_cast<size_t>(count) * ss, misalign);
    Fill(src.data, static_cast<size_t>(count) * ss, flavour);
    const unsigned os = 16;
    std::vector<uint8_t> a(count * os + 32, 0xA5), b(count * os + 32, 0xA5);
    vgx::DecodeAttr<0, TYPE, N, false, false, DEF, true>(src.data, a.data() + 16, count, ss, os, nullptr, 0, 0, scale);
    vgx::DecodeAttr<0, TYPE, N, false, false, DEF, false>(src.data, b.data() + 16, count, ss, os, nullptr, 0, 0, scale);
    Require(a == b, "kernel differs from the scalar loop", TYPE, N, static_cast<unsigned>(scale * 1e6f), DEF, count, ss);
    ++cases; vertices += count;
}
template <int TYPE> void Kernels() {
    const float scales[] = {1.f, 0.5f, 1.f / 256, 1.f / 16384, 1.f / 65536, 1.f / (1u << 31), 0.3f, 3.f, 1.f / 3, 1e-10f, 0x1p-32f};
    // (the scalar 8-bit loops look the value up by the exponent of the scale: only 2^-k, k < 32, which is all the VAT can give)
    constexpr bool eight = TYPE == C_S8 || TYPE == C_U8;
    for (float sc : scales) if (!eight || (sc >= 0x1p-31f && sc <= 1.f && (sc == 1.f || std::fabs(std::log2(sc) - std::round(std::log2(sc))) == 0))) for (unsigned count : {0u, 1u, 3u, 4u, 5u, 7u, 8u, 33u, 130u}) for (unsigned ss : {3u, 4u, 6u, 7u, 8u, 12u, 19u})
        for (unsigned flavour = 0; flavour < 4; ++flavour) for (unsigned mis : {0u, 1u}) {
            Kernel<TYPE, 2, false>(sc, count, ss, flavour, mis); Kernel<TYPE, 3, false>(sc, count, ss, flavour, mis);
            Kernel<TYPE, 2, true>(sc, count, ss, flavour, mis);  Kernel<TYPE, 3, true>(sc, count, ss, flavour, mis);
        }
}
}

int main(int argc, char** argv) {
    const unsigned want = argc > 1 ? static_cast<unsigned>(std::atoi(argv[1])) : 0;
    setenv("GXV_DECODE_NEON", argc > 1 ? argv[1] : "0", 1);
    if (static_cast<unsigned>(vgx::NeonDecodeMode()) != (want == 2 ? 2u : want == 1 ? 1u : 0u)) { std::fprintf(stderr, "FAIL: knob\n"); return 1; }
    Kernels<C_S16>(); Kernels<C_U16>(); Kernels<C_S8>(); Kernels<C_U8>();
    const unsigned counts[] = {0, 1, 3, 4, 5, 8, 129};
    const unsigned extraSets[] = {0, 1, 2, 3, 4, 8, 12, 16, 32, 36, 9, 24, 28};
    for (unsigned type = 0; type < 5; ++type) for (unsigned comps : {2u, 3u}) for (unsigned frac = 0; frac < 32; ++frac)
        for (unsigned extras : extraSets) for (unsigned count : counts) {
            const unsigned tt = (type + frac) % 4, tf = (frac * 7) % 32;
            Case(type, comps, frac, extras, count, tt, tf, (type + frac + count) & 3, extras & 1);
        }
    std::printf("decode-neon: knob=%s cases=%u vertices=%llu plans-with-fused-defaults=%llu failures=%u\n", argc > 1 ? argv[1] : "0", cases,
                static_cast<unsigned long long>(vertices), static_cast<unsigned long long>(fusedPlans), failures);
    return failures ? 1 : 0;
}
