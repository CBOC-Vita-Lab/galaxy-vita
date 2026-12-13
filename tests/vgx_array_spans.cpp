// Compare the production display-list span scan with the f876596d per-index check.
#include "../platform/vgx/src/vgx_state.cpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace {
using namespace vgx;

ArraySpans Legacy(const Plan& p, const uint8_t* src, uint32_t count, bool* complete) {
    ArraySpans spans;
    if (complete) *complete = true;
    for (int i = 0; i < p.n; ++i) {
        const AttrPlan& a = p.a[i];
        if (a.attr < A_POS || a.mode == T_DIRECT) continue;
        const ArrayRef& ar = g.arrays[a.attr];
        const uint32_t elem = (a.attr == A_NRM && a.cnt == 2) ? 3u * static_cast<uint32_t>(CompSize(a.type)) : a.elemSize;
        const uint64_t size = ar.data ? ar.size : 0;
        uint32_t lo = 0xFFFFFFFFu, hi = 0;
        const uint8_t* s = src + a.srcOff;
        for (uint32_t v = 0; v < count; ++v, s += p.streamSize) {
            const uint32_t idx = a.mode == T_INDEX16 ? be16(s) : s[0];
            const uint64_t off = static_cast<uint64_t>(idx) * ar.stride;
            if (off + elem > size) {
                if (complete) *complete = false;
                continue;
            }
            if (idx < lo) lo = idx;
            if (idx > hi) hi = idx;
        }
        if (lo <= hi) {
            spans.mask |= 1u << a.attr;
            spans.lo[a.attr - A_POS] = lo * ar.stride;
            spans.hi[a.attr - A_POS] = hi * ar.stride + elem;
        }
    }
    return spans;
}

unsigned cases = 0;
uint8_t sentinel; // A span query must never dereference the array.
uint32_t Random() {
    static uint32_t state = 0xb613cc77;
    state = state * 1664525u + 1013904223u;
    return state;
}
void Check(const Plan& p, const uint8_t* src, uint32_t count) {
    bool expected = false;
    const auto ref = Legacy(p, src, count, &expected);
    for (bool report : {false, true}) {
        bool actual = !expected;
        const auto got = MeasureArraySpans(p, src, count, report ? &actual : nullptr);
        if ((report && expected != actual) || ref.mask != got.mask ||
            std::memcmp(ref.lo, got.lo, sizeof ref.lo) || std::memcmp(ref.hi, got.hi, sizeof ref.hi)) {
            std::fprintf(stderr, "span mismatch case=%u count=%u report=%d\n", cases, count, report);
            std::exit(1);
        }
        ++cases;
    }
}

Plan Interleaved(bool mixed, bool nbt = false) {
    PlanCache cache{};
    uint8_t vcd[26] = {};
    VtxAttrFmt vat[8][26] = {};
    vcd[A_POS] = vcd[A_TEX0] = T_INDEX16;
    vcd[A_NRM] = vcd[A_CLR0] = mixed ? T_INDEX8 : T_INDEX16;
    vat[0][A_POS] = {1, C_F32, 0};
    vat[0][A_NRM] = {static_cast<uint8_t>(nbt ? 2 : 0), C_S16, 0};
    vat[0][A_CLR0] = {1, 5, 0};
    vat[0][A_TEX0] = {1, C_F32, 0};
    bool dirty = true;
    return GetPlanIn(cache, dirty, vcd, vat, 0, false);
}

