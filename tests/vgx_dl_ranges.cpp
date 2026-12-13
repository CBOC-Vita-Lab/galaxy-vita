// Exercise the actual cold-list builder, guest generation checks and vertex planner.
#include "../platform/vgx/src/vgx_dlcache.cpp"
#include "vgx_hle.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdarg>
#include <random>

namespace vgx {
bool LogEnabled() { return false; }
uint64_t CurrentFrame() { return 1; }
uint32_t SoftXformLimit() { return 24; }
uint32_t RigidMergeListMax() { return 0; }
int CharaAAMode() { return 0; }
int EdgeAAMode() { return 0; }
bool StaticCullEnabled() { return true; }
int OcclCullMode() { return 0; }
CmdBuf& Pending() { std::abort(); }
}

static bool verified;
extern "C" void port_log_summary(const char* fmt, ...) {
    if (std::strncmp(fmt, "dl-ranges-x4:", 13)) return;
    va_list args;
    va_start(args, fmt);
    const unsigned checks = va_arg(args, unsigned), errors = va_arg(args, unsigned);
    va_end(args);
    assert(checks && !errors);
    verified = true;
}

using namespace vgx;
alignas(4096) static uint8_t ram[3 << 20];
static uint8_t* const list = ram + 1;
static constexpr int attrs[] = {9, 10, 11, 13};

static unsigned Generate(unsigned segments, bool mixed) {
    std::mt19937 rng(1234);
    uint8_t* p = list;
    for (unsigned i = 0; i < segments; ++i) {
        if (i % 13 == 0) { *p++ = 0; *p++ = 0x98; *p++ = 0; *p++ = 0; }
        *p++ = mixed && (i & 1) ? 0x99 : 0x98;
        *p++ = 0;
        const unsigned count = *p++ = 3 + rng() % 6;
        for (unsigned v = 0; v < count; ++v)
            for (unsigned k = 0; k < 4; ++k) {
                const unsigned idx = (i + 1 == segments && v + 1 == count) ? 65535 : 3 + k + rng() % 8100;
                *p++ = idx >> 8;
                *p++ = idx;
            }
    }
    assert(p < ram + (1 << 20));
    hle::NotifyGuestWrite(list, p - list);
    return p - list;
}

static void Compare(unsigned bytes) {
    Entry ref, fast;
    g_boundsGuard = false;
    assert(Build(ref, list, bytes));
    g_boundsGuard = true;
    assert(Build(fast, list, bytes));
    assert(ref.idxMask == fast.idxMask && ref.fmtMask == fast.fmtMask && ref.genList == fast.genList);
    assert(ref.hash == fast.hash && ref.totalVerts == fast.totalVerts && ref.verts == fast.verts);
    assert(ref.segs.size() == fast.segs.size() && ref.rowBoxes.size() == fast.rowBoxes.size());
    for (size_t i = 0; i < ref.segs.size(); ++i) assert(ref.segs[i].posMtxMax == fast.segs[i].posMtxMax);
    for (size_t i = 0; i < ref.rowBoxes.size(); ++i) {
        const auto& a = ref.rowBoxes[i];
        const auto& b = fast.rowBoxes[i];
        assert(a.row == b.row && a.r == b.r && !std::memcmp(a.c, b.c, sizeof a.c));
        assert(!std::memcmp(a.mn, b.mn, sizeof a.mn) && !std::memcmp(a.mx, b.mx, sizeof a.mx));
    }
    for (int attr : attrs) {
        const auto& a = ref.arr[attr-9];
        const auto& b = fast.arr[attr-9];
        assert(a.p == b.p && a.stride == b.stride && a.lo == b.lo && a.hi == b.hi && a.gen == b.gen);
    }
}

static void Bench(unsigned bytes) {
    Entry e;
    const auto time = [&](bool guard) {
        g_boundsGuard = guard;
        auto t = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) assert(Build(e, list, bytes));
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now()-t).count()/20.;
    };
    std::array<double, 9> old{}, fast{};
    for (unsigned i = 0; i < old.size(); ++i) {
        if (i & 1) { old[i] = time(false); fast[i] = time(true); }
        else { fast[i] = time(true); old[i] = time(false); }
    }
    std::sort(old.begin(), old.end());
    std::sort(fast.begin(), fast.end());
    std::printf("host Build %zu strips / %u vertices: individual %.1f us, aggregate %.1f us (%.2fx)\n",
                e.segs.size(), e.totalVerts, old[4], fast[4], old[4] / fast[4]);
}

int main(int argc, char**) {
    hle::RegisterGuestRam(ram, sizeof ram);
    InitState(g);
    std::mt19937 rng(797);
    for (unsigned i = 1 << 20; i < sizeof ram; ++i) ram[i] = rng();
    for (int i = 0; i < 4; ++i) {
        const int a = attrs[i];
        const unsigned step = i < 2 ? 6 : 4;
        g.vcd[a] = 3;
        g.arrays[a] = {ram + (1 << 20) + i * (1 << 19) + 1, step * 65536, step, true};
    }
    for (int fmt : {0, 1}) {
        g.vat[fmt][9] = {static_cast<uint8_t>(1-fmt), 3, 2};
        g.vat[fmt][10] = {0, 3, 0};
        g.vat[fmt][11] = {1, 5, 0};
        g.vat[fmt][13] = {1, 3, 9};
    }
    g.layoutDirty = true;
    if (argc > 1) { Bench(Generate(5000, false)); return 0; }
    for (bool mixed : {false, true}) {
        for (unsigned n : {1u, 2u, 17u, 5000u}) Compare(Generate(n, mixed));
        const auto bytes = Generate(10, mixed);
        Entry e;
        assert(!Build(e, list, bytes-1) && g_buildWhy == BrTruncated);
        for (int a : attrs) {
            auto& ar = g.arrays[a];
            const auto saved = ar;
            ar.size -= 3;
            assert(!Build(e, list, bytes) && g_buildWhy == BrBounds);
            ar = saved;
            ar.stride = UINT32_MAX;
            assert(!Build(e, list, bytes) && g_buildWhy == BrBounds);
            ar = saved;
            ar.data = nullptr;
            assert(!Build(e, list, bytes) && g_buildWhy == BrBounds);
            ar = saved;
            ar.stride = 0;
            Compare(bytes);
            ar = saved;
        }
    }
    const long mode = EnvInt("GXV_DECODE_X4", 0);
    assert(verified == (mode == 2));
    std::printf("dl-ranges-x4 mode %ld: spans, generations, hash, bytes, mixed formats and rejected bounds match\n", mode);
}
