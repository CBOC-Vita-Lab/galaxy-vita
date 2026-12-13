// Differential check of the real planner and indexed vertex paths, including the worker snapshot.
#include "../platform/vgx/src/vgx_state.cpp"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <random>

namespace vgx {
bool LogEnabled() { return false; }
}

static bool verified;
extern "C" void port_log_summary(const char* fmt, ...) {
    if (std::strncmp(fmt, "decode-x4:", 10)) return;
    va_list args;
    va_start(args, fmt);
    const unsigned checked = va_arg(args, unsigned), errors = va_arg(args, unsigned);
    va_end(args);
    assert(checked && !errors);
    verified = true;
}

using namespace vgx;
constexpr int attr[] = {A_POS, A_NRM, A_CLR0, A_TEX0};
constexpr unsigned stride[] = {6, 6, 4, 4};

static Plan MakePlan(int variant, uint8_t xyz = 2, uint8_t st = 9) {
    PlanCache cache{};
    bool dirty = true;
    uint8_t vcd[26]{};
    VtxAttrFmt vat[8][26]{};
    for (int a : attr) vcd[a] = T_INDEX16;
    vat[0][A_POS] = {1, C_S16, xyz};
    vat[0][A_NRM] = {0, C_S16, 0};
    vat[0][A_CLR0] = {1, 5, 0};
    vat[0][A_TEX0] = {1, C_S16, st};
    switch (variant) {
    case 1: vat[0][A_POS].type = C_U16; break;
    case 2: vat[0][A_NRM].cnt = 1; break;
    case 3: vat[0][A_NRM].cnt = 2; break;
    case 4: vat[0][A_CLR0].type = 3; break;
    case 5: vat[0][A_TEX0].cnt = 0; break;
    case 6: vcd[A_CLR0] = T_INDEX8; break;
    case 7: vcd[A_PNMTXIDX] = T_DIRECT; break;
    case 8: vcd[A_TEX0] = T_DIRECT; break;
    case 9: vat[0][A_POS].cnt = 0; break;
    case 10: vat[0][A_TEX0].type = C_F32; break;
    }
    const auto& base = GetPlanIn(cache, dirty, vcd, vat, 0, false);
    return variant == 11 ? GetFoldedPlanIn(cache, 0, base) : base;
}

static std::mt19937 rng(1731);
static std::vector<uint8_t> data[4];
static void FillArrays(unsigned n) {
    for (int j = 0; j < 4; ++j) {
        data[j].resize(n * stride[j] + 1);
        for (auto& b : data[j]) b = rng();
        g.arrays[attr[j]] = {data[j].data() + 1, n * stride[j], stride[j], true};
    }
}

static void Compare(const Plan& p, const uint8_t* src, unsigned count, bool valid) {
    std::vector<uint8_t> ref(13 + count * p.layout.stride, 0xa5), dst = ref;
    const long mode = EnvInt("GXV_DECODE_X4", 0);
    if (valid && count) {
        assert(X4Layout(p, g.arrays));
        assert(IndexedX4(p, src, g.arrays, dst.data()+3, true, nullptr, count) == (mode == 1 || mode == 2));
    }
    for (bool spans : {false, true}) {
        std::fill(dst.begin(), dst.end(), 0xa5);
        ArraySpans a{}, b{};
        g_lastPosMtxMax = 0xfe;
        DecodeVertices(p, src, count, dst.data()+3, spans ? &a : nullptr);
        const auto mx = LastDecodedPosMtxMax();
        DecodeVerticesGeneral(p, src, count, ref.data()+3, spans ? &b : nullptr, false);
        assert(mx == LastDecodedPosMtxMax() && dst == ref);
        assert(a.mask == b.mask && !std::memcmp(a.lo, b.lo, sizeof a.lo) && !std::memcmp(a.hi, b.hi, sizeof a.hi));
    }
    DlX4Decoder decoder;
    const bool prepared = decoder.Prepare(p, DecodeX4Mode());
    if (valid) assert(prepared == (DecodeX4Mode() != 0 && DecodeMode() == 1));
    if (prepared) {
        std::fill(dst.begin(), dst.end(), 0xa5);
        g_lastPosMtxMax = 0xfe;
        decoder.Decode(src, count, dst.data()+3);
        assert(LastDecodedPosMtxMax() == 0 && dst == ref);
    }
    ArrayRef arrays[26]{};
    for (int a : attr) {
        arrays[a] = g.arrays[a];
        g.arrays[a] = {};
    }
    std::fill(dst.begin(), dst.end(), 0xa5);
    uint32_t errors = 0, expected = 0;
    g_lastPosMtxMax = 0xfd;
    DecodeVerticesOff(p, src, count, dst.data()+3, arrays, &errors);
    DecodeVerticesGeneral(p, src, count, ref.data()+3, nullptr, false, arrays, false, &expected);
    assert(LastDecodedPosMtxMax() == 0xfd && dst == ref && errors == expected);
    for (int a : attr) g.arrays[a] = arrays[a];
}

