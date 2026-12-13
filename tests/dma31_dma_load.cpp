// dma31: host test of platform/vgx/vita/vgx_dma_load.h (GXV_DMA_LOAD) with a stub DMA engine and a stub clock.
// Checks every mode: 0 = memcpy and nothing counted; 1 = the engine for copies >= the minimum, memcpy below it and when the engine refuses;
// 2 = verify finds a stale copy (an engine that copies an old version of the source, as one that missed the CPU cache's write-back would)
// and repairs it; 3 = census only; the bytes are always the source's; the census line.
//   tools/test_dma31.sh
#include "../platform/vgx/vita/vgx_dma_load.h"
#include <string>
#include <vector>

namespace {
int g_fail = 0;
void Check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_fail;
}
uint64_t g_us = 0;
uint64_t Clock() { return g_us += 10; }
unsigned g_dmaCalls = 0;
int g_dmaResult = 0;
bool g_stale = false; // the engine copies what memory held before the CPU's last write (all bytes 0x5A)
int Engine(void* dst, const void* src, unsigned n) {
    ++g_dmaCalls;
    if (g_dmaResult < 0) return g_dmaResult;
    if (g_stale) std::memset(dst, 0x5A, n);
    else std::memcpy(dst, src, n);
    return 0;
}
unsigned g_wcCalls = 0;
bool g_badWrite = false;
void Writer(int mode, void* dst, const void* src, uint32_t n) {
    ++g_wcCalls;
    if (mode != 1 || n < 1024 || (n & 63u)) ++g_fail;
    std::memcpy(dst, src, n);
    if (g_badWrite) static_cast<uint8_t*>(dst)[n - 1] ^= 1;
}
std::vector<uint8_t> Pattern(size_t n, uint8_t seed) {
    std::vector<uint8_t> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = static_cast<uint8_t>(seed + i * 7 + (i >> 9));
    return v;
}
} // namespace

