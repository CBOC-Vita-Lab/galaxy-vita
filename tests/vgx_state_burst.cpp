// GXV_STATE_BURST: build with the null-backend units from tools/test_vgx_fe2.sh,
// replacing BOTH tests/vgx_fe_work.cpp and vgx_state.cpp with this translation unit.
// Include the parser to exercise the exact internal run boundary, including cut commands.
#include "../platform/vgx/src/vgx_state.cpp"
#include "../platform/vgx/src/vgx_fesplit.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace {
using Bytes = std::vector<uint8_t>;
void Word(Bytes& b, uint32_t w) {
    for (int shift = 24; shift >= 0; shift -= 8) b.push_back(static_cast<uint8_t>(w >> shift));
}
void BP(Bytes& b, unsigned r, unsigned v) {
    b.push_back(0x61);
    Word(b, (r << 24) | (v & 0xFFFFFF));
}
void XF(Bytes& b, unsigned addr, unsigned n, uint32_t v) {
    b.push_back(0x10);
    Word(b, ((n - 1) << 16) | addr);
    for (unsigned i = 0; i < n; ++i) Word(b, i + 1 == n ? v : 0x7FC00001u + i);
}
uint32_t Rnd() {
    static uint32_t x = 0x86175F3Au;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}
unsigned runs;
bool GridTest() {
    using namespace vgx;
    using namespace vgx::oceangrid;
    Bytes packets(kPacket * (kMaxRows + 1));
    for (unsigned i = 0; i <= kMaxRows; ++i) {
        packets[i*kPacket] = 0x98;
        packets[i*kPacket+2] = kVerts;
    }
    for (size_t n = 0; n <= packets.size(); ++n)
        if (Scan(packets.data(), n) != std::min<size_t>(kMaxRows, n / kPacket)) return false;
    for (unsigned byte = 0; byte < 3; ++byte) {
        packets[2*kPacket + byte] ^= 1;
        if (Scan(packets.data(), packets.size()) != 2) return false;
        packets[2*kPacket + byte] ^= 1;
    }
    Bytes src(24*kVerts), next(src), uv(4*8*kVerts), uvNext(uv);
    const uint8_t* left[4], *right[4];
    for (unsigned m = 0; m < 4; ++m) {
        left[m] = uv.data() + m*8*kVerts;
        right[m] = uvNext.data() + m*8*kVerts;
    }
    if (!SameSeam(src.data(), next.data(), left, right)) return false;
    for (unsigned i = 1; i < kVerts; i += 2) for (unsigned field = 0; field < 48; ++field) {
        auto& b = field < 16 ? next[i*24+field] : uvNext[8*((field-16)/8*kVerts+i) + field%8];
        b ^= 1;
        if (SameSeam(src.data(), next.data(), left, right)) return false;
        b ^= 1;
    }
    Bytes vertices(kCapacity * kStride), row(kVerts * kStride);
    for (auto& b : vertices) b = static_cast<uint8_t>(Rnd());
    uint16_t orig[kIndices], joined[kMaxRows * kIndices];
    if (PrimIndices(0x98, kVerts, 0, orig) != kIndices) return false;
    for (unsigned rows = 2; rows <= kMaxRows; ++rows) {
        const unsigned base = 65536 - (rows + 1) * kSide;
        if (PrimIndices(kPrim, (rows + 1)*kSide, base, joined) != rows*kIndices) return false;
        for (unsigned r = 0; r < rows; ++r) {
            for (unsigned i = 0; i < kVerts; ++i) {
                const unsigned off = (r + !(i & 1)) * kSide + i/2;
                std::memcpy(row.data() + i*kStride, vertices.data() + off*kStride, kStride);
            }
            for (unsigned i = 0; i < kIndices; ++i) {
                const unsigned index = joined[r*kIndices+i] - base;
                if (index >= (rows + 1)*kSide || std::memcmp(vertices.data() + index*kStride, row.data() + orig[i]*kStride, kStride))
                    return false;
            }
        }
    }
    return !PrimIndices(kPrim, 49, 0, nullptr) && !PrimIndices(kPrim, kCapacity + kSide, 0, nullptr);
}
bool StripTest(unsigned maps) {
    using namespace vgx;
    uint8_t vcd[26] = {};
    VtxAttrFmt vat[8][26]{};
    vcd[A_POS] = vcd[A_CLR0] = T_DIRECT;
    vat[0][A_CLR0].type = 5;
    ArrayRef arrays[26]{};
    Bytes uv[4];
    for (unsigned i = 0; i < maps; ++i) {
        vcd[A_TEX0+i] = T_INDEX16;
        uv[i].resize(1200 * 8 + 1);
        for (auto& b : uv[i]) b = static_cast<uint8_t>(Rnd());
        arrays[A_TEX0+i] = {uv[i].data()+1, 1200*8, 8, true};
    }
    PlanCache pc{};
    bool dirty = true;
    const Plan& p = GetPlanIn(pc, dirty, vcd, vat, 0, false);
    const unsigned size = p.layout.stride * 50;
    Bytes a(size + 32, 0x55), b(a), data;
    for (unsigned row = 0; row < 24; ++row) {
        b.assign(size + 32, 0x55);
        data = {0}; // unaligned FIFO payload
        for (unsigned i = 0; i < 50; ++i) {
            for (int k = 0; k < 4; ++k) Word(data, Rnd());
            for (unsigned m = 0; m < maps / 2; ++m) Word(data, (row*50+i)*0x10001u);
        }
        uint8_t* s = data.data()+1;
        uint32_t oob = 0;
        DecodeVerticesGeneral(p, s, 50, a.data()+3, nullptr, true, arrays, false, &oob);
        if (oob || !TryLinearStrip(p, s, arrays, b.data()+3) || a != b) return false;
        if (!CheckLinearStrip(p, s, arrays, b.data()+3, false, &oob) || a != b) return false;
        for (unsigned first = 0; first < 48; first += 2) {
            for (unsigned n = 3; n <= 50 - first; ++n) {
                Bytes guard(size + 32, 0xa7), expected(guard);
                const uint8_t* sub = s + first * p.streamSize;
                DecodeVerticesGeneral(p, sub, n, expected.data()+3, nullptr, true, arrays, false, &oob);
                if (oob || !TryLinearStrip(p, sub, arrays, guard.data()+3, n) || expected != guard) return false;
            }
        }
        if (TryLinearStrip(p, s, arrays, b.data(), 0) || TryLinearStrip(p, s, arrays, b.data(), 51)) return false;
        for (unsigned v = 0; v < 50; ++v) for (unsigned m = 0; m < maps; ++m) {
            uint8_t& byte = s[v*p.streamSize + 17 + 2*m];
            byte ^= 1;
            b.assign(size+32, 0x35);
            if (TryLinearStrip(p, s, arrays, b.data()+3) || b != Bytes(size+32, 0x35)) return false;
            byte ^= 1;
        }
        for (unsigned m = 0; m < maps; ++m) {
            auto& ref = arrays[A_TEX0+m];
            const auto saved = ref;
            ref.size = (row + 1)*50*8 - 1;
            if (TryLinearStrip(p,s,arrays,b.data())) return false;
            ref = saved; ref.le = false;
            if (TryLinearStrip(p,s,arrays,b.data())) return false;
            ref = saved; ref.stride = 4;
            if (TryLinearStrip(p,s,arrays,b.data())) return false;
            ref = saved;
        }
    }
    for (int fast : {0,1,1,0}) {
        auto start = std::chrono::steady_clock::now();
        for (int j = 0; j < 30000; ++j) {
            data[1] = static_cast<uint8_t>(j);
            if (fast) {
                if (!TryLinearStrip(p,data.data()+1,arrays,b.data())) return false;
            } else DecodeVerticesGeneral(p,data.data()+1,50,b.data(),nullptr,true,arrays,false);
            asm volatile("" : : "r"(b.data()) : "memory");
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
        std::printf("UV strip: %u maps, fast %d, %.1f host ns/strip\n", maps, fast, ns / 30000);
    }
    return true;
}
bool Check(const Bytes& b, size_t len, uint32_t mask) {
    using namespace vgx;
    static State before, after;
    g.bpMask = mask;
    g.xfPosRowsDirty = 0;
    g.xfMtxDirty = false;
    std::memcpy(&before, &g, sizeof g);
    const uint8_t* p = b.data();
    uint32_t cmds = 0;
    const uint8_t* stop = StateRun<false>(p, p + len, cmds);
    std::memcpy(&after, &g, sizeof g);
    for (int mode : {1, 2}) {
        std::memcpy(&g, &before, sizeof g);
        uint32_t n = 0;
        const uint8_t* result = StateRun<false, true>(p, p + len, n, mode);
        if (stop != result || cmds != n || std::memcmp(&after, &g, sizeof g)) {
            std::printf("FAIL run %u, len %zu, mode %d, consumed %td vs %td, commands %u vs %u\n",
                        runs, len, mode, stop - p, result - p, cmds, n);
            return false;
        }
    }
    ++runs;
    return true;
}
bool SlVictimTest() {
    using namespace vgx;
    alignas(32) static uint8_t lists[2 * 32768 + 32]{};
    uint8_t* const a = lists;
    uint8_t* const b = lists + 32768;
    SlFront& fa = SlFrontOf(a);
    SlFront& fb = SlFrontOf(b);
    if (&fa != &fb || &SlVictim(a) == &SlVictim(b)) return false;

    SlEntry* const ea = SlFind(a);
    SlEntry* const eb = SlFind(b);
    SlRemember(fa, a, ea);
    SlRemember(fb, b, eb);
    if (fa.list != b || SlVictim(a).list != a || SlVictim(a).e != ea) return false;
    // With a single home-slot table entry, the displaced-list shortcut avoids the old table lookup's one probe.
    const SlFront& previous = SlVictim(a);
    const bool victimHit = previous.list == a && previous.e == ea;
    const uint32_t home = SlHash(a) & (kSlSlots - 1);
    const unsigned oldLookupProbes = g_slTable[home].list == a ? 1u : 0u;
    if (!victimHit || oldLookupProbes != 1 || SlLookup(a) != ea) return false;

    const void* lo[] = {a};
    const void* hi[] = {a + 1};
    const StateListStore dropped = StateListsSceneGone(lo, hi, 1, 1);
    if (dropped.dropped != 1 || dropped.entries != 1 || SlVictim(a).list || SlVictim(a).e ||
        SlFrontOf(b).list || SlLookup(a) || SlLookup(b) != eb) return false;
    SlRemember(SlFrontOf(b), b, SlLookup(b));
    if (SlFrontOf(b).list != b || SlFrontOf(b).e != eb) return false;

    const StateListStore tornDown = StateListsSceneGone(nullptr, nullptr, 0, 2);
    return tornDown.dropped == 1 && tornDown.entries == 0 && g_slStore.empty() &&
           SlFrontOf(b).list == nullptr && SlVictim(b).list == nullptr && SlLookup(b) == nullptr;
}
bool PaletteTest() {
    using namespace vgx;
    static State regs{};
    for (int shape : {1, 2, 3}) {
        VsKey vs{};
        vs.perVtxPos = shape;
        const int rows = shape == 1 ? 64 : PalRowsOfKey(shape);
        const int normals = shape == 1 ? 32 : rows;
        const uint32_t words = 4 * (rows + normals);
        UniArena arena;
        uint32_t off[UB_COUNT]{}, len[UB_COUNT]{};
        split::BlockCtx ctx{&arena, off, len, true, false, 1};
        for (unsigned j = 0; j < 1000; ++j) {
            // Changed position, changed normal, same data, stale data, and
            // signed zero in a padding lane. Exercise arena reallocation too.
            const unsigned change = j % 5;
            const auto previous = off[UB_PAL];
            uint32_t bits = Rnd();
            if (change == 0) std::memcpy(&regs.xfPos[Rnd()%rows][Rnd()%4], &bits, 4);
            if (change == 1) std::memcpy(&regs.xfNrm[Rnd()%normals][Rnd()%3], &bits, 4);
            if (change == 4) arena[previous + words - 1] = -0.f;
            ctx.stale = j == 0 || change == 3;
            float oracle[384] = {};
            std::memcpy(oracle, regs.xfPos, rows * 16);
            for (int i = 0; i < normals; ++i) std::memcpy(oracle + (rows + i)*4, regs.xfNrm[i], 12);
            const bool hit = !ctx.stale && !std::memcmp(arena.data()+previous, oracle, words * 4);
            if (split::BuildMtxC(ctx, regs, vs, false) != ~0ull || len[UB_PAL] != words ||
                hit != (previous == off[UB_PAL]) || std::memcmp(arena.data()+off[UB_PAL], oracle, words * 4)) return false;
        }
    }
    std::puts("palette: 3000 repeat/change/resize cases match");
    return true;
}
bool PositionRowsTest() {
    using namespace vgx;
    uint32_t input[12]{};
    float oracle[64][4]{};
    std::memcpy(oracle, g.xfPos, sizeof oracle);
    for (unsigned row = 0; row <= 61; ++row) {
        for (unsigned word = 0; word < 12; ++word) {
            std::memcpy(input, oracle[row], sizeof input);
            input[word] ^= 0x80000000u | Rnd();
            if (word == 4) input[word] = 0x7fc01234u;
            if (word == 9) input[word] = 0x80000000u;
            const bool changed = std::memcmp(oracle[row], input, sizeof input) != 0;
            std::memcpy(oracle[row], input, sizeof input);
            const uint64_t prior = 1ull << ((row + 5) % 64);
            g.xfPosRowsDirty = prior;
            WriteXF(row*4, 12, input);
            if (std::memcmp(g.xfPos, oracle, sizeof oracle) ||
                g.xfPosRowsDirty != (prior | (changed ? 7ull << row : 0ull))) return false;
            g.xfPosRowsDirty = 0;
            WriteXF(row*4, 12, input);
            if (g.xfPosRowsDirty || std::memcmp(g.xfPos, oracle, sizeof oracle)) return false;
        }
    }
    return true;
}
void Bench(const char* name, const Bytes& b) {
    using namespace vgx;
    for (int mode : {0, 1, 1, 0}) {
        uint32_t cmds = 0;
        const uint8_t* p = b.data();
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 1500; ++i) {
            if (mode) StateRun<false, true>(p, p + b.size(), cmds, mode);
            else StateRun<false>(p, p + b.size(), cmds);
        }
        double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count();
        std::printf("%s mode %d: %.2f host ns/command\n", name, mode, ns / cmds);
    }
}
} // namespace
int main() {
    using namespace vgx;
    if (!GridTest()) { std::fprintf(stderr, "FAIL: ocean grid topology or seams\n"); return 1; }
    if (!SlVictimTest()) { std::fprintf(stderr, "FAIL: state-list victim cache\n"); return 1; }
    if (!StripTest(2) || !StripTest(4)) { std::fprintf(stderr, "FAIL: linear UV strip\n"); return 1; }
    if (!PaletteTest()) { std::fprintf(stderr, "FAIL: palette\n"); return 1; }
    if (!PositionRowsTest()) { std::fprintf(stderr, "FAIL: position rows\n"); return 1; }
    for (int trigger : {0x45, 0x47, 0x48, 0x52, 0x65, 0xFE, 0xFF}) {
        for (int prefix = 1; prefix <= 8; ++prefix) {
            Bytes b;
            for (int j = 0; j < prefix; ++j) BP(b, 0xD0, 0);
            BP(b, trigger, 0);
            BP(b, 0xD0, 0);
            for (size_t len = 0; len <= b.size(); ++len)
                if (!Check(b, len, 0xFFFFFF)) return 1;
        }
    }
    for (unsigned addr : {0u, 1u, 244u, 255u, 0x400u, 0x457u, 0x45Fu, 0x500u, 0x5F8u, 0x5FFu, 0x1009u, 0x1018u}) {
        for (unsigned n = 1; n <= 16; ++n) {
            Bytes b;
            XF(b, addr, n, 0x80000000);
            XF(b, addr, n, 0x80000000);
            XF(b, addr, n, 0);
            for (size_t len = 0; len <= b.size(); ++len)
                if (!Check(b, len, 0xFFFFFF)) return 1;
        }
    }
    Bytes mixed, repeats;
    for (unsigned i = 0; i < 2500; ++i) {
        Bytes b;
        for (unsigned j = 0; j < 24; ++j) {
            unsigned reg = 0xC0 + Rnd() % 40;
            BP(b, reg, Rnd() % 6 ? g.bp[reg] : Rnd());
        }
        XF(b, (Rnd() % 16) * 12, 12, Rnd());
        if (!Check(b, b.size(), i % 3 ? 0xFFFFFFu : Rnd() & 0xFFFFFFu)) return 1;
        if (i < 192) mixed.insert(mixed.end(), b.begin(), b.end());
    }
    for (unsigned i = 0; i < 4800; ++i) BP(repeats, 0xD0 + i % 16, i % 16);
    std::printf("state-burst: %u runs; %llu BP extra, %llu XF single-pass; %llu checked, %llu differ\n", runs,
                static_cast<unsigned long long>(g_burst.bp), static_cast<unsigned long long>(g_burst.xf),
                static_cast<unsigned long long>(g_burst.checked), static_cast<unsigned long long>(g_burst.bad));
    if (!g_burst.bp || (RegShadow() == 1) != (g_burst.xf != 0) || !g_burst.checked || g_burst.bad) return 1;
    Bench("BP repeats", repeats);
    Bench("Mixed BP+XF", mixed);
    return 0;
}
