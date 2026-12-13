// Feed the real parser and compare both delta layouts against SlReplay.
#include "../platform/vgx/src/vgx_state.cpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
// (Linux: the logging switch lives in vgx_twocore_b.cpp, which this test does not link; macOS links with dynamic_lookup)
namespace vgx { __attribute__((weak)) bool LogEnabled() { return false; } }

namespace {
using namespace vgx;
using Bytes = std::vector<uint8_t>;

void Check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "sl-bank: failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(x) Check((x), __LINE__)
uint32_t Rand() {
    static uint32_t x = 0x311e8612u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}
void Word(Bytes& b, uint32_t x) {
    for (int n = 24; n >= 0; n -= 8) b.push_back(static_cast<uint8_t>(x >> n));
}
void Cp(Bytes& b, uint8_t reg, uint32_t value) {
    b.push_back(8);
    b.push_back(reg);
    Word(b, value);
}
Bytes Format(unsigned id, bool noisy) {
    Bytes b;
    Cp(b, 0x50, noisy ? Rand() : 0x1e00);
    Cp(b, 0x60, noisy ? Rand() : 3);
    b.push_back(0x10);
    Word(b, 0x1008);
    Word(b, noisy ? Rand() : 0x15);
    for (unsigned i = 0; i < 12; ++i) {
        Cp(b, 0xA0 + i, noisy ? Rand() : i < 5 ? 0x81000000 + 4096 * id + 256 * i : 0);
        Cp(b, 0xB0 + i, noisy ? Rand() : i < 5 ? 4 + 4 * (i % 3) : 0);
    }
    Cp(b, 0x70, noisy ? Rand() : 0x40200e09);
    Cp(b, 0x80, noisy ? Rand() : 0x80000009);
    Cp(b, 0x90, noisy ? Rand() : 0);
    b.resize(192, 0);
    return b;
}
bool Build(SlEntry& entry, const Bytes& b, bool bank) {
    entry.nbytes = static_cast<uint32_t>(b.size());
    if (!SlParse(entry, b.data(), entry.nbytes) || !SlCompileDelta(entry, bank)) return false;
    entry.delta0 = SlHotCompact() ? 4 : 2;
    CHECK(entry.dp == entry.delta.data() && entry.dbytes == entry.delta.size() * 4);
    return true;
}
void Fallback() {
    const Bytes b = Format(1, true);
    SlEntry ordinary, candidate;
    auto Same = [&](const Bytes& other) {
        CHECK(Build(ordinary, other, false) && Build(candidate, other, true));
        CHECK(ordinary.delta == candidate.delta);
    };
    // Move every register in turn, including one pair's second member.
    for (unsigned i = 0; i < 29; ++i) {
        const unsigned pos = i * 6 + (i < 2 ? 0 : 9);
        Bytes other = b;
        other[pos + 1] = 0xAF;
        Same(other);
        other = b;
        other.erase(other.begin() + pos, other.begin() + pos + 6);
        Same(other);
    }
    for (size_t n = 1; n < 183; ++n) Same(Bytes(b.begin(), b.begin() + n));
    Bytes extra = b;
    Cp(extra, 0xBC, 0x4321);
    Same(extra);
    extra = b;
    Cp(extra, 0xA0, be32(b.data() + 23) ^ 1u);
    CHECK(!Build(candidate, extra, true));
}
void Parity(int mode) {
    CHECK(RegShadow() == 1 && SlBankMode() == mode);
    SlEntry a, b;
    static State before, reference;
    for (unsigned mask = 0; mask < 4096; ++mask) {
        const Bytes list = Format(mask, true);
        CHECK(Build(a, list, false) && Build(b, list, true));
        CHECK(a.nbytes == b.nbytes && b.dp[kDCp] == 29 && a.dbytes == b.dbytes + (mode ? 112 : 0));
        g.bpMask = 0xFFFFFF;
        g.cpArrayStale = static_cast<uint16_t>(Rand() & 0xf000u);
        for (unsigned i = 0; i < 12; ++i) {
            g.cpBase[i] = be32(list.data() + 23 + i * 12);
            g.cpStride[i] = list[32 + i * 12];
            if (mask & (1u << i)) {
                if (Rand() & 1) g.cpBase[i] ^= 0x80000000u;
                else g.cpStride[i] ^= 0x80u;
            }
        }
        for (unsigned i = 12; i < 16; ++i) {
            g.cpBase[i] = Rand();
            g.cpStride[i] = Rand();
        }
        for (bool repeat : {false, true}) {
            if (repeat) g.cpArrayStale = static_cast<uint16_t>(Rand());
            std::memcpy(&before, &g, sizeof g);
            const auto bytes = stats::Cur().streamBytes;
            SlReplay(a, 1);
            CHECK(stats::Cur().streamBytes - bytes == list.size());
            CHECK(g.cpArrayStale == (before.cpArrayStale | (repeat ? 0 : mask)));
            std::memcpy(&reference, &g, sizeof g);
            for (int arm = 0; arm < 3; ++arm) {
                std::memcpy(&g, &before, sizeof g);
                const auto start = stats::Cur().streamBytes;
                if (arm == 0) SlDeltaApply(a);
                if (arm == 1) {
                    if (SlHotCompact()) { SlDeltaApplyT<true, 1>(b); SlDeltaApplyT<true, 2>(b); }
                    else { SlDeltaApplyT<false, 1>(b); SlDeltaApplyT<false, 2>(b); }
                }
                if (arm == 2) SlRun(b, 1);
                CHECK(!std::memcmp(&reference, &g, sizeof g));
                CHECK(stats::Cur().streamBytes - start == list.size());
            }
        }
    }
    CHECK(g_slBankChecked == (mode == 2 ? 8192u : 0u) && !g_slBankBad);
    std::printf("sl-bank: mode %d, compact %d, 8192 reference cases, %u checked, %u differ\n",
                mode, SlHotCompact(), g_slBankChecked, g_slBankBad);
}
void Bench() {
    constexpr unsigned n = 128, loops = 4096;
    SlEntry entries[2][n];
    for (bool variable : {false, true}) {
        for (unsigned i = 0; i < n; ++i) {
            const Bytes list = Format(i, variable);
            for (int k : {0, 1}) CHECK(Build(entries[k][i], list, k));
        }
        double times[2][7];
        for (int j = 0; j < 7; ++j) for (int k : {0, 1}) {
            const int arm = k ^ (j & 1);
            const auto start = std::chrono::steady_clock::now();
            for (unsigned t = 0; t < loops; ++t)
                for (SlEntry& e : entries[arm]) SlDeltaApply(e);
            times[arm][j] = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / (n * loops);
        }
        for (auto& row : times) std::sort(row, row + 7);
        std::printf("sl-bank: %s, host ns/replay generic %.2f packed %.2f\n",
                    variable ? "all changing" : "5 changing bases", times[0][3], times[1][3]);
    }
}
} // namespace
int main(int argc, char** argv) {
    CHECK(argc >= 2);
    Fallback();
    Parity(std::atoi(argv[1]));
    if (argc > 2) Bench();
}