int main() {
    using namespace vgx::dmaload;
    Check(DmaRange(0x80ff0000u, 65536) && !DmaRange(0x80ff0001u, 65536) &&
          !DmaRange(0x81000000u, 1) && !DmaRange(1, UINT32_MAX) &&
          !DmaRange(UINTPTR_MAX, 64) && !DmaRange(0, 8192) && !DmaRange(1, 0),
          "transfer spans: exact limit, crossing, wraparound, null and empty");
    const auto big = Pattern(256 * 256 * 4, 3), small = Pattern(32 * 32 * 4, 9);
    std::vector<uint8_t> dst(big.size());
    {
        Config c; Census s;
        Copy(c, s, dst.data(), big.data(), static_cast<uint32_t>(big.size()), &Engine, &Clock);
        Check(dst == big && g_dmaCalls == 0 && s.copies == 0 && g_us == 0, "mode 0: memcpy, no clock read, nothing counted");
    }
    {
        Config c; c.mode = 1; Census s;
        std::fill(dst.begin(), dst.end(), 0);
        const bool d1 = Copy(c, s, dst.data(), big.data(), static_cast<uint32_t>(big.size()), &Engine, &Clock);
        Check(d1 && dst == big && g_dmaCalls == 1, "mode 1: a 256 KiB copy goes to the engine, the bytes are the source's");
        std::vector<uint8_t> d2(small.size());
        const bool s1 = Copy(c, s, d2.data(), small.data(), static_cast<uint32_t>(small.size()), &Engine, &Clock);
        Check(!s1 && d2 == small && g_dmaCalls == 1, "mode 1: a 4 KiB copy (under 64 KiB) stays with the CPU");
        g_dmaResult = -1;
        std::fill(dst.begin(), dst.end(), 0);
        const bool r = Copy(c, s, dst.data(), big.data(), static_cast<uint32_t>(big.size()), &Engine, &Clock);
        g_dmaResult = 0;
        Check(!r && dst == big && s.refused == 1, "mode 1: an engine error falls back to memcpy and is counted");
        Check(s.copies == 3 && s.dmaCopies == 1 && s.dmaBytes == big.size() && s.bytes == 2 * big.size() + small.size(), "mode 1: census counts");
        char line[512];
        Line(line, sizeof line, c, s);
        std::printf("    %s\n", line);
        Check(std::string(line).find("3 texture level-0 copies") != std::string::npos && std::string(line).find("by the DMA engine 1") != std::string::npos,
              "mode 1: the census line");
    }
    {
        Config c; c.mode = 2; Census s;
        g_stale = true;
        bool differed = false;
        std::fill(dst.begin(), dst.end(), 0);
        Copy(c, s, dst.data(), big.data(), static_cast<uint32_t>(big.size()), &Engine, &Clock, &differed);
        g_stale = false;
        Check(differed && s.mismatches == 1 && dst == big, "mode 2: a stale engine copy is found and repaired by the CPU");
        differed = false;
        Copy(c, s, dst.data(), big.data(), static_cast<uint32_t>(big.size()), &Engine, &Clock, &differed);
        Check(!differed && s.mismatches == 1 && s.dmaCopies == 2, "mode 2: a good engine copy passes the check");
    }
    {
        Config c; c.mode = 3; Census s;
        const unsigned calls = g_dmaCalls;
        Copy(c, s, dst.data(), big.data(), static_cast<uint32_t>(big.size()), &Engine, &Clock);
        Check(g_dmaCalls == calls && s.copies == 1 && s.dmaCopies == 0 && s.us > 0 && dst == big, "mode 3: census only, the CPU copies");
    }
    {
        Config c; c.mode = 1; c.minBytes = 8192; Census s;
        std::vector<uint8_t> d(8192), src = Pattern(8192, 1);
        Copy(c, s, d.data(), src.data(), 8192, &Engine, &Clock);
        Check(s.dmaCopies == 1 && d == src, "mode 1: the minimum itself goes to the engine");
        const auto calls = g_dmaCalls;
        d[0] ^= 0xff;
        Check(!Copy(c, s, d.data(), src.data(), 8192, nullptr, &Clock) && g_dmaCalls == calls &&
              d == src && s.dmaCopies == 1, "an excluded range uses an ordinary copy");
    }
    {
        Check(WriteRange(0x60000010, 0x90000001, 1024) &&
              !DmaRange(0x90000001, 1024) && WriteRange(0x2000, 0x2400, 1024) &&
              !WriteRange(0x2001, 0x3000, 1024) && !WriteRange(0x2000, 0x3000, 512) &&
              !WriteRange(0x2000, 0x3000, 1025) && !WriteRange(0x2000, 0x23ff, 1024) &&
              !WriteRange(0x2000, 0x1c01, 1024) && !WriteRange(UINTPTR_MAX - 15, 1, 1024) &&
              !WriteRange(0x2000, UINTPTR_MAX - 10, 1024) && !WriteRange(0x2000, 0, 1024),
              "CPU writes accept high cached sources but not overlap, wrap, null, small or unaligned storage");
        Config c; c.wc = 1; Census s;
        const auto start = g_us;
        const auto dma = g_dmaCalls;
        alignas(64) uint8_t storage[4096 + 128];
        bool exact = true;
        for (unsigned off : {16u, 32u, 48u, 64u}) for (unsigned src = 0; src < 64; ++src) {
            std::memset(storage, 0xcc, sizeof storage);
            Copy(c, s, storage + off, big.data() + src, 4096, &Engine, &Clock, nullptr, &Writer);
            exact &= !std::memcmp(storage + off, big.data() + src, 4096);
            for (unsigned i = 0; i < sizeof storage; ++i)
                if ((i < off || i >= off + 4096) && storage[i] != 0xcc) exact = false;
        }
        Check(exact && g_wcCalls == 256 && !s.copies && start == g_us && dma == g_dmaCalls,
              "normal mode 1 CPU writer: no clock, no DMA, aligned destinations and every source alignment");
        Copy(c, s, storage + 1, big.data(), 4096, nullptr, &Clock, nullptr, &Writer);
        Copy(c, s, storage, big.data(), 512, nullptr, &Clock, nullptr, &Writer);
        Copy(c, s, storage, big.data(), 4096, nullptr, &Clock);
        Check(g_wcCalls == 256 && !std::memcmp(storage, big.data(), 4096), "unknown hook or ineligible CPU write uses memcpy");
        c.wc = 2;
        bool differed = false;
        Copy(c, s, storage, big.data(), 4096, &Engine, &Clock, &differed, &Writer);
        Check(!differed && s.wcChecked == 1 && !s.wcBad && s.verifyUs == 10 && g_dmaCalls == dma,
              "verification on the CPU path also works with DMA off");
        g_badWrite = true;
        Copy(c, s, storage, small.data(), 4096, nullptr, &Clock, &differed, &Writer);
        Check(differed && s.wcBad == 1 && !s.mismatches && s.wcChecked == 2 && !std::memcmp(storage, small.data(), 4096),
              "last-byte mismatch detected and repaired, separately from DMA");
        Copy(c, s, storage, big.data(), 4096, nullptr, &Clock, nullptr, &Writer);
        Check(g_wcCalls == 258 && !std::memcmp(storage, big.data(), 4096), "a bad CPU writer stays disabled");
        g_badWrite = false;
    }
    {
        Config c; c.wc = 1; c.mode = 3; Census s;
        const auto dma = g_dmaCalls;
        alignas(64) uint8_t storage[65536];
        Copy(c, s, storage, big.data(), sizeof storage, &Engine, &Clock, nullptr, &Writer);
        Check(s.wcCopies == 1 && s.wcBytes == sizeof storage && s.wcUs == 10 && s.copies == 1 && dma == g_dmaCalls,
              "CPU census does not issue DMA");
        c.mode = 2;
        Copy(c, s, storage, big.data(), sizeof storage, &Engine, &Clock, nullptr, &Writer);
        Check(s.wcCopies == 1 && s.dmaCopies == 1 && g_dmaCalls == dma + 1, "successful DMA is never copied twice");
        g_dmaResult = -1;
        Copy(c, s, storage, big.data(), sizeof storage, &Engine, &Clock, nullptr, &Writer);
        g_dmaResult = 0;
        Copy(c, s, storage, big.data(), sizeof storage, nullptr, &Clock, nullptr, &Writer);
        Check(s.wcCopies == 3 && s.refused == 1 && s.dmaCopies == 1 && g_dmaCalls == dma + 2,
              "refused DMA and excluded DMA ranges use the eligible CPU fallback");
        char line[512];
        const int len = Line(line, sizeof line, c, s);
        Check(len > 0 && len < static_cast<int>(sizeof line) && std::string(line).find("GXV_TEXUP_WC=1: 3 copies") != std::string::npos,
              "CPU copy timing and counts in the census line");
    }
    std::printf("%s dma31 dma load (%d failures)\n", g_fail ? "FAIL" : "PASS", g_fail);
    return g_fail ? 1 : 0;
}