void Parity() {
    const uint32_t strides[] = {0, 1, 4, 6, 8, 12, 16, 65536, 65537, 0x80000000u, UINT32_MAX};
    const uint32_t sizes[] = {0, 1, 5, 6, 7, 12, 18, 1024, 65535, 65536, UINT32_MAX};
    for (bool mixed : {false, true}) for (bool nbt : {false, true}) {
        Plan p = Interleaved(mixed, nbt);
        if (p.n != 4 || p.a[1].cnt != (nbt ? 2 : 0)) std::abort();
        std::vector<uint8_t> src(1 + 8 * p.streamSize, 0xff);
        for (int i = 0; i < p.n; ++i) {
            const auto& a = p.a[i];
            unsigned j = 0;
            for (unsigned idx : {65535, 2, 0, 65534, 1, 3, 65535}) {
                uint8_t* q = src.data() + 1 + a.srcOff + j++ * p.streamSize;
                if (a.mode == T_INDEX16) *q++ = idx >> 8;
                *q = idx;
            }
        }
        for (auto stride : strides) for (auto size : sizes) for (bool missing : {false, true}) {
            for (auto& ar : g.arrays) ar = {missing ? nullptr : &sentinel, size, stride, false};
            for (uint32_t n = 0; n <= 7; ++n) Check(p, src.data() + 1, n);
        }
        src.resize(1 + 65536 * p.streamSize);
        for (auto& b : src) b = Random() >> 24;
        for (auto& ar : g.arrays) ar = {&sentinel, 32000, 12, true};
        Check(p, src.data() + 1, 65535);
    }
    for (unsigned trial = 0; trial < 10000; ++trial) {
        Plan p{};
        for (int attr = 0; attr <= A_TEX7; ++attr) {
            if (Random() >> 31) continue;
            AttrPlan& a = p.a[p.n++];
            a.attr = attr;
            a.mode = attr < A_POS ? T_DIRECT : 1 + Random() % 3;
            a.type = Random() % 5;
            a.cnt = Random() % 3;
            a.elemSize = Random() % 37;
            a.srcOff = p.streamSize;
            p.streamSize += a.mode == T_INDEX16 ? 2 : 1;
            const uint32_t stride = trial % 4 ? strides[Random() % std::size(strides)] : Random();
            const uint32_t size = trial % 3 ? Random() % 100000 : sizes[Random() % std::size(sizes)];
            g.arrays[attr] = {Random() % 13 ? &sentinel : nullptr, size, stride, false};
        }
        const unsigned n = Random() % 200;
        std::vector<uint8_t> src(1 + (n + 1) * p.streamSize);
        for (auto& b : src) b = Random() >> 24;
        Check(p, src.data() + 1, n);
    }
    std::printf("span parity: %u checks passed (with and without complete)\n", cases);
}

// One timing loop for both implementations. Rotate through a large input for first-use lists.
using Scan = decltype(&MeasureArraySpans);
__attribute__((noinline)) double Time(Scan scan, const Plan& p, const uint8_t* src, unsigned count,
                                      unsigned step, unsigned calls, uint64_t& checksum) {
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < calls; ++i, src += step) {
        bool complete;
        auto s = scan(p, src, count, &complete);
        checksum += s.mask + s.lo[0] + s.hi[1] + s.lo[2] + s.hi[4] + complete;
    }
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / calls;
}
void Benchmark() {
    constexpr unsigned bytes = 32u << 20;
    std::vector<uint8_t> src(bytes + 64);
    for (auto& b : src) b = Random() >> 24;
    for (bool mixed : {true, false}) {
        const Plan p = Interleaved(mixed);
        for (int i = 0; i < p.n; ++i) {
            const auto& a = p.a[i];
            g.arrays[a.attr] = {&sentinel, a.elemSize * (a.mode == T_INDEX16 ? 65536u : 256u), a.elemSize, true};
        }
        for (bool cold : {false, true}) for (unsigned n : {3u, 4u, 7u, 12u, 64u, 256u}) {
            const unsigned step = cold ? (p.streamSize * n + 63u) & ~63u : 0;
            const unsigned calls = cold ? bytes / step : 3000000u / n;
            double samples[2][7];
            uint64_t sums[2] = {};
            for (unsigned j = 0; j < 7; ++j) for (unsigned order = 0; order < 2; ++order) {
                const unsigned arm = order ^ (j & 1);
                samples[arm][j] = Time(arm ? MeasureArraySpans : Legacy, p, src.data() + 1, n, step, calls, sums[arm]);
            }
            if (sums[0] != sums[1]) std::abort();
            for (auto& s : samples) std::sort(s, s + 7);
            std::printf("%s %s n=%3u legacy=%.1f current=%.1f ns/call ratio=%.3f\n",
                        mixed ? "16/8/8/16" : "16/16/16/16", cold ? "32MiB" : "reuse",
                        n, samples[0][3], samples[1][3], samples[1][3] / samples[0][3]);
        }
    }
}
}
int main(int argc, char**) {
    Parity();
    if (argc > 1) Benchmark();
}