static void Test() {
    FillArrays(65536);
    for (unsigned n : {0u, 1u, 3u, 4u, 5u, 6u, 31u, 32u, 33u, 257u, 65535u}) {
        for (int i = 0; i < (n > 1000 ? 2 : 64); ++i) {
            const auto p = MakePlan(0, i % 32, (i * 7) % 32);
            std::vector<uint8_t> stream(n * 8 + 1);
            for (auto& b : stream) b = rng();
            if (n) std::memset(stream.data()+1, 0xff, 8);
            Compare(p, stream.data()+1, n, true);
        }
    }
    for (int variant = 1; variant <= 11; ++variant) {
        const auto p = MakePlan(variant);
        assert(!X4Layout(p, g.arrays));
        std::vector<uint8_t> stream(5 * p.streamSize + 1);
        for (auto& b : stream) b = rng();
        Compare(p, stream.data()+1, 5, false);
    }
    const auto p = MakePlan(0);
    uint8_t stream[33 * 8 + 1]{};
    // The first invalid element is on the last vertex, after an entire verify chunk.
    for (int j = 0; j < 4; ++j) {
        auto& ar = g.arrays[attr[j]];
        const auto saved = ar;
        uint8_t* last = stream + 1 + 32 * 8 + 2 * j;
        last[0] = last[1] = 255;
        for (int fault = 0; fault < 7; ++fault) {
            ar = saved;
            switch (fault) {
            case 0: ar.size--; break;
            case 1: ar.data = nullptr; break;
            case 2: ar.le = false; break;
            case 3: ar.stride = 0; break;
            case 4: ar.stride = UINT32_MAX; break;
            case 5: ar.size = 0; break;
            case 6: ar.stride++; break;
            }
            Compare(p, stream+1, 33, false);
        }
        last[0] = last[1] = 0;
        ar = saved;
    }
    assert(verified == (EnvInt("GXV_DECODE_X4", 0) == 2));
    std::printf("decode-x4 mode %ld: vertex bytes, guards, matrix row, spans and worker OOB counts match\n", EnvInt("GXV_DECODE_X4", 0));
}

static void Bench() {
    FillArrays(8192);
    const Plan p = MakePlan(0);
    DlX4Decoder decoder;
    assert(decoder.Prepare(p, 1));
    const unsigned batch = 32768;
    std::vector<uint8_t> src(batch * 8 + 1), dst(batch * 40);
    for (unsigned i = 1; i < src.size(); i += 2) {
        src[i] = rng() & 31;
        src[i+1] = rng();
    }
    for (unsigned count : {3u, 4u, 5u, 6u, 32u, 512u, batch}) {
        const unsigned draws = batch / count;
        const auto time = [&](int path) {
            auto t = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < 12; ++i)
                for (unsigned j = 0; j < draws; ++j) {
                    const uint8_t* s = src.data()+1+j*count*8;
                    uint8_t* d = dst.data()+j*count*40;
                    if (path == 2) decoder.Decode(s, count, d);
                    else if (path == 1) DecodeVerticesFast(p, s, count, d, nullptr);
                    else DecodeVerticesGeneral(p, s, count, d, nullptr, true);
                    asm volatile("" : : "r"(d) : "memory");
                }
            return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now()-t).count() / (12 * draws * count);
        };
        std::array<double, 9> samples[3]{};
        for (unsigned i = 0; i < samples[0].size(); ++i)
            for (int j = 0; j < 3; ++j) samples[(i+j)%3][i] = time((i+j)%3);
        for (auto& row : samples) std::sort(row.begin(), row.end());
        std::printf("host only %5u vertices: general %.2f, fused %.2f, prepared %.2f ns/vertex (%.2fx vs fused)\n",
                    count, samples[0][4], samples[1][4], samples[2][4], samples[1][4]/samples[2][4]);
    }
}

int main(int argc, char**) {
    if (argc > 1) Bench();
    else Test();
}
